# The protocol, version 1

How gadgets talk to Server 5.0. [client/CyborgServerClient](../client/CyborgServerClient) speaks it already; this page is for everything else. The definitions are in `src/link`, which the server and the library share.

All numbers are little-endian. `u8`, `u16`, `u32`, `u64` are unsigned, `i8` and `i64` signed. **`text`** is one byte with the length and as many bytes of UTF-8, 255 at most. Times are UTC: seconds since 1970 as `u32` (0: unknown), or microseconds as `i64`. "Never" is 0xFFFFFFFF.

## Finding the server

The server calls ("advertises") as a connectable peripheral, for a third of a second every 5 to 20 seconds while it is quiet, so listen without a break for 25 seconds.

| In the call | |
|---|---|
| flags | general discoverable, no classic Bluetooth |
| 128-bit service | `7c0f5e10-3b1d-4c6e-9a52-c1b06e000100` |
| manufacturer data, company 0xFFFF | `u8` state, `u32` the lower half of the server's number |
| in the scan response: name | as in the settings |

Bits of the state: 1 open for pairing, 2 the time is valid, 4 the card is ready, 8 knows no gadget yet, 16 maintenance.

A gadget that prefers to be found can call with the service `7c0f5e10-3b1d-4c6e-9a52-c1b06e000110`. When the server hears that, it stays awake and calls more often for half a minute. It does not connect by itself.

## The service

| Characteristic | | |
|---|---|---|
| `…c1b06e000101` | read | who this is, for everybody: `u8` oldest version, `u8` newest version, `u64` number of the server, `u8` state as above, `text` name |
| `…c1b06e000102` | write, write without response | frames to the server |
| `…c1b06e000103` | notify | frames from the server |
| `…c1b06e000104` | read, encrypted and authenticated | `u8` access level. Reading it makes a phone or a computer start the pairing |

**Pairing.** LE Secure Connections with a passkey: the server has a display (its owner knows the code), the gadget a keyboard. Bonding is required. The server accepts a new gadget only while it is open, and ends connections that fail. After that, encrypt each new connection with the stored key *before* the first request.

**After connecting:** negotiate the MTU (the server takes up to 517), subscribe to the notifications, encrypt, and send HELLO. The server closes connections that make no request: after 20 s without pairing (three minutes while it is open for pairing), after `ble.idle` seconds (60) with it, never while the gadget listens for events.

## Frames

One write or notification carries one frame: one byte, then up to MTU − 4 bytes of a message, 511 at most.

| Bits | |
|---|---|
| 7 | first frame of a message |
| 6 | last frame |
| 5 to 0 | counts all frames of this direction, from 0 for each connection, modulo 64 |

Messages follow each other; their frames are never mixed. A gap in the count, or a first frame inside of a message, means that something is lost. Whoever notices ends the connection, and both begin anew.

## Messages

| At | | |
|---|---|---|
| 0 | `u8` | version: 1 |
| 1 | `u8` | kind: 1 request, 2 response, 3 event, 4 cancel |
| 2 | `u16` | id. The gadget chooses it, the response repeats it |
| 4 | `u8` | service |
| 5 | `u8` | operation, or number of the event |
| 6 | `u8` | status. 0 in requests |
| 7 | `u8` | 0 |
| 8 | `u16` | length of the payload, 2112 at most |
| 10 | | payload |
| end | `u32` | CRC-32 (as in ZIP and PNG) of everything before |

- Up to **three** requests may be under way at a time. A fourth is answered with Busy.
- Every request gets exactly one final response. Before it there may be any number with the status Progress; their payload is `u64` done, `u64` total.
- Responses to different requests may arrive in another order.
- If the status is anything but Ok or Progress, the payload is a `text` for people. It may be missing.
- **Cancel** has the id of a request and no payload. If the request was still waiting or running, its final response has the status Cancelled.
- A damaged request is answered with "damaged" and was not carried out.
- Fields may be added at the end of any payload. Ignore what you do not know.

### Status

| | | | |
|---|---|---|---|
| 0 | Ok | 40 | not found (also: the folder for a new file) |
| 1 | progress | 41 | exists already |
| 16 | version not supported | 42 | no usable card |
| 17 | unknown service | 43 | card full |
| 18 | unknown operation | 44 | card has an error |
| 19 | invalid request | 45 | not a valid path |
| 20 | arrived damaged | 46 | in use by another gadget |
| 21 | not allowed: only for the owner | 47 | is not a folder |
| 22 | not paired | 48 | is a folder |
| 23 | busy; try again later | 49 | folder is not empty |
| 24 | too large | 50 | not open (any more) |
| 25 | cancelled | 51 | transfer interrupted |
| 26 | no answer in time | 52 | wrong checksum |
| 27 | internal error | 60 | time not known or not plausible |
| | | 70 | Wi-Fi not available |
| | | 80, 81 | firmware rejected; updates locked |

