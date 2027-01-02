# PDF viewer

Tap a `.pdf` file in *Files*, or open *PDF Viewer* for a list of all documents. `Documents/PDF example.pdf` on the internal storage explains the controls and shows what can be drawn.

| | |
|---|---|
| **Move** | With a finger; it glides on when you let go |
| **Closer, back** | Tap twice, or − and + below. The page is drawn anew for each size, so letters stay sharp up to ten times the width of the screen |
| **Hide the controls** | Tap once. The document then has the whole screen, and the page number appears only while you move |
| **Go to a page** | Tap the page number |
| **Menu** | Contents, go to page, fit the width, fit the page (turns page by page), information |
| **Links** | Within the document they jump; addresses open in the browser after a question |
| **Turning the watch** | Works at any time and keeps the place |

The last 50 documents open where you stopped reading, at the same size. The screen stays on for two and a half minutes after the last touch.

## What it draws

It is a renderer, not a text extractor: every page is drawn as the file describes it.

- **Fonts:** TrueType, OpenType, Type 1, CFF, Type 0 with embedded fonts for any script, Type 3. For fonts that the file does not contain, similar ones are used (Helvetica, Times, Courier and Symbol kinds)
- **Drawing:** paths, all line styles, clipping, patterns, all seven kinds of shading, transparency, blend modes, soft masks
- **Colours:** grey, RGB, CMYK, Lab, ICC by its number of channels, Indexed, Separation, DeviceN
- **Pictures:** JPEG, fax (group 3 and 4), JBIG2, packed pixels of 1 to 16 bits; masks
- **Files:** versions 1.0 to 1.7 and what is common in 2.0, compressed objects, files changed several times, and files that are encrypted but open without a password (RC4 and AES-128)
- **Annotations** that bring their own look, such as filled-in forms, highlights and stamps

## What it does not do

| | |
|---|---|
| Files with a password, AES-256 | Refused, with the reason |
| JPEG 2000 pictures | A frame shows where they are |
| Chinese, Japanese and Korean text **without** embedded fonts | Letters are missing. Most such files embed theirs |
| Filling in forms, signatures, notes, sound, films, JavaScript in documents, layers to switch | Not there |
| Selecting or searching text | Not there |
| Exact colours for print, overprint, knockout groups | Approximated |

*Menu > About this document* says when something on the pages you have seen was left out.

## How it stays within memory

A page is never kept as a whole. The visible part is drawn in strips on the task *deep*, 1.2 to 3 MB of them are kept, and those farthest away go first. The file is read in small pieces; objects, fonts and pictures are kept only while they are useful. Pictures are shrunk while they are being unpacked. While a new size is being drawn, the old strips are shown stretched. An elaborate page can be left before it is finished.

## Damaged files

Nothing in a file is trusted: every length, offset, count and reference is checked, nesting and the time for a page are limited, and a damaged table of contents is made anew from the objects. What can be read is shown; otherwise a message says whether the file is damaged, protected, not a PDF, or too large for the memory.

## How it was tested

- The 1136 files of the [PDF.js](https://github.com/mozilla/pdf.js) test collection, most of which were collected because they broke some viewer, were opened with checks for memory errors: no crash, no hang. All but a few open; the rest need a password, are not PDF files, or are damaged beyond repair.
- The first page of each was compared with what [MuPDF](https://mupdf.com) draws. Half of them differ by less than 2 of 255 levels of brightness. Larger differences remain in about one in eight, mostly for the reasons in the table above.
- On the emulated ESP32-S3 a 14-page scientific paper opens, scrolls and zooms with more than 90 KB of internal memory left.

**Speed on the watch has not been measured.** Expect text pages to appear within a moment and pages full of large pictures or fine drawings to take seconds.

`src/pdf/` is the engine, written for this project on top of FreeType; `src/apps/pdf/` is the application.
