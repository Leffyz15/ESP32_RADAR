# V-LD3 Radar Host

**V-LD3 Radar** is a 60 GHz radar host, controlled from a **Python desktop app over USB or Wi-Fi** or from a **web page over Wi-Fi**.

```
V-LD3 Radar sensor --UART--> V-LD3 Radar host --USB cable--> Python desktop app (vld3_app.py)
                                            --Wi-Fi------> web page in a browser
```

The ESP32 configures the radar, parses its data, treats every tracked target as an object, applies the detection zones and drives three relays. The app and the web page show the live view, edit the zones and the radar config, and show the device log.

## Features

- **Radar setup**: sends the radar config file at power-up and parses the TLV frames (target list and classifier output).
- **Object detection**: every target the radar tracks counts as an object, whatever the radar classifier says. This can include people, pets, vehicles and moving clutter.
- **Roads and zones**: draw up to two roads, each with a detection zone inside it. Zones are stored in flash.
- **Hold time**: `RELAY_HOLD_MS` keeps relays 1 and 2 on after an object leaves (default 0, release at once).
- **3 relay outputs**:
  - Relay 1: zone 1, on while an object is in the zone.
  - Relay 2: zone 2, on while an object is in the zone.
  - Relay 3: fault, fail-safe. It is energised only while everything is healthy, so it also releases on power loss, reset, or when the radar stops sending data.
- **Desktop app and web page**: live radar view, zone editor, relay status, radar config editor, device status and log, firmware flashing and Wi-Fi setup.

## Hardware

| Part | Notes |
|---|---|
| V-LD3 Radar board | Target: `esp32:esp32:esp32s3` |
| V-LD3 Radar sensor | UART, 115200 baud at boot, 1250000 baud while running |
| Relay module (optional) | 3 channels |

Default pins (`config.h`, **check them against your board**; many S3-CAM pins are used by the camera):

| Signal | GPIO |
|---|---|
| Radar TX → ESP32 RX | 1 |
| ESP32 TX → radar RX | 2 |
| ESP32 → radar nRESET | 21 (`-1` = not wired) |
| Relay 1 / 2 / 3 (fault) | 41 / 42 / 14 |

Set `RELAY_ACTIVE_LOW` if your relay board switches on with a LOW signal. Share GND between the ESP32 and the radar.

## Flash the ESP32

1. Install the **Arduino IDE** and the **ESP32 board package** (Espressif). No extra libraries are needed.
2. Open `ESP32_RADAR.ino`.
3. Keep a partition scheme with OTA (needed for flashing over Wi-Fi) and a file system partition (the radar config is stored in LittleFS). Select your V-LD3 Radar board (in the Arduino IDE this is the ESP32-S3 target). If you connect through the board's native USB port, set *Tools → USB CDC On Boot: Enabled*.
4. Edit `config.h` for your pins and options, then upload.

### Main settings (`config.h`)

| Setting | Default | Meaning |
|---|---|---|
| `HOST_BAUD` | `460800` | USB serial speed (ignored by native USB) |
| `AUTO_START` | `true` | Send the radar config at power-up |
| `AP_SSID` / `AP_PASS` | `V-LD3 Radar` / `radar1234` | First-boot access point name and password |
| `MDNS_NAME` | `V-LD3` | Web address `http://V-LD3.local` on the router network |
| `HOLD_MS` | `2000` | Hold time for the status LED and the `det` flag in live frames (not the relays) |
| `STATUS_LED_PIN` | `-1` | GPIO for a detection LED (`-1` = none) |
| `RELAY_ACTIVE_LOW` | `false` | `true` for relay modules that switch on with a LOW signal |
| `RELAY_HOLD_MS` | `0` | Relays 1 and 2 stay on this long after the object leaves |
| `FAULT_TIMEOUT_MS` | `3000` | No radar frame for this long = fault |
| `FAST_FRAME_MS` | `0` | Shorter radar frame period in ms (`0` = use the config file as it is) |
| `VOTES_NEEDED` | `2` | Classifier votes (1 to 5); no effect on detection |
| `COUNT_UNCLASSIFIED` | `true` | No effect on detection; all targets count |

## Web page (Wi-Fi)

1. Join the `V-LD3 Radar` network (password `radar1234`) and open `http://192.168.4.1`.
2. On the **Wi-Fi** page, change the password. You can also connect the ESP32 to a 2.4 GHz router.
3. Once the router is connected, open `http://V-LD3.local` or the IP address shown in the log. The access point turns off 15 seconds later and comes back if the router connection is lost.

