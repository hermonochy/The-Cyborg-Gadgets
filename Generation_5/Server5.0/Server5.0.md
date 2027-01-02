*SPDX-License-Identifier: CC-BY-NC-SA-4.0*

# Server 5.0

Server 5.0 is the first non-watch gadget in the project: an ESP32-C3 Super Mini with an SD card and a touch button, small enough for a bag or a pocket. It is the shared memory and the shared clock of all other gadgets. They reach it over Bluetooth Low Energy, without any Wi-Fi network. Only sound and video, which are too much for Bluetooth, come over Wi-Fi. The server itself goes online now and then to set its clock.

What it does:

- **Files.** The SD card as a file system for every gadget: list, read, write, append, copy, move, delete, folders, free space. Files of any size up to 4 GB, in pieces, checked, and continued after a lost connection.
- **Sound and video.** Streamed over Wi-Fi to gadgets and ordinary players, in a network that the server opens for the purpose, or in one of yours.
- **Time.** UTC in microseconds, with an honest statement of how far it may be off.
- **Wi-Fi.** Up to eight saved networks with priorities; random hardware addresses; short visits instead of a permanent connection.
- **Gadgets.** Pairing with a six-digit code, encrypted connections, three levels of trust.
- **Itself.** Settings, diagnostics and firmware updates over Bluetooth, with a way back if a firmware does not work.

## Wiring

| Part | Pin of the part | ESP32-C3 Super Mini |
|---|---|---|
| SD module | CS | GPIO 7 |
| | SCK / CLK | GPIO 4 |
| | MISO / DO | GPIO 5 |
| | MOSI / DI | GPIO 6 |
| | VCC | 3V3 (see below) |
| | GND | GND |
| Touch button | OUT / I/O | GPIO 2 |
| | VCC | 3V3 |
| | GND | GND |
| Blue light on the board | | GPIO 8, already there |
| Battery | through its charger or a switch | 5V and GND, never while USB is plugged in unless the charger separates the two |

## Putting the firmware on it

| Needed for | |
|---|---|
| the server | Arduino IDE 2 or `arduino-cli`, and **esp32 by Espressif 3.3.x** in the boards manager (compiled with 3.3.11). Nothing else: NimBLE, Wi-Fi, SPI, SD and FatFs come with it. Older cores have another Bluetooth stack and will not do |
| other gadgets | the same core, and the library in `client/` |
| the tool for computers | Python 3.10 or later and `bleak` |
| the tests | CMake and a C++20 compiler. FatFs is in `tests/fat`, with its licence at the top of `ff.c` |

1. Open `Server5.0.ino` from this folder.
2. Choose under *Tools*:

   | | |
   |---|---|
   | Board | **ESP32C3 Dev Module** |
   | USB CDC On Boot | **Enabled** |
   | Partition Scheme | **Minimal SPIFFS (1.9MB APP with OTA/128KB SPIFFS)** |

   The rest stays as it is. The board entries named after the Super Mini do not offer two places for the firmware.
3. Connect USB and upload. If the port does not appear, hold BOOT, press RESET, let go of BOOT, and upload again; press RESET afterwards.

## First steps

Open the serial monitor (115200 baud) and type `help`. The commands do everything that needs no gadget:

```
code                       the pairing code of this server
pair                       opens it for new gadgets for three minutes
wifi add                   asks for name and password of a network
wifi                       what is saved, and how it went
time, info, card, gadgets, settings, set <key> <value>, log, look, restart
```

1. `wifi add` your networks. A phone's hotspot is a good one to have. Networks can be added, changed and removed over Bluetooth as well, without a new firmware.
2. Pair the first gadget. As long as the server knows nobody, it needs no button: connect with the code from `code`. The first gadget becomes the **owner**.
3. For every further gadget, hold the button for two seconds. The light flashes slowly, and for three minutes gadgets with the code are let in.

