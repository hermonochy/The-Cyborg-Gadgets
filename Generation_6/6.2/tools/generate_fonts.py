#!/usr/bin/env python3
"""Regenerates src/ui/fonts/*.c and src/config/Icons.h.

Needs Node.js with these packages installed in --packages:
  npm i lv_font_conv @fontsource/chakra-petch @fontsource/barlow-semi-condensed @tabler/icons-webfont
JetBrains Mono (--mono) and DejaVu Sans (--maths) are plain TTF files.
Python needs fonttools, brotli and skia-pathops.
"""
import argparse
import pathlib
import re
import subprocess
import tempfile

import pathops
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont

ICONS = {
    "clock": "clock", "world": "world", "hourglass": "hourglass", "stopwatch": "stopwatch", "alarm": "alarm",
    "calendar": "calendar", "calculator": "calculator", "graph": "chart-line", "equation": "equal-double",
    "inequality": "math-lower", "binary": "binary", "ruler": "ruler-2", "maths": "math-symbols", "dice": "dice-5",
    "score": "trophy", "metronome": "metronome", "folder": "folder", "folderUp": "folder-up", "folderPlus": "folder-plus",
    "file": "file", "fileText": "file-text", "filePlus": "file-plus", "photo": "photo", "music": "music", "movie": "movie",
    "notes": "notes", "wifi": "wifi", "wifiOff": "wifi-off", "wifi1": "wifi-1", "wifi2": "wifi-2", "bluetooth": "bluetooth",
    "settings": "settings", "moon": "moon", "battery0": "battery", "battery1": "battery-1", "battery2": "battery-2",
    "battery3": "battery-3", "battery4": "battery-4", "batteryCharging": "battery-charging", "bolt": "bolt",
    "chevronLeft": "chevron-left", "chevronRight": "chevron-right", "chevronUp": "chevron-up", "chevronDown": "chevron-down",
    "close": "x", "check": "check", "plus": "plus", "minus": "minus", "more": "dots-vertical", "search": "search",
    "refresh": "refresh", "trash": "trash", "edit": "pencil", "copy": "copy", "cut": "scissors", "paste": "clipboard",
    "play": "player-play", "pause": "player-pause", "stop": "player-stop", "forward": "rewind-forward-10",
    "rewind": "rewind-backward-10", "next": "player-track-next", "previous": "player-track-prev", "repeat": "repeat",
    "repeatOnce": "repeat-once", "repeatOff": "repeat-off", "volume": "volume", "volumeOff": "volume-off",
    "bell": "bell", "bellOff": "bell-off", "snooze": "bell-z", "sun": "sun", "palette": "palette", "cpu": "cpu",
    "info": "info-circle", "warning": "alert-triangle", "power": "power", "restart": "rotate-clockwise",
    "save": "device-floppy", "undo": "arrow-back-up", "redo": "arrow-forward-up", "textSize": "text-size", "lock": "lock",
    "home": "home", "sdCard": "device-sd-card", "database": "database", "grid": "layout-grid", "history": "history",
    "backspace": "backspace", "shift": "arrow-big-up", "shiftFilled": "arrow-big-up-line", "enter": "corner-down-left",
    "space": "space", "flag": "flag", "users": "users", "vibrate": "device-mobile-vibration", "watch": "device-watch",
    "microphone": "microphone", "zoomIn": "zoom-in", "zoomOut": "zoom-out", "fit": "arrows-minimize", "expand": "arrows-maximize",
    "target": "focus-2", "sort": "sort-ascending", "eye": "eye", "eyeOff": "eye-off", "wrap": "text-wrap",
    "checked": "square-check", "unchecked": "square", "shuffle": "arrows-shuffle", "plug": "plug", "sync": "cloud-download",
    "activity": "activity", "compass": "compass", "selectAll": "select-all", "tune": "adjustments", "swap": "arrows-exchange",
    "arrowLeft": "arrow-left", "arrowRight": "arrow-right", "arrowUp": "arrow-up", "arrowDown": "arrow-down", "sleep": "zzz",
    "link": "link", "broadcast": "broadcast", "crosshair": "crosshair", "rotate": "rotate-2", "move": "folder-symlink",
    "help": "help-circle",
    "list": "list-details", "hand": "hand-stop", "autoRotate": "rotate-rectangle", "brush": "brush", "eraser": "eraser", "line": "line-dashed", "rectangle": "rectangle", "circle": "circle",
    "fill": "bucket-droplet", "colorPicker": "color-picker", "record": "player-record", "waveform": "waveform",
    "cloud": "cloud", "cloudRain": "cloud-rain", "cloudSnow": "cloud-snow", "cloudStorm": "cloud-storm", "cloudFog": "cloud-fog",
    "partlyCloudy": "cloud+sun", "cloudyNight": "cloud+moon", "clearNight": "moon-stars", "wind": "wind", "droplet": "droplet", "gauge": "gauge", "temperature": "temperature",
    "sunrise": "sunrise", "sunset": "sunset", "umbrella": "umbrella", "mapPin": "map-pin", "book": "book-2", "star": "star",
    "gamepad": "device-gamepad-2", "rocket": "rocket", "plane": "plane", "sailboat": "sailboat", "car": "car", "steering": "steering-wheel",
    "road": "road", "sword": "sword", "swords": "swords", "shield": "shield", "heart": "heart", "skull": "skull", "ghost": "ghost", "planet": "planet",
    "satellite": "satellite", "castle": "building-castle", "golf": "golf", "run": "run", "flame": "flame", "meteor": "meteor", "ufo": "ufo",
    "pingPong": "ping-pong", "wall": "wall", "feather": "feather", "alien": "alien", "coins": "coins", "hammer": "hammer", "trees": "trees",
    "route": "route", "crown": "crown", "tower": "tower", "building": "building-community", "flask": "flask", "bow": "bow", "medal": "medal",
    "marble": "circle-dotted", "mountain": "mountain", "key": "key", "door": "door", "bomb": "bomb", "worm": "vector-spline",
    "browser": "world-www", "bookmark": "bookmark", "bookmarks": "bookmarks", "download": "download", "lockOpen": "lock-open", "reader": "article",
    "incognito": "spy", "terminal": "terminal-2", "code": "code", "script": "file-code", "keyboard": "keyboard", "externalLink": "external-link",
    "cookie": "cookie", "photoOff": "photo-off", "tuner": "wave-sine", "shieldLock": "shield-lock", "puzzle": "puzzle", "ban": "ban",
    "filePdf": "file-type-pdf",
    "mail": "mail", "mailOpen": "mail-opened", "inbox": "inbox", "send": "send", "replyAll": "arrow-back-up-double", "attachment": "paperclip",
    "torch": "bulb", "archive": "archive", "userPlus": "user-plus",
}
MEDIUM_ICONS = ("chevronLeft", "pause", "play", "close", "check", "arrowUp", "arrowDown", "arrowLeft", "arrowRight")
FIRST_ICON = 0xE000

