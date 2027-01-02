# Testing

## What has been run

| | Result |
|---|---|
| **Compiled:** firmware for the ESP32-S3, Arduino-ESP32 3.3.11, options from the README | Passes, no warnings in this project's own code, 10.1 MB |
| **On an emulated ESP32-S3,** version 3.2: the whole firmware with two established mail servers ([pymap](https://github.com/icgood/pymap) for reading, [aiosmtpd](https://github.com/aio-libs/aiosmtpd) for sending) and a name server, all behind TLS with certificates of a test authority | Signing in, a wrong password, a certificate for another name (refused), reading plain and formatted mail, umlauts and emoji, attachments, saving, replying, forwarding a picture that arrives unchanged, deleting, searching, looking for new mail with Wi-Fi at rest. Name lookup encrypted and always 128 bytes long; when the provider cannot be reached, *Balanced* asks the network and *Strict* gives up. No memory lost in six rounds |
| **On an emulated ESP32-S3,** version 3.1: the whole firmware with a wired network, a local HTTPS server with a certificate authority of its own, and a flash image with files; 40 to 45 KB of internal memory taken away on purpose | 23 saved websites, one page with 32 kinds of pictures, one with scripts, 18 sound files with pausing and jumping, 13 films, a 14-page PDF file opened seven times; music in the background while browsing. Found: the memory of the PDF viewer, the hidden message in the video player, pictures drawn at the wrong size. All repaired since |
| **On an emulated ESP32-S3** (QEMU), version 3.0: the whole firmware, with stand-ins for display, sound chip and internet | Starts; opens every application twice, loads pages with pictures, runs and stops scripts. No restart, no memory lost |
| **On an emulated ESP32-S3:** the Python interpreter on its real task class, 33 scripts | Errors, full memory, deep recursion and endless loops are handled; a script that does not react is ended by force and the next one runs; no memory is lost |
| **On an emulated ESP32-S3:** all sound, picture and video decoders with 31 test files | All decode; stacks measured, and that of the music task enlarged as a result |
| **On an emulated ESP32-S3:** the web engine with 6 real pages and 8 very deeply nested ones | All laid out. One of them used up the stack; since then the engine watches it and stops nesting in time |
| **On an emulated ESP32-S3:** pitch detection with the chip's vector instructions | 440 Hz measured as 440.0 Hz |
| **On a PC:** 209 unit tests | All pass |
| **On a PC:** 97 interface tests; every screen is opened, tapped, typed on and turned | All pass |
| **On a PC:** opening and closing every application, browsing and running scripts repeatedly | No growth in memory |
| **On a PC:** 1136 PDF files of the PDF.js collection, 2361 SVG and 167 PNG files, with checks for memory errors | No crash, no hang; compared with MuPDF, librsvg and Pillow |
| **On a watch:** versions 1 and 3.0 | Run, as their owner reports; 3.0 with the problems that 3.1 repairs |
| **On a watch:** everything new or changed in versions 3.1 and 3.2 | **Not done** |
| **With a real mail account** at any of the services listed | **Not done** |
| **With a receiver** that shows which addresses the watch sends | **Not done** |

The emulator runs the chip's instructions, but it has no display, sound, radio, card or sensors, and its speed says nothing about the watch.

All PC tests run with address and undefined-behaviour checks on. They use pretend hardware and pretend web servers, so they say nothing about pins, radio, certificates, timing, sound quality, power use or speed on the chip.

Some of what the tests do:

- **Browser:** feed the parser hundreds of nonsensical pages; check addresses, cookies, forms, style sheets and tables; use the application with a pretend website, from search to download. The reader view was compared with Mozilla's own results on 130 saved real pages; those pages are not part of this project. DuckDuckGo and Marginalia themselves could not be reached from the test machine; the search was tested with made-up answers in their form.
- **Mail:** take messages apart that arrive in pieces of any size, are cut short, or were damaged in 300 ways; read again what the watch has written; use a pretend mail service with wrong passwords, lost connections, refused recipients and addresses that try to smuggle in commands. Unsent mail survives a restart, half a message is never delivered, hidden copies stay hidden, and nothing written names the watch.
- **Privacy:** which address each rule gives, that a refused address means no connection, that levels, PIN, waiting times and erasing do what they say; digests compared with the published test values.
- **PDF:** draw the pages of the example and of scanned documents, compare parts with the whole, follow links, find the place again, open files that were damaged in 160 ways. The large collection above is not part of this project.
- **Page scripts:** change pages, answer clicks and requests; endless loops, endless recursion, endless memory and slow expressions must be ended; nothing of the watch may be within reach.
- **Tilt:** a simulated hand that trembles, shakes and turns, with a sensor that has the errors of real ones: the middle stays the middle for minutes, the control follows without delay, in every position.
- **Tuner:** computed tones over the whole range, with noise, weak fundamentals and strong harmonics. Recordings of violin, clarinet and six other instruments were measured separately ([results](TUNER.md#how-well-it-works)); they are not part of this project either.
- **Scripts:** every module, permissions, files, errors, endless loops, full memory; all examples; the shell; scripts among the applications; the command list in the documentation is compared with the firmware.
- **Media:** decode files in all supported formats, compare pictures and films with what other decoders make of them, and damage every kind of file in hundreds of places.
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
WRITE_REFERENCE=1 build/ui commandReference         # docs/SCRIPTING_API.md, after changing commands
```

## Checklist for the watch

Keep the serial monitor open at 115200 baud.

### First checks for version 3.2

Update first, then see that settings, saved networks and files are still there. The router sees a new device; that is intended.

**Random addresses**
- [ ] Wi-Fi connects as before. *Settings > Privacy > In use now* shows an address with *random* behind it
- [ ] The router's list of devices shows the same address, and **no name**
- [ ] *New for every connection:* switch Wi-Fi off and on; the router shows another address
- [ ] *Factory address*, then back again: both connect
- [ ] The serial log does not say *the radio did not take the address*
- [ ] With a computer that can record Wi-Fi (`airodump-ng`, Wireshark in monitor mode): search and join a network. The factory address appears nowhere. It is the one at *Factory address > In use now*
- [ ] With an app that lists Bluetooth devices, such as nRF Connect: the watch appears only while its *Gadgets* page is open, and with another address each time
- [ ] Level *Strict:* Wi-Fi goes off a minute after the last use, and comes back for the weather, the browser and *Synchronise now*

**Name lookup**
- [ ] Websites open with *Balanced* and with *Strict*. If not with *Strict*, the network may block port 853

**Mail**
- [ ] Set up your account. Note the service, and what the watch says if it does not work
- [ ] Read a plain and a formatted message; save an attachment and a whole message; open the saved one with Wi-Fi off
- [ ] Write to yourself; reply; forward a message with an attachment; compare on a computer
- [ ] Send without a connection: it waits in the outbox and goes out later, once
- [ ] Look every 15 minutes: a notification comes, also with the screen off. Then switch notifications off: none comes
- [ ] Note the battery percentage over a night with and without looking

**Screen lock**
- [ ] Set a PIN, press PWR, unlock. Note how long checking takes; it should be below a second
- [ ] An alarm rings while locked and can be stopped
- [ ] Five wrong PINs, then restart: the wait is still there

### First checks for version 3.1

Update first, then see that settings, saved networks and files are still there.

**What did not work before**
- [ ] *Browser:* open `en.wikipedia.org/wiki/Moss`. Text within some seconds, then pictures. If not: *menu > About this page > What was loaded*, and note what it says
- [ ] A news site you read, a page of documentation, a GitHub project, a page with many pictures
- [ ] Ten pages in a row, then *Settings > About > Internal RAM*, lowest value: above 20 KB
- [ ] *Music:* an MP3 and a WAV file, from the card and from internal storage; pause, jump, next; the same with Wi-Fi on; screen off
- [ ] *Videos:* a Motion JPEG file and an H.264 file; a file that cannot be played says why
- [ ] *Games > Marble Run > Settings > Try the tilt control:* the ball rests when the watch rests, and follows without delay. Try flat, upright and lying down. Note if a direction is wrong
- [ ] Three tilt games for some minutes each: the middle does not wander

**New**
- [ ] Without a card: every example script runs, every game starts
- [ ] Hold an application, drag it to another place, restart: it is still there
- [ ] *PDF Viewer:* the example, then documents of your own, from *Files*. Note how long a full page takes at first and after coming closer
- [ ] A website with a button that opens something, with *Settings > Scripts of the page: When a page needs them*

### New in version 3.0

**Browser**
- [ ] Search with DuckDuckGo; open a result; go back and forward: the place on the page is kept
- [ ] Open a long article from Wikipedia: note the seconds until the first text and until it is complete. Scrolling is smooth while pictures arrive
- [ ] Reader view, find on page, larger letters, dark pages, landscape
- [ ] Sign in or send a form on a website you know
- [ ] Download a song and a picture; open another application meanwhile; cancel one
- [ ] Open `https://expired.badssl.com` and `https://wrong.host.badssl.com`: both must be refused
- [ ] Switch Wi-Fi off in the middle of loading: a message, no freeze
- [ ] After ten pages, note *About > Internal RAM*, lowest value, and *PSRAM*; close the browser and compare

**Tuner**
- [ ] Compare A4 with a tuner you trust; if every note is off by the same amount, note how much
- [ ] Violin: all four open strings, slow and loud, soft, and plucked; no wrong octave
- [ ] Clarinet in B♭: written E3, G3, B♭4, C5, G5, C6. The sounding note is a tone lower
- [ ] In a noisy room and in silence: nothing jumps about when nobody plays
- [ ] Reference tones G3 to E6 are clear; they stop when you leave
- [ ] Turning, screen off and back, an alarm in between: the tuner goes on or stops cleanly

**Scripts**
- [ ] All examples run; *Draw* follows the finger, *Bubble level* moves the right way
- [ ] Shell: `2 ** 100`, a loop over several lines, an error, arrow up
- [ ] `while True: pass`, then ■: it stops within three seconds and the watch stays usable
- [ ] The same with music playing: no gaps
- [ ] `x = 9 ** 9 ** 7` cannot be interrupted by Python itself; ■ must end it all the same, and the next script must work
- [ ] A script in *Scripts/Apps* appears among the applications and asks before its first start
- [ ] Refusing a permission gives the script an error and nothing else

**Media**
- [ ] A song each in M4A, OGG, OPUS and FLAC: right speed, no gaps, also with the screen off and while scrolling
- [ ] An animated GIF and WebP move; a photograph saved as progressive JPEG opens
- [ ] The same film as Motion JPEG, H.264 Baseline and MPEG-1 (commands in [MEDIA.md](MEDIA.md)): note time per picture and skipped ones in *Playback details*
- [ ] A film from a phone (H.264 High) is refused with a message that says why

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
