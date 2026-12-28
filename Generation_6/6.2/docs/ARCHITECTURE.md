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
  media/  maths/      decoders and mathematics; no interface code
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

## Time

`Scheduler` keeps every wall-clock deadline (alarms, timer, reminders, retries). `PowerService` uses the same list to set the wake-up timer before sleeping, so a new kind of deadline works during sleep as soon as it is registered. The timer, stopwatch and metronome count monotonic time or audio samples, never screen updates.

## Memory

- **Internal RAM:** task stacks, two 30-line draw buffers for DMA, audio blocks, radio stacks.
- **PSRAM:** LVGL's 1 MB heap, pictures, video and sound buffers, open documents, folder listings, JSON. Use `allocateLarge<T>()` or `LargeVector<T>`.

An application's widgets exist only while it is open. Closing it deletes its screen, and handlers attached with `ui::on()` go with their widgets.

## Storage

- **Settings** (`SystemSettings`) go to NVS, two seconds after the last change and only where values differ.
- **Application data** goes through `store.save(name, document)`: JSON on internal flash, written to a temporary file and swapped in.
- **User files** go through `FileService` only. Copying, moving and deleting report progress, can be cancelled and ask about conflicts. A *lease* protects a file that is being edited or played.

## Sound

Four channels in rising priority: media, metronome, effects, alerts. Effects lower the music to a quarter; alerts pause it and it continues afterwards. The rules are one function, `gainWhileActive()`.

## Applications and pages

`AppManager` keeps a short stack. Opening a file from the explorer puts the player on top, and closing it returns to the same folder and position. Going home closes everything after `saveState()`; that state comes back on the next opening and survives deep sleep. A running service such as the music player or a timer does not notice.