# Phonetic letters for the dictionary, with their stress marks and ties.
PHONETIC = "0x250-0x2AF,0x2B0-0x2B8,0x2C8-0x2D1,0x2E0-0x2E4,0x303,0x31A,0x320,0x325,0x329,0x32A,0x32F,0x361,0x3B2,0x3C7"
LATIN_EXTENDED = "0x100-0x17F,0x218-0x21B"  # Names of places.
LATIN = "0x20-0x7E,0xA0-0xFF,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026,0x20AC"
MATHS = "0x2212,0x221E,0x2264,0x2265,0x2248,0x2260,0x221A,0x221B,0x222A,0x2229,0x2208,0x2205,0x03C0,0x03B8,0x0394,0x207B,0x207F,0x2190-0x2193,0x211D,0x00D7,0x00F7,0x2070,0x2074-0x2079,0x2080-0x2089,0x25CF,0x25CB,0x2219"
# What web pages and files in other languages need: Greek, Cyrillic, Vietnamese, punctuation, currencies, arrows and symbols.
WORLD = ("0x180-0x24F,0x300-0x36F,0x370-0x3FF,0x400-0x4FF,0x1E00-0x1EFF,0x2010-0x2027,0x2030-0x205E,0x2070-0x209C,0x20A0-0x20BF,0x2100-0x214F,0x2150-0x2189,"
         "0x2190-0x21FF,0x2200-0x22FF,0x2300-0x2328,0x2500-0x257F,0x2580-0x259F,0x25A0-0x25FF,0x2600-0x26B0,0x2701-0x27BE,0xFFFD")