200 and above are used by the library for its own findings and never sent.

## Requests

*Who*: V visitors too, G paired gadgets, O owners only. `→` is the payload of the request, `←` that of the response. "–" is empty.

### 1 System

| | | Who | |
|---|---|---|---|
| 1 | HELLO | V | → `u8` oldest, `u8` newest version of the gadget, `text` its name, `text` its kind<br>← `u8` version, `u16` longest payload, `u8` requests at a time, `u8` access (0 visitor, 1 gadget, 2 owner), `u64` number of the server, `text` name, `u8` state of the time, `u8` state as in the call |
| 2 | SERVICES | V | → –<br>← `u8` count, for each: `u8` number, `u8` version, `u8` operations, `text` name |
| 3 | DESCRIBE | V | → `u8` service<br>← `u8` number, `u8` version, `text` name, `text` capabilities, `u8` count, for each operation: `u8` number, `u8` access, `text` name |
| 4 | INFO | G | → –<br>← see below |
| 5 | ECHO | G | → anything ← the same |
| 6 | LISTEN | G | → `u8` count, as many `u8` services whose events are wanted. Replaces the earlier list ← – |
| 7 | DISCOVER | G | → – ← –. The same as a short touch |
| 8 | NEARBY | G | → –<br>← `u8` count, for each gadget heard: 6 bytes address, `u8` type (0 public, 1 random), `text` name, `i8` dBm, `u8` looks for a server, `u32` seconds ago |
| 9 | RESTART | O | → – ← –, then the connection ends |
| 10 | LOG | O | → `u32` start ← the latest lines from there on, plain text |

INFO: `text` name, `text` firmware, `u8` protocol, `u64` number, `u32` uptime in s, `u8` reason of the last start (0 power, 1 timer, 2 button, 3 restart, 4 crash, 5 low voltage), `u32` crashes, `u32` free memory, `u32` lowest ever, `u32` largest piece, `u8` card (0 missing, 1 ready, 2 unreadable, 3 failing), `u64` size, `u64` free, `u8` Wi-Fi state (0 off, 1 scanning, 2 joining, 3 waiting for an address, 4 online, 5 pausing, 6 has a network of its own open), `u8` last trouble, `text` network, `u8` connections, `u8` power state, `u8` state of the time, `i64` last synchronisation in s, `u16` battery in mV (0: cannot be measured), `u32` light sleeps, `u32` deep sleeps, `u32` seconds slept, `text` last error.

Troubles with Wi-Fi: 0 none, 1 not in reach, 2 wrong password, 3 authentication failed, 4 no answer from the access point, 5 no address, 6 connection lost, 7 refused, 8 no internet, 9 driver. Power states: 0 starting, 1 idle, 2 looking around, 3 connected, 4 working, 5 transferring, 6 online, 7 light sleep, 8 deep sleep, 9 maintenance, 10 updating, 11 streaming.

### 2 Time

| | | Who | |
|---|---|---|---|
| 1 | GET | V | → `u64` anything, best the gadget's own clock<br>← `u64` the same, `i64` UTC in µs, `u8` state (0 unknown, 1 valid, 2 uncertain), `u8` source (0 none, 1 network, 2 gadget), `u32` seconds since the last synchronisation, `u32` how many ms it may be off |
| 2 | SET | O | → `i64` UTC in µs ← – |
| 3 | SYNC | G | → – ← –. Goes online for it; the result comes as an event |

When the answer arrives, add half of the time since the request was sent. If the state is 0, the UTC is 0 too: use another source.

### 3 Files

