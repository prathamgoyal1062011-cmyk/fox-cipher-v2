# FOX CIPHER — PHANTOM FOX SAFE EDITION

Standalone offline ESP32 DOIT DevKit V1 firmware for the FOX CIPHER visual identity.

## Included
- SSD1306 128x64 OLED interface (I2C address 0x3C, fallback 0x3D)
- Optional 16x2 I2C LCD using a common PCF8574 backpack mapping
- Physical buttons: Up GPIO33, Down GPIO32, Select GPIO25, Back GPIO26
- PHANTOM FOX startup animation
- Menu, system diagnostics, I2C scan, display test and About screens
- GitHub Actions cloud build and merged firmware artifact

## Safety / scope
This is a standalone offline UI and diagnostics firmware. It does not include wireless attack, credential capture, RFID emulation, remote-shell or similar offensive capabilities from the original multi-purpose firmware. It is not a drop-in replacement for the complete BRUCE firmware and does not preserve its feature set.

## Hardware
- Board: ESP32 DOIT DevKit V1, classic ESP32
- OLED SDA=GPIO21, SCL=GPIO22
- LCD shares the I2C bus; default address detection checks 0x27 and 0x3F first.
- Buttons connect between the listed GPIO and GND. Internal pull-ups are enabled.
- ESP32 GPIO is not 5V tolerant. Ensure I2C pull-ups are at 3.3V or use a suitable level shifter.
- GPIO26 is assigned to Back in this standalone project. Disconnect any other peripheral from GPIO26.

## Cloud build
1. Extract this ZIP.
2. Create an empty GitHub repository.
3. Upload/push the extracted files and folders to the repository root (the `platformio.ini` must be at the root).
4. Open the repository's Actions tab.
5. Run `FOX CIPHER PHANTOM SAFE Build` or push to `main`.
6. Download the `FOX-CIPHER-PHANTOM-SAFE-firmware` artifact from the successful run.

The merged `FOX_CIPHER_PHANTOM_SAFE.bin` contains bootloader, partition table and app image. It is intended to be flashed at address `0x0` using an ESP32-compatible flashing utility.

## Local build (optional)
```bash
pio run -e esp32doit-devkit-v1
```

## LCD note
The LCD driver supports the common PCF8574 backpack mapping P0=RS, P1=RW, P2=EN, P3=Backlight, P4..P7=D4..D7. Backpack clones can use a different mapping; a display that stays blank may need a mapping adjustment.
