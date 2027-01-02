# CyborgOS

A watch operating environment for the Waveshare **ESP32-S3-Touch-AMOLED-2.06**, built on Arduino-ESP32, LVGL and FreeRTOS. Part of The Cyborg Gadgets.

![Twenty screens of CyborgOS](docs/screens.png)

*Drawn by the PC test build, which runs the same code as the watch. Not photographs.*

> **Status of version 3.2:** compiles for the ESP32-S3, runs on an emulated one, and passes its tests on a PC with simulated hardware. Versions 1 and 3.0 have run on the watch; **nothing from 3.1 or 3.2 is known to have been tried on one.** [HARDWARE.md](docs/HARDWARE.md) lists what is verified and untested; [TESTING.md](docs/TESTING.md) has the checklist. [WHATS_NEW.md](docs/WHATS_NEW.md) sums up the changes.

## Contents

| | |
|---|---|
| Time | Clock, world clock, timer, stopwatch, alarms |
| Maths | Scientific calculator, graphs, equations, inequalities, number bases, units |
| Everyday | Calendar, weather, dictionary, random numbers, score counter |
| Internet | [Browser](docs/BROWSER.md) with private search, reader view, JavaScript for smaller pages and downloads |
| Mail | [Your own account](docs/MAIL.md) at a private service: read, write, reply, forward, save |
| Music | [Tuner](docs/TUNER.md) for violin, clarinet and others, reference tones, metronome |
| Scripts | [Python](docs/SCRIPTING.md) on the watch: shell, scripts, your own small applications |
| Files | File explorer, notepad, drawing pad, voice recorder, [PDF viewer](docs/PDF.md), picture viewer, music and video players for [many formats](docs/MEDIA.md) |
| Games | [26 games](docs/GAMES.md): arcade, action, racing, flight, space and sailing simulators, strategy, adventure, sports |
| Privacy | [Random radio addresses](docs/PRIVACY.md), quiet search, encrypted name lookup, screen lock, *Erase traces* |
| System | Wi-Fi, automatic rotation, settings, sleep, notifications, quick settings, torch, three watch faces |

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

Use Waveshare's Arduino_GFX. The public release 1.6.1 was tried and does not compile with board support 3.3.11. If Library Manager lacks one of the last three versions, take the tag from GitHub; PNGdec's tag 1.1.7 still calls itself 1.1.6. `Arduino_DriveBus` is not needed, and the MP3 decoder comes with the board support. Everything else (Python, JavaScript, FreeType, decoders for sound, pictures and video) lies in `src/vendor` and needs no installation. **Version 3.2 needs no new library.**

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

**4. Upload.** Keep the folder name `CyborgOS`, open `CyborgOS.ino`, choose the port and press Upload. If the board is not found, hold BOOT while plugging in USB. The first build compiles about 600 files and can take well over ten minutes; later ones only take what has changed. The serial monitor runs at 115200 baud and reports each peripheral as it starts.

The IDE compares the size with 16 MB; the real limit is the 12 MB slot. This version needs 10.1 MB.

