# Third-party material

Included in this project, converted to LVGL's format. Licence texts are in [licences](licences).

| | Used for | Licence |
|---|---|---|
| Barlow Semi Condensed | Interface text | SIL Open Font License 1.1 |
| Chakra Petch | Clock and numbers | SIL Open Font License 1.1 |
| JetBrains Mono | Formulas and notepad | SIL Open Font License 1.1 |
| DejaVu Sans | Mathematical and phonetic symbols | Bitstream Vera and public domain |
| Tabler Icons | All icons | MIT |
| IANA time zone database 2026f | City rules in `TimeZoneTable.cpp` | Public domain |

Installed separately:

| | Licence |
|---|---|
| LVGL, XPowersLib, SensorLib, ArduinoJson | MIT |
| JPEGDEC, PNGdec | Apache 2.0 |
| Arduino_GFX | No licence file in Waveshare's copy; see its repository |
| Arduino-ESP32 | LGPL 2.1, with components under Apache 2.0 and others |
| Helix MP3 decoder, inside the board support | RealNetworks RPSL/RCSL. Read it before selling anything that uses it |

Services on the internet, used by Weather and Dictionary. Their names are shown in the applications, as their licences ask:

| | Terms |
|---|---|
| [Open-Meteo](https://open-meteo.com/en/licence) | Free for non-commercial use, up to 10,000 requests a day. Data CC BY 4.0. Selling a product with it needs a paid plan |
| [dictionaryapi.dev](https://dictionaryapi.dev/) | Free, no stated limit or guarantee |
| [freedictionaryapi.com](https://freedictionaryapi.com/) | Free, 1,000 requests an hour. Text from Wiktionary, CC BY-SA 4.0 |

All game graphics, levels, melodies and sound effects were made for this project. The generator `tools/generate_fonts.py` needs the Python packages fontTools and skia-pathops; the watch does not.

Pin assignments and start-up sequences follow Waveshare's published examples, schematic and factory firmware.