Paths begin with `/` and have 255 bytes at most. Upper and lower case do not matter for finding a file. Not allowed are `"*:<>?|\`, control characters, `.` and `..`, and names that end with a dot or a blank. `/CYBORG.SYS` belongs to the server.

Flags: 1 overwrite, 2 create missing folders, 4 continue an upload, 8 with everything in it.

| | | Who | |
|---|---|---|---|
| 1 | LIST | G | → `text` folder, `u32` start (0), `u8` most entries (0: as many as fit)<br>← `u32` next start (0: that was all), `u8` count, for each: `u8` type (1 file, 2 folder), `u8` attributes, `u32` size, `u32` time, `text` name |
| 2 | STAT | G | → `text` path ← `u8` type, `u8` attributes (1 read-only, 2 hidden, 4 system), `u32` size, `u32` time, `u8` in use |
| 3 | EXISTS | G | → `text` path ← `u8` type, 0 if there is nothing |
| 4 | READ | G | → `text` path, `u32` offset, `u16` length, 2048 at most ← `u32` size of the file, the bytes |
| 5 | WRITE | G | → `text` path, `u8` flags, the whole contents ← `u32` size |
| 6 | APPEND | G | → `text` path, `u8` flags, bytes. Creates the file if necessary ← `u32` new size |
| 7 | CREATE | G | → `text` path, `u8` flags ← –. An empty file; fails if there is one |
| 8 | DELETE | G | → `text` file ← – |
| 9 | MKDIR | G | → `text` folder, `u8` flags ← –. With flag 2 no error if it exists |
| 10 | RMDIR | G | → `text` folder, `u8` flags ← –. With flag 8 it may be full |
| 11 | RENAME | G | → `text` path, `text` new name, without folder ← – |
| 12 | MOVE | G | → `text` from, `text` to, `u8` flags ← – |
| 13 | COPY | G | → `text` from, `text` to, `u8` flags ← –. Files or whole folders; reports progress |
| 14 | SPACE | G | → – ← `u8` card as in INFO, `u64` size, `u64` free |
| 15 | OPEN | G | → `text` path, `u8` 0 read, 1 write, 2 append, `u8` flags, `u32` size if known, else never, `u32` mark<br>← `u8` handle, `u32` position, `u32` size, `u32` time |
| 16 | PULL | G | → `u8` handle, `u32` offset, `u16` length, 2048 at most ← `u32` offset, the bytes; fewer only at the end |
| 17 | PUSH | G | → `u8` handle, `u32` offset, bytes. Offsets must follow each other ← `u32` new position |
| 18 | CLOSE | G | → `u8` handle, `u8` 0 finish, 1 abandon, 2 keep for later, `u8` 1 if the CRC-32 counts, `u32` CRC-32 of the whole file ← `u32` size, `u32` CRC-32 |
| 19 | CHECKSUM | G | → `text` path, `u8` 0 CRC-32, 1 SHA-256 ← `u32` size, `u32` or 32 bytes |
| 20 | MOUNT | G | → – ← `u8` card. Tries the card again |

**A download:** OPEN for reading, PULL as often as necessary with up to three under way, CLOSE. Compare with CHECKSUM if it matters. After a lost connection open again, look whether size and time are the same, and go on at the old offset.

**An upload:** OPEN for writing with the size, PUSH, and CLOSE with the CRC-32. The bytes first go to a file out of sight. At CLOSE the server reads them back from the card, compares the CRC-32, and only then puts the file in its place. Until then an existing file of that name stays as it is. After a lost connection, OPEN with flag 4 and the *same* path, size and mark: the answer says from which position to go on. The mark is up to the gadget; it changes when the contents do. Unfinished uploads are kept for a week.

While a file is open for reading, nobody can change it; while it is written, nobody can open it. Each gadget's files are closed when it leaves. Files that nobody touches for ten minutes are closed too, if their place is needed.

### 4 Wi-Fi

| | | Who | |
|---|---|---|---|
| 1 | STATUS | G | → – ← `u8` state, `u8` last trouble, `text` network, `text` IP address, `i8` dBm |
| 2 | NETWORKS | G | → –<br>← `u8` count, for each: `text` name, `u8` has a password, `i8` priority, `u8` address rule, `u8` hidden, `u8` last trouble, `u8` failures in a row |
| 3 | SAVE | O | → `text` name, `u8` 1 if the password counts, 0 to keep the old one, `text` password, `i8` priority, `u8` address rule (0 to 3, 255 as in the settings), `u8` hidden ← – |
| 4 | REMOVE | O | → `text` name ← – |
| 5 | SCAN | G | → – ← `u8` count, for each: `text` name, `i8` dBm, `u8` channel, `u8` open, `u8` saved. Takes a few seconds |
| 6 | CONNECT | G | → – ← –. Goes online once; the result comes as an event |
| 7 | DISCONNECT | O | → – ← – |

No request returns the password of a saved network.

### 5 Firmware

| | | Who | |
|---|---|---|---|
| 1 | INFO | G | → –<br>← `text` version, `text` half it runs from, `u8` still on trial, `u32` largest size, `u8` an update is under way, `u32` position, `u32` size |
| 2 | BEGIN | O | → `u32` size, 32 bytes SHA-256 ← `u32` position. Not 0 if the same image was under way before |
| 3 | PUSH | O | → `u32` offset, bytes ← `u32` position |
| 4 | FINISH | O | → – ← –, then the server restarts |
| 5 | ABANDON | O | → – ← – |
| 6 | INSTALL | O | → `text` path of an image on the card, 32 bytes SHA-256 ← –, reports progress, then the server restarts |

BEGIN and INSTALL need a long touch first, unless `update.button` is off.

### 6 Settings

An entry is `text` key, `u8` type (0 number, 1 switch, 2 text), `text` value, `u32` lowest, `u32` highest; for texts the last two are lengths.

| | | Who | |
|---|---|---|---|
| 1 | LIST | G | → `u8` start (0) ← `u8` next start (0: that was all), `u8` count, entries |
| 2 | GET | G | → `text` key ← entry |
| 3 | SET | O | → `text` key, `text` value ← entry |
| 4 | RESET | O | → – ← `u8` 1. Networks and gadgets stay |

### 7 Gadgets

| | | Who | |
|---|---|---|---|
| 1 | LIST | G | → –<br>← `u8` count, for each: `u8` number, `text` name, `text` kind, `u8` access, `u32` last seen, `u8` connected, `u8` is the one that asks |
| 2 | ACCESS | O | → `u8` number, `u8` 1 gadget or 2 owner ← – |
| 3 | FORGET | O | → `u8` number ← –. Its connection ends |
| 4 | PAIR | O | → `u16` seconds, 600 at most ← `u32` the code. Opens the server for pairing |
| 5 | CODE | O | → – ← `u32` the code |
| 6 | SETCODE | O | → `u32` 100000 to 999999 ← – |

### 8 Streaming

For sound and video only; recognised by the ending of the name. Everything else is an invalid request here.

| | | Who | |
|---|---|---|---|
| 1 | OPEN | G | → `text` path, `u8` 0 own network, 1 saved one<br>← `u32` id, `u8` network as above, `text` its name, `text` password (empty for a saved one), `text` IP address, `u16` port, `text` target, `text` media type, `u32` size, `u16` seconds until an unused stream ends. May take up to a minute in a saved network, and reports progress meanwhile |
| 2 | CLOSE | G | → `u32` id ← –. Only the gadget that has opened it, or an owner |
| 3 | LIST | G | → –<br>← `u8` network, `text` its name, `u8` count, for each: `u32` id, `text` path, `u32` size, `u64` bytes sent, `u8` being fetched, `u8` opened by the one that asks |

OPEN for a file that this gadget has open already returns the same stream. The answer is "in use" while another gadget streams over the other kind of network, and "Wi-Fi not available" with the reason in words if the network does not come about.

The address is `http://<IP address>:<port><target>`. Join the network, then speak HTTP/1.1:

