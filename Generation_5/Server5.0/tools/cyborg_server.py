#!/usr/bin/env python3
"""Talks to a Server 5.0 from a computer: files, time, Wi-Fi, settings and firmware updates.

    pip install bleak
    python cyborg_server.py find
    python cyborg_server.py ls /
    python cyborg_server.py put photo.jpg /Pictures/photo.jpg
    python cyborg_server.py stream /Music/song.mp3
    python cyborg_server.py update Server5.0.ino.bin

The computer has to be paired first, in its own Bluetooth settings: hold the server's button for two seconds, choose
"Server 5.0" there, and type the code that the server prints on its serial port after "code".

The upper half of this file needs no Bluetooth library and can be used by other programs: give Client anything that
has the three members of BleakLink (longest_frame, send and on_frame). docs/PROTOCOL.md describes what it says.
"""

import argparse
import asyncio
import datetime
import hashlib
import os
import struct
import sys
import time
import urllib.request
import zlib

SERVICE = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000100"
INFO = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000101"
REQUEST = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000102"
RESPONSE = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000103"
TRUST = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000104"

REQUEST_KIND, RESPONSE_KIND, EVENT_KIND, CANCEL_KIND = 1, 2, 3, 4
PIECE = 2048
NEVER = 0xFFFFFFFF
OVERWRITE, MAKE_FOLDERS, RESUME, RECURSIVE = 1, 2, 4, 8
OK, PROGRESS, BUSY = 0, 1, 23

SYSTEM, TIME, FILES, WIFI, FIRMWARE, SETTINGS, GADGETS, STREAMING = range(1, 9)

STATUS = {
    16: "Protocol version not supported", 17: "Unknown service", 18: "Unknown operation", 19: "Invalid request",
    20: "The message arrived damaged", 21: "Not allowed", 22: "Not paired", 23: "Busy", 24: "Too large", 25: "Cancelled",
    26: "No answer in time", 27: "Internal error", 40: "Not found", 41: "Exists already", 42: "No card",
    43: "The card is full", 44: "The card has an error", 45: "Not a valid path", 46: "In use", 47: "Not a folder",
    48: "A folder", 49: "The folder is not empty", 50: "Not open", 51: "The transfer was interrupted",
    52: "Wrong checksum", 60: "The time is not known", 70: "Wi-Fi is not available", 80: "The firmware was rejected",
    81: "Firmware updates are locked",
}


class ServerError(Exception):
    def __init__(self, status, text=""):
        super().__init__(text or STATUS.get(status, f"Error {status}"))
        self.status = status


class LinkLost(Exception):
    pass


class Reader:
    """Takes an answer apart."""

    def __init__(self, data):
        self.data, self.at = data, 0

    def take(self, length):
        if self.at + length > len(self.data):
            raise ValueError("The answer is shorter than expected")
        self.at += length
        return self.data[self.at - length:self.at]

    def number(self, form):
        return struct.unpack("<" + form, self.take(struct.calcsize("<" + form)))[0]

    def u8(self): return self.number("B")
    def i8(self): return self.number("b")
    def u16(self): return self.number("H")
    def u32(self): return self.number("I")
    def u64(self): return self.number("Q")
    def i64(self): return self.number("q")
    def text(self): return self.take(self.u8()).decode("utf-8", "replace")
    def rest(self): return self.take(len(self.data) - self.at)


def text(value):
    data = value.encode()
    if len(data) > 255:
        raise ValueError("Longer than 255 bytes")
    return bytes([len(data)]) + data


def seal(kind, number, service, operation, payload, status=0, version=1):
    head = struct.pack("<BBHBBBBH", version, kind, number, service, operation, status, 0, len(payload))
    return head + payload + struct.pack("<I", zlib.crc32(head + payload))


