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

Source code in `src/vendor`, unchanged except for include paths and what is noted beside them, with one `config.h` each. Their licences are in the files and in [licences](licences):

| | Version | Used for | Licence |
|---|---|---|---|
| MicroPython | 1.29.0 | Scripts | MIT |
| libwebp | 1.6.0 | WebP pictures | BSD |
| Opus | 1.5.2 | Opus sound | BSD |
| h264bsd | 42bcb5d | H.264 Baseline | Apache 2.0 |
| Helix AAC decoder | from arduino-libhelix 1c98fa0 | AAC sound | RealNetworks RPSL. Read it before selling anything that uses it. The GPL files of that repository are not used |
| pl_mpeg | c871f2b | MPEG-1 and MP2 | MIT |
| stb_vorbis, dr_flac | | Vorbis, FLAC | Public domain |
| miniz (decompressor only) | 347653f | Compressed web pages, PDF files | MIT |
| QuickJS-ng | 0.12.1 | Scripts of websites | MIT |
| FreeType (part of it) | 2.13.3 | Letters in PDF files | FreeType Licence. **Asks that a product's documentation says: "Portions of this software are copyright © The FreeType Project (www.freetype.org)."** |
| Foxit fonts, from PDFium | | The 14 fonts a PDF file may take for granted | BSD |
| DejaVu Sans Condensed (excerpt) | 2.37 | Letters that fonts in PDF files lack | Bitstream Vera and public domain |

The list of named HTML characters comes from the HTML standard (WHATWG, BSD licence for code).

`tools/update_libraries.py` and `tools/update_micropython.py` fetch newer versions the same way.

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

Services on the internet, used by the browser when you search:

| | Terms |
|---|---|
| [DuckDuckGo](https://duckduckgo.com/terms) | Its page for browsers without JavaScript is opened like any website, on your request. Its [acceptable use](https://duckduckgo.com/acceptable-use) forbids framing or showing parts of its service inside another one, or disrupting it, so results are not copied into a list of the watch's own |
| [Marginalia Search](https://about.marginalia-search.com/article/api) | Public interface with a shared key; own keys free for non-commercial use. Results CC BY-NC-SA 4.0. **Selling a product with it needs their agreement** |

All game graphics, levels, melodies and sound effects were made for this project. The generator `tools/generate_fonts.py` needs the Python packages fontTools and skia-pathops; the watch does not.

Pin assignments and start-up sequences follow Waveshare's published examples, schematic and factory firmware.
