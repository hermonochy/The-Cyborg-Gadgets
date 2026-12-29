# Testing

## What has been run

| | Result |
|---|---|
| **Compiled:** firmware for the ESP32-S3, Arduino-ESP32 3.3.11, options from the README | Passes, no warnings in this project's code, 4.9 MB |
| **On an emulated ESP32-S3** (QEMU): setting up network time | The old code stops for ever, the new code runs through |
| **On a PC:** 144 unit tests | All pass |
| **On a PC:** 47 interface tests; every screen is opened, tapped, typed on and turned | All pass |
| **On a PC:** opening and closing every application and every game repeatedly | No growth in memory |
| **On a watch:** version 1 | Runs, as its owner reports |
| **On a watch:** everything new or changed in version 2 | **Not done** |

All PC tests run with address and undefined-behaviour checks on. They use pretend hardware and pretend web servers, so they say nothing about pins, radio, certificates, timing, sound quality, power use or speed on the chip.

Some of what the tests do:

- **System:** compare 533 time-zone conversions with Python's `zoneinfo`; check text editing and undo against a simple model over 6000 random edits; cut media files short; pull the card out; switch Wi-Fi on and off 20 times in a row and deliver answers too late.
- **Rotation and video:** compare turned pixels with a slow, obvious version; hold, shake and turn a simulated watch; check the shape of circles in films with odd or wrong headers.
- **Flight:** every aircraft stands still, takes off, stalls and recovers, turns at the rate its bank demands, glides, loses energy without an engine, and lands at the airports of the real landscape in wind.
- **3D pictures:** perspective, cutting at the camera, what covers what, and 6000 wild shapes that must not leave the picture.
- **Space:** orbits follow Kepler's laws and stay stable for 300 turns; a test pilot launches, docks and lands on a moon with the buttons on the screen.
- **Sailing:** speed depends on the course to the wind as it should, no course leads straight into the wind, and whole races are sailed in light, fresh and strong wind.
- **Strategy:** 40 galaxies and 40 continents are fought out by the computer to a decision; a plain builder holds the gate; villages thrive with care and fail without.
- **Other games:** test players finish every race track, all five decks of the station, all marble levels, three golf rounds and twelve dungeon floors. Every game survives random touches, is saved and reloaded, and is given broken level files.

## Running the PC tests

Needs Linux or WSL with CMake, a C++20 compiler, ffmpeg and Python with Pillow. The tests create and **empty** the folders `/sdcard` and `/flash`, so use a container or a spare machine account.

```sh
cmake -B build -DLIBRARIES=$HOME/Arduino/libraries tests
cmake --build build -j
ctest --test-dir build --output-on-failure
CYBORG_SCREENSHOTS=$PWD build/ui everyWatchFace     # One test, with pictures of the screen
GAME=flight build/unit everyGame                    # One game
GAME_PICTURES=$PWD build/unit gamePictures          # Pictures of all games
GAME_LIST=1 build/unit gameList                     # The list in GAMES.md
```

## Checklist for the watch

Keep the serial monitor open at 115200 baud.

### New in version 2

**Wi-Fi, first of all**
- [ ] Connect, and leave the watch alone for ten minutes: no freeze, no restart, the time is right
- [ ] Restart the watch five times with Wi-Fi on
- [ ] Switch Wi-Fi off and on ten times quickly, then again slowly
- [ ] Walk out of range and back: it reconnects by itself
- [ ] *Settings > About* shows no restart reason other than your own

**Rotation**
- [ ] The picture turns in all four directions, and touch still lands where the finger is
- [ ] Flat on a table it does not flip; walking does not turn it
- [ ] Locking in quick settings works and survives a restart
- [ ] Scrolling in landscape feels nearly as smooth as in portrait

**Video:** a film with a circle in it shows a circle, in portrait, in landscape and full screen

**Drawing Pad**
- [ ] Lines follow the finger without gaps, also fast ones
- [ ] Save, reopen, and open a photograph from the card

**Recorder**
- [ ] Record two minutes, pause once, switch the screen off meanwhile; it plays back complete and at the right speed
- [ ] Start a recording while music plays

**Weather and dictionary**
- [ ] Both load over Wi-Fi. If they report a certificate problem, check the clock first
- [ ] Switch Wi-Fi off: the last forecast and looked-up words still open, marked with their age
- [ ] After a refresh with Bluetooth on, note *About > Internal RAM*, lowest value

**Games**
- [ ] *Games > ⋮ > Show the frame rate*: note it for Snake, Horizon Rally, Station Zero, Open Skies and Last Light
- [ ] Tilt in Marble Run and Open Skies goes the right way in both landscape positions, and does not drift
- [ ] An alarm during a game pauses it, rings, and the game goes on
- [ ] Leave a game, open another application, continue the saved game
- [ ] Play for 15 minutes: the watch gets no more than warm

### Everything else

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
- [ ] Wi-Fi: wrong password message, reconnect after the router restarts
- [ ] Bluetooth: switch on, find a device; two gadgets link and exchange text
- [ ] With both on, note *Settings > About > Internal RAM*, lowest value

**Sleep** (do this last, on battery, with USB unplugged)
- [ ] Light sleep, then wake with each button, a touch and a raised wrist
- [ ] An alarm two minutes ahead rings from light sleep, then from deep sleep
- [ ] Deep sleep, then wake with BOOT and with PWR; the last application reopens
- [ ] Leave it asleep overnight and note the battery percentage before and after

**Endurance**
- [ ] After a day of use, *About > Interface memory* and *PSRAM* are close to their first values
