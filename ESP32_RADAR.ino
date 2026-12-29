// V-LD3 Radar host (Arduino IDE)
//
//   V-LD3 Radar sensor --UART--> V-LD3 Radar host --USB cable--> Python desktop app (vld3_app.py)
//
// The ESP32 does what the Python scripts did on the PC:
//   1. sends the radar config to the radar          (sendConfig.py)
//   2. reads and parses the TLV frames              (dataParsing.py)
//   3. classifies targets by voting                 (targetClassification.py)
//   4. applies the detection zone + hold time       (detectionStatus.py)
//   5. talks to the desktop app over the USB serial port
//
// It also serves a web page over Wi-Fi (web.h). No extra libraries: everything comes with the ESP32 board package.

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <stdarg.h>
#include <math.h>
#include "config.h"
#include "default_cfg.h"

// NOTE: all types are declared before the first function on purpose.
// The Arduino IDE inserts function prototypes at the top of the sketch.

// ---------------------------------------------------------------- constants
static const uint8_t  MAGIC[8]    = {2, 1, 4, 3, 6, 5, 8, 7};
static const uint32_t HEADER_LEN  = 40;
static const uint32_t MAX_FRAME   = 8000;
static const size_t   RX_BUF      = 8192;
static const uint32_t TARGET_SIZE = 112;   // 1 uint32 ID + 27 floats
static const uint32_t TLV_TARGET_LIST = 308;
static const uint32_t TLV_CLASSIFIER  = 317;
static const int      MAX_T       = 20;
static const int      VOTE_SLOTS  = 5;     // each target remembers its last 5 votes
static const float    CONF        = 0.6f;  // radar must be more than 60% sure to cast a vote
static const float    MIN_VEL     = 0.3f;  // m/s: a known human slower than this gets no new votes
static const int      NUM_ZONES   = 2;     // two roads, each with one zone inside it (drawn in the app)
static const int      MAX_PTS     = 16;    // corners per zone
static const int      LOGN        = 40;
static const char*    CFG_PATH    = "/radar.cfg";

static_assert(VOTES_NEEDED >= 1 && VOTES_NEEDED <= 5, "VOTES_NEEDED must be 1 to 5 (config.h)");

enum RadarState { R_IDLE, R_CONFIGURING, R_RUNNING, R_STOPPED, R_ERROR };
static const char* STATE_NAME[] = {"idle", "configuring", "running", "stopped", "error"};

// ---------------------------------------------------------------- types
struct Track {
  bool     used;
  bool     seen;
  bool     wasHuman;            // labelled Human in the previous frame?
  uint32_t tid;
  int8_t   votes[VOTE_SLOTS];   // newest first; 0 = empty slot, +1 human, -1 non-human
};

struct Zone {                   // one detection zone (polygon, normally 4 corners, radar coordinates in meters)
  uint8_t n;                    // number of corners, 0 = not drawn
  float   x[MAX_PTS];           // x = left/right (positive = right)
  float   y[MAX_PTS];           // y = distance in front of the radar
};

struct Road {                   // one road drawn in the app: a centre line + width, with its zone inside it
  bool    set;                  // false = not drawn
  float   v[9];                 // ax ay bx by width s0 s1 u0 u1  (s = along the road 0..1, u = across the road -1..1)
};                              // detection only uses the zone polygon; the road is stored so the app can show and edit it

struct TargetOut {
  uint32_t id;
  float x, y, z, vx, vy, vz, vr, pH, pN;
  bool  hasCls, inZone;
  int8_t label;
  int8_t voteSum, voteCnt;
};

struct Snap {
  uint32_t frame, seq, lastFrameMs;
  uint32_t pts;
  uint8_t  n;
  uint8_t  humansInZone;
  uint8_t  zoneHumans[NUM_ZONES];   // humans inside each zone in this frame
  TargetOut t[MAX_T];
};

// ---------------------------------------------------------------- globals
HardwareSerial    RadarSerial(1);
SemaphoreHandle_t mtx;             // protects snap, zones, roads, logs
SemaphoreHandle_t smtx;            // protects writes to Serial

volatile int  radarState = R_IDLE;
volatile bool reqApply = false, reqStop = false, reqStart = false, reqReset = false;
uint32_t      curBaud = BOOT_BAUD;
volatile uint32_t framesTotal = 0;
volatile uint32_t lastHumanMs = 0;

Zone          zones[NUM_ZONES];                          // the zone inside each road
Road          roads[NUM_ZONES];                          // the roads those zones belong to
volatile bool zFlip = false;                             // display only: mirrors left/right in the app
volatile uint32_t lastZoneMs[NUM_ZONES] = {0, 0};        // when a human was last seen in each zone
bool          relayState[3] = {false, false, false};     // true = relay energised

Track tracks[32];
Snap  snap;

char     logs[LOGN][100];
uint32_t logSeq = 0;

uint8_t rx[RX_BUF];
size_t  rxLen = 0;

volatile bool reqRestart = false;
uint32_t      restartAt = 0;

// radar UART diagnostics
uint32_t      lastRxCount = 0;
char          lastRxPreview[40] = "";

