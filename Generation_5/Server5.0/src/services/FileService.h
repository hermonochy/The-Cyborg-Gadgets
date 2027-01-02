#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "../server/Desk.h"
#include "../storage/PathLocks.h"
#include "../storage/Volume.h"

namespace cyborg {

// The SD card for gadgets that have none.
class FileService : public Service {
 public:
  FileService(Desk& desk, Volume& volume);

  std::span<const Operation> operations() const override;
  void gadgetLeft(uint32_t session) override;
  bool isAtWork() const override;

  bool hasOpenTransfers() const;
  void announceState(link::StorageState state);
  void tidyUp(uint32_t nowUtc);  // Removes uploads that nobody has continued for a week.

  PathLocks locks;

 private:
  static constexpr int mostTransfers = 4;

  // A file that a gadget reads or writes piece by piece.
  struct Transfer {
    explicit Transfer(Volume& volume) : file(volume) {}
    uint8_t handle = 0;
    uint32_t session = 0;
    link::OpenMode mode = link::OpenMode::Read;
    CardFile file;
    PathLock lock;
    std::string path, partial;
    uint32_t unflushed = 0;
    uint32_t usedAtMs = 0;
    link::Status trouble = link::Status::Ok;  // The first one. Later pieces would only fill a file with a hole in it.
  };
  struct Listing {
    explicit Listing(Volume& volume) : folder(volume) {}
    uint32_t session = 0, position = 0;
    std::string path;
    CardFolder folder;
    Entry held;  // Read already, but without room in the last answer.
  };

  void list(Call& call);
  void stat(Call& call);
  void exists(Call& call);
  void read(Call& call);
  void write(Call& call);
  void append(Call& call);
  void create(Call& call);
  void remove(Call& call);
  void makeFolder(Call& call);
  void removeFolder(Call& call);
  void rename(Call& call);
  void move(Call& call);
  void copy(Call& call);
  void space(Call& call);
  void open(Call& call);
  void pull(Call& call);
  void push(Call& call);
  void close(Call& call);
  void checksum(Call& call);
  void mount(Call& call);

  bool accepts(Call& call, std::string_view path, bool isChange, std::string& clean);
  bool prepareTarget(Call& call, const std::string& path, uint8_t flags);
  void relocate(Call& call, const std::string& from, const std::string& to, bool overwrites);
  void openForReading(Call& call, const std::string& path);
  void openForWriting(Call& call, const std::string& path, link::OpenMode mode, uint8_t flags, uint32_t size, uint32_t mark);
  std::unique_ptr<Transfer>* freeSlot();
  Transfer* transferOf(Call& call, uint8_t handle);
  void add(std::unique_ptr<Transfer> transfer, std::unique_ptr<Transfer>& slot, Call& call);

  Desk& desk;
  Volume& volume;
  std::array<std::unique_ptr<Transfer>, mostTransfers> transfers;
  std::array<std::unique_ptr<Listing>, 2> listings;  // Where the last lists ended, so that the next page need not start over.
  uint8_t round = 0;
};

}  // namespace cyborg