The web page has the same pages as the desktop app. Its **Flash firmware** page updates over Wi-Fi and takes the app-only `.ino.bin`, not the merged file.

**Security:** the web page has no login of its own. Anyone on the same network can change settings and upload firmware, so use it only on a network you trust.

## Desktop app

```bash
pip install pyserial customtkinter esptool
python vld3_app.py                    # pick the port in the window
python vld3_app.py --port COM5        # connect automatically
```

- Close the Arduino Serial Monitor first: only one program can use the COM port.
- The baud rate must match `HOST_BAUD` (460800 by default).
- The app remembers the last port and baud.

Pages:

- **Radar**: live view of objects (the graph is hidden while the ESP32 is not connected), detection / direction / angle / speed (km/h) tiles, a targets table (with speed in km/h), relay status, and radar control (Send config, Reset radar). Reset radar clears all objects and releases the zone relays; it needs the nRESET pin wired.
- **Config**: load, edit, import, export, save and restore the default radar config. It can send the config to the radar right after saving.
- **Device & log**: firmware build, chip, radar state, uptime, free memory, the ESP32 log, and a restart button.
- **Flash firmware**: writes a compiled `.bin` to the ESP32 with esptool (in the Arduino IDE use *Sketch → Export Compiled Binary*; pick the `.ino.merged.bin`, address `0x0`). For the app-only `.ino.bin` use address `0x10000`. It disconnects first, shows progress, and reconnects afterwards. If it cannot connect, hold BOOT, tap RESET, release BOOT and try again.
- **Wi-Fi**: access point name and password, router connection and network scan.

The top bar has a **USB / Wi-Fi** switch and separate **Connect** and **Disconnect** buttons. For Wi-Fi, join the ESP32's access point (or the same router), choose **Wi-Fi**, enter the device name `V-LD3` (or the ESP32's IP address) and connect. Flashing from the desktop app still needs the USB cable.

To draw a road: press *Draw road* and drag one line on the radar view. A road with its zone appears. Use *+ Add* for the second road beside it. Drag the road to move it, the blue handles to change length and width, and the white squares to resize the zone.

### Build a Windows .exe

Double-click `build_exe.bat` (needs Python installed). It installs PyInstaller and the app's packages, then writes `dist\V-LD3 Radar.exe`: one file that runs without Python, including the Flash page (esptool is built in). The `build` and `dist` folders are ignored by git.

### Serial protocol

Line based, so you can write your own client.

```
app -> ESP32 :  <id> <command> [argument]\n
ESP32 -> app :  @<id> ok <payload>\n     or     @<id> err <message>\n
                F <json>\n                live frame
                L <text>\n                log line
```

In arguments and payloads a backslash is sent as `\\` and a newline as `\n`.

Commands: `hello`, `ping`, `bye`, `status`, `zones.get`, `zones.set`, `cfg.get`, `cfg.set`, `cfg.default`, `apply`, `start`, `stop`, `reset`, `restart`, `wifi.get`, `wifi.scan`, `wifi.sta`, `wifi.ap`, `wifi.forget`. A Wi-Fi scan result arrives as `S <json>`. The web page and the desktop app in Wi-Fi mode send the same commands over a WebSocket at `/ws`.

Send `hello` first, then any command (normally `ping`) at least every 6 seconds. Frames and logs only stream while an app is attached.

## Repository layout

```
ESP32_RADAR.ino       ESP32 firmware
config.h              pins and options
default_cfg.h         default radar config (copied to flash on first boot)
web.h                 Wi-Fi, web server, WebSocket and firmware upload
web_page.h            the web page
vld3_app.py           Python desktop app
build_exe.bat         builds the Windows .exe of the app
make_icon.py          draws icon.ico (the app / exe icon; build_exe.bat runs it)
LICENSE               MIT license
```

## Troubleshooting

- **"The ESP32 did not answer"**: close the Serial Monitor, check the port and `HOST_BAUD`, and enable *USB CDC On Boot* if you use the native USB port.
- **Radar does not answer** (see the Device log): check GND, the RX/TX wires (they cross), radar power, and the pins in `config.h`. The log shows how many bytes were seen at each baud rate: 0 bytes means no signal; bytes without "Done" means wrong baud or noise.
- **Fault relay shows FAULT**: the reason is shown in the app (for example "no data from the radar").

## Credits

Developed by **Leffyz15**.

## License

MIT. See the `LICENSE` file.