// desktop app link
volatile bool hostActive = false;       // an app said hello and keeps talking: frames and logs are streamed to it
uint32_t      hostSeenMs = 0;           // last command received from the app
bool          hostForceFrame = false;   // send a frame right away (after hello)

int  webFd = -1;                        // >= 0 while a command from a browser is being handled
void webSend(int fd, const String& s);  // web.h
void wifiCommand(long id, const String& cmd, const String& raw);  // web.h

// ---------------------------------------------------------------- log ring
void rlog(const char* fmt, ...) {
  char b[100];
  va_list a;
  va_start(a, fmt);
  vsnprintf(b, sizeof b, fmt, a);
  va_end(a);
  if (hostActive) { String s = String("L ") + b + "\n"; serialRaw(s); }   // app attached: protocol line
  else Serial.println(b);                                                  // otherwise plain text for the Serial Monitor
  xSemaphoreTake(mtx, portMAX_DELAY);
  strncpy(logs[logSeq % LOGN], b, sizeof logs[0]);
  logs[logSeq % LOGN][sizeof logs[0] - 1] = 0;
  logSeq++;
  xSemaphoreGive(mtx);
}

// ---------------------------------------------------------------- helpers
static inline uint32_t rd32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }
static inline float    rdf(const uint8_t* p)  { float v;    memcpy(&v, p, 4); return v; }

bool detectedNow() {
  uint32_t now = millis();
  bool fresh = (now - snap.lastFrameMs) < 2000;
  if (fresh && snap.humansInZone > 0) return true;
  return lastHumanMs != 0 && (now - lastHumanMs) < (uint32_t)HOLD_MS;
}

Track* getTrack(uint32_t tid) {
  for (int i = 0; i < 32; i++) if (tracks[i].used && tracks[i].tid == tid) return &tracks[i];
  for (int i = 0; i < 32; i++) if (!tracks[i].used) {
    memset(&tracks[i], 0, sizeof(Track));
    tracks[i].used = true;
    tracks[i].tid = tid;
    return &tracks[i];
  }
  return nullptr;
}

// ---------------------------------------------------------------- frame handling
bool pointInZone(const Zone& z, float px, float py) {   // ray casting (same formula as the app)
  if (z.n < 3) return false;
  bool in = false;
  for (int i = 0, j = z.n - 1; i < z.n; j = i++) {
    if (((z.y[i] > py) != (z.y[j] > py)) &&
        (px < (z.x[j] - z.x[i]) * (py - z.y[i]) / (z.y[j] - z.y[i]) + z.x[i])) in = !in;
  }
  return in;
}

void pushVote(Track* t, int v) {          // newest vote goes in on the left, oldest drops out
  for (int k = VOTE_SLOTS - 1; k > 0; k--) t->votes[k] = t->votes[k - 1];
  t->votes[0] = (int8_t)v;
}

