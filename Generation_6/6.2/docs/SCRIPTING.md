# Scripts

Write and run Python programs on the watch, without a computer and without a new firmware. The language is [MicroPython](https://micropython.org) 1.29, built into CyborgOS as an interpreter; it does not replace the firmware or any driver.

**[All commands](SCRIPTING_API.md)**, also on the watch under *Scripts > ?*.

## Quick start

1. Open *Scripts > Examples*, pick one, press **Run**.
2. Press **Edit**, change something, press ▶ in the notepad: it saves and runs again.
3. If something goes wrong, the message names the line, and **Edit** jumps to it.

```python
# name: Counter
# icon: star
"""Counts how often a button is pressed."""
from watch import app, ui

count = app.load("count", 0)

def press():
    global count
    count += 1
    label.text(count)
    app.save("count", count)

ui.title("Counter")
label = ui.label(count, "digits")
ui.button("Press", press, "plus")
app.run()
```

`name`, `icon` and the text in triple quotes are optional; they are what the lists show. Icons: dice, game, clock, timer, music, star, heart, compass, level, chart, list, cloud, sun, moon, flame, rocket, book, bolt, target, palette, microphone, wifi, calculator, flask, puzzle, worm.

## Where scripts live

```text
Scripts/              your scripts (.py); on the card when there is one, else on internal storage
Scripts/Examples/     examples, always on internal storage; run, open and change them like any other script
Scripts/Apps/         these also appear among the applications
Scripts/Modules/      files that other scripts import
Scripts/Data/         what scripts keep with app.save()
```

A script can also lie anywhere else. In the file explorer, tapping a `.py` file shows its description with a Run button, and holding it offers *Run* and *Edit*. **Nothing starts by itself:** a script among the applications asks before its first start, and again after its file has changed.

## The shell

*Scripts > Shell* takes one line at a time: `2 ** 100`, `x = 5`, `from watch import system`, `system.battery()`. Lines that end with a colon continue until an empty line. The arrows bring back earlier lines. The menu interrupts, copies, pastes, clears, resets Python and shows the memory in use. `help()` lists the modules, `help(display)` their commands, `help(display.circle)` explains one.

Commands that draw or make buttons need a script; the shell has no page for them.

## Pictures

`display` is a picture of its own. Draw, then call `display.show()`:

```python
import time
from watch import display, touch

while True:
    display.clear("black")
    x, y = touch.position()
    display.fill_circle(x, y, 30, "red")
    display.show()
```

- `display.width()` and `height()` give the size; it changes when the watch turns (`display.on_resize`).
- `display.fullscreen()` hides the header; `display.scale(2)` uses pixels twice as large, four times fewer to draw.
- Colours are `0xRRGGBB` or names.

## Waiting and events

Functions given to buttons, timers and touches run **only while the script waits**: in `time.sleep()`, `display.show()` or `app.run()`. A long calculation delays them; put a short `time.sleep_ms(1)` in it. A script that has made buttons or timers waits by itself when it reaches its end.

## A script as an application

Put it into `Scripts/Apps`. Give it a name and an icon, keep its state with `app.save()` and `app.load()`, and build its pages with `ui` or `display`. *Tally*, *Bubble level* and *Catch* among the examples are complete ones.

`app.background()` lets a script go on after its page is closed, for timers, sounds and notifications. A script symbol then shows in the status bar, and the watch does not sleep, which uses battery. Without `app.background()` a script pauses when the watch falls asleep and goes on when it wakes.

## What Python can do here

Classes, generators, closures, exceptions, `with`, comprehensions, f-strings, integers of any size, and the modules `array, binascii, cmath, collections, errno, gc, hashlib` (SHA-256)`, heapq, io, json, math, random, re, struct, sys, time`. `open()`, `print()` and `input()` work.

Different from Python on a computer: floating-point numbers have about 7 digits; there are no `os`, `threading`, `asyncio`, `socket` or `pip`; compiled `.mpy` files and access to registers or memory addresses are left out on purpose.

## Safety

| | |
|---|---|
| **Stopping** | ■ in the header, leaving the page, or *Stop the script* in quick settings, which no script can cover or change. A script cannot catch it. If the interpreter is stuck inside one huge operation, its task is ended after 2.5 seconds |
| **Endless loops** | The script runs on the second core at the lowest priority and pauses regularly. The interface, alarms, music and Wi-Fi go on. After 60 seconds of computing without a pause it is stopped; the time can be changed |
| **Memory** | A block of its own in PSRAM, 512 KB unless changed (128 KB to 3 MB). When it is full, the script gets a `MemoryError`; nothing else is affected |
| **Deep recursion** | A `RuntimeError` |
| **Files** | `Scripts` is free. For other folders the script has to ask. `/flash/system`, which holds settings and what applications save, is closed. Deleting a folder with something in it always asks |
| **Permissions** | Internet, files elsewhere, microphones, Bluetooth, sleep and running in the background: *Allow now*, *Always for this script* or *Do not allow*. *Settings > Take back permissions* starts afresh |
| **Wi-Fi passwords** | No command returns them |
| **Afterwards** | Sensors, microphones, files, timers, brightness and memory are given back however a script ends |

**What this is not:** a proven protection against hostile programs. The limits guard against mistakes and nosy scripts, and they have been tested, but the interpreter has not been audited, and it shares memory with everything else. Read a script before you run it if you do not know where it comes from.

## Extending it

The commands are C++ functions in `src/scripting/commands/`. A new one needs only a line in a table there; the help, the on-watch reference and the checking of arguments follow from it. A new module is a new file:

```cpp
const CommandRegistration lamp({"lamp", "A lamp on the wrist.", true, {
    {"set", "color, percent=100", "Lights the lamp.", [](CommandCall& call) {
       const uint32_t color = call.color(0);
       call.session.onInterface([&] { /* anything that belongs to the interface or a service */ });
     }},
}});
```

Commands run on the script's task. `onInterface()` and `onFiles()` hand work to the task that owns LVGL and the services, or the files, and wait for it.