- **GET** with or without `Range: bytes=a-b`, `a-` or `-n`. The answer is 200, 206, or 416 for a place behind the end. Each answer ends the connection.
- **HEAD** is GET without the contents.
- **DELETE** closes the stream, as CLOSE does, for gadgets that have left Bluetooth. The answer is 204.
- 404: no such stream, or no longer. 503: two streams are running already, or memory or the card is short; try again.

A new GET for the same stream ends the one before, so to jump to another place just ask for it. A connection without a complete request is closed after 5 s. A stream ends when neither it nor another one of the same gadget has been fetched for the time given in OPEN, when the card fails, or when its network is gone for good; not when the gadget leaves Bluetooth. The server keeps its network for ten more seconds after the last stream, so the next title can use it without joining again.

## Events

Kind 3, id 0, for gadgets that asked with LISTEN. An event can be left out when the server has a lot to do, so take it as a hint and ask for what matters.

| Service | Event | Payload |
|---|---|---|
| 1 System | 1 power state changed | `u8` state |
| 2 Time | 1 the clock was set | `i64` UTC in µs, `u8` state, `u8` source |
| 3 Files | 1 card came or went | `u8` card |
| 4 Wi-Fi | 1 state changed | as STATUS |
| 8 Streaming | 1 a stream has ended | `u32` id, `u8` status: 0 closed, 26 not used any more, 42 or 44 card, 70 network, others as they are |

## An example

A gadget asks for the time. The payload is 8 bytes of its own clock; id 7; the fifth message of this connection.

```
write  C4  01 01 07 00  02 01 00 00  08 00  E8 03 00 00 00 00 00 00  <CRC-32>
```

`C4`: first and last frame, count 4. Version 1, request, id 7, service 2, operation 1, status 0, 0, length 8.

## Versions

HELLO tells the server which versions the gadget speaks, and the answer says which one is used from then on. Version 1 will not change in ways that an old gadget could stumble over: new operations and services get new numbers, new fields go to the end. Anything else would be version 2.