void handleFrame(const uint8_t* f, uint32_t total) {
  uint32_t frameNum = rd32(f + 20);
  uint32_t pts      = rd32(f + 28);
  uint32_t ntlv     = rd32(f + 32);

  const uint8_t *pT = nullptr, *pC = nullptr;
  uint32_t lT = 0, lC = 0;
  size_t off = HEADER_LEN;
  for (uint32_t i = 0; i < ntlv; i++) {
    if (off + 8 > total) break;
    uint32_t type = rd32(f + off), len = rd32(f + off + 4);
    if (off + 8 + len > total) break;
    if (type == TLV_TARGET_LIST) { pT = f + off + 8; lT = len; }
    if (type == TLV_CLASSIFIER)  { pC = f + off + 8; lC = len; }
    off += 8 + len;
  }

  int nT = lT / TARGET_SIZE;
  if (nT > MAX_T) nT = MAX_T;

  for (int i = 0; i < 32; i++) tracks[i].seen = false;

  Snap s;
  memset(&s, 0, sizeof s);
  s.frame = frameNum;
  s.pts = pts;
  s.n = nT;
  s.lastFrameMs = millis();

  // copy of the zones: they can be edited from the app at any time
  Zone zl[NUM_ZONES];
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (int k = 0; k < NUM_ZONES; k++) zl[k] = zones[k];
  xSemaphoreGive(mtx);

  // fast detection: a label is given after VOTES_NEEDED votes (config.h)
  const int maxUnknown = VOTE_SLOTS - VOTES_NEEDED;      // empty vote slots allowed before a label is given

  for (int i = 0; i < nT; i++) {
    const uint8_t* p = pT + i * TARGET_SIZE;
    TargetOut& o = s.t[i];
    o.id = rd32(p);
    float x = rdf(p + 4), y = rdf(p + 8);
    o.z = rdf(p + 12);
    float vx = rdf(p + 16), vy = rdf(p + 20);
    o.vz = rdf(p + 24);
    o.x = x; o.y = y; o.vx = vx; o.vy = vy;

    // radar probabilities (0.5 / 0.5 means "no decision")
    o.hasCls = lC >= (uint32_t)(2 * (i + 1));
    float pN = 0.5f, pH = 0.5f;
    if (o.hasCls) { pN = pC[2 * i] / 128.0f; pH = pC[2 * i + 1] / 128.0f; }
    o.pN = pN; o.pH = pH;

    // speed towards or away from the radar
    float r3 = sqrtf(x * x + y * y + o.z * o.z);
    o.vr = (r3 > 0) ? (x * vx + y * vy + o.z * o.vz) / r3 : 0.0f;

    // classify by voting (HumanClassifier.update)
    Track* tr = getTrack(o.id);
    if (tr) {
      tr->seen = true;
      bool still = tr->wasHuman && fabsf(o.vr) < MIN_VEL;   // known human, almost still: no new votes
      if (pN != 0.5f && !still) {
        if (pN > CONF) pushVote(tr, -1);
        if (pH > CONF) pushVote(tr, +1);
      }
      int sum = 0, empty = 0;
      for (int k = 0; k < VOTE_SLOTS; k++) { sum += tr->votes[k]; if (!tr->votes[k]) empty++; }
      if (empty > maxUnknown || sum == 0) { tr->wasHuman = false; o.label = 0;  }   // Unknown
      else if (sum < 0)                    { tr->wasHuman = false; o.label = -1; }   // Non-Human
      else                                 { tr->wasHuman = true;  o.label = 1;  }   // Human
      o.voteSum = sum;
      o.voteCnt = VOTE_SLOTS - empty;
    }

    // what counts as a detection: every tracked target
    bool counted = true;   // every tracked target is an object, whatever the classifier says

    // inside a zone? (point in polygon on the floor plan)
    o.inZone = false;
    for (int k = 0; k < NUM_ZONES; k++) {
      if (pointInZone(zl[k], x, y)) {
        o.inZone = true;
        if (counted) s.zoneHumans[k]++;
      }
    }
    if (counted && o.inZone) s.humansInZone++;
  }

  for (int i = 0; i < 32; i++) if (tracks[i].used && !tracks[i].seen) tracks[i].used = false;

  xSemaphoreTake(mtx, portMAX_DELAY);
  s.seq = snap.seq + 1;
  snap = s;
  if (s.humansInZone > 0) lastHumanMs = millis();
  for (int k = 0; k < NUM_ZONES; k++) if (s.zoneHumans[k] > 0) lastZoneMs[k] = millis();
  xSemaphoreGive(mtx);
  framesTotal++;
}

// ---------------------------------------------------------------- radar UART
int findMagic(const uint8_t* b, size_t n) {
  for (size_t i = 0; i + 8 <= n; i++)
    if (b[i] == 2 && memcmp(b + i, MAGIC, 8) == 0) return (int)i;
  return -1;
}

void processRx() {
  for (;;) {
    int idx = findMagic(rx, rxLen);
    if (idx < 0) {
      if (rxLen > 7) { memmove(rx, rx + rxLen - 7, 7); rxLen = 7; }
      return;
    }
    if (idx > 0) { memmove(rx, rx + idx, rxLen - idx); rxLen -= idx; }
    if (rxLen < 16) return;
    uint32_t total = rd32(rx + 12);
    if (total < HEADER_LEN || total > MAX_FRAME) {   // bad length: skip marker, resync
      memmove(rx, rx + 8, rxLen - 8); rxLen -= 8;
      continue;
    }
    if (rxLen < total) return;
    handleFrame(rx, total);
    memmove(rx, rx + total, rxLen - total);
    rxLen -= total;
  }
}

void pumpRadar() {
  uint8_t tmp[512];
  int avail;
  while ((avail = RadarSerial.available()) > 0) {
    if (avail > (int)sizeof tmp) avail = sizeof tmp;
    int n = RadarSerial.readBytes(tmp, avail);
    if (n <= 0) break;
    if (rxLen + n > RX_BUF) rxLen = 0;
    memcpy(rx + rxLen, tmp, n);
    rxLen += n;
    processRx();
  }
}

void drainRadar() {
  while (RadarSerial.available()) RadarSerial.read();
  rxLen = 0;
}

bool hasText(const uint8_t* b, size_t n, const char* s) {
  size_t m = strlen(s);
  for (size_t i = 0; i + m <= n; i++) if (memcmp(b + i, s, m) == 0) return true;
  return false;
}

// Send one CLI command and wait for "Done" (true) or "Error"/timeout (false).
bool radarCommand(const char* cmd, uint32_t waitMs, bool quiet) {
  drainRadar();
  RadarSerial.print(cmd);
  RadarSerial.print('\n');
  uint8_t resp[400];
  size_t n = 0;
  uint32_t total = 0;
  uint32_t t0 = millis();
  bool done = false, err = false;
  while (millis() - t0 < waitMs) {
    while (RadarSerial.available()) {
      uint8_t c = RadarSerial.read();
      total++;
      if (n < sizeof resp) resp[n++] = c;
      else { memmove(resp, resp + 200, 200); n = 200; resp[n++] = c; }
    }
    done = hasText(resp, n, "Done");
    err  = hasText(resp, n, "Error");
    if (done || err) break;
    delay(1);
  }
  lastRxCount = total;
  size_t pv = n < 32 ? n : 32;
  for (size_t i = 0; i < pv; i++) lastRxPreview[i] = (resp[i] >= 32 && resp[i] < 127) ? (char)resp[i] : '.';
  lastRxPreview[pv] = 0;
  if (!quiet) {
    rlog("%s -> %s", cmd, done ? "Done" : "FAILED");
    if (!done) rlog("  radar sent %u bytes: \"%s\"", (unsigned)total, lastRxPreview);
  }
  return done;
}

