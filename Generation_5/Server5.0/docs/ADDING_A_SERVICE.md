# Adding a service

A service answers requests on one subject. It gets a number, a name and a table of operations. Everything else is there already: messages of any size, encryption, access levels, several gadgets at once, the list of services that gadgets can ask for, and a library function that calls it. Neither the protocol nor the library changes.

As an example, a noticeboard: gadgets leave a line of text that all others can read.

`src/services/NoticeService.h`

```cpp
#pragma once

#include <string>

#include "../server/Desk.h"

namespace cyborg {

class NoticeService : public Service {
 public:
  explicit NoticeService(Desk& desk) : Service(128, 1, "Noticeboard", "single-line events"), desk(desk) {}

  std::span<const Operation> operations() const override {
    static constexpr Operation table[] = {
        {1, "READ", link::Access::Gadget, calls<&NoticeService::read>},
        {2, "WRITE", link::Access::Owner, calls<&NoticeService::write>},
    };
    return table;
  }

 private:
  void read(Call& call) { call.out.text(notice); }

  void write(Call& call) {
    const std::string_view text = call.in.text();
    if (!call.isComplete()) return;
    if (text.empty()) return call.fail(link::Status::InvalidRequest, "Nothing to write");
    notice = text;
    desk.announce(id, 1, [this](link::ByteWriter& out) { out.text(notice); });
  }

  Desk& desk;
  std::string notice = "Welcome";
};

}  // namespace cyborg
```

In `Server5.0.ino`:

```cpp
#include "src/services/NoticeService.h"

// in setup(), before server().begin():
static cyborg::NoticeService notices(server().desk);
server().add(notices);
```

A gadget:

```cpp
std::string notice;
server.call(128, 2, [](auto& out) { out.text("Back at six"); });
server.call(128, 1, nullptr, [&](auto& in) { notice = in.text(); });
server.listenTo({128}, [](uint8_t service, uint8_t event, auto& data) { /* data.text() is the new one */ });
```

## Rules

- **Numbers.** 1 to 8 are taken, 9 to 127 kept for services that come with the server, 128 to 254 are yours. Operations begin at 1. A number that has been used never gets another meaning.
- **First read, then act.** Take all fields from `call.in`, ask `call.isComplete()`, and only then change anything. Fields added later go to the end; an old gadget leaves them out, which `call.in.remaining()` tells.
- **`call.out`** holds up to 2112 bytes. If more is written, the gadget gets "Too large". Send long lists in pages, as LIST of the files does.
- **Errors** go back with `call.fail(status, "text for people")`. `call.succeeds(status)` does it for anything but Ok.
- **Do not wait.** All services run in the same loop. What takes longer than some 20 ms becomes a `Job` whose `step()` does a slice at a time: keep `call.later()`, add the job to `desk.jobs`, and answer at the end with `desk.answer()` or `desk.fail()`. `FileJobs.cpp` has five of them. Report progress every now and then, or gadgets give up after eight seconds.
- **Files** go through `Volume`, `CardFile` and `PathLocks` from `src/storage`, so that nobody writes to what another gadget is reading.
- **The internet**: derive from `NetworkTask` and add the task to `server().wifi`. It is started when the server happens to be online and the task is due, and must cope with never being started at all.
- **Things to remember** that belong to a gadget are let go in `gadgetLeft()`. If something must not be interrupted by sleep, say so in `isAtWork()`.
- **Settings** get a field in `Config` and a line in the table of `Settings.cpp`; they then appear on the serial port, in the library and in the tool.
- **Hardware** that the chip shares is entered in `src/config/Board.h`.

Weather, messages between gadgets or a common calendar fit into this frame without touching anything that exists. Whatever is too much for Bluetooth Low Energy can take Wi-Fi: `StreamService` shows how.