class Client:
    """One connection to a server. Everything can be called at the same time; at most three requests are under way."""

    def __init__(self, link):
        self.link = link
        self.counter = self.expected = self.last_number = 0
        self.collected = None
        self.waiting = {}
        self.events = asyncio.Queue()
        self.slots = asyncio.Semaphore(3)
        self.sending = asyncio.Lock()
        self.is_synchronised = False
        self.server = {}
        link.on_frame = self.take_frame

    # ---- Frames and messages ----

    def take_frame(self, frame):
        frame = bytes(frame)
        mark = frame[0]
        is_first = bool(mark & 0x80)
        if (self.is_synchronised and mark & 0x3F != self.expected) or is_first == (self.collected is not None):
            return self.lost()
        self.is_synchronised = True
        self.expected = (mark + 1) & 0x3F
        self.collected = (self.collected or b"") + frame[1:]
        if mark & 0x40:
            message, self.collected = self.collected, None
            self.take_message(message)

    def take_message(self, message):
        _, kind, number, service, operation, status, _, length = struct.unpack_from("<BBHBBBBH", message)
        if length != len(message) - 14 or zlib.crc32(message[:-4]) != struct.unpack("<I", message[-4:])[0]:
            return self.lost()
        payload = message[10:-4]
        if kind == EVENT_KIND:
            self.events.put_nowait((service, operation, payload))
        elif number in self.waiting:
            self.waiting[number].put_nowait((status, payload))

    def lost(self):
        """The connection has ended, or can no longer be trusted."""
        for queue in self.waiting.values():
            queue.put_nowait((None, b""))

    async def post(self, message):
        async with self.sending:
            room = self.link.longest_frame() - 1
            for at in range(0, len(message), room):
                part = message[at:at + room]
                mark = self.counter | (0x80 if at == 0 else 0) | (0x40 if at + len(part) == len(message) else 0)
                self.counter = (self.counter + 1) & 0x3F
                await self.link.send(bytes([mark]) + part)

    async def call(self, service, operation, payload=b"", progress=None, limit=15.0):
        for attempt in range(5):
            try:
                return await self.request(service, operation, payload, progress, limit)
            except ServerError as error:
                if error.status != BUSY or attempt == 4:
                    raise
            await asyncio.sleep(0.1 * 2 ** attempt)  # It has not been carried out.

    async def request(self, service, operation, payload, progress, limit):
        async with self.slots:
            self.last_number = number = self.last_number % 0xFFFF + 1
            queue = self.waiting[number] = asyncio.Queue()
            try:
                await self.post(seal(REQUEST_KIND, number, service, operation, payload))
                while True:
                    try:
                        status, answer = await asyncio.wait_for(queue.get(), limit)
                    except asyncio.CancelledError:
                        await self.post(seal(CANCEL_KIND, number, service, operation, b""))
                        raise
                    if status is None:
                        raise LinkLost("The connection was lost")
                    if status == PROGRESS:
                        if progress:
                            progress(*struct.unpack("<QQ", answer))
                    elif status == OK:
                        return Reader(answer)
                    else:
                        raise ServerError(status, Reader(answer).text() if answer else "")
            finally:
                del self.waiting[number]

    async def hello(self, name="Computer", kind="PC"):
        answer = await self.call(SYSTEM, 1, bytes([1, 1]) + text(name) + text(kind))
        self.server = {"version": answer.u8(), "longest": answer.u16(), "window": answer.u8(), "access": answer.u8(),
                       "id": answer.u64(), "name": answer.text(), "time": answer.u8(), "flags": answer.u8()}
        return self.server

    # ---- The server ----

    async def info(self):
        a = await self.call(SYSTEM, 4)
        return {"name": a.text(), "firmware": a.text(), "protocol": a.u8(), "id": f"{a.u64():016x}", "uptime": a.u32(),
                "start reason": a.u8(), "crashes": a.u32(), "free memory": a.u32(), "lowest free memory": a.u32(),
                "largest free block": a.u32(), "card": ["missing", "ready", "unreadable", "failing"][a.u8()],
                "card size": a.u64(), "card free": a.u64(), "wifi state": a.u8(), "wifi trouble": a.u8(),
                "network": a.text(), "connections": a.u8(), "power state": a.u8(), "time state": a.u8(),
                "last time sync": a.i64(), "battery mV": a.u16(), "light sleeps": a.u32(), "deep sleeps": a.u32(),
                "slept seconds": a.u32(), "last error": a.text()}

    async def services(self):
        answer, found = await self.call(SYSTEM, 2), []
        for _ in range(answer.u8()):
            found.append({"id": answer.u8(), "version": answer.u8(), "operations": answer.u8(), "name": answer.text()})
        return found

    async def describe(self, service):
        a = await self.call(SYSTEM, 3, bytes([service]))
        found = {"id": a.u8(), "version": a.u8(), "name": a.text(), "capabilities": a.text()}
        found["operations"] = [(a.u8(), a.u8(), a.text()) for _ in range(a.u8())]
        return found

    async def log(self):
        return (await self.call(SYSTEM, 10)).rest().decode("utf-8", "replace")

    async def listen(self, *services):
        await self.call(SYSTEM, 6, bytes([len(services)]) + bytes(services))

    async def get_time(self):
        """UTC in seconds as the server has it now, its state, and how many milliseconds it may be off."""
        before = time.monotonic_ns() // 1000
        a = await self.call(TIME, 1, struct.pack("<Q", before))
        delay = time.monotonic_ns() // 1000 - a.u64()
        utc, state, _, _, error = a.i64(), a.u8(), a.u8(), a.u32(), a.u32()
        return (utc + delay / 2) / 1e6, ["unknown", "valid", "uncertain"][state], error

    async def set_time(self, utc):
        await self.call(TIME, 2, struct.pack("<q", int(utc * 1e6)))

    # ---- Files ----

    async def list(self, path):
        following, found = 0, []
        while True:
            a = await self.call(FILES, 1, text(path) + struct.pack("<IB", following, 0))
            following = a.u32()
            for _ in range(a.u8()):
                kind, attributes, size, modified = a.u8(), a.u8(), a.u32(), a.u32()
                found.append({"is_folder": kind == 2, "attributes": attributes, "size": size, "modified": modified, "name": a.text()})
            if following == 0:
                return found

    async def stat(self, path):
        a = await self.call(FILES, 2, text(path))
        return {"is_folder": a.u8() == 2, "attributes": a.u8(), "size": a.u32(), "modified": a.u32(), "in_use": a.u8()}

    async def delete(self, path): await self.call(FILES, 8, text(path))
    async def make_folder(self, path, flags=MAKE_FOLDERS): await self.call(FILES, 9, text(path) + bytes([flags]))
    async def remove_folder(self, path, flags=0): await self.call(FILES, 10, text(path) + bytes([flags]))
    async def move(self, source, target, flags=0): await self.call(FILES, 12, text(source) + text(target) + bytes([flags]))
    async def copy(self, source, target, flags=0, progress=None): await self.call(FILES, 13, text(source) + text(target) + bytes([flags]), progress)

    async def space(self):
        a = await self.call(FILES, 14)
        return a.u8(), a.u64(), a.u64()

    async def checksum(self, path):
        a = await self.call(FILES, 19, text(path) + b"\0")
        a.u32()
        return a.u32()

    async def download(self, path, write, start=0, progress=None):
        """Hands the file to write piece by piece, in order. Returns its size."""
        a = await self.call(FILES, 15, text(path) + struct.pack("<BBII", 0, 0, 0, 0))
        handle, _, size = a.u8(), a.u32(), a.u32()
        try:
            pieces = [(at, min(PIECE, size - at)) for at in range(start, size, PIECE)]
            for first in range(0, len(pieces), 3):
                answers = await asyncio.gather(*(self.call(FILES, 16, struct.pack("<BIH", handle, at, length)) for at, length in pieces[first:first + 3]))
                for (at, length), answer in zip(pieces[first:first + 3], answers):
                    if answer.u32() != at:
                        raise ServerError(51)
                    data = answer.rest()
                    if len(data) != length:
                        raise ServerError(51)
                    write(data)
                    if progress:
                        progress(at + length, size)
        finally:
            await self.close(handle, 0)
        return size

    async def close(self, handle, action, crc=None, progress=None):
        await self.call(FILES, 18, struct.pack("<BBBI", handle, action, crc is not None, crc or 0), progress)

    async def upload(self, path, data, flags=0, mark=0, progress=None):
        """Goes on where an earlier try with the same path, length and mark has stopped."""
        a = await self.call(FILES, 15, text(path) + struct.pack("<BBII", 1, flags | RESUME, len(data), mark))
        handle, start = a.u8(), a.u32()
        try:
            for at in range(start, len(data), PIECE):
                await self.call(FILES, 17, struct.pack("<BI", handle, at) + data[at:at + PIECE])
                if progress:
                    progress(min(at + PIECE, len(data)), len(data))
        except ServerError:
            await self.close(handle, 1)
            raise
        await self.close(handle, 0, zlib.crc32(data), progress)
        return start

    # ---- Sound and video ----

    async def open_stream(self, path, is_shared=False):
        """Has the server offer the file over Wi-Fi: in a network of its own, or in one of its saved ones."""
        a = await self.call(STREAMING, 1, text(path) + bytes([is_shared]))
        found = {"id": a.u32(), "is_shared": bool(a.u8()), "network": a.text(), "password": a.text()}
        host, port, target = a.text(), a.u16(), a.text()
        return found | {"url": f"http://{host}{'' if port == 80 else f':{port}'}{target}", "type": a.text(), "size": a.u32(), "idle_seconds": a.u16()}

    async def close_stream(self, number): await self.call(STREAMING, 2, struct.pack("<I", number))

    async def streams(self):
        a = await self.call(STREAMING, 3)
        a.u8(), a.text()
        return [{"id": a.u32(), "path": a.text(), "size": a.u32(), "sent": a.u64(), "is_being_fetched": bool(a.u8()), "is_mine": bool(a.u8())} for _ in range(a.u8())]

    # ---- Wi-Fi, settings, gadgets, firmware ----

    async def networks(self):
        a = await self.call(WIFI, 2)
        return [{"name": a.text(), "has_password": bool(a.u8()), "priority": a.i8(), "address_rule": a.u8(), "is_hidden": bool(a.u8()),
                 "trouble": a.u8(), "failures": a.u8()} for _ in range(a.u8())]

    async def save_network(self, name, password, priority=0, rule=255, is_hidden=False):
        await self.call(WIFI, 3, text(name) + bytes([password is not None]) + text(password or "") + struct.pack("<bBB", priority, rule, is_hidden))

    async def remove_network(self, name): await self.call(WIFI, 4, text(name))
    async def connect_wifi(self): await self.call(WIFI, 6)

    async def scan(self):
        a = await self.call(WIFI, 5)
        return [{"name": a.text(), "signal": a.i8(), "channel": a.u8(), "is_open": bool(a.u8()), "is_saved": bool(a.u8())} for _ in range(a.u8())]

    async def settings(self):
        start, found = 0, []
        while True:
            a = await self.call(SETTINGS, 1, bytes([start]))
            start = a.u8()
            for _ in range(a.u8()):
                found.append({"key": a.text(), "type": a.u8(), "value": a.text(), "lowest": a.u32(), "highest": a.u32()})
            if start == 0:
                return found

    async def set(self, key, value): await self.call(SETTINGS, 3, text(key) + text(value))

    async def gadgets(self):
        a = await self.call(GADGETS, 1)
        return [{"id": a.u8(), "name": a.text(), "kind": a.text(), "access": ["visitor", "gadget", "owner"][a.u8()], "last_seen": a.u32(),
                 "is_connected": bool(a.u8()), "is_this": bool(a.u8())} for _ in range(a.u8())]

    async def update(self, image, progress=None):
        a = await self.call(FIRMWARE, 2, struct.pack("<I", len(image)) + hashlib.sha256(image).digest(), limit=60)
        start = a.u32()
        for at in range(start, len(image), PIECE):
            await self.call(FIRMWARE, 3, struct.pack("<I", at) + image[at:at + PIECE], limit=60)
            if progress:
                progress(min(at + PIECE, len(image)), len(image))
        await self.call(FIRMWARE, 4, limit=60)
        return start