void setBaud(uint32_t b) {
  RadarSerial.updateBaudRate(b);
  curBaud = b;
}

void radarHardReset() {
  if (RADAR_RST_PIN < 0) return;
  pinMode(RADAR_RST_PIN, OUTPUT);
  digitalWrite(RADAR_RST_PIN, LOW);
  delay(50);
  pinMode(RADAR_RST_PIN, INPUT);       // module has its own pull-up
  setBaud(BOOT_BAUD);
  delay(1500);                         // radar boots into CLI at 115200
  drainRadar();
  rlog("Radar reset");
}

// Reach the CLI whatever state the radar is in.
bool radarConnect() {
  uint32_t got[2] = {0, 0};
  if (RADAR_RST_PIN >= 0) {
    radarHardReset();
    if (radarCommand("sensorStop 0", 1000, true)) return true;
    got[0] += lastRxCount;
  }
  const uint32_t bauds[2] = {BOOT_BAUD, RUN_BAUD};
  for (int attempt = 0; attempt < 3; attempt++)
    for (int i = 0; i < 2; i++) {
      setBaud(bauds[i]);
      RadarSerial.print('\n');            // wake the CLI
      delay(80);
      if (radarCommand("sensorStop 0", 800, true)) return true;
      got[i] += lastRxCount;
    }
  rlog("No answer. Bytes seen: %u at %u baud, %u at %u baud",
       (unsigned)got[0], (unsigned)BOOT_BAUD, (unsigned)got[1], (unsigned)RUN_BAUD);
  rlog("0 bytes = no signal: check GND, RX/TX wires, radar power.");
  rlog("Bytes but no Done = wrong baud, noise or signal levels.");
  return false;
}

// ---------------------------------------------------------------- faster frames
// The radar sends a frame every FAST_FRAME_MS instead of the period in the config file (frameCfg, 5th number).
// The file itself is not changed. FAST_FRAME_MS 0 = send the file exactly as it is.
String frameAdjust(const String& line) {
  if (FAST_FRAME_MS <= 0 || !line.startsWith("frameCfg")) return line;
  String tok[8];
  int n = 0, pos = 0, len = line.length();
  while (pos < len && n < 8) {
    while (pos < len && line[pos] == ' ') pos++;
    int e = pos;
    while (e < len && line[e] != ' ') e++;
    if (e > pos) tok[n++] = line.substring(pos, e);
    pos = e;
  }
  if (n < 7) return line;                              // frameCfg <chirps> <accum> <burst us> <bursts> <frame ms> <frames>
  if (tok[5].toFloat() <= (float)FAST_FRAME_MS) return line;
  tok[5] = String((int)FAST_FRAME_MS);
  String out = tok[0];
  for (int i = 1; i < n; i++) { out += ' '; out += tok[i]; }
  return out;
}

// ---------------------------------------------------------------- relays + fault
//   relay 1 = zone 1, relay 2 = zone 2: energised while a human is in the zone (+ hold time)
//   relay 3 = fault: FAIL-SAFE. It is energised only while everything is healthy, so it
//             also releases when the ESP32 loses power, resets or the radar stops talking.
//             Wire the fault line to COM + NC: closed = FAULT.
bool radarHealthy() {
  return radarState == R_RUNNING && snap.lastFrameMs != 0 &&
         (millis() - snap.lastFrameMs) < (uint32_t)FAULT_TIMEOUT_MS;
}

const char* faultReason() {
  if (radarState == R_ERROR)       return "radar did not answer or rejected the config";
  if (radarState == R_CONFIGURING) return "configuring the radar";
  if (radarState == R_STOPPED)     return "radar stopped";
  if (radarState == R_IDLE)        return "starting up";
  if (snap.lastFrameMs == 0 || (millis() - snap.lastFrameMs) >= (uint32_t)FAULT_TIMEOUT_MS)
    return "no data from the radar";
  return "";
}

bool zoneActive(int k) {   // human in zone k right now, or within the hold time
  if (radarState != R_RUNNING) return false;
  uint32_t now = millis();
  if ((now - snap.lastFrameMs) < 2000 && snap.zoneHumans[k] > 0) return true;
  return RELAY_HOLD_MS > 0 && lastZoneMs[k] != 0 && (now - lastZoneMs[k]) < (uint32_t)RELAY_HOLD_MS;
}

void setRelay(int idx, int pin, bool on) {
  relayState[idx] = on;
  if (pin < 0) return;
  digitalWrite(pin, (on != (bool)RELAY_ACTIVE_LOW) ? HIGH : LOW);
}

