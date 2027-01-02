# What has been tested, and how

| | Meaning |
|---|---|
| **PC** | the real source code of server and library, compiled for a computer, with a simulated card, clock, networks and gadgets |
| **Emulator** | the real firmware in Espressif's QEMU for the ESP32-C3, with its real Bluetooth host; the radio controller played by [Bumble](https://github.com/google/bumble), an independent Bluetooth stack |
| **Compiled** | built without errors for the ESP32-C3, but not run |
| **Hardware** | run on the real thing. **Nothing has been, so far.** |

| Function | State |
|---|---|
| Protocol: frames of every size, damage, gaps, nonsense, several requests, cancelling, limits | PC, emulator |
| All file operations, large files, interrupted and continued transfers, checksums, locks, paths, short names | PC, emulator |
| Power cut at every single write while a file is replaced or uploaded | PC, with the FAT library of the core |
| Missing, unreadable, failing card | PC |
| SD card over SPI | compiled |
| Calling, connecting, MTU 23 to 517, pairing with right and wrong codes, twelve gadgets, keys after a power cut | emulator |
| Three gadgets at a time, one that vanishes, one that says nothing | PC, emulator |
| The client library | PC; and emulator, two emulated ESP32-C3 with each other, also beside `BLEDevice` |
| Bluetooth over the air, its range and speed; the 2M mode; the controller's own power saving | compiled |
| Choosing networks, classes of failure, retries, waiting times, random addresses, refusals | PC |
| Joining a real network, taking on a random address | compiled |
| Streaming: addresses, ranges, several streams, jumping, loss and return of the network, expiry, a failing card, nonsense | PC; and emulator, with the chip's real TCP/IP stack |
| Playing from the address with an ordinary player (FFmpeg: MP3, AVI, MP4; from the start and from the middle) | emulator |
| `MediaStream` and `TcpLink` | PC; and emulator, two emulated ESP32-C3 with each other |
| The server's own Wi-Fi network, `WifiLink`, speed of streaming, Bluetooth beside it, memory with all of it running | compiled |
| The example MusicPlayer | compiled |
| Time servers | PC; emulator against a local time server |
| Time during sleep, learning the drift, uncertain time, loss of power | PC |
| Rules for sleeping, windows, being found in between, the button, 52 days in a row | PC |
| Switching Bluetooth off and on again and again without losing memory | emulator, 210 times in a row |
| The real light and deep sleep, waking by GPIO 2, current consumption | compiled |
| Firmware update: interrupted, continued, damaged, foreign, wrong chip | PC, emulator |
| Trial run of a new firmware, and going back after a crash, with the real bootloader | emulator |
| Bluetooth and Wi-Fi at the same time | compiled |
| `tools/cyborg_server.py` | its protocol in the emulator; its Bluetooth part (`bleak`) not at all |

What the emulator does not have, stand-ins replaced: SD card (a file system in flash), Wi-Fi (a network card), sleep (a pause, or a restart), button and light.

The set-up for the emulator is not part of this folder. To run the PC tests: CMake, Ninja or Make, and a compiler for C++20.

```
cmake -S tests -B build && cmake --build build && ./build/tests
```

# On the real thing

With the serial monitor open and `log on`. Tick off what works.

**Basics**

- [ ] Starts without a card: three flashes, `info` says "missing". Starts with one: one flash, "ready".
- [ ] `card` finds a card that was put in later.
- [ ] A short touch writes "short touch", two seconds "long touch", ten seconds still only one "long touch". If it is the other way round, connect the power again without touching the button, or set `buttonLevel` in `Board.h`.
- [ ] The light is on when it should be. If not, `lightIsOnWhenHigh`.
- [ ] `wifi add`, then a touch: "online in …", then the right time in `time`.
- [ ] A wrong password, a network out of reach and a hotspot without internet are named as such in `wifi`.

**Gadgets**

- [ ] FileManager on another ESP32: pairs with the code, not with a wrong one; `ls`, `put`, `get`, `cp`, `mv`, `rm`, `rmtree`.
- [ ] `speed` next to the server and two rooms away.
- [ ] Walk out of reach during a large transfer and come back: it goes on, and the checksum is right.
- [ ] Switch the server off during an upload over an existing file: the old file is still there and whole.
- [ ] Pull the card out during a download: an error, no crash; put it back: works again.
- [ ] Two gadgets at the same time.
- [ ] A download while the server goes online (`look`).

**Sound and video**

- [ ] `python cyborg_server.py stream /Music/song.mp3`: a phone or computer sees the network, joins with the password, and plays the address. `wifi` on the serial port says "network of its own".
- [ ] `speed` with that address: next to the server and two rooms away; with and without a gadget on Bluetooth.
- [ ] The network has a new name and a new hardware address the next time.
- [ ] Ten seconds after `streams close`, or two minutes after the last fetching, the network is gone.
- [ ] `info` during a stream: how much memory is left, and the lowest. If the lowest is below 15 KB, set `mostStreams` in `src/services/MediaServer.h` to 1.
- [ ] MusicPlayer with an amplifier: how many gaps.
- [ ] `stream … shared`, with the server and the player in the same network.

**Sleep** (without USB, on the battery)

- [ ] After a minute, a gadget finds the server within about 6 s; after 20 minutes within about 21 s.
- [ ] A touch wakes it in both cases.
- [ ] The next day the time is right, and `errorMs` honest.
- [ ] After a night: `info` shows no crashes and as much free memory as before.
- [ ] Current with a meter, see [POWER.md](POWER.md).

**Updates**

- [ ] Refused without a long touch. With it: arrives, restarts, `info` shows the new version.
- [ ] Interrupted half-way and started again: goes on.

If connections are unstable, set `controllerRests` in `src/hardware/BleRadio.cpp` to `false`: it lets the radio rest between two packets, which the Arduino core does not do by itself. If the card fails now and then, lower `cardFrequency` in `Board.h`. If the board restarts when Wi-Fi starts ("supply voltage collapsed"), its regulator is too weak for the peaks: use a fresh battery, shorter wires, and a capacitor of 100 µF or more at 3V3.
