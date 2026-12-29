# Hardware compatibility and limitations

What the words mean here:

- **Verified on PC**: the real code ran against simulated hardware and passed automated tests.
- **Compiled**: builds for the ESP32-S3 without errors, but needs the chip to try. **Untested.**
- **Unsupported**: the board or the software cannot do it.

Version 1 runs on a watch, as its owner reports. **Nothing new or changed in version 2 has been run on one.** The table shows what version 2 has been through.

## Peripherals

| Part | Used for | Pins and address | Status |
|---|---|---|---|
| CO5300 AMOLED, 410 × 502 | Interface, games, rotation in software, brightness, panel sleep | QSPI 4–7, 11, 12, reset 8 | Drawing and rotation verified on PC; driver compiled |
| FT3168/FT6146 **or** CST820B touch | One finger, interrupt-driven | I²C 0x38 or 0x15, INT 38, reset 9 | Compiled |
| AXP2101 power chip | Battery percentage, voltage, charging, power off | I²C 0x34 | Compiled |
| PCF85063 clock | Keeps time through sleep and power-off | I²C 0x51 | Compiled |
| QMI8658 IMU | Raise to wake, gestures, rotation, tilt control in games, calibration | I²C, INT1 21 | Logic verified on PC; driver compiled |
| ES8311 speaker, ES7210 microphones | 44.1 kHz stereo out and in | I²S 16, 40, 41, 42, 45; amplifier 46 | Mixing verified on PC; drivers compiled |
| SD card | One-bit SDMMC | 1, 2, 3 | File logic verified on PC; driver compiled |
| Vibration motor | Alerts and touch feedback | 18 | Compiled |
| BOOT, PWR | Configurable press, double press, hold | 0, 10 | Recognition verified on PC; inputs compiled |
| Wi-Fi | Station, NTP, HTTPS | | Connection logic verified on PC; network time verified on an emulated ESP32-S3; radio and HTTPS compiled |
| Bluetooth LE | Finding and linking gadgets | | Compiled |
| 8 MB PSRAM, 32 MB flash | See the README | | Compiled |

**Two touch controllers.** Waveshare ships boards with either chip. CyborgOS detects which one answers; the supplied examples only know the first. *Settings > About* shows what was found.

**Pin sources.** Waveshare's examples, the V1.0 schematic, and Waveshare's factory firmware for the PWR button and motor.

## Sleep and waking

| | Buttons | Touch | Movement | Alarm, timer, reminder |
|---|---|---|---|---|
| Screen off | yes | yes | yes | yes |
| Light sleep | yes | yes | yes | yes |
| Deep sleep | yes | **no** | any movement only | yes |
| Switched off | PWR | no | no | **no** |

- Touch cannot end deep sleep because its interrupt is on GPIO 38, which has no RTC function.
- The clock chip's alarm output is on GPIO 39, with the same limit, so the ESP32's own timer does the waking. That timer drifts. Long sleeps are therefore split: the watch wakes early, checks the clock chip and sleeps again.
- Raising the wrist needs the processor to judge the movement, so it works in light sleep only. In deep sleep, choose *On any movement*.
- Light sleep waits while Wi-Fi or Bluetooth is on, sound plays, files are being written, or USB power is present (unless you turn that rule off). The Sleep page says what it is waiting for.
- Light sleep and deep sleep are **untested** on hardware. Until you trust them, *Settings > Power* can switch light sleep off; automatic deep sleep is off by default.

## Known limits

| Area | Limit |
|---|---|
| Touch | One finger, because the CST820B reports only one. Zooming uses buttons and double taps, and games never need two |
| Rotation | The panel cannot turn its picture by 90 degrees. Software does it, which costs some speed in landscape; how much has not been measured |
| Games | Pictures per second have not been measured on the watch. *Games > ⋮* can show them |
| Weather, dictionary | Need Wi-Fi and a correct clock. They depend on free services that promise no availability |
| Drawing | Pictures up to 800,000 pixels, about 1030 × 776. Larger ones are opened smaller |
| Battery | The percentage is the power chip's own estimate. No runtime is shown, because no capacity is documented |
| Power chip | Its interrupt is not wired to the ESP32, so charging changes appear within 20 seconds |
| SD card | No detect line. Cards are looked for every 4 seconds while the screen is on; use *Remove safely* before pulling one out |
| Wi-Fi | 2.4 GHz only. No enterprise networks or captive portals |
| **Wi-Fi passwords** | **Stored unencrypted in flash.** They are never shown or logged, but someone with the watch and a cable could read them. Flash encryption would prevent that |
| **Bluetooth links** | **Not paired or encrypted.** Treat every message as untrusted |
| Equations | Polynomial and rational equations are solved completely. Anything else is searched numerically in a range you choose, and roots very close together can be missed. Not a general symbolic solver |
| Inequalities | Polynomials and their quotients, joined by *and* / *or* |
| Time zones | 99 cities with the rules of tzdata 2026f, for the present and future only. Havana shows one hour less until March 2027, because Cuba skips a change that repeating rules cannot express |
| Notepad | Edits up to 512 KB. Larger files open in read-only parts |
| Orientation | Pitch and roll only. There is no compass, so no heading |
| Updates | Two firmware slots exist, but no over-the-air updater yet |

## Memory

| | |
|---|---|
| Firmware | 4.9 MB of a 6 MB slot |
| Static internal RAM | 62 KB of 320 KB |
| Everything else | Not measured. *Settings > About* shows free memory and the lowest value since starting |

The hardest cases for internal RAM are Wi-Fi with Bluetooth, and a web request, whose encryption takes a good part of it for a moment. Check the lowest value after refreshing the weather with both radios on.