**Updating** keeps settings, saved networks, saved games and files. The libraries, board options and partitions are those of version 3.0. Do not choose *Erase all flash*. Your router will see the watch as a new device; [WHATS_NEW.md](docs/WHATS_NEW.md#good-to-know-when-updating) says what else is different.

**Nothing else has to be uploaded.** The levels of the games, the example scripts and an example PDF come with the firmware and are put on the internal storage at the first start.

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
| app0 | 12 MB | The firmware. There is no second slot and no over-the-air update |
| storage | 19.9 MB | LittleFS: `/system` for application data and saved games, `/files` for files kept without a card |
| coredump | 64 KB | Reserved for crash reports |

Waveshare's example notes say to select 16 MB, but the schematic shows a 32 MB chip. *Settings > About > Firmware* shows what your board reports. If it says 16 MB, copy `docs/partitions_16MB.csv` over `partitions.csv` and select 16 MB.

## Files on the internal storage

The folder [`data/files`](data/files) of this project is what the watch finds in *Internal storage*:

```text
Documents/PDF example.pdf      shows what the PDF viewer can do
Games/<game>/                  levels of seven games
Scripts/Examples/              nine example scripts, ready to run, open and change
Scripts/Modules/               what they import
```

The firmware contains a packed copy. When the watch starts, it writes those files that it has never had, and newer versions of those you have not changed. It never writes over a changed file and does not bring back a deleted one; *Settings > Storage > Game data and examples* brings back what is missing when you ask for it. Missing or damaged levels are replaced from the firmware while playing.

**To add files of your own**, there are three ways:

- Copy them on the watch, from the SD card to the internal storage, in *Files*.
- Put them into `data/files`, run `python3 tools/pack_data.py`, and compile. They come with every update then. Good for small files, because they take room in the firmware.
- Write `data/` straight to the internal storage over USB, without the firmware:

```sh
python3 tools/upload_data.py --port COM5 --merge      # Keeps what is there and adds what is missing
python3 tools/upload_data.py --port COM5              # Replaces everything, including settings and saved games. Asks first
python3 tools/upload_data.py --build storage.bin      # Only makes the image
```

The tool needs Python 3 and uses `mklittlefs` and `esptool` from the board support. By hand it would be:

```sh
mklittlefs -c data -b 4096 -p 256 -s 0x13E0000 storage.bin
esptool --chip esp32s3 --port COM5 write_flash 0xC10000 storage.bin
```

The usual LittleFS upload plug-ins for the Arduino IDE look for a partition called `spiffs` and are not needed.

## SD card

Optional. Everything runs without one; recordings, drawings and files then go to internal storage. FAT32, any folders you like. CyborgOS creates these when they are needed:

```text
Recordings/              voice recordings (WAV)
Drawings/                pictures from the drawing pad (PNG)
Downloads/               files and pages saved by the browser, attachments
Mail/                    messages you saved
Scripts/                 Python scripts; Scripts/Apps also appear among the applications
Web cache/               only if you switch on "Keep pages on the card"
Games/<game>/            your own levels, see docs/GAMES.md
Documents/               a good place for PDF files; they are found anywhere
```

## Internet services

All of them need Wi-Fi. Apart from mail, no accounts or keys. Weather and dictionary send only the chosen place or word.

- **Weather:** [Open-Meteo](https://open-meteo.com/), free for non-commercial use up to 10,000 requests a day; data under CC BY 4.0. For a product that is sold, they offer paid access.
- **Dictionary:** [dictionaryapi.dev](https://dictionaryapi.dev/), a volunteer project that was unreachable for days in October 2026. When it does not answer, [freedictionaryapi.com](https://freedictionaryapi.com/) is asked instead (1,000 requests an hour, text from Wiktionary under CC BY-SA 4.0). The last 200 words stay available offline.
- **Search:** [DuckDuckGo](https://duckduckgo.com), or [Marginalia](https://marginalia-search.com), or an address of your own; [BROWSER.md](docs/BROWSER.md#search) explains the choice. Only what you send with Enter leaves the watch.
- **Names of servers:** [Quad9](https://quad9.net), or [Digitale Gesellschaft](https://www.digitale-gesellschaft.ch/dns/), or your network; [PRIVACY.md](docs/PRIVACY.md#encrypted-name-lookup) explains it.
- **Time:** [pool.ntp.org](https://www.ntppool.org/).
- **Mail:** only the service you sign in to.

## Using it

- **Watch face:** swipe up for applications, down for quick settings, hold to change the face.
- **Status bar:** tap it anywhere for quick settings.
- **BOOT:** press for back (applications, from the watch face), twice for recent applications, hold for quick settings.
- **PWR:** press for screen on or off, twice for the watch face, hold for the sleep menu. Holding it for six seconds cuts the power in hardware.
- **Rotation:** the picture turns with the watch. Tap the rotation button in quick settings to lock it; *Settings > Display > Orientation* has fixed positions too.
- **Files:** tap to open, hold for the menu.
- **Order of the applications:** hold one and drag it, also over the upper or lower edge. Held without moving, it opens a menu with single steps and *Original order of all*.

All button functions can be changed in *Settings > Buttons*.

## Documentation

- [WHATS_NEW.md](docs/WHATS_NEW.md): what is new in 3.2, and earlier changes
- [PRIVACY.md](docs/PRIVACY.md): what the watch gives away, what it hides, and what cannot be hidden
- [MAIL.md](docs/MAIL.md): services that work, setting up, security, limits
- [BROWSER.md](docs/BROWSER.md): search, privacy, what websites can and cannot do
- [PDF.md](docs/PDF.md): the PDF viewer, what it draws and what it does not
- [TUNER.md](docs/TUNER.md): instruments, transposition, how pitch is measured
- [SCRIPTING.md](docs/SCRIPTING.md): writing scripts and applications in Python; [all commands](docs/SCRIPTING_API.md)
- [MEDIA.md](docs/MEDIA.md): formats, limits and conversion with ffmpeg
- [ARCHITECTURE.md](docs/ARCHITECTURE.md): how it fits together
- [GAMES.md](docs/GAMES.md): all games with their controls, and how to make your own levels
- [ADDING_AN_APP.md](docs/ADDING_AN_APP.md): a complete small application
- [ADDING_A_GAME.md](docs/ADDING_A_GAME.md): a complete small game
- [HARDWARE.md](docs/HARDWARE.md): compatibility, limitations and what has been verified
- [TESTING.md](docs/TESTING.md): PC tests and the checklist for the watch
- [THIRD_PARTY.md](docs/THIRD_PARTY.md): fonts, icons and libraries with their licences

The code itself carries no licence yet; that choice is yours.
