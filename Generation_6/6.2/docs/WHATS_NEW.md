# What is new in version 3.2

Privacy and mail. Tried on a PC and, with real encryption and real mail servers, on an emulated ESP32-S3. **None of it has been tried on a watch yet**; [TESTING.md](TESTING.md#first-checks-for-version-32) says what to check first.

**3.2.1** adds Mailo, a free mail service without phone number or invitation, and says of each service what an account takes.

## New

| | | More |
|---|---|---|
| **Random addresses** | Wi-Fi and Bluetooth no longer show the address from the factory. A new one every day by default; for every connection, for each network, or none if you prefer | [PRIVACY.md](PRIVACY.md#random-addresses) |
| **Quiet radio** | Networks no longer learn the watch's name, searching for networks only listens, and Bluetooth can be found only while the *Gadgets* page is open | [PRIVACY.md](PRIVACY.md) |
| **Encrypted name lookup** | The network can no longer read which servers the watch asks for | [PRIVACY.md](PRIVACY.md#encrypted-name-lookup) |
| **Privacy page** | *Settings > Privacy*: three levels, each detail by itself, *Erase traces*, and a list of what stays visible | |
| **Screen lock** | A PIN, with growing waits after wrong ones | [PRIVACY.md](PRIVACY.md#screen-lock) |
| **Mail** | Receive, send, reply, forward, save, attachments, notifications that can be switched off, for Mailo (free), Posteo, mailbox.org and others | [MAIL.md](MAIL.md) |
| **Small things** | Torch (also in quick settings), password maker (*Random >* key), *Send by mail* in *Files* | |

## Changed

- Wi-Fi can rest until something needs it (level *Strict*, or *Only when needed*).
- The time no longer comes from Google or Cloudflare, but from the volunteers of pool.ntp.org.
- The browser takes marks that follow you out of addresses, and opens mail addresses in *Mail*.
- The weather is asked for with a rounded position.
- A network that imitates yours without asking for a password is not joined.
- Factory reset also erases mail, PIN and the secret behind the random addresses.

## Repaired

- The clock and the Wi-Fi sign in the status bar stood still while an application stayed open. They had done so since version 2.
- A crash when a page with a number pad closed while a key was still pressed.

## Good to know when updating

- **The router sees a new device,** and a new one each day. If it only admits known ones, choose *Settings > Privacy > Address (MAC) > One for each network* and enter the address shown there.
- **Other gadgets find the watch only while its *Gadgets* page is open.** *Always findable* brings the old behaviour back.
- Settings, networks, saved games and files stay.

## Left out, and why

| | |
|---|---|
| Proton Mail, Tuta | Only their own programs can open their mail. [MAIL.md](MAIL.md#which-services-work) explains it |
| Gmail, Outlook | You did not want them, and they demand a sign-in on their website |
| OpenPGP | Handling keys on a watch deserves a version of its own |
| Mullvad's name lookup | Ended by its makers in November 2026 |
| A VPN or Tor | WireGuard would be possible later. Tor needs far more memory than there is |

# Version 3.1

Mostly repairs. The causes were found by running the real firmware on an emulated ESP32-S3 with a network, a flash image and little free memory. **None of the fixes has been reported from a watch yet**; [TESTING.md](TESTING.md#first-checks-for-version-31) says what to check first.

## What was wrong in 3.0

| You saw | Cause | Now |
|---|---|---|
| **No picture ever loaded** in the browser | Addresses such as `/bee.png` only make sense together with the address of the page. The browser asked for pictures while the page was still arriving, but noted the page's address only at its end. Every such request failed, and failures were remembered | The address is there from the first byte |
| **Pages did not load or stopped halfway** | Wi-Fi, encryption, the stacks of a dozen tasks and thousands of small pieces of the page itself competed for 300 KB of internal memory. When it ran out, connections failed without a word | Background tasks have their stacks and everything they make in PSRAM. On the emulator, over 60 KB of internal memory stay free on every page tried. Failed requests are tried again, and an arriving page is shown in part |
| **"Certificate" errors** right after connecting | The clock was not set again within six hours of the last time, although a restart had made it wrong | Set whenever it cannot be trusted |
| **Music showed "Playing", but nothing happened** | The decoder's task needed 14 KB of internal memory in one piece. Without it, it never started, and nobody looked | The task needs no internal memory, and a failed start gives a message |
| **Videos stayed black** without a reason | The same, and the message was drawn behind the black background | Started reliably; the reason is readable |
| **Tilt controls did what they liked** | The sensors were combined once for each picture of the game, with whatever sample was the latest, so every stutter became a turn. The gyroscope's resting error was only known after a calibration by hand and otherwise let the position drift. The middle was a single reading, taken again at each pause, often in mid-movement | One new filter for all games; see below |

## New

| | | More |
|---|---|---|
| **PDF viewer** | Draws real pages with fonts, drawings, pictures and transparency; zoom, page fitting, contents, links, remembered places | [PDF.md](PDF.md) |
| **JavaScript** | An established interpreter, for pages that need it, with limits on time and memory | [BROWSER.md](BROWSER.md#javascript) |
| **Pictures in websites** | SVG, all kinds of PNG and JPEG, late loading, addresses inside the page | [BROWSER.md](BROWSER.md#what-it-can-show) |
| **Page details** | *Browser > menu > About this page > What was loaded* says what was loaded, how long it took and what failed for which reason | |
| **Tilt** | Sensitivity, dead zone, smoothing and direction for each game, *Try the tilt control*, and a new neutral position from the pause menu | [GAMES.md](GAMES.md#tilt-controls) |
| **Files inside the firmware** | Levels, example scripts and an example PDF are on the internal storage from the first start | [README](../README.md#files-on-the-internal-storage) |
| **Order of the applications** | Hold an application and drag it. Held without moving, it opens a menu that also restores the original order | |

## Changed

- Example scripts and levels used to be shown from inside the program, or had to be copied to a card. They are ordinary files now: open, run, change them. A changed file is never overwritten, a deleted one does not come back, *Restore the example* undoes changes to a script, and *Settings > Storage > Game data and examples* brings back files that are missing.
- The folder `sdcard/` of this project is gone; the files are in `data/`.
- Nothing was removed from the [formats](MEDIA.md) for sound, pictures and films. Every kind was played on the emulated watch.
- Settings, saved games, networks and files of version 3.0 stay.

## Left out, and why

| | |
|---|---|
| Large web applications (maps, mail, office, video sites) | Their programs are bigger than the watch's memory. The browser says so and shows what there is |
| JPEG 2000 in PDF files, forms, signatures | See [PDF.md](PDF.md#what-it-does-not-do) |
| Fonts for Chinese, Japanese, Korean, Arabic and Hebrew | Several megabytes each. PDF files that bring their fonts along are not affected |

# Version 3.0

## New

| | | More |
|---|---|---|
| **Browser** | Search with DuckDuckGo or Marginalia, ordinary websites, reader view, bookmarks, forms, downloads, private browsing | [BROWSER.md](BROWSER.md) |
| **Tuner** | Violin, four clarinets and eleven other instruments, written and sounding notes, pure fifths, reference tones | [TUNER.md](TUNER.md) |
| **Scripts** | Python on the watch: shell, scripts from the card, 141 commands for the watch, permissions, scripts as applications | [SCRIPTING.md](SCRIPTING.md) |
| **Sound** | AAC and M4A, Ogg Vorbis, Opus, FLAC, AIFF, compressed WAV | [MEDIA.md](MEDIA.md) |
| **Pictures** | Animated GIF and WebP, progressive JPEG in full detail | |
| **Video** | MP4, MOV, MKV and MPEG besides AVI; H.264 Baseline and MPEG-1 besides Motion JPEG | |

## Changed

- **One firmware slot of 12 MB** instead of two of 6 MB, as you allowed. There never was an over-the-air updater; only the room for it is gone. Settings, saved networks and files stay, because everything else is where it was.
- `.py` files open in *Scripts*, which shows what they are and offers Run and Edit. They never start by being opened.
- The notepad runs scripts, indents Python and jumps to the line of an error. Its clipboard is shared with the shell.
- Up to three web requests and two downloads can run at once, each with a connection that stays open for a few seconds. Weather and dictionary use the same service as before.
- New service: `DownloadService`. New kinds of tasks: one with a large stack in PSRAM for deep work, and one that can be ended from outside, for scripts.

## Added without a specification

The file you sent jumps from section 3.2 to 3.6 and from 5 to 5.2. Instruments, transposition and strings of the tuner, and the list of sound formats, were therefore chosen without your text. Tell me if it said something else.

## Left out, and why

| | |
|---|---|
| WebM, VP8, VP9, H.265 | Too much work for this chip |
| MPEG-4 Part 2 (DivX, Xvid) | Only decoders under GPL or LGPL were found |
| ALAC, WMA | Not attempted |

# Version 2.0

- **Wi-Fi freeze fixed.** Version 1 set the time server from inside the network stack, which since IDF 5.5 waits for itself there. Network time is now set up outside of it, all driver calls have a task of their own, and every step has a time limit. The cause and the fix were confirmed on an emulated ESP32-S3.
- Automatic rotation, larger back button, right shape of videos.
- Drawing Pad, Voice Recorder, Weather, Dictionary and [26 games](GAMES.md).