# ---- From here on: the command line, over the computer's own Bluetooth ----


class BleakLink:
    def __init__(self, client):
        self.client = client
        self.request = client.services.get_characteristic(REQUEST)
        self.on_frame = None

    def longest_frame(self):
        return min(self.request.max_write_without_response_size, 512)

    async def send(self, frame):
        await self.client.write_gatt_char(self.request, frame, response=False)


def show_progress(done, total):
    print(f"\r{done:>12,} of {total:,} bytes", end="", file=sys.stderr, flush=True)


def measure(url):
    """Fetches a stream and says how fast it came."""
    size, started, shown = 0, time.monotonic(), 0
    with urllib.request.build_opener(urllib.request.ProxyHandler({})).open(url, timeout=10) as answer:
        total = int(answer.headers["Content-Length"])
        while data := answer.read(16384):
            size += len(data)
            if time.monotonic() - shown > 0.2:
                shown = time.monotonic()
                show_progress(size, total)
    seconds = time.monotonic() - started
    print(f"\n{size:,} bytes in {seconds:.1f} s: {size / 1000 / seconds:,.0f} KB/s. Uncompressed CD sound needs 176 KB/s.")


async def run(arguments):
    if arguments.command == "speed":
        return measure(*arguments.arguments)
    try:
        from bleak import BleakClient, BleakScanner
    except ImportError:
        sys.exit("This needs the package bleak:  pip install bleak")

    print("Looking for the server ...", file=sys.stderr)
    found = await BleakScanner.discover(timeout=arguments.seconds, return_adv=True, service_uuids=[SERVICE])
    if arguments.command == "find" or not found:
        for device, advertisement in found.values():
            extra = advertisement.manufacturer_data.get(0xFFFF, b"\0")
            print(f"{device.address}  {advertisement.local_name or 'Server'}  {advertisement.rssi} dBm{'  open for pairing' if extra[0] & 1 else ''}")
        return 0 if found else sys.exit("Nothing found. A sleeping server calls every few seconds; a touch on its button wakes it.")
    device = next((device for device, _ in found.values() if arguments.address in (None, device.address)), None)
    if not device:
        sys.exit("That server was not found.")

    server = None
    async with BleakClient(device, disconnected_callback=lambda _: server and server.lost()) as client:
        link = BleakLink(client)
        server = Client(link)
        try:
            await client.read_gatt_char(TRUST)  # Has the system encrypt the connection, or pair if it can.
        except Exception:
            print("Not paired: only the time can be read. Pair the server in the computer's Bluetooth settings.", file=sys.stderr)
        await client.start_notify(RESPONSE, lambda _, frame: link.on_frame(frame))
        await server.hello(arguments.name)
        await COMMANDS[arguments.command][0](server, *arguments.arguments)


