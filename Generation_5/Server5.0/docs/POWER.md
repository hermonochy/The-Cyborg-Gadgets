# Power

The ESP32-C3 cannot keep a Bluetooth connection or call for gadgets while it sleeps, at least not with the libraries of the Arduino core. So the server takes turns: it calls for a third of a second, switches its radio off, sleeps, and calls again. Gadgets listen until they hear it.

## States

| State | When | Sleeps |
|---|---|---|
| starting | after power, a restart or deep sleep | no |
| updating | a firmware is arriving, or a restart is due | no |
| streaming | Wi-Fi is on for sound or video, until ten seconds after the last stream | no |
| transferring | a file is open for a transfer | no |
| working | a request is being answered, a job is running, something is still to be sent | no |
| connected | a gadget is there | no |
| online | in a Wi-Fi network | no |
| maintenance | for three minutes after a long touch | no |
| looking around | listening for networks or gadgets, or the short window between two naps | no |
| idle | for `power.attend` seconds after a gadget or the button was there; always on USB | no |
| light sleep | nothing of the above; for `power.nap` seconds | yes |
| deep sleep | the same, after `power.deepafter` minutes without any gadget or touch; for `power.deep` seconds | yes |

The first line that applies wins, from top to bottom; `src/power/PowerPolicy.cpp` contains nothing else. A sleep never lasts longer than until the next scheduled work. The button wakes the server out of both kinds of sleep. Gadgets see the state in INFO and as an event.

Light sleep keeps the memory, and the server is back in a moment. After deep sleep the chip starts anew; the time, the waiting times of networks and the statistics survive in the memory of its real-time clock, everything else is loaded from the flash. If the memory should ever run short, the server takes a deep sleep of its own accord.

## Settings

| Key | Normal | |
|---|---|---|
| `power.attend` | 60 s | awake after a gadget or a touch |
| `power.nap` | 5 s | light sleep between two windows; 0: never sleep |
| `power.deepafter` | 15 min | of quiet until deep sleep; 0: never |
| `power.deep` | 20 s | deep sleep between two windows |
| `ble.window` | 350 ms | how long the server calls between two sleeps |
| `ble.advertise` | 100 ms | between calls while awake; 30 ms in a window and after a touch |
| `ble.listen` | 30 min | between listening for gadgets that call themselves; 0: never |
| `ble.listentime` | 3 s | how long it listens then |
| `ble.idle` | 60 s | an unused connection ends |
| `stream.idle` | 120 s | until a stream that nobody fetches ends, and Wi-Fi with it |
| `wifi.scan`, `time.sync` | 60 min, 12 h | how often the most expensive part happens |

Change them with `set` on the serial port, `changeSetting()` in the library or `settings` in the tool. Some starting points:

- **At once, whatever it costs:** `power.nap 0`.
- **Quicker to find:** `power.nap 2`, `power.deepafter 0`.
- **As long as possible:** `power.nap 15`, `power.deepafter 2`, `power.deep 60`, `ble.listen 0`, `wifi.scan 360`, `light 0`. A gadget then looks for up to a minute (`findMs` in the library, 25 s if nothing is said), or somebody touches the button.

`power.nap` and `power.deep` must stay below the time for which gadgets look.

## Consumption

**Nothing has been measured.** What follows is worked out from the data sheet of the chip at 25 °C, and is only good for comparing settings.

From the [data sheet](https://www.espressif.com/sites/default/files/documentation/esp32-c3_datasheet_en.pdf): 5 µA in deep sleep with the clock and its memory running; 130 µA in light sleep; 13 to 22 mA awake at 80 MHz without radio; peaks of 84 mA while receiving Wi-Fi and up to 335 mA while sending. The values for Bluetooth are not stated there.

From the simulation: with the normal settings the server is awake for 3.6 % of the time in deep sleep, starting included.

If one *assumes* 25 mA on average while awake with Bluetooth, the chip alone takes roughly:

| | Average |
|---|---|
| awake, waiting (`power.nap 0`, or on USB) | 25 mA |
| naps of 5 s | 2 mA |
| deep sleep of 20 s | 1 mA |
| one visit to a Wi-Fi network of 5 s each hour, at 100 mA | + 0.15 mA |
| streaming, at the same 100 mA | 100 mA while it lasts |

In a network of its own the server has to listen all the time, which alone is 84 mA; sending comes on top. So streaming costs as much in an hour as naps do in two days. Gadgets should end a stream when they are done with it rather than leave that to the two minutes.

The board adds its own part, and in deep sleep that is by far the larger one: the red light takes a milliampere or more, the regulator some tens of microamperes, a TTP223 a few, and an SD card at rest anything from 0.1 to over 1 mA, depending on its make. To find out, put a meter into the battery lead, wait fifteen minutes without USB, and compare with and without card.

To take the card out of the sum, let a P-channel transistor switch its 3.3 V, and set `cardPowerPin` in `Board.h`. The server then switches the card on when a gadget needs it, and off before deep sleep.

At the ends of the scale: at 1 mA a 500 mAh battery would last three weeks, at 5 mA four days. That is arithmetic, not a promise.
