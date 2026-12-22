#pragma once
// Web interface: access point + router (station) Wi-Fi, web page and WebSocket.
// Uses only what comes with the ESP32 board package. Included by ESP32_RADAR.ino.

#include <WiFi.h>
#include <ESPmDNS.h>
#include <esp_http_server.h>
#include <Update.h>
#include "web_page.h"

struct WebCmd { int fd; char* text; };
struct WebOut { int fd; size_t len; };            // text follows the struct

static httpd_handle_t web = nullptr;
static QueueHandle_t  webQueue;
static volatile int   webPending = 0;             // messages waiting to be sent
static String   staSsid, staPass, apSsid, apPass;
static uint32_t staRetryAt = 0, apRestartAt = 0;
static bool     scanning = false;
static bool     apOn = true;                      // the access point is off while the router is connected
static uint32_t apOffAt = 0;

static void webSendWork(void* a) {                // runs in the server task
  WebOut* o = (WebOut*)a;
  httpd_ws_frame_t f = {};
  f.type = HTTPD_WS_TYPE_TEXT;
  f.payload = (uint8_t*)(o + 1);
  f.len = o->len;
  if (httpd_ws_send_frame_async(web, o->fd, &f) != ESP_OK) httpd_sess_trigger_close(web, o->fd);
  free(o);
  __atomic_sub_fetch(&webPending, 1, __ATOMIC_SEQ_CST);
}

void webSend(int fd, const String& s) {
  WebOut* o = (WebOut*)malloc(sizeof(WebOut) + s.length());
  if (!o) return;
  o->fd = fd;
  o->len = s.length();
  memcpy(o + 1, s.c_str(), s.length());
  __atomic_add_fetch(&webPending, 1, __ATOMIC_SEQ_CST);
  if (httpd_queue_work(web, webSendWork, o) != ESP_OK) {
    free(o);
    __atomic_sub_fetch(&webPending, 1, __ATOMIC_SEQ_CST);
  }
}

static int webClients(int* out) {                 // open WebSocket connections
  int fds[8];
  size_t n = 8;
  int count = 0;
  if (!web || httpd_get_client_list(web, &n, fds) != ESP_OK) return 0;
  for (size_t i = 0; i < n; i++)
    if (httpd_ws_get_fd_info(web, fds[i]) == HTTPD_WS_CLIENT_WEBSOCKET) out[count++] = fds[i];
  return count;
}

static esp_err_t pageHandler(httpd_req_t* r) {
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  return httpd_resp_send(r, WEB_PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t wsHandler(httpd_req_t* r) {
  if (r->method == HTTP_GET) {                    // handshake: refuse pages from other sites
    char host[64] = "", origin[96] = "";
    httpd_req_get_hdr_value_str(r, "Host", host, sizeof host);
    httpd_req_get_hdr_value_str(r, "Origin", origin, sizeof origin);
    return (origin[0] && !strstr(origin, host)) ? ESP_FAIL : ESP_OK;
  }
  httpd_ws_frame_t f = {};
  if (httpd_ws_recv_frame(r, &f, 0) != ESP_OK || f.len > 14000) return ESP_FAIL;
  char* buf = (char*)malloc(f.len + 1);
  if (!buf) return ESP_FAIL;
  f.payload = (uint8_t*)buf;
  if (f.len && httpd_ws_recv_frame(r, &f, f.len) != ESP_OK) { free(buf); return ESP_FAIL; }
  buf[f.len] = 0;
  WebCmd c = { httpd_req_to_sockfd(r), buf };     // handled in loop()
  if (f.type != HTTPD_WS_TYPE_TEXT || xQueueSend(webQueue, &c, 0) != pdTRUE) free(buf);
  return ESP_OK;
}

// Firmware upload from the web page (app .bin only). The X-Radar header stops other web sites from posting here.
static esp_err_t updateHandler(httpd_req_t* r) {
  char mark[4] = "";
  if (httpd_req_get_hdr_value_str(r, "X-Radar", mark, sizeof mark) != ESP_OK)
    return httpd_resp_send_err(r, HTTPD_400_BAD_REQUEST, "not allowed");
  if (!Update.begin(r->content_len))
    return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, Update.errorString());
  uint8_t buf[1024];
  size_t left = r->content_len;
  int timeouts = 0;
  while (left > 0) {
    int n = httpd_req_recv(r, (char*)buf, left < sizeof buf ? left : sizeof buf);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
    if (n <= 0) { Update.abort(); return ESP_FAIL; }
    timeouts = 0;
    if (Update.write(buf, n) != (size_t)n) {
      const char* why = Update.errorString();
      Update.abort();
      return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, why);
    }
    left -= n;
  }
  if (!Update.end(true)) return httpd_resp_send_err(r, HTTPD_500_INTERNAL_SERVER_ERROR, Update.errorString());
  restartAt = millis() + 1500;                    // let the reply go out first
  reqRestart = true;
  return httpd_resp_sendstr(r, "ok");
}

