# Testing

## What has been run

| Check | Result |
|---|---|
| Firmware build, Arduino-ESP32 3.3.11, options from the README | Passes, no warnings in this project's code, 3.4 MB |
| Unmodified Waveshare example `06_LVGL_Arduino_v9` with the same tools | Builds, so the setup matches theirs |
| Unit tests on a PC | 16,490 checks pass |
| Interface tests on a PC: every screen is opened, tapped and typed on | 148 checks pass |
| Opening and closing every application five times over | No growth in memory, to the byte in LVGL's heap |
| On a watch | **Not done** |

All PC tests run with address and undefined-behaviour checks on. They use pretend hardware, so they say nothing about pins, timing, sound quality, power use or speed on the chip.

Among other things, the tests compare 533 time-zone conversions with Python's `zoneinfo`; check text editing, wrapping and undo against a simple model over 6000 random edits; cut media files short; pull the card out; answer every file-conflict choice; and play video while comparing its clock with real time.

## Running the PC tests

Needs Linux or WSL with CMake, a C++20 compiler, ffmpeg and Python with Pillow. The tests create and **empty** the folders `/sdcard` and `/flash`, so use a container or a spare machine account.

```sh
cmake -B build -DLIBRARIES=$HOME/Arduino/libraries tests
cmake --build build -j
ctest --test-dir build --output-on-failure
CYBORG_SCREENSHOTS=$PWD build/ui everyWatchFace     # One test, with pictures of the screen
```

## First run on the watch

Keep the serial monitor open at 115200 baud. Work from the top: later parts depend on earlier ones.

**Start and basics**
- [ ] The serial log ends with `ready after … ms` and shows no peripheral errors
- [ ] The watch face appears with correct colours, centred, nothing cut off
- [ ] Touch lands where the finger is, in all four corners
- [ ] *Settings > About* shows 32 MB flash, 8 MB PSRAM and a touch controller
- [ ] BOOT and PWR: press, double press and hold each do what *Settings > Buttons* says
- [ ] Brightness, accent colour and watch face change at once and survive a restart

**Clock and alerts**
- [ ] Set the time, restart, unplug for a minute: the time stays correct
- [ ] A one-minute timer rings with sound and vibration while another application is open
- [ ] An alarm rings, snoozes and dismisses; it also rings with the screen off
- [ ] The metronome holds 120 beats per minute against a phone for five minutes

**Sound and motion**
- [ ] Test tone is clear; volume, mute and silent mode work
- [ ] A recording plays back at the right speed from both sides of the watch
- [ ] *Settings > Motion*: lying flat face up reads about 0, 0, −1 g; the bubble moves to the higher side
- [ ] Raising the wrist wakes the screen; walking does not wake it all the time

**Card and files**
- [ ] Start without a card, insert one, and it appears within seconds
- [ ] Copy a large folder, cancel halfway, and copy again with *Keep both*
- [ ] Pull the card out while browsing: a message, no crash
- [ ] Files edited on the watch open on a computer, and the other way round

**Media**
- [ ] Music plays without gaps while scrolling menus, and with the screen off
- [ ] A converted video keeps lips and sound together; note the figures in *Playback details*
- [ ] Large photographs open; zooming and turning work

**Radio**
- [ ] Wi-Fi: scan, connect, wrong password message, reconnect after the router restarts, network time
- [ ] Bluetooth: switch on, find a device; two gadgets link and exchange text
- [ ] With both on, note *Settings > About > Internal RAM*, lowest value

**Sleep** (do this last, on battery, with USB unplugged)
- [ ] Light sleep, then wake with each button, a touch and a raised wrist
- [ ] An alarm two minutes ahead rings from light sleep, then from deep sleep
- [ ] Deep sleep, then wake with BOOT and with PWR; the last application reopens
- [ ] Leave it asleep overnight and note the battery percentage before and after

**Endurance**
- [ ] After a day of use, *About > Interface memory* and *PSRAM* are close to their first values
