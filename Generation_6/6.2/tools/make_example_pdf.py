#!/usr/bin/env python3
"""Writes the example document of the PDF viewer, data/files/Documents/PDF example.pdf. Run tools/pack_data.py after it."""
import math
import pathlib
import zlib

target = pathlib.Path(__file__).resolve().parent.parent / "data" / "files" / "Documents" / "PDF example.pdf"
objects = []


def add(content):
    objects.append(content if isinstance(content, bytes) else content.encode("latin-1"))
    return len(objects)


def reserve():
    objects.append(b"")
    return len(objects)


def stream(entries, data):
    packed = zlib.compress(data if isinstance(data, bytes) else data.encode("latin-1"), 9)
    return add(f"<< {entries} /Filter /FlateDecode /Length {len(packed)} >>\nstream\n".encode() + packed + b"\nendstream")


def escaped(text):
    return text.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def line(font, size, x, y, text, color="0 0 0"):
    return f"BT /{font} {size} Tf {color} rg {x} {y} Td ({escaped(text)}) Tj ET\n"


def paragraph(font, size, x, y, lines, leading):
    shown = "".join(f"({escaped(text)}) Tj T*\n" for text in lines)
    return f"BT /{font} {size} Tf 0.15 0.15 0.2 rg {leading} TL {x} {y} Td\n{shown}ET\n"


tree, resources, contents = reserve(), reserve(), reserve()
fonts = {name: add(f"<< /Type /Font /Subtype /Type1 /BaseFont /{base} {'' if base == 'Symbol' else '/Encoding /WinAnsiEncoding '}>>")
         for name, base in (("H", "Helvetica"), ("B", "Helvetica-Bold"), ("T", "Times-Roman"), ("I", "Times-Italic"), ("C", "Courier"), ("S", "Symbol"))}

# A picture: 160 x 100 pixels with a colour for each direction and distance from its middle.
rows = b""
for y in range(100):
    row = bytearray()
    for x in range(160):
        dx, dy = x - 79.5, y - 49.5
        turn, wave = math.atan2(dy, dx), math.cos(math.hypot(dx, dy) / 6)
        row += bytes(round(255 * (0.5 + 0.35 * math.sin(turn + shift) + 0.15 * wave)) for shift in (0, 2.1, 4.2))
    rows += b"\1" + bytes((row[at] - (row[at - 3] if at >= 3 else 0)) & 255 for at in range(len(row)))
picture = stream("/Type /XObject /Subtype /Image /Width 160 /Height 100 /ColorSpace /DeviceRGB /BitsPerComponent 8 /DecodeParms << /Predictor 15 /Colors 3 /Columns 160 >>", rows)

sunrise = add("<< /ShadingType 2 /ColorSpace /DeviceRGB /Coords [0 60 0 400] /Extend [true true] /Function << /FunctionType 3 /Domain [0 1] /Bounds [0.45] /Encode [0 1 0 1] /Functions ["
              "<< /FunctionType 2 /Domain [0 1] /N 1 /C0 [1 0.75 0.35] /C1 [0.95 0.45 0.45] >> << /FunctionType 2 /Domain [0 1] /N 1 /C0 [0.95 0.45 0.45] /C1 [0.15 0.2 0.45] >>] >> >>")
sun = add("<< /ShadingType 3 /ColorSpace /DeviceRGB /Coords [420 215 0 420 215 42] /Function << /FunctionType 2 /Domain [0 1] /N 1 /C0 [1 1 0.85] /C1 [1 0.8 0.3] >> >>")
pattern = stream("/Type /Pattern /PatternType 1 /PaintType 1 /TilingType 1 /BBox [0 0 12 12] /XStep 12 /YStep 12 /Resources << >>", "0.2 0.45 0.4 rg 0 0 12 12 re f 0.3 0.6 0.5 rg 3 3 6 6 re f")
objects[resources - 1] = (f"<< /Font << {' '.join(f'/{name} {number} 0 R' for name, number in fonts.items())} >> /XObject << /Picture {picture} 0 R >> /Shading << /Sunrise {sunrise} 0 R /Sun {sun} 0 R >> "
                          f"/Pattern << /Fields {pattern} 0 R >> /ExtGState << /Half << /ca 0.45 /CA 0.45 >> >> >>").encode()

pages = []


def page(width, height, drawing, links=()):
    body = stream("", drawing)
    pages.append(reserve())
    marks = " ".join(f"<< /Type /Annot /Subtype /Link /Rect [{box}] /Border [0 0 0] {action} >>" for box, action in links)
    objects[pages[-1] - 1] = f"<< /Type /Page /Parent {tree} 0 R /MediaBox [0 0 {width} {height}] /Resources {resources} 0 R /Contents {body} 0 R /Annots [{marks}] >>".encode()


first = "0.1 0.45 0.55 rg 0 520 420 75 re f\n" + line("B", 26, 36, 546, "Reading PDF files", "1 1 1")
first += paragraph("T", 15, 36, 484, ["This document shows what the PDF viewer can do.", "Move it with a finger. It glides on when you let go.", "", "Tap twice to come closer, and twice again to go back.",
                                       "The buttons below do the same in smaller steps.", "", "Tap once to hide the buttons, and once more to", "bring them back. The number between them is the", "page; tap it to go to another one.", "",
                                       "The menu at the top right has the contents, the way", "the page fits the screen, and more. The viewer", "remembers where you stopped reading."], 21)
