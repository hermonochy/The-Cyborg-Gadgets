#!/usr/bin/env python3
"""Regenerates src/ui/fonts/*.c and src/config/Icons.h.

Needs Node.js with these packages installed in --packages:
  npm i lv_font_conv @fontsource/chakra-petch @fontsource/barlow-semi-condensed @tabler/icons-webfont
JetBrains Mono (--mono) and DejaVu Sans (--maths) are plain TTF files.
Python needs fonttools and brotli.
"""
import argparse
import pathlib
import re
import subprocess
import tempfile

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
}
FIRST_ICON = 0xE000

LATIN = "0x20-0x7E,0xA0-0xFF,0x2013,0x2014,0x2018,0x2019,0x201C,0x201D,0x2022,0x2026,0x20AC"
MATHS = "0x2212,0x221E,0x2264,0x2265,0x2248,0x2260,0x221A,0x221B,0x222A,0x2229,0x2208,0x2205,0x03C0,0x03B8,0x0394,0x207B,0x207F,0x2190-0x2193,0x211D,0x00D7,0x00F7,0x2070,0x2074-0x2079,0x2080-0x2089,0x25CF,0x25CB,0x2219"
DIGITS = "0x20-0x7E,0xB0,0x2212"
CLOCK = "0x30-0x3A"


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


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--packages", type=pathlib.Path, required=True, help="folder that holds node_modules")
    parser.add_argument("--mono", type=pathlib.Path, required=True, help="JetBrainsMono-Medium.ttf")
    parser.add_argument("--maths", type=pathlib.Path, required=True, help="DejaVuSans.ttf")
    arguments = parser.parse_args()

    modules = arguments.packages / "node_modules"
    converter = modules / ".bin" / "lv_font_conv"
    scratch = tempfile.TemporaryDirectory()
    text = unpack(modules / "@fontsource/barlow-semi-condensed/files/barlow-semi-condensed-latin-500-normal.woff2", scratch.name)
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
    mapping, header = [], ["#pragma once", "", "// Generated by tools/generate_fonts.py", "", "namespace cyborg::icons {", ""]
    for index, (name, source) in enumerate(ICONS.items()):
        target = FIRST_ICON + index
        mapping.append(f"0x{points[source]:X}=>0x{target:X}")
        escaped = "".join(f"\\x{byte:02X}" for byte in chr(target).encode())
        header.append(f'inline constexpr const char* {name} = "{escaped}";')
    header += ["", "}  // namespace cyborg::icons", ""]
    (source_folder / "config" / "Icons.h").write_text("\n".join(header))

    icon_file = tabler / "fonts" / "tabler-icons-outline.ttf"
    icon_range = ",".join(mapping)
    for size in (24, 32, 48):
        convert(f"cyborg_icons_{size}", size, (icon_file, icon_range))
    for size, icon in ((20, 24), (26, 32), (32, 32)):
        convert(f"cyborg_text_{size}", size, (text, LATIN), (arguments.maths, MATHS), fallback=f"cyborg_icons_{icon}")
    for size in (30, 44, 64):
        convert(f"cyborg_display_{size}", size, (display, DIGITS), fallback="cyborg_icons_32")
    convert("cyborg_clock_118", 118, (display, CLOCK))
    missing_in_mono = ("0x221B", "0x207B", "0x207F")
    mono_maths = ",".join(code for code in MATHS.split(",") if code not in missing_in_mono)
    for size in (18, 23, 29):
        convert(f"cyborg_mono_{size}", size, (arguments.mono, LATIN + "," + mono_maths),
                (arguments.maths, ",".join(missing_in_mono)), fallback="cyborg_icons_24")


if __name__ == "__main__":
    main()