void updateRelays() {
  setRelay(0, RELAY1_PIN, zoneActive(0));
  setRelay(1, RELAY2_PIN, zoneActive(1));
  setRelay(2, RELAY3_PIN, radarHealthy());
}

void initRelays() {                    // everything off first: the fault relay stays released
  const int pins[3] = {RELAY1_PIN, RELAY2_PIN, RELAY3_PIN};
  for (int i = 0; i < 3; i++) {
    relayState[i] = false;
    if (pins[i] < 0) continue;
    digitalWrite(pins[i], RELAY_ACTIVE_LOW ? HIGH : LOW);
    pinMode(pins[i], OUTPUT);
    digitalWrite(pins[i], RELAY_ACTIVE_LOW ? HIGH : LOW);
  }
}

bool writeConfig(const char* text, size_t len) {
  File f = LittleFS.open(CFG_PATH, "w");
  if (!f) return false;
  f.write((const uint8_t*)text, len);
  f.close();
  return true;
}

bool sendConfig() {
  radarState = R_CONFIGURING;
  snap.lastFrameMs = 0;                // forget old data
  updateRelays();                      // fault relay releases, zone relays drop
  File f = LittleFS.open(CFG_PATH, "r");
  if (!f) { rlog("ERROR: config file not found"); radarState = R_ERROR; return false; }

  if (!radarConnect()) {
    rlog("ERROR: radar does not answer");
    f.close(); radarState = R_ERROR; return false;
  }
  rlog("Radar CLI reachable at %u baud", (unsigned)curBaud);

  while (f.available()) {
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.length() == 0 || line.startsWith("%")) continue;

    if (line.startsWith("baudRate")) {
      uint32_t nb = line.substring(8).toInt();
      if (nb != curBaud) {
        RadarSerial.print(line); RadarSerial.print('\n');
        RadarSerial.flush();
        delay(300);                    // let the radar switch speed
        setBaud(nb);
        drainRadar();
        rlog("%s -> ESP32 switched to %u baud", line.c_str(), (unsigned)nb);
        continue;
      }
    }
    String cmd = frameAdjust(line);
    if (cmd != line) rlog("Faster frames: %s", cmd.c_str());
    if (!radarCommand(cmd.c_str(), 2000, false)) {
      rlog("Stopped: radar rejected the command");
      f.close(); radarState = R_ERROR; return false;
    }
  }
  f.close();
  drainRadar();
  radarState = R_RUNNING;
  rlog("Config sent. Radar running.");
  return true;
}

void radarTask(void* arg) {
  static uint32_t retryAt = 0;
  static int autoTries = 0;
  static bool wasHealthy = false;
  delay(2500);                              // give the radar time to boot after power-up
  for (;;) {
    if (reqReset) {
      reqReset = false; radarHardReset(); radarState = R_IDLE;
      xSemaphoreTake(mtx, portMAX_DELAY);          // forget all objects so the app's graph clears
      uint32_t nextSeq = snap.seq + 1;             // a new seq sends the empty frame right away
      memset(&snap, 0, sizeof snap);
      snap.seq = nextSeq;
      memset(tracks, 0, sizeof tracks);
      lastHumanMs = 0;
      for (int k = 0; k < NUM_ZONES; k++) lastZoneMs[k] = 0;
      xSemaphoreGive(mtx);
    }
    if (reqApply) {
      reqApply = false;
      if (sendConfig()) {
        autoTries = 0;
      } else if (AUTO_START && autoTries < 8) {
        autoTries++;
        retryAt = millis() + 6000;
        rlog("Will retry in 6 s (%d/8)", autoTries);
      }
    }
    if (retryAt && (int32_t)(millis() - retryAt) > 0) { retryAt = 0; reqApply = true; }
    if (reqStop)  { reqStop = false;  if (radarCommand("sensorStop 0", 2000, false)) radarState = R_STOPPED; }
    if (reqStart) { reqStart = false; if (radarCommand("sensorStart 0 0 0 0", 2000, false)) radarState = R_RUNNING; }
    pumpRadar();
    updateRelays();
    bool healthy = radarHealthy();
    if (healthy != wasHealthy) {
      wasHealthy = healthy;
      if (healthy) rlog("Fault cleared: radar OK");
      else         rlog("FAULT: %s", faultReason());
    }
    if (STATUS_LED_PIN >= 0) digitalWrite(STATUS_LED_PIN, detectedNow() ? HIGH : LOW);
    delay(1);
  }
}

