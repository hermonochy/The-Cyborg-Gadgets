# Using the server from another gadget

`client/CyborgServerClient` is an Arduino library for every ESP32 whose Bluetooth stack is NimBLE: ESP32-C3, S3, C6 and their relatives with core 3.3 or later. The first ESP32 and cores before 3.3 use another stack, and the library refuses to compile there. It needs nothing else.

Copy the folder `CyborgServerClient` into the `libraries` folder of your sketchbook (*File > Preferences* shows where that is) and restart the IDE. Four examples come with it: **FirstSteps**, **Logger** (measures without a pause and delivers when the server is near), **FileManager** (all file operations from the serial monitor, with a speed test) and **MusicPlayer** (WAV files from the server to an I2S amplifier, over Wi-Fi).

## In short

```cpp
#include <CyborgServerClient.h>

cyborg::NimbleLink radio;
cyborg::ServerClient server(radio);

void setup() {
  Serial.begin(115200);
  cyborg::ConnectOptions options;
  options.gadgetName = "Watch 5.2";
  options.pairingCode = 123456;  // Only for the first time.
  if (server.connect(options) != cyborg::Status::Ok) {
    Serial.println(server.lastError().c_str());
    return;
  }

  cyborg::ServerTime now;
  if (server.getTime(now) == cyborg::Status::Ok) Serial.println(static_cast<uint32_t>(now.utcUs / 1000000));

  server.writeFile("/Notes/hello.txt", "Hello", cyborg::overwrite | cyborg::makeFolders);
  std::string text;
  server.readFile("/Notes/hello.txt", text);
  server.disconnect();
}

void loop() {}
```

Every call waits for its answer and returns a `cyborg::Status`; `lastError()` explains the last failure in words. Use one `ServerClient` from one task only. If waiting would disturb the display, give it a task of its own with 8 KB of stack.

## Connecting

- **The first time** the server must be open for pairing: hold its button for two seconds, or it does not know any gadget yet. `pairingCode` is what it prints after `code` on the serial port. Later connections need no code; leaving it in does no harm.
- Without a code and without an earlier pairing the gadget is a **visitor**, who can ask for the time and nothing else. `server.server().access` tells.
- `connect()` looks for up to 25 s (`findMs`), because a server at rest calls only every 5 to 20 s.
- The server ends a connection after a minute without requests, so that it can sleep. The next call then connects again by itself. **If power matters, connect, do everything at once, and `disconnect()`.** `radio.end()` switches Bluetooth off altogether.
- With `LinkLost` nobody knows whether the server has still carried out the last request. Reading, `writeFile` with `overwrite`, and transfers can simply be repeated; look before repeating `appendFile`, `move` or `rename`.
- `NimbleLink::forgetServers()` helps if the server has forgotten this gadget. Pair again afterwards.

## Time

`getTime()` already takes the way of the answer into account. Look at `state`: `Valid`, `Uncertain` (the server slept long without a network; `errorMs` says how far it may be off), and `TimeInvalid` as the result if it does not know the time at all. A gadget that has a real-time clock can give the time to the server with `setTime()`, if it is an owner.

## Files

Small ones in one call: `readFile`, `writeFile`, `appendFile`. For large ones there are three ways, none of which holds the file in memory:

```cpp
// 1. Whole files. Both go on by themselves after a lost connection, and check what has arrived.
server.download("/Documents/map.bin",
                [&](const uint8_t* data, size_t length) { return local.write(data, length) == length; },
                [](uint64_t done, uint64_t total) { showBar(done, total); });

server.upload("/Pictures/view.jpg", local.size(),
              [&](uint32_t offset, uint8_t* buffer, size_t length) { return local.seek(offset) ? local.read(buffer, length) : 0; },
              cyborg::overwrite, nullptr, local.getLastWrite());

// 2. Piece by piece.
cyborg::RemoteFile file;
if (server.open("/Documents/book.txt", cyborg::link::OpenMode::Read, file) == cyborg::Status::Ok) {
  char page[512];
  file.seek(40960);
  const size_t got = file.read(page, sizeof(page));
}

// 3. As any other file system of the Arduino core.
fs::FS card = cyborg::remoteFileSystem(server);
File log = card.open("/Logs/today.txt", FILE_APPEND);
```

The last argument of `upload` is a mark: the time of the last change, a version, anything that is different when the contents are. Only with the same mark, size and path is an interrupted upload continued, even after a restart of the gadget.

`cancelTransfer()`, called from inside of one of the functions above, stops a transfer.

