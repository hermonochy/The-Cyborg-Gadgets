# What is new in version 2.0

## The Wi-Fi freeze

**What happened.** Shortly after connecting, the watch started network time. Version 1 set the time server with `esp_sntp_setservername()` from inside `esp_netif_tcpip_exec()`. Since IDF 5.5 that function takes the network stack's core lock itself, and `esp_netif_tcpip_exec()` already holds it. The lock is not recursive, so the network task waited for itself for ever. Whatever used the network next waited too, including the interface task, until the watch froze or the watchdog restarted it. This was a mistake in version 1, not a fault of the board or the router.

**How it was found.** The start-up sequence was run on an emulated ESP32-S3 (QEMU). The old code stopped at that call every time; the new code runs through.

**What was changed**

- Network time is set up by one plain call sequence, outside the locked section, from the radio task (`services/NetworkTime`).
- Everything that calls the Wi-Fi driver has its own task (`hardware/WifiRadio`), so a slow driver can no longer stop the interface. Callbacks from the driver only pass on what happened.
- Every step has a time limit. Attempts, late answers and repeated switching on and off are told apart by a session number.
- A second fault turned up while testing: if a search for networks took longer than 15 seconds and its result arrived later, that late result cancelled the next attempt, and the watch did not reconnect until Wi-Fi was switched off and on. Fixed, with a test.
- The task watchdog stays on. After an unexpected restart, *Settings > About* shows the reason and the task that caused it.

The fix is confirmed in the emulator and in tests, **not yet on your watch**. The first items in the [checklist](TESTING.md) are for that.

## Fixed

| | |
|---|---|
| Video looked stretched | The player ignored the pixel shape stored in the file and trusted wrong sizes in some file headers. Both are now read, and the size of the first picture counts. *Menu > Picture size* offers Fit, Fill and Original |
| Back button hard to hit | 72 pixels wide with a 40-pixel arrow and extra reach around it, the same on every screen |

## New

- **Automatic rotation** in all four directions, for every application. It ignores a watch that lies flat or is only half turned. Lock it in quick settings.
- **Drawing Pad:** smooth brush, eraser, line, rectangle, ellipse, fill, colour picker, undo and redo, zoom. Saves PNG, opens pictures, and recovers an unsaved drawing after a restart.
- **Voice Recorder:** four qualities, pause, level display, continues with the screen off and in other applications, list with playback, renaming, deleting.
- **Weather:** current conditions, 24 hours, days ahead, several places, offline copy with its age.
- **Dictionary:** definitions, examples, pronunciation with sound where available, similar words, favourites, history, 200 words offline.
- **Games:** a launcher, a shared framework and [26 games](GAMES.md).

## Also changed

- The notepad's *Save as* page is now shared: drawings and recordings use it, and it can create folders.
- A fifth sound channel with its own volume for games.
- Closing an application cancels its web request.
- The flash layout for boards that report 16 MB has larger firmware slots (`docs/partitions_16MB.csv`). The normal layout is unchanged.

## Not in the specification you sent

Sections 8.7 and 8.9 are missing from the file, although later parts mention a sailing simulator and sports and motion-controlled games. Four games fill the gap and were designed without that text: Fair Winds, Fairways (golf), Marble Run and Slalom.
