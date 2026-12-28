# CyborgOS

A watch operating environment for the Waveshare **ESP32-S3-Touch-AMOLED-2.06**, built on Arduino-ESP32, LVGL and FreeRTOS. Part of The Cyborg Gadgets.

![Fifteen screens of CyborgOS](docs/screens.png)

*Drawn by the PC test build, which runs the same code as the watch. Not photographs.*

> **Status:** compiles for the ESP32-S3 and passes its tests on a PC with simulated hardware. **It has not been run on a watch yet.** [HARDWARE.md](docs/HARDWARE.md) lists what is verified, untested and unsupported; [TESTING.md](docs/TESTING.md) has the checklist for the first run.

## Contents

| | |
|---|---|
| Time | Clock, world clock, timer, stopwatch, alarms |
| Maths | Scientific calculator, graphs, equations, inequalities, number bases, units |
| Everyday | Calendar, random numbers, score counter, metronome |
| Files | File explorer, notepad, picture viewer, music and video players |
| System | Wi-Fi, settings, sleep, notifications, quick settings, three watch faces |

## Install

**1. Board support.** In Arduino IDE 2, add this to *Preferences > Additional boards manager URLs*:
`https://espressif.github.io/arduino-esp32/package_esp32_index.json`
Then install **esp32 by Espressif, version 3.3.11**.

**2. Libraries.** Copy the first four from Waveshare's repository, [`examples/arduino/libraries`](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06/tree/main/examples/arduino/libraries), into `Documents/Arduino/libraries`. The project was built with these exact versions:

| Library | Version | From |
|---|---|---|
| Arduino_GFX | 1.6.0, Waveshare's modified copy | Waveshare |
| lvgl | 9.3.0 | Waveshare |
| XPowersLib | 0.3.0 | Waveshare |
| SensorLib | 0.3.1 | Waveshare |
| ArduinoJson | 7.4.3 | Library Manager |
| JPEGDEC | 1.8.5 | Library Manager |
| PNGdec | 1.1.6 | Library Manager |

Use Waveshare's Arduino_GFX. The public release 1.6.1 was tried and does not compile with board support 3.3.11. If Library Manager lacks one of the last three versions, take the tag from GitHub; PNGdec's tag 1.1.7 still calls itself 1.1.6. `Arduino_DriveBus` is not needed, and the MP3 decoder comes with the board support.

No library needs editing. LVGL finds `lv_conf.h` in the sketch folder, and `build_opt.h` and `partitions.csv` are picked up from there too.

**3. Board options** (*Tools* menu):

| Option | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| USB CDC On Boot | Enabled |
| USB Mode | Hardware CDC and JTAG |
| CPU Frequency | 240 MHz (WiFi) |
| Flash Mode | QIO 80 MHz |
| Flash Size | **32 MB** |
| Partition Scheme | **Custom** |
| PSRAM | **OPI PSRAM** |

**4. Upload.** Keep the folder name `CyborgOS`, open `CyborgOS.ino`, choose the port and press Upload. If the board is not found, hold BOOT while plugging in USB. The first build takes several minutes. The serial monitor runs at 115200 baud and reports each peripheral as it starts.

The IDE compares the size with 16 MB; the real limit is the 6 MB slot. This version needs 3.4 MB.

With arduino-cli instead:

```sh
FQBN=esp32:esp32:esp32s3:FlashSize=32M,PartitionScheme=custom,PSRAM=opi,CDCOnBoot=cdc
arduino-cli compile -b $FQBN CyborgOS
arduino-cli upload -b $FQBN -p /dev/ttyACM0 CyborgOS
```

## Flash layout

| Partition | Size | Use |
|---|---|---|
| nvs | 20 KB | Settings, saved Wi-Fi networks, calibration |
| app0, app1 | 6 MB each | Two firmware slots, so that over-the-air updates can be added later |
| storage | 19.9 MB | LittleFS: application data and files kept without a card |
| coredump | 64 KB | Reserved for crash reports |

Waveshare's example notes say to select 16 MB, but the schematic shows a 32 MB chip. *Settings > About > Firmware* shows what your board reports. If it says 16 MB, copy `docs/partitions_16MB.csv` over `partitions.csv` and select 16 MB.

## Using it

- **Watch face:** swipe up for applications, down for quick settings, hold to change the face.
- **Status bar:** tap it anywhere for quick settings.
- **BOOT:** press for back (applications, from the watch face), twice for recent applications, hold for quick settings.
- **PWR:** press for screen on or off, twice for the watch face, hold for the sleep menu. Holding it for six seconds cuts the power in hardware.
- **Files:** tap to open, hold for the menu.

All button functions can be changed in *Settings > Buttons*.

## Documentation

- [ARCHITECTURE.md](docs/ARCHITECTURE.md): how it fits together
- [ADDING_AN_APP.md](docs/ADDING_AN_APP.md): a complete small application
- [HARDWARE.md](docs/HARDWARE.md): compatibility, limitations and what has been verified
- [MEDIA.md](docs/MEDIA.md): formats, limits and conversion
- [TESTING.md](docs/TESTING.md): PC tests and the checklist for the watch
- [THIRD_PARTY.md](docs/THIRD_PARTY.md): fonts, icons and libraries with their licences

The code itself carries no licence yet; that choice is yours.
