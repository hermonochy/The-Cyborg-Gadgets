#!/usr/bin/env python3
"""Writes the folder data/ to the internal storage of the watch over USB.

    python3 tools/upload_data.py --port COM5            all of data/, in place of everything on the internal storage
    python3 tools/upload_data.py --port COM5 --merge    reads the storage first and adds only what is not there yet
    python3 tools/upload_data.py --build storage.bin    makes the image and does not touch the watch

This is rarely needed: the firmware brings these files along and puts them on the internal storage itself. It is meant for
files of your own that should be there from the start. Without --merge, settings, saved games, notes and everything else on
the internal storage are lost. The memory card is never touched.

Uses mklittlefs and esptool, which come with the ESP32 core of the Arduino IDE. Close the serial monitor before.
"""
import argparse
import csv
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

root = pathlib.Path(__file__).resolve().parent.parent


def tool(name):
    """Finds a program in the ESP32 core, or else on the path."""
    homes = [os.environ.get("ARDUINO_DIRECTORIES_DATA"), pathlib.Path.home() / ".arduino15", pathlib.Path.home() / "Library/Arduino15", os.path.join(os.environ.get("LOCALAPPDATA", ""), "Arduino15")]
    for home in filter(None, homes):
        found = sorted(path for path in pathlib.Path(home).glob(f"packages/esp32/tools/*/*/{name}*") if path.is_file() and path.suffix in ("", ".exe", ".py"))
        if found:
            newest = found[-1]
            return [sys.executable, str(newest)] if newest.suffix == ".py" else [str(newest)]
    if path := shutil.which(name) or shutil.which(name + ".py"):
        return [path]
    sys.exit(f"{name} was not found. Install the ESP32 core in the Arduino IDE first, or set ARDUINO_DIRECTORIES_DATA to its folder.")


def storage():
    """Where the internal storage is, from the same table that the firmware is built with."""
    with open(root / "partitions.csv", newline="") as table:
        for row in csv.reader(line for line in table if not line.startswith("#")):
            if row and row[0].strip() == "storage":
                return int(row[3].strip(), 0), int(row[4].strip(), 0)
    sys.exit("partitions.csv has no storage")


def pack(folder, image, size):
    result = subprocess.run(tool("mklittlefs") + ["-c", str(folder), "-b", "4096", "-p", "256", "-s", str(size), str(image)], capture_output=True, text=True)
    if result.returncode != 0:
        sys.exit("The files do not fit or cannot be packed:\n" + (result.stderr or result.stdout)[-800:])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--port", help="the serial port, such as COM5, /dev/ttyACM0 or /dev/cu.usbmodem101")
    parser.add_argument("--baud", default="921600")
    parser.add_argument("--merge", action="store_true", help="keep what is on the watch and add what is missing")
    parser.add_argument("--build", metavar="FILE", help="only make the image")
    parser.add_argument("--yes", action="store_true", help="do not ask")
    wanted = parser.parse_args()
    offset, size = storage()
    data = root / "data"
    if wanted.build:
        pack(data, wanted.build, size)
        print(f"{wanted.build}: {size} bytes for address 0x{offset:X}")
        return
    if not wanted.port:
        parser.error("--port is needed")
    if not wanted.merge and not wanted.yes:
        print("Everything on the internal storage of the watch will be replaced: settings, saved games, notes and recordings.")
        if input("Type yes to go on: ").strip().lower() != "yes":
            sys.exit("Nothing was changed.")
    esptool = tool("esptool") + ["--chip", "esp32s3", "--port", wanted.port, "--baud", wanted.baud]
    with tempfile.TemporaryDirectory() as folder:
        image = pathlib.Path(folder) / "storage.bin"
        source = data
        if wanted.merge:
            print("Reading the internal storage. This takes a few minutes.")
            subprocess.run(esptool + ["read_flash", hex(offset), hex(size), str(image)], check=True)
            source = pathlib.Path(folder) / "files"
            source.mkdir()
            unpacked = subprocess.run(tool("mklittlefs") + ["-u", str(source), "-b", "4096", "-p", "256", "-s", str(size), str(image)], capture_output=True, text=True)
            if unpacked.returncode != 0:
                sys.exit("What is on the watch could not be read, so nothing was changed.\n" + (unpacked.stderr or unpacked.stdout)[-800:])
            backup = root / "storage-backup.bin"  # Only until the new one is written, as it has the Wi-Fi passwords in it.
            shutil.copy(image, backup)
            added = 0
            for path in sorted(data.rglob("*")):
                target = source / path.relative_to(data)
                if path.is_file() and not target.exists():
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy(path, target)
                    added += 1
            print(f"{added} files are new.")
            if added == 0:
                backup.unlink()
                return
        pack(source, image, size)
        if subprocess.run(esptool + ["write_flash", hex(offset), str(image)]).returncode != 0:
            sys.exit("Writing failed. Try again" + (f"; what was on the watch is in {backup.name}, to be written to {hex(offset)}." if wanted.merge else "."))
        if wanted.merge:
            backup.unlink()
    print("Done.")


main()
