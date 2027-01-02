# Browser

*Browser* opens ordinary websites and searches the web. It fetches the pages itself over Wi-Fi; no other computer, account or key is involved.

It is a small browser. Articles, documentation, blogs, forums, encyclopaedias, news, shops with plain pages and forms are what it is for. It runs [JavaScript](#javascript) where a page needs it, within limits. Large web applications do not work, and it says so instead of showing an empty page.

## Using it

- **Start page:** the search field takes words or an address. Below it are bookmarks (hold one to rename, move or remove it).
- **Toolbar:** back, forward, address, reload or stop, menu. It slides away while you read downwards and returns when you scroll up a little. *Menu > Hide the toolbar* keeps it away; a small button in the corner brings it back.
- **Tap** links, buttons, fields, pictures. **Hold** a link or picture to save it, bookmark it, or open the picture in the viewer.
- **Menu:** reader view, find on page, text size, bookmark, pictures, colours, save page, *about this page* with everything that was loaded and what went wrong, downloads, settings.
- **BOOT** goes one page back, and from the first page to the start page.

## Search

| Search engine | What it is | How it is used |
|---|---|---|
| **DuckDuckGo** (default) | The whole web, without building a profile of you | Its [pages for browsers without JavaScript](https://duckduckgo.com/duckduckgo-help-pages/features/non-javascript), opened like any website when you search. Nothing is copied into another list; the browser only makes the layout fit |
| **Marginalia** | Small, independent, text-heavy websites | Its [public interface for programs](https://about.marginalia-search.com/article/api). The shared key is often busy; you can enter a free one of your own. Results are under CC BY-NC-SA 4.0 |
| **Own address** | Any search page, for example a SearXNG server | You enter an address with `%s` in the place of the words |

Why these: DuckDuckGo needs no registration, key, payment or JavaScript and finds things all over the web. Mojeek's [terms](https://www.mojeek.com/about/legal/api-terms.html) reserve automatic access for paying customers, and public SearXNG servers mostly block programs, so neither is built in.

Good to know:

- DuckDuckGo takes many of its results from Microsoft's Bing. The watch itself never contacts Google or Bing, and nothing falls back to them.
- DuckDuckGo sometimes asks whether a person is searching. That check is more than this browser can do, so it explains it and offers Marginalia for this search. It does not try to get around it.
- Suggestions while typing come only from your bookmarks and, if you keep them, earlier searches and pages. Nothing leaves the watch until you press Enter.
- **A private search engine does not make you anonymous.** It, every website you open and your network provider still see your internet address.

## Privacy and security

| | |
|---|---|
| History, searches | Not kept unless you switch it on |
| Cookies | From the website you are on, until the browser closes. Can be off, or kept until they run out. Third-party cookies are off |
| Trackers | About 90 known tracking companies are not contacted (list in `src/web/Cookies.cpp`) |
| Marks in addresses | `utm_…`, `fbclid`, `gclid` and about 30 more, which tell a website who sent you and which visitor you are, are taken out before a page is opened, unless you allow trackers |
| Names of servers | Looked up through an [encrypted connection](PRIVACY.md#encrypted-name-lookup) |
| Private browsing | Separate cookies and memory, forgotten when you leave |
| What websites are told | `Mozilla/5.0 (Mobile; small touch screen) CyborgOS/3.2`, English, and *do not sell or share my data* (Sec-GPC). The same for every watch. The previous page is named only within one website |
| Encryption | `https` is tried first. Certificates are always checked, and there is no button to ignore a bad one. If the clock was never set, the browser says that this is the reason |
| `http` | Works after you agree, with *Not secure* in the address line. Passwords and forms that would travel unencrypted need a confirmation |
| Telemetry | None |

*Settings > Clear browsing data* removes history, searches, cookies and saved pages, together or one by one. Websites have no access to files, sensors or anything else on the watch.

## What it can show

| | Supported | Not supported |
|---|---|---|
| **HTML** | Headings, paragraphs, lists, tables with spans, quotes, code, pictures, links and places within a page, forms, details, definition lists, progress bars, all named entities; missing and misplaced tags are repaired | Frames and embedded pages (offered as links), SVG and MathML written into the page itself, canvas |
| **Encodings** | UTF-8, UTF-16, Western and Central European, Cyrillic, Greek | East Asian encodings other than UTF-8. The fonts have no Chinese, Japanese, Korean, Arabic or Hebrew letters |
| **CSS** | Embedded, inline and external sheets, cascade and specificity, classes, identifiers, attributes, child and sibling selectors, `:nth-child` `:not()`, `:is()`, `:has()` and the like, media queries, variables, `calc()`; colours, fonts, margins, padding, borders, widths, lists, alignment, inline blocks, flexible boxes, tables | Grid (shown one below the other), animation, shadows, background pictures, fixed and absolute places, web fonts, `@import` |
| **Pictures** | JPEG of every kind including progressive and CMYK, PNG of every kind, GIF and WebP (first frame), BMP, **SVG** files with shapes, gradients and style sheets. Relative, absolute and redirected addresses, `data:` addresses, `srcset`, `picture`, the usual and unusual attributes for late loading | AVIF, HEIC. In SVG: text, filters, masks, movement |
| **Forms** | Text, password, long text, checkboxes, radio buttons, menus, hidden fields; GET and POST | Sending files, line breaks in long texts |

Pages made for large screens are rearranged: columns go below each other, tables used for layout are unfolded, very wide spacing shrinks. Data tables and code that are still too wide can be moved sideways.

**Dark pages** turn a light page dark by reversing its lightness; colours keep their hue and pictures are not touched. *Original colours* switches this off.

**Reader view** keeps the article and leaves out menus, adverts and the rest. On 130 saved real pages from Mozilla's test collection it kept 96% of the words Mozilla's own Readability keeps, and 96% of what it showed was right.

### JavaScript

Pages run their scripts in [QuickJS-ng](https://github.com/quickjs-ng/quickjs), a small, complete and maintained interpreter of current JavaScript (ES2023). Around it, `src/web/ScriptPrelude.inc.h` provides what websites expect of a browser: the document and its elements, events, classes and styles, forms, timers, `fetch` and `XMLHttpRequest`, `localStorage` (for the visit), promises, modules, observers, history and location.

*Settings > Scripts of the page* has three positions:

| | |
|---|---|
| **When a page needs them** (default) | Pages that already have an article's worth of text stay as they are, which is faster and safer. Scripts run where there would be little or nothing without them, and on small pages with small programs |
| **Always** | On every page |
| **Never** | |

What keeps the watch safe and usable:

- Scripts run on a background task. The interface goes on, and *Stop*, back and closing the browser end them.
- One script, event or timer may take 3 seconds, all together 15 until you touch the page again. An endless loop is stopped and the page stays.
- Their memory is separate and limited: up to 2.5 MB, less when the page is large. A program over 768 KB (changeable) is not started; the page is then shown without it.
- They see the page and nothing else: no files, no sensors, no settings, nothing of CyborgOS. They reach other websites only as far as those allow it (CORS), never your home network, and never send cookies elsewhere.

**What to expect.** Menus, tabs, folding sections, small calculators, pages that load their text later, comment lists and the like work. Large applications built with today's frameworks are often one to several megabytes of program and need layout features that are missing here; the browser says that a page needs more than it can do, *Details* says what was missing, and *Show what there is* shows the rest. There is no canvas, no WebGL, no web workers, no WebSocket, no WebAssembly.

## Downloads

Files that are not pages are offered for download: with name, size and origin, into the *Downloads* folder or one you choose. They go straight to the card, continue while you do something else, can be cancelled, and appear under their name only when complete. An existing file is only replaced if you choose its name yourself. Downloaded files open like any others; scripts are never started by themselves.

Sound and video in pages are saved and then opened in the player. Streaming services do not work.

## Compatibility

Real pages saved from these sites were opened on the emulated ESP32-S3 with the complete firmware, over HTTPS from a local server (their pictures were stand-ins of the same kinds and sizes, and most style sheets were missing):

| | |
|---|---|
| Wikipedia, two articles, one of them with 1 MB of HTML | Text, tables, info boxes, all pictures |
| BBC, New York Times, Guardian, Washington Post, Telegraph, CNN, CNBC, Bloomberg, Heise, Ars Technica, Android Central | Text, navigation, pictures. Long menus come first, as on any screen without the site's layout; *Reader view* goes straight to the article |
| Documentation and blogs: Google SRE book, IETF draft, Python, V8, Dropbox, LWN, Quanta | Text, code, pictures |
| GitHub project page | Read-me, file list, pictures |
| Asahi (Japanese) | Laid out, but the letters are missing in the fonts |
| A page with 32 kinds of pictures and addresses, a page with typical scripts | All as listed above; an endless loop was stopped |

Internal memory never fell below 60 KB during this, and with 40 KB taken away on purpose it still worked. **The live sites could not be reached from the test machine**, so the first real visit happens on your watch.

## Limits

All in *Settings > Limits*:

| | Default | Range |
|---|---|---|
| Longest page | 1 MB | 64 KB to 3 MB |
| Largest picture or style file | 2 MB | 64 KB to 4 MB |
| Widest picture | 4000 pixels | 500 to 12,000 |
| Scripts of one page | 768 KB | 64 KB to 2 MB |
| Redirections in a row | 10 | 1 to 20 |
| Elements inside each other | 90 | 20 to 90 |
| Pages kept in memory | 768 KB | 0 to 2 MB |
| Longest wait | 60 s | 10 to 300 s |
| Requests, downloads at the same time | 2, 1 | up to 3, 2 |

Fixed: 40,000 parts and 2.5 MB of memory per page, 12 style sheets, 1.5 MB of decoded pictures. What is beyond a limit is left out, and the browser says so. The defaults were not raised to make large pages fit; pages take less memory instead.

*Keep pages on the card* (off by default) stores up to 64 MB of what you visit in the folder `Web cache`, unencrypted, and shows it when there is no connection.

## How it works

`src/web/` is the engine: address handling, text decoding, HTML parser, style sheets, layout and reader view. It knows nothing of LVGL or the network and is tested on its own. `src/apps/browser/` is the application.

1. `WebLoader` fetches a page through the shared `WebService`: redirections, cookies, caches, blocked addresses.
2. While data arrives, `LoadedPage` parses it on the task *deep*, whose large stack is in PSRAM. After about a second there is a first layout.
3. Style sheets follow, then the final layout. The place you are reading stays put.
4. `PageView` is a single LVGL object. It draws only the lines on the screen, found by binary search, so the length of a page does not matter.
5. `PagePictures` fetches pictures shortly before they come into view, stores them at exactly the size they are shown at, and drops those far away. A picture that fails leaves its description and does not hold up anything else.
6. `PageRunner` runs scripts, if any, on *deep* as well. What they change is laid out again.

Every step reports to *About this page > What was loaded*: network, encryption, size, memory, unknown kinds of pictures and errors of scripts are told apart. The same lines go to the serial monitor.

A request that fails without an answer is tried again after a pause, pictures twice. If a connection breaks in the middle of a page, what has arrived is shown.

The parser is written for this project. Existing ones were tried: lexbor needs about 405 KB of code for HTML alone, and litehtml keeps several hundred bytes per element. This one needs roughly 1.6 bytes of memory per byte of HTML on a PC and less on the watch. On the same 130 pages it extracts the same text as lexbor from 128.

### Extending it

- **CSS property:** a name in `CssParser.cpp`, its value in `Style.cpp`, its effect in `Layout.cpp`.
- **HTML element:** a name in `Names.h`, its usual look in `Style.cpp`, and only if it is more than a box or a piece of text, a case in `Layout.cpp`.
- **Search engine:** an entry in `SearchProviders.cpp`. Read its terms first.
- **Tracker:** a line in the list in `Cookies.cpp`.

`tests/unit/WebTests.cpp` shows how to check each of them without the watch.