// ---------------------------------------------------------------- JSON for the app
String frameJson() {
  Snap s;
  xSemaphoreTake(mtx, portMAX_DELAY);
  s = snap;
  xSemaphoreGive(mtx);

  String j;
  j.reserve(3000);
  char b[460];
  bool det = detectedNow();
  bool healthy = radarHealthy();
  snprintf(b, sizeof b,
           "{\"f\":%u,\"pts\":%u,\"age\":%u,\"det\":%s,\"nz\":%u,\"state\":\"%s\","
           "\"z\":[%d,%d],\"rl\":[%d,%d,%d],\"fault\":%s,\"why\":\"%s\",\"cu\":%d,\"t\":[",
           (unsigned)s.frame, (unsigned)s.pts, (unsigned)(millis() - s.lastFrameMs),
           det ? "true" : "false", s.humansInZone, STATE_NAME[radarState],
           zoneActive(0) ? 1 : 0, zoneActive(1) ? 1 : 0,
           relayState[0] ? 1 : 0, relayState[1] ? 1 : 0, relayState[2] ? 1 : 0,
           healthy ? "false" : "true", faultReason(), (int)(COUNT_UNCLASSIFIED ? 1 : 0));
  j += b;
  for (int i = 0; i < s.n; i++) {
    const TargetOut& o = s.t[i];
    snprintf(b, sizeof b,
             "%s{\"id\":%u,\"x\":%.2f,\"y\":%.2f,\"z\":%.2f,\"vx\":%.2f,\"vy\":%.2f,\"vr\":%.2f,"
             "\"ph\":%.2f,\"pn\":%.2f,\"cls\":%d,\"zone\":%s,\"votes\":%d,\"n\":%d}",
             i ? "," : "", (unsigned)o.id, o.x, o.y, o.z, o.vx, o.vy, o.vr,
             o.hasCls ? o.pH : -1.0f, o.hasCls ? o.pN : -1.0f, o.label,
             o.inZone ? "true" : "false", o.voteSum, o.voteCnt);
    j += b;
  }
  j += "]}";
  return j;
}

String statusJson() {
  char b[200];
  snprintf(b, sizeof b, "{\"state\":\"%s\",\"baud\":%u,\"uptime\":%u,\"frames\":%u,\"heap\":%u}",
           STATE_NAME[radarState], (unsigned)curBaud, (unsigned)(millis() / 1000),
           (unsigned)framesTotal, (unsigned)ESP.getFreeHeap());
  return String(b);
}

// ---------------------------------------------------------------- zones
// Two roads, each holding one zone. Text format (app <-> ESP32 <-> flash):
//   flip 0
//   road 1 ax ay bx by width s0 s1 u0 u1   (the drawn line, its width and the zone's place inside the road; missing = not drawn)
//   poly 1 x1 y1 x2 y2 x3 y3 ...           (the zone's corners in meters, up to MAX_PTS; no numbers = not drawn)
//   poly 2 ...
String zonesText() {
  String t = String("flip ") + (zFlip ? "1" : "0") + "\n";
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (int k = 0; k < NUM_ZONES; k++) {
    if (!roads[k].set) continue;
    t += "road "; t += (k + 1);
    for (int i = 0; i < 9; i++) {
      char b[32];
      snprintf(b, sizeof b, " %.3f", (double)roads[k].v[i]);
      t += b;
    }
    t += "\n";
  }
  for (int k = 0; k < NUM_ZONES; k++) {
    t += "poly "; t += (k + 1);
    for (int i = 0; i < zones[k].n; i++) {
      char b[32];
      snprintf(b, sizeof b, " %.2f %.2f", (double)zones[k].x[i], (double)zones[k].y[i]);
      t += b;
    }
    t += "\n";
  }
  xSemaphoreGive(mtx);
  return t;
}

String zonesJson() {
  String j = String("{\"flip\":") + (zFlip ? "true" : "false") + ",\"zones\":[";
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (int k = 0; k < NUM_ZONES; k++) {
    if (k) j += ',';
    j += "{\"id\":"; j += (k + 1); j += ",\"p\":[";
    for (int i = 0; i < zones[k].n; i++) {
      char b[40];
      snprintf(b, sizeof b, "%s[%.2f,%.2f]", i ? "," : "", (double)zones[k].x[i], (double)zones[k].y[i]);
      j += b;
    }
    j += "]}";
  }
  j += "],\"roads\":[";
  bool firstRoad = true;
  for (int k = 0; k < NUM_ZONES; k++) {
    if (!roads[k].set) continue;
    if (!firstRoad) j += ',';
    firstRoad = false;
    j += "{\"id\":"; j += (k + 1); j += ",\"v\":[";
    for (int i = 0; i < 9; i++) {
      char b[24];
      snprintf(b, sizeof b, "%s%.3f", i ? "," : "", (double)roads[k].v[i]);
      j += b;
    }
    j += "]}";
  }
  xSemaphoreGive(mtx);
  j += "]}";
  return j;
}