DIGITS = "0x20-0x7E,0xB0,0x2212"
CLOCK = "0x30-0x3A,0x41-0x47"


def run(command):
    subprocess.run([str(part) for part in command], check=True, stdout=subprocess.DEVNULL)


def equalise_digits(font):
    """Gives 0-9 one advance width so a running clock does not jitter."""
    glyphs, metrics = font["glyf"], font["hmtx"]
    names = [font.getBestCmap()[ord(digit)] for digit in "0123456789"]
    width = max(metrics[name][0] for name in names)
    for name in names:
        advance, bearing = metrics[name]
        shift = (width - advance) // 2
        glyphs[name].coordinates.translate((shift, 0))
        glyphs[name].recalcBounds(glyphs)
        metrics[name] = (width, bearing + shift)


def unpack(source, folder, tabular=False):
    font = TTFont(source)
    font.flavor = None
    if tabular:
        equalise_digits(font)
    target = pathlib.Path(folder) / (source.stem + ".ttf")
    font.save(target)
    return target


def add_combined_icons(source, folder, points):
    """Tabler has no sun or moon behind a cloud. The cloud's outline cuts away what it hides."""
    font = TTFont(source, recalcBBoxes=False)  # Its outlines do not match their stated bounds, and correcting that would shift them.
    glyphs, characters = font.getGlyphSet(), font.getBestCmap()

    def path_of(name, scale, x, y):
        path = pathops.Path()
        glyphs[characters[points[name]]].draw(TransformPen(path.getPen(glyphSet=glyphs), (scale, 0, 0, scale, x, y)))
        path.simplify(clockwise=True)
        return path

    em = font["head"].unitsPerEm
    for name in {source for source in ICONS.values() if "+" in source}:
        front, back = name.split("+")
        cloud, light = path_of(front, 0.86, -0.02 * em, -0.03 * em), path_of(back, 0.62, 0.40 * em, 0.36 * em)
        outline = pathops.Path()
        outer = max(cloud.contours, key=lambda contour: contour.area)
        outer.draw(outline.getPen())
        pen = TTGlyphPen(None)
        pathops.op(cloud, pathops.op(light, outline, pathops.PathOp.DIFFERENCE), pathops.PathOp.UNION).draw(Cu2QuPen(pen, em / 500))
        glyph, target = name.replace("+", "_"), 0xF8000 + len(points)
        font["glyf"][glyph] = pen.glyph()
        font["glyf"][glyph].recalcBounds(font["glyf"])
        font["hmtx"][glyph] = (font["hmtx"][characters[points[front]]][0], font["glyf"][glyph].xMin)
        for table in font["cmap"].tables:
            if table.isUnicode() and (table.format == 12 or target < 0x10000):
                table.cmap[target] = glyph
        points[name] = target
    target = pathlib.Path(folder) / "icons.ttf"
    font.save(target)
    return target


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--packages", type=pathlib.Path, required=True, help="folder that holds node_modules")
    parser.add_argument("--mono", type=pathlib.Path, required=True, help="JetBrainsMono-Medium.ttf")
    parser.add_argument("--maths", type=pathlib.Path, required=True, help="DejaVuSans.ttf")
    parser.add_argument("--world", type=pathlib.Path, required=True, help="DejaVuSansCondensed.ttf")
    arguments = parser.parse_args()

    modules = arguments.packages / "node_modules"
    converter = modules / ".bin" / "lv_font_conv"
    scratch = tempfile.TemporaryDirectory()
    text = unpack(modules / "@fontsource/barlow-semi-condensed/files/barlow-semi-condensed-latin-500-normal.woff2", scratch.name)
    extended = unpack(modules / "@fontsource/barlow-semi-condensed/files/barlow-semi-condensed-latin-ext-500-normal.woff2", scratch.name)
    faces = {}
    for style, weight, slant in (("bold", 700, "normal"), ("italic", 500, "italic")):
        for script in ("latin", "latin-ext"):
            faces[style, script] = unpack(modules / f"@fontsource/barlow-semi-condensed/files/barlow-semi-condensed-{script}-{weight}-{slant}.woff2", scratch.name)
    display = unpack(modules / "@fontsource/chakra-petch/files/chakra-petch-latin-600-normal.woff2", scratch.name, tabular=True)
    tabler = modules / "@tabler/icons-webfont/dist"
    source_folder = pathlib.Path(__file__).resolve().parent.parent / "src"

    def convert(name, size, *sources, fallback=None, bpp=4):
        command = ["node", converter, "--bpp", bpp, "--size", size, "--format", "lvgl", "--no-compress", "--no-prefilter",
                   "--lv-font-name", name, "--lv-include", "lvgl.h", "-o", source_folder / "ui" / "fonts" / f"{name}.c"]
        for font, ranges in sources:
            command += ["--font", font, "-r", ranges]
        if fallback:
            command += ["--lv-fallback", fallback]
        run(command)

    css = (tabler / "tabler-icons.css").read_text()
    points = {name: int(code, 16) for name, code in re.findall(r"\.ti-([a-z0-9-]+):before\s*\{\s*content:\s*\"\\([0-9a-f]+)\"", css)}
    icon_file = add_combined_icons(tabler / "fonts" / "tabler-icons-outline.ttf", scratch.name, points)
    mapping, header = [], ["#pragma once", "", "// Generated by tools/generate_fonts.py", "", "namespace cyborg::icons {", ""]
    for index, (name, source) in enumerate(ICONS.items()):
        target = FIRST_ICON + index
        mapping.append(f"0x{points[source]:X}=>0x{target:X}")
        escaped = "".join(f"\\x{byte:02X}" for byte in chr(target).encode())
        header.append(f'inline constexpr const char* {name} = "{escaped}";')
    header += ["", "}  // namespace cyborg::icons", ""]
    (source_folder / "config" / "Icons.h").write_text("\n".join(header))

    icon_range = ",".join(mapping)
    for size in (24, 32, 48):
        convert(f"cyborg_icons_{size}", size, (icon_file, icon_range))
    medium = ",".join(mapping[list(ICONS).index(name)] for name in MEDIUM_ICONS)
    convert("cyborg_icons_40", 40, (icon_file, medium))
    convert("cyborg_text_13", 13, (text, "0x20-0x7E,0xB0,0xD7,0x2212,0x2022"), bpp=4)
    # Rare letters sit in fonts of their own, because their tall marks would push all lines further apart.
    for size, icon in ((20, 24), (26, 32), (32, 32)):
        convert(f"cyborg_world_{size}", size, (arguments.world, WORLD), fallback=f"cyborg_icons_{icon}")
        convert(f"cyborg_extra_{size}", size, (extended, LATIN_EXTENDED), *([(arguments.maths, PHONETIC)] if size < 32 else []), fallback=f"cyborg_world_{size}")
        convert(f"cyborg_text_{size}", size, (text, LATIN), (arguments.maths, MATHS), fallback=f"cyborg_extra_{size}")
    # Web pages: two more sizes, and bold and italic letters.
    for size, world in ((23, 20), (40, 32)):
        convert(f"cyborg_text_{size}", size, (text, LATIN), (extended, LATIN_EXTENDED), (arguments.maths, MATHS), fallback=f"cyborg_world_{world}")
    for style, size, world in (("bold", 20, 20), ("bold", 23, 20), ("bold", 26, 26), ("bold", 32, 32), ("bold", 40, 32), ("italic", 20, 20), ("italic", 23, 20), ("italic", 26, 26)):
        convert(f"cyborg_{style}_{size}", size, (faces[style, "latin"], LATIN), (faces[style, "latin-ext"], LATIN_EXTENDED), fallback=f"cyborg_world_{world}")
    for size in (30, 44, 64):
        convert(f"cyborg_display_{size}", size, (display, DIGITS), fallback="cyborg_icons_32")
    convert("cyborg_clock_118", 118, (display, CLOCK))
    missing_in_mono = ("0x221B", "0x207B", "0x207F")
    mono_maths = ",".join(code for code in MATHS.split(",") if code not in missing_in_mono)
    for size in (18, 23, 29):
        convert(f"cyborg_mono_{size}", size, (arguments.mono, LATIN + "," + mono_maths),
                (arguments.maths, ",".join(missing_in_mono)), fallback="cyborg_world_20")


if __name__ == "__main__":
    main()
