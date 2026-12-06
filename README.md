# PocketStatus Firmware

PocketStatus is a compact ESP32-based desktop gadget that displays real-time time and weather updates on a small OLED display.

## Software Requirements

- [PlatformIO](https://platformio.org/) or Arduino IDE
- ESP32 Arduino framework
- U8g2 graphics library
- Wi-Fi credentials and any required API configuration for the weather feature

Install the U8g2 library through the PlatformIO Library Manager or Arduino IDE Library Manager.

## Build and Upload

### PlatformIO

1. Open the PocketStatus project folder in VS Code.
2. Verify the ESP32 board configuration and required libraries in `platformio.ini`.
3. Connect the ESP32 through USB.
4. Build the firmware.
5. Upload the firmware to the board.
6. Open the Serial Monitor to inspect startup messages and debug network connectivity.

## Startup Display

On boot, the display shows a greeting while Wi-Fi and network time are being
checked. It switches to the clock after at least 2.5 seconds once time is
available; otherwise it stays on the greeting and reports Wi-Fi or time-sync
status.

## BLE Template Mode

The template mode is stored on the device and defaults to manual on existing
installations. In manual mode, press the BOOT button to move to the next enabled
template. In automatic mode, the device advances through enabled templates
every 10 seconds; the BOOT button can still advance immediately. The one-shot
`spot` measurement template is not included in automatic cycling.

Send these JSON commands to the BLE command characteristic:

```json
{"action":"get_template_mode"}
{"action":"set_template_mode","mode":"auto"}
{"action":"set_template_mode","mode":"manual"}
```

The device notifies the BLE data characteristic with the current setting:

```json
{"event":"template_mode","mode":"auto","auto_advance":true,"interval_seconds":10}
```

### Arduino IDE

1. Open the firmware project or its main sketch.
2. Install the required libraries.
3. Select the appropriate ESP32 board and serial port.
4. Compile and upload the firmware.

## Development Status

PocketStatus is an experimental gadget project. Features, module names, hardware configuration, and documentation may change as development continues.
