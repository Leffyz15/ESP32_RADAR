# DYNA-RADAR Host

**DYNA-RADAR** is a 60 GHz radar host, controlled from a **Python desktop app over a USB cable**. There is no Wi-Fi and no web server.

```
DYNA-RADAR sensor --UART--> DYNA-RADAR host --USB cable--> Python desktop app (vld3_app.py)
```

The ESP32 configures the radar, parses its data, classifies targets as human or not, applies the detection zones and drives three relays. The app shows the live view, edits the zones and the radar config, and shows the device log.

## Features

- **Radar setup**: sends the radar config file at power-up and parses the TLV frames (target list and classifier output).
- **Human classification by voting**: each target remembers its last 5 votes; a label is given after `VOTES_NEEDED` votes (default 4).
- **Roads and zones**: draw up to two roads, each with a detection zone inside it. Zones are stored in flash.
- **Hold time**: "human detected" stays on for `HOLD_MS` after the last human leaves the zone.
- **3 relay outputs**:
  - Relay 1: zone 1, on while a human is in the zone.
  - Relay 2: zone 2, on while a human is in the zone.
  - Relay 3: fault, fail-safe. It is energised only while everything is healthy, so it also releases on power loss, reset, or when the radar stops sending data.
- **Desktop app**: live radar view, zone editor, relay status, radar config editor, device status and log.

## Hardware

| Part | Notes |
|---|---|
| DYNA-RADAR board | Target: `esp32:esp32:esp32s3` |
| DYNA-RADAR sensor | UART, 115200 baud at boot, 1250000 baud while running |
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
3. Select your DYNA-RADAR board (in the Arduino IDE this is the ESP32-S3 target). If you connect through the board's native USB port, set *Tools → USB CDC On Boot: Enabled*.
4. Edit `config.h` for your pins and options, then upload.

### Main settings (`config.h`)

| Setting | Default | Meaning |
|---|---|---|
| `HOST_BAUD` | `460800` | USB serial speed (ignored by native USB) |
| `AUTO_START` | `true` | Send the radar config at power-up |
| `HOLD_MS` | `2000` | Keep "detected" this long after the last human leaves |
| `VOTES_NEEDED` | `4` | Votes (1 to 5) needed to call a target Human |
| `COUNT_UNCLASSIFIED` | `false` | Also count targets the radar has not classified yet |
| `FAULT_TIMEOUT_MS` | `3000` | No radar frame for this long = fault |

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

- **Radar**: live view with human, non-human and unknown targets, detection / direction / angle / speed (km/h) tiles, a targets table (with speed in km/h), relay status, and radar control (Send config, Start, Stop, Reset).
- **Config**: load, edit, import, export, save and restore the default radar config. It can send the config to the radar right after saving.
- **Device & log**: firmware build, chip, radar state, uptime, free memory, the ESP32 log, and a restart button.
- **Flash firmware**: writes a compiled `.bin` to the ESP32 with esptool (in the Arduino IDE use *Sketch → Export Compiled Binary*; pick the `.ino.merged.bin`, address `0x0`). It disconnects first, shows progress and a log, and reconnects afterwards. If it cannot connect, hold BOOT, tap RESET, release BOOT and try again.

The top bar has separate **Connect** and **Disconnect** buttons for the COM port.

To draw a road: press *Draw road* and drag one line on the radar view. A road with its zone appears. Use *+ Add* for the second road beside it. Drag the road to move it, the blue handles to change length and width, and the white squares to resize the zone.

### Build a Windows .exe

Double-click `build_exe.bat` (needs Python installed). It installs PyInstaller and the app's packages, then writes `dist\DYNA-RADAR.exe`: one file that runs without Python, including the Flash page (esptool is built in). The `build` and `dist` folders are ignored by git.

### Serial protocol

Line based, so you can write your own client.

```
app -> ESP32 :  <id> <command> [argument]\n
ESP32 -> app :  @<id> ok <payload>\n     or     @<id> err <message>\n
                F <json>\n                live frame
                L <text>\n                log line
```

In arguments and payloads a backslash is sent as `\\` and a newline as `\n`.

Commands: `hello`, `ping`, `bye`, `status`, `zones.get`, `zones.set`, `cfg.get`, `cfg.set`, `cfg.default`, `apply`, `start`, `stop`, `reset`, `restart`.

Send `hello` first, then any command (normally `ping`) at least every 6 seconds. Frames and logs only stream while an app is attached.

## Repository layout

```
ESP32_RADAR.ino       ESP32 firmware
config.h              pins and options
default_cfg.h         default radar config (copied to flash on first boot)
vld3_app.py           Python desktop app
build_exe.bat         builds the Windows .exe of the app
make_icon.py          draws icon.ico (the app / exe icon; build_exe.bat runs it)
LICENSE               MIT license
```

## Troubleshooting

- **"The ESP32 did not answer"**: close the Serial Monitor, check the port and `HOST_BAUD`, and enable *USB CDC On Boot* if you use the native USB port.
- **Radar does not answer** (see the Device log): check GND, the RX/TX wires (they cross), radar power, and the pins in `config.h`. The log shows how many bytes were seen at each baud rate: 0 bytes means no signal; bytes without "Done" means wrong baud or noise.
- **Fault relay shows FAULT**: the reason is shown in the app (for example "no data from the radar").

## License

MIT. See the `LICENSE` file.
