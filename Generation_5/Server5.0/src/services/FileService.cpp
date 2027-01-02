#include "FileService.h"

#include <algorithm>
#include <cstdio>
#include <utility>

#include "../core/Log.h"
#include "../storage/Paths.h"
#include "../storage/SafeReplace.h"
#include "FileJobs.h"

namespace cyborg {

namespace {

using link::Access;
using link::Status;

constexpr uint32_t flushEvery = 64 * 1024;           // At most this much of an upload is lost with the power.
constexpr uint64_t spareSpace = 64 * 1024;           // For folders and the FAT itself.
constexpr uint32_t abandonedAfterMs = 10 * 60'000;   // An open file nobody has touched.
constexpr uint32_t partialKeptForSeconds = 7 * 86'400;

}  // namespace

FileService::FileService(Desk& desk, Volume& volume)
    : Service(link::ServiceId::Files, 1, "Files", "nested-folders ranges resume checksums crc32 sha256"), desk(desk), volume(volume) {}

std::span<const Operation> FileService::operations() const {
  static constexpr Operation table[] = {
      {link::op::List, "LIST", Access::Gadget, calls<&FileService::list>},
      {link::op::Stat, "STAT", Access::Gadget, calls<&FileService::stat>},
      {link::op::Exists, "EXISTS", Access::Gadget, calls<&FileService::exists>},
      {link::op::Read, "READ", Access::Gadget, calls<&FileService::read>},
      {link::op::Write, "WRITE", Access::Gadget, calls<&FileService::write>},
      {link::op::Append, "APPEND", Access::Gadget, calls<&FileService::append>},
      {link::op::Create, "CREATE", Access::Gadget, calls<&FileService::create>},
      {link::op::Delete, "DELETE", Access::Gadget, calls<&FileService::remove>},
      {link::op::MakeFolder, "MKDIR", Access::Gadget, calls<&FileService::makeFolder>},
      {link::op::RemoveFolder, "RMDIR", Access::Gadget, calls<&FileService::removeFolder>},
      {link::op::Rename, "RENAME", Access::Gadget, calls<&FileService::rename>},
      {link::op::Move, "MOVE", Access::Gadget, calls<&FileService::move>},
      {link::op::Copy, "COPY", Access::Gadget, calls<&FileService::copy>},
      {link::op::Space, "SPACE", Access::Gadget, calls<&FileService::space>},
      {link::op::Open, "OPEN", Access::Gadget, calls<&FileService::open>},
      {link::op::Pull, "PULL", Access::Gadget, calls<&FileService::pull>},
      {link::op::Push, "PUSH", Access::Gadget, calls<&FileService::push>},
      {link::op::Close, "CLOSE", Access::Gadget, calls<&FileService::close>},
      {link::op::Checksum, "CHECKSUM", Access::Gadget, calls<&FileService::checksum>},
      {link::op::Mount, "MOUNT", Access::Gadget, calls<&FileService::mount>},
  };
  return table;
}

// ---- Shared by the operations ----

// Reads nothing itself: all fields must have been taken from the request before.
bool FileService::accepts(Call& call, std::string_view path, bool isChange, std::string& clean) {
  return call.isComplete() && call.succeeds(paths::check(path, call.session.access, isChange ? paths::Purpose::Change : paths::Purpose::Look, clean)) &&
         call.succeeds(volume.prepare()) && call.succeeds(volume.isShortName(clean) ? Status::InvalidPath : Status::Ok);
}

// Whether something may be put at the path: its folder is there, and nothing is overwritten unasked.
bool FileService::prepareTarget(Call& call, const std::string& path, uint8_t flags) {
  Entry entry;
  if (paths::isRoot(path)) return call.succeeds(Status::IsADirectory);
  const Status found = volume.stat(path, entry);
  if (found == Status::Ok) {
    if (entry.type == link::EntryType::Folder) return call.succeeds(Status::IsADirectory);
    return call.succeeds(flags & link::overwrites ? Status::Ok : Status::AlreadyExists);
  }
  if (found != Status::NotFound) return call.succeeds(found);
  const std::string folder = paths::parentOf(path);
  if (flags & link::makesFolders) return call.succeeds(volume.makeFolder(folder, true));
  const Status parent = volume.stat(folder, entry);
  return call.succeeds(parent == Status::Ok && entry.type != link::EntryType::Folder ? Status::NotADirectory : parent);
}

// ---- Looking ----

void FileService::list(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint32_t start = call.in.u32();
  const uint8_t most = call.in.u8();
  if (!accepts(call, wanted, false, path)) return;

  auto listing = std::find_if(listings.begin(), listings.end(), [&](const auto& item) {
    return item && item->session == call.session.number && item->path == path && item->position == start && item->folder.isOpen();
  });
  if (listing == listings.end()) {
    std::rotate(listings.begin(), listings.end() - 1, listings.end());
    listing = listings.begin();
    *listing = std::make_unique<Listing>(volume);
    Listing& fresh = **listing;
    fresh.session = call.session.number;
    fresh.path = path;
    if (!call.succeeds(fresh.folder.open(path))) return listing->reset();
    for (Entry skipped; fresh.position < start; ++fresh.position) {
      if (!call.succeeds(fresh.folder.next(skipped))) return listing->reset();
      if (skipped.type == link::EntryType::None) break;
    }
  }
  Listing& page = **listing;
  call.out.u32(0).u8(0);
  uint8_t count = 0;
  bool isAtEnd = false;
  while (count < (most == 0 ? 255 : most)) {
    Entry entry = std::exchange(page.held, Entry());
    if (entry.type == link::EntryType::None && !call.succeeds(page.folder.next(entry))) return listing->reset();
    if (entry.type == link::EntryType::None) {
      isAtEnd = true;
      break;
    }
    if (call.session.access < Access::Owner && paths::isInSystemFolder(paths::join(path, entry.name))) {
      ++page.position;
      continue;
    }
    if (call.out.remaining() < 11 + entry.name.size()) {
      page.held = std::move(entry);
      break;
    }
    call.out.u8(static_cast<uint8_t>(entry.type)).u8(entry.attributes).u32(entry.size).u32(entry.modifiedUtc).text(entry.name);
    ++count;
    ++page.position;
  }
  const uint32_t next = isAtEnd ? 0 : page.position;
  for (int byte = 0; byte < 4; ++byte) call.out.putU8(static_cast<size_t>(byte), static_cast<uint8_t>(next >> (8 * byte)));
  call.out.putU8(4, count);
  if (isAtEnd) listing->reset();
}

void FileService::stat(Call& call) {
  std::string path;
  Entry entry;
  if (!accepts(call, call.in.text(), false, path) || !call.succeeds(volume.stat(path, entry))) return;
  const bool isInUse = !locks.isFree(path, PathLocks::Kind::Exclusive);
  call.out.u8(static_cast<uint8_t>(entry.type)).u8(entry.attributes).u32(entry.size).u32(entry.modifiedUtc).u8(isInUse);
}

void FileService::exists(Call& call) {
  std::string path;
  Entry entry;
  if (!accepts(call, call.in.text(), false, path)) return;
  const Status found = volume.stat(path, entry);
  if (found != Status::NotFound && !call.succeeds(found)) return;
  call.out.u8(static_cast<uint8_t>(entry.type));
}

void FileService::space(Call& call) {
  uint64_t total = 0, free = 0;
  const Status status = volume.space(total, free);
  if (status != Status::Ok && status != Status::StorageUnavailable && !call.succeeds(status)) return;
  call.out.u8(static_cast<uint8_t>(volume.state())).u64(total).u64(free);
}

void FileService::mount(Call& call) {
  if (call.succeeds(volume.mount())) call.out.u8(static_cast<uint8_t>(volume.state()));
}

// ---- Small files in one message ----

void FileService::read(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint32_t offset = call.in.u32();
  const size_t length = std::min<size_t>(call.in.u16(), link::longestData);
  if (!accepts(call, wanted, false, path)) return;
  if (!locks.isFree(path, PathLocks::Kind::Shared)) return call.fail(Status::InUse);
  CardFile file(volume);
  if (!call.succeeds(file.open(path, CardFile::Mode::Read))) return;
  call.out.u32(file.size());
  if (offset >= file.size()) return;
  size_t got = 0;
  if (call.succeeds(file.seek(offset)) && call.succeeds(file.read(call.out.position(), length, got))) call.out.advance(got);
}

void FileService::write(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t flags = call.in.u8();
  if (!accepts(call, wanted, true, path) || !prepareTarget(call, path, flags)) return;
  if (!locks.isFree(path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  // Completed out of sight first, so that no power cut can leave half a file behind.
  const std::string partial = paths::join(paths::partialFolder, "WRITE.PRT");
  const size_t length = call.in.remaining();
  if (!call.succeeds(volume.makeFolder(std::string(paths::partialFolder), true))) return;
  CardFile file(volume);
  Status status = file.open(partial, CardFile::Mode::Create);
  if (status == Status::Ok) status = file.write(call.in.position(), length);
  if (status == Status::Ok) status = file.close();
  if (status == Status::Ok) status = SafeReplace(volume).move(partial, path);
  if (status != Status::Ok) {
    file.close();
    volume.removeFile(partial);
    return call.fail(status);
  }
  call.out.u32(static_cast<uint32_t>(length));
}

void FileService::append(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t flags = call.in.u8();
  if (!accepts(call, wanted, true, path) || !prepareTarget(call, path, flags | link::overwrites)) return;
  if (!locks.isFree(path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  CardFile file(volume);
  if (!call.succeeds(file.open(path, CardFile::Mode::Append))) return;
  const Status written = file.write(call.in.position(), call.in.remaining());
  const uint32_t size = file.size();
  const Status closed = file.close();
  if (call.succeeds(written) && call.succeeds(closed)) call.out.u32(size);
}

void FileService::create(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t flags = call.in.u8();
  if (!accepts(call, wanted, true, path) || !prepareTarget(call, path, flags & link::makesFolders)) return;
  if (!locks.isFree(path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  CardFile file(volume);
  if (call.succeeds(file.open(path, CardFile::Mode::Create))) call.succeeds(file.close());
}

// ---- Changing folders ----

void FileService::remove(Call& call) {
  std::string path;
  if (!accepts(call, call.in.text(), true, path)) return;
  if (!locks.isFree(path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  call.succeeds(volume.removeFile(path));
}

void FileService::makeFolder(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t flags = call.in.u8();
  if (accepts(call, wanted, true, path)) call.succeeds(volume.makeFolder(path, (flags & link::makesFolders) != 0));
}

void FileService::removeFolder(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t flags = call.in.u8();
  if (!accepts(call, wanted, true, path)) return;
  if (paths::isRoot(path)) return call.fail(Status::PermissionDenied);
  PathLock lock;
  if (!lock.acquire(locks, path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  if (!(flags & link::isRecursive)) return void(call.succeeds(volume.removeEmptyFolder(path)));
  Entry entry;
  if (!call.succeeds(volume.stat(path, entry))) return;
  if (entry.type != link::EntryType::Folder) return call.fail(Status::NotADirectory);
  desk.jobs.add(std::make_unique<RemoveFolderJob>(call.later(), desk, volume, path, std::move(lock)));
}

void FileService::rename(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const std::string_view name = call.in.text();
  if (!accepts(call, wanted, true, path)) return;
  if (!paths::isValidName(name) || paths::isRoot(path)) return call.fail(Status::InvalidPath);
  std::string target;
  if (call.succeeds(paths::check(paths::join(paths::parentOf(path), name), call.session.access, paths::Purpose::Change, target))) relocate(call, path, target, false);
}

void FileService::move(Call& call) {
  std::string from, to;
  const std::string_view source = call.in.text(), target = call.in.text();
  const uint8_t flags = call.in.u8();
  if (accepts(call, source, true, from) && accepts(call, target, true, to)) relocate(call, from, to, (flags & link::overwrites) != 0);
}

void FileService::relocate(Call& call, const std::string& from, const std::string& to, bool overwrites) {
  Entry source, target;
  if (!call.succeeds(volume.stat(from, source))) return;
  if (paths::isRoot(from) || paths::isRoot(to)) return call.fail(Status::InvalidPath);
  const std::string foldedFrom = paths::folded(from), foldedTo = paths::folded(to);
  const bool isSameEntry = foldedFrom == foldedTo;  // Only upper and lower case change.
  if (!isSameEntry && paths::isSameOrInside(foldedTo, foldedFrom)) return call.fail(Status::InvalidPath, "A folder cannot move into itself");
  if (!locks.isFree(from, PathLocks::Kind::Exclusive) || !locks.isFree(to, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  const Status found = volume.stat(to, target);
  if (found != Status::Ok && found != Status::NotFound) return call.fail(found);
  if (found == Status::Ok && !isSameEntry && (!overwrites || target.type != link::EntryType::File || source.type != link::EntryType::File)) return call.fail(Status::AlreadyExists);
  const bool canBeSafe = source.type == link::EntryType::File && !isSameEntry;
  call.succeeds(canBeSafe ? SafeReplace(volume).move(from, to) : volume.rename(from, to));
}

void FileService::copy(Call& call) {
  std::string from, to;
  const std::string_view source = call.in.text(), target = call.in.text();
  const uint8_t flags = call.in.u8();
  if (!accepts(call, source, false, from) || !accepts(call, target, true, to)) return;
  Entry entry;
  if (!call.succeeds(volume.stat(from, entry))) return;
  const bool isFolder = entry.type == link::EntryType::Folder;
  if (paths::isSameOrInside(paths::folded(to), paths::folded(from))) return call.fail(Status::InvalidPath, "Cannot be copied into itself");
  if (isFolder) {
    Entry existing;
    const Status found = volume.stat(to, existing);
    if (found != Status::NotFound) return call.fail(found == Status::Ok ? Status::AlreadyExists : found);
  } else {
    if (!prepareTarget(call, to, flags)) return;
    uint64_t total = 0, free = 0;
    if (!call.succeeds(volume.space(total, free))) return;
    if (free < entry.size + spareSpace) return call.fail(Status::StorageFull);
  }
  PathLock reading, writing;
  if (!reading.acquire(locks, from, PathLocks::Kind::Shared) || !writing.acquire(locks, to, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  desk.jobs.add(std::make_unique<CopyJob>(call.later(), desk, volume, from, to, isFolder, entry.size, std::move(reading), std::move(writing)));
}

void FileService::checksum(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t kind = call.in.u8();
  if (!accepts(call, wanted, false, path)) return;
  if (kind > static_cast<uint8_t>(link::ChecksumKind::Sha256)) return call.fail(Status::InvalidRequest);
  Entry entry;
  if (!call.succeeds(volume.stat(path, entry))) return;
  if (entry.type != link::EntryType::File) return call.fail(Status::IsADirectory);
  PathLock lock;
  if (!lock.acquire(locks, path, PathLocks::Kind::Shared)) return call.fail(Status::InUse);
  desk.jobs.add(std::make_unique<ChecksumJob>(call.later(), desk, volume, path, static_cast<link::ChecksumKind>(kind), std::move(lock)));
}

// ---- Files piece by piece ----

std::unique_ptr<FileService::Transfer>* FileService::freeSlot() {
  for (auto& slot : transfers) {
    if (slot && uptimeMs() - slot->usedAtMs > abandonedAfterMs) slot.reset();
    if (!slot) return &slot;
  }
  return nullptr;
}

FileService::Transfer* FileService::transferOf(Call& call, uint8_t handle) {
  if (!call.isComplete()) return nullptr;
  for (auto& transfer : transfers) {
    if (!transfer || transfer->handle != handle || transfer->session != call.session.number) continue;
    transfer->usedAtMs = uptimeMs();
    return transfer.get();
  }
  call.fail(Status::InvalidHandle);
  return nullptr;
}

void FileService::add(std::unique_ptr<Transfer> transfer, std::unique_ptr<Transfer>& slot, Call& call) {
  // The slot is part of the number, so it is unique; the round tells a new file from an earlier one in the same slot.
  round = static_cast<uint8_t>((round + 1) % 60);
  transfer->handle = static_cast<uint8_t>(1 + round * mostTransfers + (&slot - transfers.data()));
  transfer->session = call.session.number;
  transfer->usedAtMs = uptimeMs();
  slot = std::move(transfer);
}

void FileService::open(Call& call) {
  std::string path;
  const std::string_view wanted = call.in.text();
  const uint8_t mode = call.in.u8(), flags = call.in.u8();
  const uint32_t size = call.in.u32(), mark = call.in.u32();
  if (!accepts(call, wanted, mode != static_cast<uint8_t>(link::OpenMode::Read), path)) return;
  if (mode > static_cast<uint8_t>(link::OpenMode::Append)) return call.fail(Status::InvalidRequest);
  if (mode == static_cast<uint8_t>(link::OpenMode::Read)) return openForReading(call, path);
  openForWriting(call, path, static_cast<link::OpenMode>(mode), flags, size, mark);
}

void FileService::openForReading(Call& call, const std::string& path) {
  auto* slot = freeSlot();
  if (!slot) return call.fail(Status::Busy, "Too many open files");
  auto transfer = std::make_unique<Transfer>(volume);
  Entry entry;
  if (!call.succeeds(volume.stat(path, entry))) return;
  if (entry.type != link::EntryType::File) return call.fail(Status::IsADirectory);
  if (!transfer->lock.acquire(locks, path, PathLocks::Kind::Shared)) return call.fail(Status::InUse);
  if (!call.succeeds(transfer->file.open(path, CardFile::Mode::Read))) return;
  transfer->path = path;
  add(std::move(transfer), *slot, call);
  call.out.u8((*slot)->handle).u32(0).u32(entry.size).u32(entry.modifiedUtc);
}

void FileService::openForWriting(Call& call, const std::string& path, link::OpenMode mode, uint8_t flags, uint32_t size, uint32_t mark) {
  auto* slot = freeSlot();
  if (!slot) return call.fail(Status::Busy, "Too many open files");
  const bool isAppending = mode == link::OpenMode::Append;
  if (!prepareTarget(call, path, isAppending ? flags | link::overwrites : flags)) return;
  auto transfer = std::make_unique<Transfer>(volume);
  if (!transfer->lock.acquire(locks, path, PathLocks::Kind::Exclusive)) return call.fail(Status::InUse);
  transfer->mode = mode;
  transfer->path = path;
  if (isAppending) {
    if (!call.succeeds(transfer->file.open(path, CardFile::Mode::Append))) return;
  } else {
    // The name says whose upload of what it is. The same gadget can so continue after any interruption.
    std::string identity = paths::folded(path);
    identity.append(reinterpret_cast<const char*>(call.session.peer.bytes.data()), call.session.peer.bytes.size());
    uint32_t numbers[2] = {size, mark};
    identity.append(reinterpret_cast<const char*>(numbers), sizeof(numbers));
    char name[16];
    std::snprintf(name, sizeof(name), "%08lX.PRT", static_cast<unsigned long>(link::crc32(identity.data(), identity.size())));
    transfer->partial = paths::join(paths::partialFolder, name);
    if (!call.succeeds(volume.makeFolder(std::string(paths::partialFolder), true))) return;
    Entry entry;
    const bool continues = (flags & link::resumes) && volume.stat(transfer->partial, entry) == Status::Ok && entry.size <= size;
    const uint32_t present = continues ? entry.size : 0;
    if (size != link::never) {
      uint64_t total = 0, free = 0;
      if (!call.succeeds(volume.space(total, free))) return;
      if (!continues && volume.stat(transfer->partial, entry) == Status::Ok) free += entry.size;
      if (free < size - present + spareSpace) return call.fail(Status::StorageFull);
    }
    if (!call.succeeds(transfer->file.open(transfer->partial, continues ? CardFile::Mode::Append : CardFile::Mode::Create))) return;
  }
  add(std::move(transfer), *slot, call);
  const uint32_t position = (*slot)->file.position();
  call.out.u8((*slot)->handle).u32(position).u32(position).u32(0);
}

void FileService::pull(Call& call) {
  const uint8_t handle = call.in.u8();
  const uint32_t offset = call.in.u32();
  const size_t length = std::min<size_t>(call.in.u16(), link::longestData);
  Transfer* transfer = transferOf(call, handle);
  if (!transfer) return;
  if (transfer->mode != link::OpenMode::Read) return call.fail(Status::InvalidRequest, "Opened for writing");
  call.out.u32(offset);
  if (offset >= transfer->file.size()) return;
  size_t got = 0;
  if (call.succeeds(transfer->file.seek(offset)) && call.succeeds(transfer->file.read(call.out.position(), length, got))) call.out.advance(got);
}

void FileService::push(Call& call) {
  const uint8_t handle = call.in.u8();
  const uint32_t offset = call.in.u32();
  Transfer* transfer = transferOf(call, handle);
  if (!transfer) return;
  if (transfer->mode == link::OpenMode::Read) return call.fail(Status::InvalidRequest, "Opened for reading");
  if (transfer->trouble != Status::Ok) return call.fail(transfer->trouble);
  if (offset != transfer->file.position()) return call.fail(Status::InvalidRequest, "Pieces must follow each other");
  const size_t length = call.in.remaining();
  Status status = transfer->file.write(call.in.position(), length);
  transfer->unflushed += static_cast<uint32_t>(length);
  if (status == Status::Ok && transfer->unflushed >= flushEvery) {
    status = transfer->file.flush();
    transfer->unflushed = 0;
  }
  if (status != Status::Ok) transfer->trouble = status;
  if (call.succeeds(status)) call.out.u32(transfer->file.position());
}

void FileService::close(Call& call) {
  const uint8_t handle = call.in.u8(), action = call.in.u8();
  const bool isChecked = call.in.u8() != 0;
  const uint32_t expected = call.in.u32();
  Transfer* found = transferOf(call, handle);
  if (!found) return;
  const auto slot = std::find_if(transfers.begin(), transfers.end(), [found](const auto& item) { return item.get() == found; });
  const std::unique_ptr<Transfer> transfer = std::move(*slot);
  const uint32_t size = transfer->file.size();
  const Status closed = transfer->file.close();
  const bool isUpload = transfer->mode == link::OpenMode::Write;
  if (action == static_cast<uint8_t>(link::CloseAction::Abandon) && isUpload) {
    volume.removeFile(transfer->partial);
  } else if (action == static_cast<uint8_t>(link::CloseAction::Finish) && isUpload) {
    if (!call.succeeds(transfer->trouble) || !call.succeeds(closed)) return;
    desk.jobs.add(std::make_unique<CommitJob>(call.later(), desk, volume, transfer->partial, transfer->path, isChecked, expected, std::move(transfer->lock)));
    return;
  }
  if (transfer->mode == link::OpenMode::Read || call.succeeds(closed)) call.out.u32(size).u32(0);
}

// ---- The rest ----

void FileService::gadgetLeft(uint32_t session) {
  // What has arrived of an upload stays on the card, and the gadget can go on from there.
  for (auto& transfer : transfers) {
    if (transfer && transfer->session == session) transfer.reset();
  }
  for (auto& listing : listings) {
    if (listing && listing->session == session) listing.reset();
  }
}

bool FileService::hasOpenTransfers() const {
  return std::any_of(transfers.begin(), transfers.end(), [](const auto& transfer) { return transfer && uptimeMs() - transfer->usedAtMs < abandonedAfterMs; });
}

bool FileService::isAtWork() const { return hasOpenTransfers(); }

void FileService::announceState(link::StorageState state) {
  desk.announce(link::ServiceId::Files, link::storageChanged, [state](link::ByteWriter& out) { out.u8(static_cast<uint8_t>(state)); });
}

void FileService::tidyUp(uint32_t nowUtc) {
  if (!volume.isReady() || hasOpenTransfers() || !desk.jobs.isEmpty()) return;
  CardFolder folder(volume);
  if (folder.open(std::string(paths::partialFolder)) != Status::Ok) return;
  std::vector<std::string> stale;
  for (Entry entry; folder.next(entry) == Status::Ok && entry.type != link::EntryType::None && stale.size() < 32;) {
    // Without a date nobody can tell how old it is. It goes when the clock is right and it still has none.
    const bool isOld = entry.modifiedUtc == 0 || (nowUtc > entry.modifiedUtc && nowUtc - entry.modifiedUtc > partialKeptForSeconds);
    if (entry.type == link::EntryType::File && isOld) stale.push_back(paths::join(paths::partialFolder, entry.name));
  }
  folder.close();
  for (const std::string& path : stale) volume.removeFile(path);
  if (!stale.empty()) logInfo("card", "%u unfinished uploads removed", static_cast<unsigned>(stale.size()));
}

}  // namespace cyborg