From a computer with Python, [tools/cyborg_server.py](tools/cyborg_server.py) does the same as a gadget: `pip install bleak`, then `python cyborg_server.py -h`.

### The button

| | |
|---|---|
| short touch | wakes the server, looks for networks and gadgets, and makes it easy to find for half a minute |
| two seconds | opens the server for pairing and firmware updates for three minutes; again: closes it |

However long the button is held, it counts once. Something that lies on it does not keep the server awake.

### The light

One flash: started, or heard you. Three: started, but there is no usable card. Slow flashing: open for pairing and updates. Two: closed again. `set light off` switches it off for good.

## Who may do what

| | Visitor (not paired) | Gadget | Owner |
|---|---|---|---|
| time, name and list of services | yes | yes | yes |
| files, streams, diagnostics, scanning for networks | | yes | yes |
| settings, saved networks, setting the time, updates, trusting others | | | yes |

Every connection of a paired gadget is encrypted (LE Secure Connections), and the code protects the pairing against listeners. Three wrong codes close the door until the button is held again. The folder `/CYBORG.SYS`, where the server keeps unfinished uploads, is invisible to gadgets and closed to changes for everyone. Passwords of saved networks never leave the server, neither in an answer nor in a log.

## Sound and video over Wi-Fi

Everything goes over Bluetooth, except what Bluetooth is too slow for. A gadget that wants to play a sound or video file asks for it over Bluetooth, gets an address, and fetches the file from there over Wi-Fi (HTTP). Meanwhile Bluetooth goes on working for everybody, and the gadget that plays may leave it: the stream does not depend on it.

The gadget chooses the network:

| | |
|---|---|
| **the server's own** (normal) | The server opens a network just for this, with a new name, a new random password and a new random hardware address each time, and hands name and password over on the encrypted Bluetooth connection. Needs nothing else, so it works anywhere. Meanwhile the server does not go online |
| **a saved one** | The server joins one of its saved networks and stays there while it streams. For gadgets and computers that are in the same network anyway |

The address contains 128 random bits, is good for one file, and becomes void when the gadget says so or when nobody has fetched anything for two minutes (`stream.idle`). Ten seconds after the last stream has ended, the server switches Wi-Fi off. It does not sleep before.

From a computer:

```
python cyborg_server.py stream /Music/song.mp3          name, password and address; then join the network
ffplay http://192.168.4.1/3f…c2.mp3                     or VLC, or a browser
python cyborg_server.py speed http://192.168.4.1/3f…c2.mp3
```

- **The files are sent as they are.** The server does not convert anything, so the player has to know the format. Streamed are mp3, wav, aac, m4a, m4b, flac, ogg, oga, opus, weba, wma, aif, aiff, amr, mp4, m4v, mov, avi, mkv, webm, mjpeg, mjpg, mpg, mpeg, ts, 3gp, ogv, wmv and flv. Anything else is refused and has to take the way over Bluetooth.
- **Jumping** works in any file (HTTP ranges), and a player can go on at the same place after the connection was lost.
- **How fast it is** depends on distance and neighbours and has not been measured; `speed` does it. An MP3 needs 16 to 40 KB a second, uncompressed CD sound 176, a small video 50 to 250. HD video is not what this chip is for.
- Two streams can run at the same time and eight can be open. While one is open, its file can be neither changed nor deleted.
- If the gadget stays connected to Bluetooth while it plays, both share the one antenna of the chip. Espressif [rates](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c3/api-guides/coexist.html) an own network beside Bluetooth as supported but not always stable, so gadgets should leave Bluetooth until the title is over. The library makes that one line.
- The server's own network is encrypted (WPA2). HTTP itself is not: in a shared network, others in it could listen in with some effort.

## Wi-Fi

Every hour (`wifi.scan`), after a short touch, or when a gadget asks, the server listens for networks. If one of the saved ones is there **and** something needs the internet, it joins the one with the highest priority, does its work and switches the radio off. It never joins a network that is not saved, nor an open one that bears the name of a saved one with a password.