A file that is being written becomes visible only when it is complete. Existing files are never replaced without `overwrite`.

## Sound and video

These come over Wi-Fi while they play. All the rest stays on Bluetooth, which also gets the address of the stream:

```cpp
#include <CyborgServerStreaming.h>  // Instead of CyborgServerClient.h. Brings Wi-Fi along.

cyborg::WifiLink wifi;
cyborg::MediaStream song(wifi);

cyborg::StreamAddress address;
if (server.openStream("/Music/song.mp3", address) == cyborg::Status::Ok) {
  radio.end();                 // Or server.disconnectForNow(). Leaves the radio, and some memory, to Wi-Fi.
  if (song.begin(address) == cyborg::Status::Ok) {
    while (!song.isOver()) {
      const size_t length = song.readBytes(buffer, sizeof(buffer));
      decode(buffer, length);
    }
  }
  song.end();                  // Closes the stream on the server.
}
wifi.leave();                  // After the last title. The next one within ten seconds uses the same network.
```

- `MediaStream` is a `Stream` of the Arduino core, which most decoders accept. `seek()`, `position()`, `size()` and `type()` are there as well. A lost connection is renewed at the same place; only after 20 s without one does `isOver()` become true and `status()` say `LinkLost`. `NotFound` means that the server has closed the stream, so open it again.
- Its buffer, 32 KB unless the constructor is told otherwise, is filled during each call. Ask for small pieces and often, from a task that does nothing slow in between. `available()` may be 0 for a moment; only `isOver()` is the end.
- Players that take an address get `address.url()`. They have to join the network themselves, or let `wifi.join(address.networkName, address.password)` do it.
- `openStream(path, address, cyborg::link::StreamNetwork::Shared)` uses a network that the server has saved. The gadget has to be in it on its own.
- A program with its own control over Wi-Fi joins by itself and takes `TcpLink` from `TcpLink.h` instead of `WifiLink`. That also leaves the Wi-Fi library out.
- `closeStream()` and `listStreams()` are for gadgets that stay on Bluetooth.

On an ESP32-C3 there is not much memory for Bluetooth, Wi-Fi and a decoder at the same time. `radio.end()` before `begin()` helps most; the next request starts Bluetooth again.

## Everything else

`listDirectory`, `stat`, `exists`, `rename`, `move`, `copy`, `deleteFile`, `makeDirectory`, `removeDirectory`, `getSpace`, `checksum`, `sha256`; `listServices`, `describeService`, `getReport`; `listNetworks`, `saveNetwork`, `changeNetwork`, `removeNetwork`, `scanNetworks`; `listSettings`, `changeSetting`; `listGadgets`, `openPairing`, `setAccess`, `forgetGadget`; `openStream`, `closeStream`, `listStreams`; `updateFirmware`. `src/ServerClient.h` has a line for each.

`call()` reaches any service, also one that you have added to the server. `listenTo()` hands over events during calls and `poll()`; a gadget that listens keeps its connection, and with it the server awake.

## Memory and speed

A connected `ServerClient` needs 5 KB, `NimbleLink` 7 KB, an open file 2 KB, and the Bluetooth stack what it always needs. A program that has switched it off gets that back with `end()`.

The speed depends on distance and on what the chip of the gadget can do. FileManager measures it with `speed`.

## In the existing watches

**Watch 5.0 to 5.2 and similar sketches.** Add the library, connect when the user opens the app that needs the server, and disconnect when it closes. Watch out for `WiFi` running at the same time: both share one antenna, and on an ESP32-C3 there is little memory for both.

**CyborgOS.** The library uses the Bluetooth stack that CyborgOS has already started. Two things to know:

- CyborgOS changes its Bluetooth address to be harder to follow. A server recognises a paired gadget by its address, so after a change the watch would be a stranger. Before connecting to the server it has to go back to the address with which it was paired, for example its own from the factory, or one kept for this purpose.
- The calls wait. In CyborgOS they belong into a task of their own, as its mail does it, with the results posted to the interface.
- For music, CyborgOS has its own control over Wi-Fi. `TcpLink` fits beside it, once it has joined the network from `openStream()`.

This has not been built into CyborgOS; the library has only been tried beside `BLEDevice`, which CyborgOS uses.

**Other processors or languages.** `ServerClient` does not know Bluetooth. Give it another `ClientLink` with nine small functions, and it runs elsewhere; the tests do that. Without the library, [PROTOCOL.md](PROTOCOL.md) is enough; `tools/cyborg_server.py` shows it in 300 lines of Python.
