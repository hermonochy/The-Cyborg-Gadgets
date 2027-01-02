# Architecture

```text
CyborgOS.ino          setup() and loop(), nothing else
lv_conf.h             LVGL options        partitions.csv   flash layout
src/
  AppKit.h            one include for applications
  config/             pins, version, icon names
  hardware/           one class per chip; the only code that includes vendor libraries
  core/               tasks, event bus, scheduler, application framework, System
  services/           everything that runs whichever application is open
  media/  maths/      decoders, encoders, pitch detection and mathematics; no interface code
  mail/               the languages of mail servers and messages; no interface code
  web/                the browser's engine: HTML, CSS, layout, scripts, addresses; no interface or network code
  pdf/                the PDF engine: files, fonts, pictures, painting; no interface code
  scripting/          Python sessions, the table of commands, permissions; commands/ holds the commands
  vendor/             other people's source code, each with a config.h of ours
  graphics/           drawing into pixels: Painter, DrawingCanvas, 3D renderer, vectors
  games/              framework/ and one folder per category; no interface code
  ui/                 theme, widgets, dialogs, keyboard, shell (watch face, launcher, panels)
  apps/               one file or folder per application
data/files/           what is on the internal storage from the start: levels, example scripts, an example document
tests/                the same code on a PC with simulated hardware
tools/                generators for fonts, icons, tables and the packed files; upload_data.py
```

Applications use the interface, services and mathematics; services use the hardware classes; nothing below knows about applications. No header includes itself through others. `System` owns every object and connects them; it is the single global. Services receive what they need through their constructors, which is what lets the tests run them alone.

## Tasks

LVGL and all service state belong to **one task**, Arduino's loop task on core 1. No other task may touch them. Everything else does its work and hands the result back.

| Task | Core | Priority | Work |
|---|---|---|---|
| interface (loop) | 1 | 1 | LVGL, events, services, scheduler |
| display | 0 | 6 | Sends finished strips to the panel by DMA while the next is drawn |
| audio | 0 | 12 | Mixes the four sound channels and feeds the codec |
| capture | 0 | 11 | Microphones, only while in use |
| video read / video decode | 0 | 5 / 3 | Only while a video is open |
| music, recorder | 0 | 4 | Decoding and writing, only while in use |
| motion | 0 | 3 | IMU, only while something needs it |
| radio | 0 | 3 | Everything that calls the Wi-Fi driver |
| web (up to 4) | 0 | 2 | HTTPS requests; exist only while they have work |
| mail | 0 | 2 | Everything that talks to mail servers, with a 48 KB stack in PSRAM; starts with the first use |
| lookup | 0 | 3 | Encrypted name lookup, one question after the other |
| files | 0 | 2 | One queue for everything that changes files, so operations never overlap |
| work | 0 | 1 | Graphs, equations, picture decoding, pitch detection, radio start-up |
| deep | 0 | 1 | Building web pages and running their scripts, drawing PDF pages and SVG pictures, with a 96 KB stack in PSRAM; starts with the first use |
| flash | 0 | 5 | Runs errands on the internal flash for tasks whose stack is in PSRAM |
| script | 0 | 1 | The running script, with a 48 KB stack in PSRAM; can be ended from outside |

While the flash is being written, PSRAM cannot be reached, so a task whose stack is there must not write to it. `onInternalStack(work)` has the task *flash* do it and waits. `FileService` does this by itself; nothing else needs to know. The stacks of *display, audio, capture, motion, radio* and *flash* are in internal RAM, all others in PSRAM.

Core 0 also runs Wi-Fi and Bluetooth, whose tasks have higher priorities than all of these. The table's tasks sleep on queues and semaphores; none polls while idle.

Three ways back to the interface task:

```cpp
inBackground(system().workJobs, work, whenDone);  // From a page. Skips whenDone if the page has closed.
system().loop.post(action);                       // From any task.
system().events.post({EventType::Custom, value, id});
```

`work` must not touch the page or any widget: capture copies or `shared_ptr`s.

