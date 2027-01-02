# V-LD3 Radar - Desktop App

A Windows control panel for the V-LD3 Radar ESP32-S3 host. It connects over USB or Wi-Fi, shows live radar targets and lets you set up detection zones and relays.

## Features

- Live radar view of detected objects, shown while the ESP32 is connected
- **Reset radar** clears all objects (needs the nRESET pin wired)
- Road and zone editor with two zones
- Detection, direction, angle and speed readouts
- Relay status for Zone 1, Zone 2 and Fault
- Radar config editor with import and export
- Device status and log
- Firmware flashing from the app
- Wi-Fi setup
- Connect without a cable over Wi-Fi
- Dark mode and a soft light mode

## Requirements

- Windows PC
- ESP32-S3 running the V-LD3 Radar firmware
- V-LD3 Radar sensor wired to the ESP32-S3
- USB data cable (for flashing and first setup; Wi-Fi works without it afterwards)

## Getting started

1. Download `V-LD3.Radar.exe` from the [Releases page](https://github.com/Leffyz15/ESP32_RADAR/releases).
2. Connect the ESP32-S3 to your PC.
3. Close the Arduino Serial Monitor if it's open.
4. Run the app, choose the COM port and click **Connect**.

No Python installation is needed. Windows may warn that the publisher is unknown because the app isn't code-signed.

### Connect over Wi-Fi

1. Join the ESP32's Wi-Fi network, or connect your PC to the same router as the ESP32.
2. In the app, select **Wi-Fi** in the top bar.
3. Keep the device name `V-LD3` (or enter the ESP32's IP address) and click **Connect**.

## Setting up zones

1. Click **Draw road** and drag one line on the radar view. A road appears with its zone inside.
2. Drag the handles to adjust the road and zone.
3. Click **+ Add** to place the second road beside the first.

Relay 1 follows Zone 1 and Relay 2 follows Zone 2.

## Flashing firmware

Open **Flash firmware**, choose a `.bin` file and start flashing.

| File | Address | Use |
|---|---|---|
| `.ino.merged.bin` | `0x0` | Full flash |
| `.ino.bin` | `0x10000` | App only |

## Run from source

```bash
pip install pyserial customtkinter esptool
python vld3_app.py
```

To build the `.exe`, run `build_exe.bat`.

## Troubleshooting

- **No COM port:** try another USB cable (some only charge), then press the refresh button.
- **ESP32 does not answer:** check the port and baud rate (default `460800`).
- **No radar data:** check the sensor's power, GND and RX/TX wiring, then read the log under **Device & log**.

## Credits

Developed by **Leffyz15**.

## License

MIT. See [LICENSE](LICENSE).