async def do_info(server):
    for key, value in (await server.info()).items():
        print(f"{key:20} {value}")


async def do_ls(server, path="/"):
    for entry in sorted(await server.list(path), key=lambda entry: (not entry["is_folder"], entry["name"].lower())):
        when = datetime.datetime.fromtimestamp(entry["modified"]).strftime("%Y-%m-%d %H:%M") if entry["modified"] else ""
        print(f"{'' if entry['is_folder'] else format(entry['size'], ','):>14}  {when:16}  {entry['name']}{'/' if entry['is_folder'] else ''}")


async def do_get(server, source, target=None):
    target = target or source.rsplit("/", 1)[-1]
    if os.path.exists(target):
        sys.exit(f"{target} exists already.")
    crc = 0

    def write(data):
        nonlocal crc
        crc = zlib.crc32(data, crc)
        file.write(data)

    with open(target + ".part", "wb") as file:
        await server.download(source, write, progress=show_progress)
    if crc != await server.checksum(source):
        sys.exit("\nThe checksums differ; the file was not kept.")
    os.replace(target + ".part", target)
    print(file=sys.stderr)


async def do_put(server, source, target=None, *flags):
    with open(source, "rb") as file:
        data = file.read()
    await server.upload(target or "/" + os.path.basename(source), data, MAKE_FOLDERS | (OVERWRITE if "overwrite" in flags else 0),
                        int(os.path.getmtime(source)) & NEVER, show_progress)
    print(file=sys.stderr)