static String jsonStr(const String& s) {
  String o = "\"";
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 32) o += c;
  }
  return o + "\"";
}

static String wifiJson() {
  bool up = WiFi.status() == WL_CONNECTED;
  return String("{\"ap\":") + jsonStr(apSsid) + ",\"apip\":\"" + (apOn ? WiFi.softAPIP().toString() : String("192.168.4.1 (off while the router is connected)")) +
         "\",\"sta\":" + jsonStr(staSsid) + ",\"up\":" + (up ? "true" : "false") +
         ",\"ip\":\"" + (up ? WiFi.localIP().toString() : String("")) +
         "\",\"rssi\":" + String(up ? WiFi.RSSI() : 0) + "}";
}

static void staConnect() {
  staRetryAt = millis() + 30000;
  if (staSsid.length()) WiFi.begin(staSsid.c_str(), staPass.c_str());
}

static void saveWifi() {
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", staSsid); p.putString("pass", staPass);
  p.putString("apssid", apSsid); p.putString("appass", apPass);
  p.end();
}

void wifiCommand(long id, const String& cmd, const String& raw) {   // from USB or a browser
    String arg = hostUnescape(raw);
    int nl = arg.indexOf('\n');
    String ssid = (nl < 0) ? arg : arg.substring(0, nl);
    String pass = (nl < 0) ? String("") : arg.substring(nl + 1);
    bool ssidOk = ssid.length() >= 1 && ssid.length() <= 32;
    bool passOk = pass.length() >= 8 && pass.length() <= 63;

    if (cmd == "wifi.get") {
      hostReply(id, true, wifiJson());
    } else if (cmd == "wifi.scan") {
      if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();   // a pending connect blocks scanning
      staRetryAt = millis() + 30000;
      WiFi.scanDelete();
      WiFi.scanNetworks(true);
      scanning = true;
      hostReply(id, true, String("scanning"));
    } else if (cmd == "wifi.sta") {
      if (!ssidOk || (pass.length() && !passOk)) hostReply(id, false, String("Password must be 8 to 63 characters, or empty for an open network"));
      else {
        staSsid = ssid; staPass = pass; saveWifi();
        WiFi.disconnect(); staConnect();
        hostReply(id, true, String("Saved. Connecting..."));
      }
    } else if (cmd == "wifi.forget") {
      staSsid = ""; staPass = ""; saveWifi();
      WiFi.disconnect();
      hostReply(id, true, String("Router forgotten"));
    } else if (cmd == "wifi.ap") {
      if (!ssidOk || !passOk) hostReply(id, false, String("Name: 1 to 32 characters. Password: 8 to 63"));
      else {
        apSsid = ssid; apPass = pass; saveWifi();
        apRestartAt = millis() + 1000;            // let the reply go out first
        hostReply(id, true, String("Saved. Reconnect to the new access point"));
      }
    }
}

static void webCommand(int fd, const String& line) {
  if (line.endsWith(" bye")) return;              // belongs to the USB app
  webFd = fd;                                     // hostReply() now answers this browser
  handleHostLine(line);
  webFd = -1;
}

