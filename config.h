#pragma once

// ---------------- USB cable (desktop app) ----------------
// The Python app (vld3_app.py) talks to the ESP32 over the USB serial port. Set the same speed in the app.
// Anything from 115200 to 921600 works; lower it if your USB-serial chip loses data.
// A board using its native USB port (USB CDC On Boot: Enabled) ignores the speed.
#define HOST_BAUD         460800

// ---------------- Wi-Fi and web page ----------------
// The access point turns off while the router is connected. Name and password can be changed on the web page.
#define AP_SSID        "V-LD3 Radar"
#define AP_PASS        "radar1234"    // first-boot password, 8 characters or more: change it
#define MDNS_NAME      "V-LD3"        // http://V-LD3.local on the router network

// ---------------- Radar UART ----------------
// CHECK THESE AGAINST YOUR BOARD. Many pins of the ESP32-S3-CAM are used
// by the camera. GPIO 1 and 2 are free on most boards, but verify.
#define RADAR_RX_PIN   1     // ESP32 RX  <-  radar UART TX
#define RADAR_TX_PIN   2     // ESP32 TX  ->  radar UART RX
#define RADAR_RST_PIN  21    // ESP32 GPIO -> radar nRESET (-1 = not wired)

#define BOOT_BAUD      115200   // radar CLI speed after reset
#define RUN_BAUD       1250000  // must match the "baudRate" line in the radar config

// ---------------- Behaviour ----------------
#define AUTO_START     true     // send the radar config automatically at power-up
#define HOLD_MS        2000     // keep "HUMAN DETECTED" this long after the last human leaves
#define STATUS_LED_PIN -1       // set a GPIO to drive an LED (HIGH = human detected)

// ---------------- Relays ----------------
// Relay 1 = zone 1, relay 2 = zone 2, relay 3 = FAULT. Set a pin to -1 to disable that relay.
// CHECK THESE AGAINST YOUR BOARD (they must be free GPIOs, not camera / SD / strapping pins).
#define RELAY1_PIN        41       // zone 1: energised while a human is in zone 1
#define RELAY2_PIN        42       // zone 2: energised while a human is in zone 2
#define RELAY3_PIN        14       // fault : energised while everything is OK (fail-safe)
#define RELAY_ACTIVE_LOW  false    // true for relay modules that switch on with a LOW signal
#define RELAY_HOLD_MS     0        // relays 1 and 2 stay on this long after the human leaves the zone (0 = release at once)
#define FAULT_TIMEOUT_MS  3000     // no radar frame for this long = fault

// ---------------- Detection tuning ----------------
#define FAST_FRAME_MS      0       // 0 = send the config file exactly as it is (frame period from the file, 150 ms)
                                   // e.g. 100 = frame every 100 ms. The radar may refuse a period that is too short
#define VOTES_NEEDED       2       // classifier votes needed to call a target Human, 1 to 5
#define COUNT_UNCLASSIFIED true    // true = a tracked target the radar has not classified yet also counts