## Network

`WebService` fetches everything that has a web address. It runs up to three requests and two downloads at once, each on a task that keeps its connection for a few seconds. An answer can be used while it arrives (`stream()`). It checks certificates against the bundle that comes with the board support, needs a correct clock for that, limits size and time, and hands the answer to the interface task. `DocumentCache` keeps answers on internal flash. Closing the page cancels its request.

`SecureConnection` is for everything that is not HTTP: mail and name lookup. It checks certificates in the same way and never starts unencrypted.

Whoever needs the network holds a `WifiService::Use`. Meanwhile the radio stays on or comes back, even with the screen off; without any, it may rest. The user's switch outranks both.

Every lookup of a name passes through `NameLookupService`, because the network stack leaves a hook for that (`hardware/NameResolver.cpp`). It answers from memory, over an encrypted connection, or leaves the question to the network. `RadioIdentity` decides which address the radio shows; [PRIVACY.md](PRIVACY.md) has the rules.

No callback of the network stack may call back into the stack. `NetworkTime` therefore only sets flags in callbacks, and changes SNTP settings with one plain function call from the radio task; see [WHATS_NEW.md](WHATS_NEW.md).

## Browser

`web/` turns HTML and CSS into a list of fragments: text, boxes, pictures, controls, each with its place. It asks for the width of letters through `FontMetrics` and knows nothing else about the watch. `LoadedPage` runs it on the task *deep* while data still arrives. The interface only reads the finished list, and holds a lock while it looks at the document. `PageView` is one LVGL object that draws the visible fragments. [BROWSER.md](BROWSER.md#how-it-works) has the details.

Pictures are requested by `PagePictures` when they come near the visible part. `PageRunner` owns the scripts of a page: it fetches them, runs `web::PageScripts` on *deep*, and answers what they ask through `ScriptHost`, which is all they can reach.

## PDF

`pdf::File` finds objects and unpacks streams, `Renderer` draws a part of a page into RGB565 pixels with `Painter`, FreeType (`vendor/freetype`) supplies the outlines of letters. `PdfView` asks for strips and keeps the latest. One job at a time works with a file; the interface only sets `cancelled`. [PDF.md](PDF.md) lists what is supported.

`Painter` also draws SVG pictures (`media/SvgDecoder`).

## Tilt

`MotionService` reads both halves of the sensor a hundred times a second, with the measured time between two samples, and passes them to `AttitudeFilter`. That combines them into the direction of *up*, learns the gyroscope's resting error whenever the watch lies still, and trusts the accelerometer only as far as its strength is that of gravity. `TiltControl` in the games' framework compares *up* with the neutral position and applies the player's settings; games only see `steer()`, `pull()` or `lean()`, from −1 to 1. A game's `TiltProfile` says how far to tilt and how fine the middle is.

## Files inside the firmware

`tools/pack_data.py` turns `data/files` into `services/BuiltInFiles.inc.h`. At each start, `installBuiltInFiles()` writes those that this watch has never had to the internal storage, and newer versions of those that are still as they were delivered. Changed files are left alone and deleted ones stay away. Games ask `loadAsset()`, which tries the card, the internal storage and the firmware in this order, until one of them can be used.

## Scripts

`ScriptService` holds the one running `ScriptSession`. The interpreter (C, `vendor/micropython`) and the session (C++) meet in `ScriptBridge.h`: Python errors travel by `longjmp`, which must not cross C++ frames, so commands report errors as values and never call back into Python. Functions of the script run only while it waits.

Commands run on the script's task and hand everything else to the task that owns it: `onInterface()`, `onFiles()`, `onStage()`. The main loop calls `supervise()` on every pass. It lets the idle task run when the interpreter does not look up, ends scripts that ignore being stopped, and gives back what they used. While C++ code runs, the task is never ended.

Commands are tables of name, signature, help and function that register themselves. Arguments are matched to the signature, by position or name, before the function runs; [SCRIPTING_API.md](SCRIPTING_API.md) is generated from the same tables.

## Mail

`ImapClient` and `SmtpClient` block and know nothing about tasks. `MailService` runs them on *mail*, in order, keeps the connection for a moment, and answers on the interface task. Messages are fetched in pieces of 24 KB, so none has to fit in memory. An outgoing message is put together in a temporary file, because its size has to be known first and the same bytes go to two servers. Everything that a server sends is untrusted: `ImapAssembler` limits sizes and nesting, `MailText` turns damaged text into less text.

## Films

`MovieReader` takes a container apart (AVI, MP4, MPEG, Matroska), `PictureDecoder` and `PacketDecoder` turn packets into pictures and sound. The sound sets the time. When pictures are late, single ones are skipped where each stands alone, and otherwise everything up to the next key picture.

## Rotation

`layout::width` and `layout::height` change when the watch is turned. Widgets that need more than a flexible layout attach their arrangement with `ui::fit(object, apply)`, which runs at once and after each turn; pages can override `onTurn()`. The CO5300 cannot turn its picture by 90 degrees, so the display task turns each strip of pixels while it sends it; LVGL turns the touch positions.

`OrientationService` decides. It asks the accelerometer ten times a second, only while the screen is on and rotation is automatic, and `OrientationFilter` ignores a watch that lies flat, shakes or is only half turned. A page can hold the picture with `lockOrientation()`; the earlier setting returns when it closes.

## Games

A game knows nothing about LVGL. `GamePage` gives it touches and tilt, calls `update()` in fixed steps and lets it draw into one of two buffers in PSRAM. That buffer goes straight to the panel through the display task, which stays the only owner of the display bus. As soon as anything of the interface lies on top (a menu, a notification, quick settings), the picture goes through LVGL instead, so nothing is ever covered or drawn twice.

Sound effects are computed while they play, in the audio task, on their own channel with its own volume. Scores and settings are in NVS, one record per game; saved games are JSON files written to a temporary name and swapped in.

The larger simulations keep their model apart from the game: `FlightModel`, `SpaceModel`, `SailModel`, `GalaxyModel`, `TerritoryModel` and `SettlementModel` can be tested and reused alone.

## Time

`Scheduler` keeps every wall-clock deadline (alarms, timer, reminders, retries). `PowerService` uses the same list to set the wake-up timer before sleeping, so a new kind of deadline works during sleep as soon as it is registered. `Scheduler::Wakes` says from which sleep: looking for mail ends light sleep, but not deep sleep. The timer, stopwatch and metronome count monotonic time or audio samples, never screen updates.

## Memory

- **Internal RAM:** the stacks of the six tasks named above, two 30-line draw buffers for DMA, audio blocks, radio stacks, encryption.
- **PSRAM:** LVGL's 1 MB heap, web pages and their pictures, the memory of scripts, the stacks of all other tasks and everything these tasks make (`core/Memory.cpp` sees to that), the two pictures of a running game (up to 823 KB), drawings and their history, pictures, video and sound buffers, open documents, folder listings, JSON. Use `allocateLarge<T>()` or `LargeVector<T>`.

An application's widgets exist only while it is open. Closing it deletes its screen, and handlers attached with `ui::on()` go with their widgets.

## Storage

- **Settings** (`SystemSettings`) go to NVS, two seconds after the last change and only where values differ.
- **Application data** goes through `store.save(name, document)`: JSON on internal flash, written to a temporary file and swapped in.
- **User files** go through `FileService` only. Copying, moving and deleting report progress, can be cancelled and ask about conflicts. A *lease* protects a file that is being edited or played.

## Sound

Five channels: media, games, metronome, effects, alerts. Effects lower music and games to a quarter; alerts pause them and they continue afterwards. The rules are one function, `gainWhileActive()`.

## Applications and pages

`AppManager` keeps a short stack. Opening a file from the explorer puts the player on top, and closing it returns to the same folder and position. Going home closes everything after `saveState()`; that state comes back on the next opening and survives deep sleep. A running service such as the music player or a timer does not notice.