void webBegin() {
  Preferences p;
  p.begin("wifi", false);
  staSsid = p.getString("ssid", "");
  staPass = p.getString("pass", "");
  apSsid  = p.getString("apssid", AP_SSID);
  apPass  = p.getString("appass", AP_PASS);
  p.end();

  WiFi.persistent(false);
  WiFi.mode(WIFI_AP_STA);                         // the access point stays on, so you cannot lock yourself out
  WiFi.setAutoReconnect(false);                   // constant retries would disturb the access point
  WiFi.setSleep(false);
  WiFi.softAP(apSsid.c_str(), apPass.c_str());
  staConnect();
  MDNS.begin(MDNS_NAME);

  webQueue = xQueueCreate(8, sizeof(WebCmd));
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 8192;
  cfg.lru_purge_enable = true;
  if (httpd_start(&web, &cfg) != ESP_OK) { web = nullptr; rlog("Web server failed to start"); return; }

  httpd_uri_t page = {};
  page.uri = "/"; page.method = HTTP_GET; page.handler = pageHandler;
  httpd_register_uri_handler(web, &page);
  httpd_uri_t ws = {};
  ws.uri = "/ws"; ws.method = HTTP_GET; ws.handler = wsHandler; ws.is_websocket = true;
  httpd_register_uri_handler(web, &ws);
  httpd_uri_t upd = {};
  upd.uri = "/update"; upd.method = HTTP_POST; upd.handler = updateHandler;
  httpd_register_uri_handler(web, &upd);

  rlog("Web: join \"%s\", open http://%s", apSsid.c_str(), WiFi.softAPIP().toString().c_str());
}

void webLoop() {
  static uint32_t lastSeq = 0, lastSend = 0, sentLog = 0;
  static bool wasUp = false;
  if (!web) return;
  uint32_t now = millis();

  WebCmd c;
  while (xQueueReceive(webQueue, &c, 0) == pdTRUE) {
    webCommand(c.fd, String(c.text));
    free(c.text);
  }

  if (apRestartAt && (int32_t)(now - apRestartAt) > 0) {
    apRestartAt = 0;
    if (apOn) WiFi.softAP(apSsid.c_str(), apPass.c_str());
  }
  bool up = WiFi.status() == WL_CONNECTED;
  if (up != wasUp) {
    wasUp = up;
    if (up) {
      rlog("Router connected: http://%s", WiFi.localIP().toString().c_str());
      apOffAt = now + 15000;                      // time to read the new address on the access point
    } else {
      rlog("Router connection lost");
      apOffAt = 0;
      if (!apOn) {                                // bring the access point back so the ESP32 stays reachable
        WiFi.softAP(apSsid.c_str(), apPass.c_str());
        apOn = true;
        staRetryAt = now + 30000;
        rlog("Access point on");
      }
    }
  }
  if (apOffAt && (int32_t)(now - apOffAt) > 0) {
    apOffAt = 0;
    WiFi.softAPdisconnect(true);
    apOn = false;
    rlog("Access point off");
  }
  if (!up && !scanning && staSsid.length() && (int32_t)(now - staRetryAt) > 0) {
    WiFi.disconnect();
    staConnect();
  }

  int fds[8];
  int n = webClients(fds);

  if (scanning && WiFi.scanComplete() != WIFI_SCAN_RUNNING) {
    String s = "S [";
    int found = WiFi.scanComplete();
    for (int i = 0; i < found && i < 20; i++) { if (i) s += ','; s += jsonStr(WiFi.SSID(i)); }
    s += ']';
    for (int i = 0; i < n; i++) webSend(fds[i], s);
    if (hostActive) serialRaw(s + "\n");
    WiFi.scanDelete();
    scanning = false;
    staRetryAt = now;                             // reconnect straight away
  }

  if (!n) return;

  // new log lines (lines written while no browser was open are sent to the next one)
  String lines[4];
  int nl = 0;
  xSemaphoreTake(mtx, portMAX_DELAY);
  if (logSeq - sentLog > (uint32_t)LOGN) sentLog = logSeq - LOGN;
  while (sentLog < logSeq && nl < 4) lines[nl++] = String("L ") + logs[sentLog++ % LOGN];
  xSemaphoreGive(mtx);
  for (int k = 0; k < nl; k++)
    for (int i = 0; i < n; i++) webSend(fds[i], lines[k]);

  // live frame, at most 10 per second; skipped when a slow browser is behind
  if (now - lastSend >= 100 && (snap.seq != lastSeq || now - lastSend > 1000) && webPending < n * 2) {
    lastSeq = snap.seq;
    lastSend = now;
    String s = "F " + frameJson();
    for (int i = 0; i < n; i++) webSend(fds[i], s);
  }
}