first += line("H", 14, 36, 168, "Go on with the drawing on page 3", "0.05 0.3 0.75") + line("H", 14, 36, 138, "About PDF in an encyclopedia", "0.05 0.3 0.75")
first += "0.05 0.3 0.75 RG 0.8 w 36 164 m 251 164 l S 36 134 m 227 134 l S\n"

second = line("B", 22, 36, 546, "Letters") + line("H", 18, 36, 506, "Helvetica: The quick brown fox") + line("T", 18, 36, 476, "Times: jumps over the lazy dog") + line("I", 18, 36, 446, "Times italic: fi fl ß é ñ ø €".encode("cp1252").decode("latin-1"))
second += line("C", 18, 36, 416, "Courier: 0123456789") + line("S", 18, 36, 386, "a b g d p S \xa5 \xb1 \xd6", "0.6 0.1 0.3")
second += line("H", 6, 36, 362, "Small print is a good reason to come closer. Try it here: the letters are drawn anew for each size, so they stay sharp.")
second += "".join(f"BT /B 20 Tf {0.2 + 0.1 * step} 0.35 {0.9 - 0.1 * step} rg {math.cos(math.radians(step * 45)):.4f} {math.sin(math.radians(step * 45)):.4f} {-math.sin(math.radians(step * 45)):.4f} "
                  f"{math.cos(math.radians(step * 45)):.4f} 210 190 Tm (      turning) Tj ET\n" for step in range(8))

third = "q /Sunrise sh Q q /Sun sh Q\n/Half gs 1 1 1 rg\n" + "".join(f"{x} {y} m {x} {y + 14} {x + 24} {y + 22} {x + 40} {y + 10} c {x + 56} {y + 26} {x + 88} {y + 18} {x + 90} {y} c h f\n" for x, y in ((60, 320), (250, 350), (470, 300)))
third += "q 0.28 0.3 0.45 rg 0 0 m 0 190 l 90 260 l 160 200 l 250 285 l 340 190 l 430 225 l 595 150 l 595 0 l h f Q\nq /Pattern cs /Fields scn 0 0 m 0 90 l 200 130 380 40 595 95 c 595 0 l h f Q\n"
third += "q 0.95 0.95 1 RG 3 w 1 J 1 j [14 9] 0 d 40 20 m 180 110 330 -30 560 50 c S Q\n" + line("B", 22, 30, 382, "Shapes, colours and transparency", "1 1 1")

fourth = line("B", 22, 36, 546, "A picture and a table") + "q 348 0 0 217.5 36 310 cm /Picture Do Q\n0.88 0.94 0.95 rg 36 258 348 26 re f\n0.4 0.5 0.55 RG 0.7 w\n"
table = [("Planet", "Diameter", "Year in days"), ("Mercury", "4 879 km", "88"), ("Venus", "12 104 km", "225"), ("Earth", "12 756 km", "365"), ("Mars", "6 792 km", "687"), ("Jupiter", "142 984 km", "4 331"), ("Saturn", "120 536 km", "10 747")]
for number, cells in enumerate(table):
    y = 266 - number * 26
    fourth += "".join(line("B" if number == 0 else "H", 13, x, y, cell) for x, cell in zip((46, 170, 290), cells)) + f"36 {y - 8} m 384 {y - 8} l S\n"

page(420, 595, first)
page(420, 595, second)
page(595, 420, third)
page(420, 595, fourth)
objects[pages[0] - 1] = objects[pages[0] - 1].replace(b"/Annots []", (f"/Annots [<< /Type /Annot /Subtype /Link /Rect [30 158 260 186] /Border [0 0 0] /Dest [{pages[2]} 0 R /Fit] >> "
                                                                      "<< /Type /Annot /Subtype /Link /Rect [30 128 260 156] /Border [0 0 0] /A << /S /URI /URI (https://en.wikipedia.org/wiki/PDF) >> >>]").encode())
titles = ["How to read", "Letters", "Shapes", "A picture and a table"]
entries = [reserve() for _ in titles]
for number, title in enumerate(titles):
    beside = (f"/Prev {entries[number - 1]} 0 R " if number else "") + (f"/Next {entries[number + 1]} 0 R " if number + 1 < len(entries) else "")
    objects[entries[number] - 1] = f"<< /Title ({title}) /Parent {contents} 0 R {beside}/Dest [{pages[number]} 0 R /Fit] >>".encode()
objects[contents - 1] = f"<< /Type /Outlines /First {entries[0]} 0 R /Last {entries[-1]} 0 R /Count {len(entries)} >>".encode()
objects[tree - 1] = f"<< /Type /Pages /Kids [{' '.join(f'{number} 0 R' for number in pages)}] /Count {len(pages)} >>".encode()
root = add(f"<< /Type /Catalog /Pages {tree} 0 R /Outlines {contents} 0 R >>")
information = add("<< /Title (PDF example) /Producer (CyborgOS) >>")

data = b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n"
offsets = []
for number, content in enumerate(objects, 1):
    offsets.append(len(data))
    data += f"{number} 0 obj\n".encode() + content + b"\nendobj\n"
start = len(data)
data += f"xref\n0 {len(objects) + 1}\n0000000000 65535 f \n".encode() + "".join(f"{offset:010d} 00000 n \n" for offset in offsets).encode()
data += f"trailer\n<< /Size {len(objects) + 1} /Root {root} 0 R /Info {information} 0 R >>\nstartxref\n{start}\n%%EOF\n".encode()
target.parent.mkdir(parents=True, exist_ok=True)
target.write_bytes(data)
print(f"{target.name}: {len(pages)} pages, {len(data)} bytes")