async def do_rm(server, path): await server.delete(path)
async def do_mkdir(server, path): await server.make_folder(path)
async def do_rmdir(server, path, *flags): await server.remove_folder(path, RECURSIVE if "everything" in flags else 0)
async def do_mv(server, source, target): await server.move(source, target)
async def do_cp(server, source, target): await server.copy(source, target, progress=show_progress)


async def do_stream(server, path, *how):
    stream = await server.open_stream(path, "shared" in how)
    print(f"Wi-Fi     {stream['network']}")
    if stream["password"]:
        print(f"Password  {stream['password']}")
    print(f"Address   {stream['url']}\nNumber    {stream['id']}")
    print(f"Join that network and open the address in a player within {stream['idle_seconds']} seconds.", file=sys.stderr)


async def do_streams(server, action="list", number=None):
    if action == "close":
        return await server.close_stream(int(number))
    for stream in await server.streams():
        print(f"{stream['id']:>4}  {stream['sent'] // 1000:>9,} KB sent  {stream['path']}{'  being fetched' if stream['is_being_fetched'] else ''}")


async def do_time(server, *action):
    if action == ("set",):
        await server.set_time(time.time())
    utc, state, error = await server.get_time()
    print(f"{datetime.datetime.fromtimestamp(utc):%Y-%m-%d %H:%M:%S.%f}, {state}, at most {error} ms off; this computer differs by {(utc - time.time()) * 1000:.0f} ms")