void applyZonesText(const String& body) {
  Zone nz[NUM_ZONES];
  Road nr[NUM_ZONES];
  memset(nz, 0, sizeof nz);
  memset(nr, 0, sizeof nr);
  bool nf = false;
  int  pos = 0, len = body.length();
  while (pos < len) {
    int e = body.indexOf('\n', pos);
    if (e < 0) e = len;
    String line = body.substring(pos, e);
    pos = e + 1;
    line.trim();
    if (line.startsWith("flip")) {
      nf = line.substring(4).toInt() != 0;
    } else if (line.startsWith("road")) {
      const char* c = line.c_str() + 4;
      char* end;
      long id = strtol(c, &end, 10);
      if (end == c || id < 1 || id > NUM_ZONES) continue;
      c = end;
      Road& r = nr[id - 1];
      r.set = true;
      for (int i = 0; i < 9; i++) {
        r.v[i] = strtof(c, &end);
        if (end == c) { r.set = false; break; }
        c = end;
      }
      if (r.set) {                           // sanity check: coordinates in range, width positive
        for (int i = 0; i < 4; i++) if (r.v[i] < -100 || r.v[i] > 100) r.set = false;
        if (r.v[4] <= 0 || r.v[4] > 50) r.set = false;
      }
    } else if (line.startsWith("poly")) {
      const char* c = line.c_str() + 4;
      char* end;
      long id = strtol(c, &end, 10);
      if (end == c || id < 1 || id > NUM_ZONES) continue;
      c = end;
      Zone& z = nz[id - 1];
      z.n = 0;
      while (z.n < MAX_PTS) {
        float xv = strtof(c, &end); if (end == c) break; c = end;
        float yv = strtof(c, &end); if (end == c) break; c = end;
        if (xv < -100 || xv > 100 || yv < -100 || yv > 100) { z.n = 0; break; }
        z.x[z.n] = xv; z.y[z.n] = yv; z.n++;
      }
      if (z.n < 3) z.n = 0;                  // a zone needs at least 3 corners
    }
  }
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (int k = 0; k < NUM_ZONES; k++) { zones[k] = nz[k]; roads[k] = nr[k]; }
  zFlip = nf;
  xSemaphoreGive(mtx);
}

void saveZones() {
  Preferences p;
  p.begin("zones", false);
  p.putString("t", zonesText());
  p.end();
}

void loadZones() {                           // nothing saved yet = both zones not drawn
  Preferences p;
  p.begin("zones", false);
  String t = p.getString("t", "");
  p.end();
  if (t.length() > 0) applyZonesText(t);
}

// ---------------------------------------------------------------- USB link to the desktop app
// Line protocol:
//   app -> ESP32 :  <id> <command> [argument]\n      (in the argument, a backslash is sent as \\ and a newline as \n)
//   ESP32 -> app :  @<id> ok <payload>\n   or   @<id> err <message>\n     (payload escaped the same way)
//                   F <json>\n    live frame
//                   L <text>\n    log line
// Frames and log lines are only streamed while an app is attached: it sends "hello" and then a command
// (normally "ping") at least every few seconds. Without an app the serial port prints plain log text.
static const size_t   HOST_LINE_MAX   = 24000;
static const uint32_t HOST_TIMEOUT_MS = 6000;

void serialRaw(const String& s) {                 // one write under a lock so lines from two tasks never mix
  if (!smtx) return;
  xSemaphoreTake(smtx, portMAX_DELAY);
  Serial.write((const uint8_t*)s.c_str(), s.length());
  xSemaphoreGive(smtx);
}

String hostEscape(const String& s) {
  String o;
  o.reserve(s.length() + 16);
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\\') o += "\\\\";
    else if (c == '\n') o += "\\n";
    else if (c != '\r') o += c;
  }
  return o;
}

String hostUnescape(const String& s) {
  String o;
  o.reserve(s.length());
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '\\' && i + 1 < s.length()) {
      char n = s[i + 1];
      if (n == 'n')  { o += '\n'; i++; continue; }
      if (n == '\\') { o += '\\'; i++; continue; }
    }
    o += c;
  }
  return o;
}

void hostReply(long id, bool ok, const String& payload) {
  String s = "@";
  s += String(id);
  s += ok ? " ok " : " err ";
  s += hostEscape(payload);
  s += '\n';
  if (webFd >= 0) webSend(webFd, s);
  else            serialRaw(s);
}

