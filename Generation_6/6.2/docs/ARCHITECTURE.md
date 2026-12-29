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
  media/  maths/      decoders, encoders and mathematics; no interface code
  graphics/           drawing into pixels: Painter, DrawingCanvas, 3D renderer, vectors
  games/              framework/ and one folder per category; no interface code
  ui/                 theme, widgets, dialogs, keyboard, shell (watch face, launcher, panels)
  apps/               one file or folder per application
tests/                the same code on a PC with simulated hardware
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
| web | 0 | 2 | HTTPS requests; exists only while one runs |
| files | 0 | 2 | One queue for everything that changes files, so operations never overlap |
| work | 0 | 1 | Graphs, equations, picture decoding, radio start-up |

Core 0 also runs Wi-Fi and Bluetooth, whose tasks have higher priorities than all of these. The table's tasks sleep on queues and semaphores; none polls while idle.

Three ways back to the interface task:

```cpp
inBackground(system().workJobs, work, whenDone);  // From a page. Skips whenDone if the page has closed.
system().loop.post(action);                       // From any task.
system().events.post({EventType::Custom, value, id});
```

`work` must not touch the page or any widget: capture copies or `shared_ptr`s.

## Network

`WebService` runs one HTTPS request at a time and is the only code that talks to the internet. It checks certificates against the bundle that comes with the board support, needs a correct clock for that, limits size and time, and hands the answer to the interface task. `DocumentCache` keeps answers on internal flash. Closing the page cancels its request.

No callback of the network stack may call back into the stack. `NetworkTime` therefore only sets flags in callbacks, and changes SNTP settings with one plain function call from the radio task; see [WHATS_NEW.md](WHATS_NEW.md).

## Rotation

`layout::width` and `layout::height` change when the watch is turned. Widgets that need more than a flexible layout attach their arrangement with `ui::fit(object, apply)`, which runs at once and after each turn; pages can override `onTurn()`. The CO5300 cannot turn its picture by 90 degrees, so the display task turns each strip of pixels while it sends it; LVGL turns the touch positions.

`OrientationService` decides. It asks the accelerometer ten times a second, only while the screen is on and rotation is automatic, and `OrientationFilter` ignores a watch that lies flat, shakes or is only half turned. A page can hold the picture with `lockOrientation()`; the earlier setting returns when it closes.

## Games

A game knows nothing about LVGL. `GamePage` gives it touches and tilt, calls `update()` in fixed steps and lets it draw into one of two buffers in PSRAM. That buffer goes straight to the panel through the display task, which stays the only owner of the display bus. As soon as anything of the interface lies on top (a menu, a notification, quick settings), the picture goes through LVGL instead, so nothing is ever covered or drawn twice.

Sound effects are computed while they play, in the audio task, on their own channel with its own volume. Scores and settings are in NVS, one record per game; saved games are JSON files written to a temporary name and swapped in.

The larger simulations keep their model apart from the game: `FlightModel`, `SpaceModel`, `SailModel`, `GalaxyModel`, `TerritoryModel` and `SettlementModel` can be tested and reused alone.

## Time

`Scheduler` keeps every wall-clock deadline (alarms, timer, reminders, retries). `PowerService` uses the same list to set the wake-up timer before sleeping, so a new kind of deadline works during sleep as soon as it is registered. The timer, stopwatch and metronome count monotonic time or audio samples, never screen updates.

## Memory

- **Internal RAM:** task stacks, two 30-line draw buffers for DMA, audio blocks, radio stacks.
- **PSRAM:** LVGL's 1 MB heap, the two pictures of a running game (up to 823 KB), drawings and their history, pictures, video and sound buffers, open documents, folder listings, JSON. Use `allocateLarge<T>()` or `LargeVector<T>`.

An application's widgets exist only while it is open. Closing it deletes its screen, and handlers attached with `ui::on()` go with their widgets.

## Storage

- **Settings** (`SystemSettings`) go to NVS, two seconds after the last change and only where values differ.
- **Application data** goes through `store.save(name, document)`: JSON on internal flash, written to a temporary file and swapped in.
- **User files** go through `FileService` only. Copying, moving and deleting report progress, can be cancelled and ask about conflicts. A *lease* protects a file that is being edited or played.

## Sound

Five channels: media, games, metronome, effects, alerts. Effects lower music and games to a quarter; alerts pause them and they continue afterwards. The rules are one function, `gainWhileActive()`.

## Applications and pages

`AppManager` keeps a short stack. Opening a file from the explorer puts the player on top, and closing it returns to the same folder and position. Going home closes everything after `saveState()`; that state comes back on the next opening and survives deep sleep. A running service such as the music player or a timer does not notice.