async def do_wifi(server, action="list", *words):
    if action == "add":
        import getpass
        await server.save_network(words[0], getpass.getpass("Password: "), int(words[1]) if len(words) > 1 else 0)
    elif action == "remove":
        await server.remove_network(words[0])
    elif action == "connect":
        await server.connect_wifi()
    elif action == "scan":
        for network in await server.scan():
            print(f"{network['signal']:>5} dBm  {'open  ' if network['is_open'] else '      '}{'saved ' if network['is_saved'] else '      '}{network['name']}")
    else:
        for network in await server.networks():
            trouble = f"  {network['failures']} failures" if network["failures"] else ""
            print(f"{network['priority']:>4}  {network['name']}{'' if network['has_password'] else '  (open)'}{trouble}")


async def do_settings(server, key=None, value=None):
    if value is not None:
        return await server.set(key, value)
    for item in await server.settings():
        if key in (None, item["key"]):
            print(f"{item['key']:18} {item['value'] or '-':24} {'on or off' if item['type'] == 1 else str(item['lowest']) + ' to ' + str(item['highest']) + (' characters' if item['type'] == 2 else '')}")


async def do_gadgets(server):
    for gadget in await server.gadgets():
        print(f"{gadget['id']:>3}  {gadget['access']:8} {gadget['name']} {gadget['kind']}{'  connected' if gadget['is_connected'] else ''}{'  (this computer)' if gadget['is_this'] else ''}")


async def do_log(server): print(await server.log())


async def do_update(server, path):
    with open(path, "rb") as file:
        image = file.read()
    await server.update(image, show_progress)
    print("\nDone. The server is starting the new firmware.", file=sys.stderr)


COMMANDS = {
    "find": (None, "lists the servers in reach"),
    "info": (do_info, "how the server is doing"),
    "ls": (do_ls, "[folder]"),
    "get": (do_get, "<file on the server> [file here]"),
    "put": (do_put, "<file here> [file on the server] [overwrite]"),
    "rm": (do_rm, "<file>"),
    "mkdir": (do_mkdir, "<folder>"),
    "rmdir": (do_rmdir, "<folder> [everything]"),
    "mv": (do_mv, "<from> <to>"),
    "cp": (do_cp, "<from> <to>"),
    "stream": (do_stream, "<sound or video file> [shared]: for a player, over Wi-Fi"),
    "streams": (do_streams, "[list | close <number>]"),
    "speed": (None, "<address of a stream>: fetches it all and says how fast it came; needs no Bluetooth"),
    "time": (do_time, "[set]"),
    "wifi": (do_wifi, "[list | add <name> [priority] | remove <name> | scan | connect]"),
    "settings": (do_settings, "[key [value]]"),
    "gadgets": (do_gadgets, "who is trusted"),
    "log": (do_log, "the latest log lines"),
    "update": (do_update, "<firmware.bin>, after holding the server's button for two seconds"),
}


def main():
    parser = argparse.ArgumentParser(description="Talks to a Server 5.0 over Bluetooth.", formatter_class=argparse.RawDescriptionHelpFormatter,
                                     epilog="commands:\n" + "\n".join(f"  {name:10} {entry[1]}" for name, entry in COMMANDS.items()))
    parser.add_argument("command", choices=COMMANDS)
    parser.add_argument("arguments", nargs="*")
    parser.add_argument("--address", help="if more than one server is near")
    parser.add_argument("--name", default="Computer", help="by which the server knows this computer")
    parser.add_argument("--seconds", type=float, default=22, help="how long to look for the server")
    arguments = parser.parse_args()
    try:
        asyncio.run(run(arguments))
    except (ServerError, LinkLost, OSError) as error:
        sys.exit(f"\n{error}")


if __name__ == "__main__":
    main()