void handleHostLine(const String& line) {
  int sp = line.indexOf(' ');
  if (sp <= 0) return;
  long id = line.substring(0, sp).toInt();
  String rest = line.substring(sp + 1);
  int sp2 = rest.indexOf(' ');
  String cmd = (sp2 < 0) ? rest : rest.substring(0, sp2);
  String raw = (sp2 < 0) ? String("") : rest.substring(sp2 + 1);      // still escaped
  if (webFd < 0) hostSeenMs = millis();   // browsers must not keep the USB link alive

  if (cmd.startsWith("wifi.")) { wifiCommand(id, cmd, raw); return; }

  if (cmd == "hello") {
    char b[200];
    snprintf(b, sizeof b, "{\"proto\":2,\"build\":\"%s %s\",\"chip\":\"%s\"}", __DATE__, __TIME__, ESP.getChipModel());
    if (webFd >= 0) { hostReply(id, true, String(b)); return; }   // browser: only the build info
    hostActive = true;
    hostReply(id, true, String(b));
    String replay;                                // the app also gets the log lines that were written before it connected
    xSemaphoreTake(mtx, portMAX_DELAY);
    uint32_t first = (logSeq > (uint32_t)LOGN) ? logSeq - LOGN : 0;
    for (uint32_t i = first; i < logSeq; i++) { replay += "L "; replay += logs[i % LOGN]; replay += '\n'; }
    xSemaphoreGive(mtx);
    if (replay.length()) serialRaw(replay);
    hostForceFrame = true;
    return;
  }
  if (cmd == "ping")   { hostReply(id, true, String("pong")); return; }
  if (cmd == "bye")    { hostActive = false; hostReply(id, true, String("bye")); return; }
  if (cmd == "status") { hostReply(id, true, statusJson()); return; }

  if (cmd == "zones.get") { hostReply(id, true, zonesJson()); return; }
  if (cmd == "zones.set") {
    String body = hostUnescape(raw);
    if (body.length() > 2000) { hostReply(id, false, String("too big")); return; }
    applyZonesText(body);
    saveZones();
    hostReply(id, true, zonesJson());
    return;
  }

  if (cmd == "cfg.get") {
    File f = LittleFS.open(CFG_PATH, "r");
    if (!f) { hostReply(id, false, String("no config")); return; }
    String t = f.readString();
    f.close();
    hostReply(id, true, t);
    return;
  }
  if (cmd == "cfg.set") {
    String body = hostUnescape(raw);
    if (body.length() < 10 || body.length() > 12000) { hostReply(id, false, String("bad size")); return; }
    if (!writeConfig(body.c_str(), body.length())) { hostReply(id, false, String("write failed")); return; }
    rlog("Config saved (%u bytes)", (unsigned)body.length());
    hostReply(id, true, String("saved"));
    return;
  }
  if (cmd == "cfg.default") {
    writeConfig(DEFAULT_CFG, strlen_P(DEFAULT_CFG));
    rlog("Default config restored");
    hostReply(id, true, String("restored"));
    return;
  }

  if (cmd == "apply") { reqApply = true; hostReply(id, true, String("ok")); return; }
  if (cmd == "start") { reqStart = true; hostReply(id, true, String("ok")); return; }
  if (cmd == "stop")  { reqStop  = true; hostReply(id, true, String("ok")); return; }
  if (cmd == "reset") {
    if (RADAR_RST_PIN < 0) { hostReply(id, false, String("nRESET pin not wired")); return; }
    reqReset = true;
    hostReply(id, true, String("ok"));
    return;
  }
  if (cmd == "restart") {
    hostReply(id, true, String("ok"));
    reqRestart = true; restartAt = millis() + 500;
    return;
  }
  hostReply(id, false, String("unknown command"));
}

void hostPoll() {                                 // called from loop(): read commands from the app
  static String line;
  static bool skip = false;                       // the current line was too long: ignore it up to the next newline
  while (Serial.available() > 0) {
    int c = Serial.read();
    if (c < 0) break;
    if (c == '\n') {
      if (!skip && line.length() > 0) { String l = line; line = ""; handleHostLine(l); }
      line = "";
      skip = false;
    } else if (c != '\r') {
      if (skip) continue;
      if (line.length() >= HOST_LINE_MAX) { skip = true; line = ""; }
      else line += (char)c;
    }
  }
  if (hostActive && (millis() - hostSeenMs) > HOST_TIMEOUT_MS) hostActive = false;   // the app went away
}

void hostStream() {                               // called from loop(): send the live frame to the app
  static uint32_t lastSeq = 0, lastSend = 0;
  if (!hostActive) return;
  uint32_t now = millis();
  if (hostForceFrame || snap.seq != lastSeq || now - lastSend > 1000) {
    hostForceFrame = false;
    lastSeq = snap.seq;
    lastSend = now;
    String s = "F ";
    s += frameJson();
    s += '\n';
    serialRaw(s);
  }
}

#include "web.h"

// ---------------------------------------------------------------- setup / loop
void setup() {
  initRelays();                  // all relays off (fault relay released) until the radar is confirmed OK
  Serial.setRxBufferSize(16384); // room for a whole config file sent by the desktop app
  Serial.begin(HOST_BAUD);
  delay(300);
  mtx = xSemaphoreCreateMutex();
  smtx = xSemaphoreCreateMutex();
  if (STATUS_LED_PIN >= 0) pinMode(STATUS_LED_PIN, OUTPUT);

  if (!LittleFS.begin(true)) Serial.println("LittleFS mount failed");
  if (!LittleFS.exists(CFG_PATH)) {                       // first boot: store the default config
    writeConfig(DEFAULT_CFG, strlen_P(DEFAULT_CFG));
    Serial.println("Default radar config written to flash");
  }

  RadarSerial.setRxBufferSize(16384);
  RadarSerial.begin(BOOT_BAUD, SERIAL_8N1, RADAR_RX_PIN, RADAR_TX_PIN);

  loadZones();
  webBegin();

  xTaskCreatePinnedToCore(radarTask, "radar", 8192, nullptr, 2, nullptr, 1);
  if (AUTO_START) reqApply = true;
}

void loop() {
  hostPoll();
  hostStream();
  webLoop();
  if (reqRestart && (int32_t)(millis() - restartAt) > 0) ESP.restart();
  delay(2);
}