| Setting `wifi.address` | The network sees |
|---|---|
| 0 | the address from the factory |
| 1 | a random address, always the same one in the same network |
| 2 (normal) | a random address, another one each day |
| 3 | another one each time |

Each network can have its own rule. Networks that admit only known devices need 0, or the address from the log. The address never changes during a connection, and a refusal never leads to another one: a network that turns the server away is left alone for a day.

If a connection fails, the server says why (out of reach, wrong password, no address from DHCP, refused, no internet behind it), tries again up to `wifi.attempts` times where that can help, then the next network, and after that waits longer each time, up to a day. All other services keep running.

## Time

The time comes from the internet (`time.server1` to `3`) or from an owner. The chip has no battery-backed clock: **it survives sleep and restarts, but not a power cut.** Then the server says "unknown" until it has asked again.

While asleep the clock runs on an oscillator that may be off by up to 2 % or so. From the second synchronisation on the server knows the error of its own chip and corrects it. Each answer says how far the time may be off by now; beyond `time.limit` seconds it is called uncertain.

## Firmware updates over Bluetooth

1. *Sketch > Export Compiled Binary*, and take `Server5.0.ino.bin` (not `merged`).
2. Hold the server's button for two seconds.
3. `python cyborg_server.py update Server5.0.ino.bin`, or `updateFirmware()` from a gadget, or from the card with INSTALL.

The new firmware goes to the unused half of the flash. It is started only if it is complete, has the right SHA-256, and is made for this server and this chip. If the transfer breaks off, it goes on where it stopped. Once started it has to run for twenty seconds with working Bluetooth; if it crashes before, the chip goes back to the old one. The images are not signed: whoever owns the server, touches it and sends a firmware can replace it. `update.allowed off` forbids updates altogether.

## Settings

| Key | Normal | |
|---|---|---|
| `name` | Server 5.0 | 1 to 20 characters |
| `wifi.on` | 1 | |
| `wifi.scan` | 60 | minutes between looking for networks, 0: only when something needs one |
| `wifi.retry` | 15 | minutes after a failure, doubled each time |
| `wifi.attempts` | 2 | for each network and visit |
| `wifi.address` | 2 | see above |
| `stream.on` | 1 | 0: no streaming |
| `stream.idle` | 120 | seconds without any fetching until a stream ends, 10 to 3600 |
| `time.server1` ... `3` | pool.ntp.org, time.cloudflare.com, none | |
| `time.sync` | 12 | hours |
| `time.limit` | 60 | seconds |
| `ble.*`, `power.*` | | see [docs/POWER.md](docs/POWER.md) |
| `light` | 1 | |
| `log.detail` | 0 | writes much more to the serial port |
| `update.allowed` | 1 | |
| `update.button` | 1 | updates only after a long touch |

## Limits

- Three gadgets connected at a time and twelve trusted ones. The first is fixed in the libraries of the Arduino core.
- The server cannot be reached while it sleeps. It takes a gadget up to about 6 s to find it, and 21 s when nobody has been there for fifteen minutes. A touch wakes it at once.
- Bluetooth carries tens of kilobytes a second at best, less with a poor connection. That is good for notes, data and pictures. Music and video take Wi-Fi.
- Files up to 4 GB, paths up to 255 bytes. At most five files can be open at a time, four of them for transfers; a copy needs two, each running stream one.
- The card is in danger only if it is pulled out during a write. A power cut leaves either the old or the new version of a file; renaming a *folder* and appending to a file do not have this protection.
- Settings and passwords lie in the flash unencrypted. Whoever holds the board and a USB cable can read them. Flash encryption would prevent that and cannot be undone, so it is not used.
- The server's Bluetooth address is its own and never changes. Somebody who listens can recognise the server.
- On USB the server does not sleep, so that the serial port keeps working.
- Two protocols that this version does not speak: Bluetooth Classic, and the direct link between two CyborgOS watches.