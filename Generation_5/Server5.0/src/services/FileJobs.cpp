#include "FileJobs.h"

#include <cstdio>

#include <new>
#include <utility>

#include "../core/Platform.h"
#include "../storage/Paths.h"
#include "../storage/SafeReplace.h"

namespace cyborg {

namespace {

constexpr uint32_t reportEveryMs = 700;  // Also tells the gadget that the server is still at it.
constexpr size_t deepestFolder = 12;

using link::Status;

}  // namespace

bool FileJob::takeBuffer() {
  if (!buffer) buffer.reset(new (std::nothrow) uint8_t[bufferSize]);
  return buffer != nullptr;
}

void FileJob::report(uint64_t done, uint64_t total) {
  if (uptimeMs() - reportedAtMs < reportEveryMs) return;
  reportedAtMs = uptimeMs();
  desk.progress(ticket, done, total);
}

bool FileJob::end(Status status, const Desk::Fill& fill) {
  if (status == Status::Ok) {
    desk.answer(ticket, status, fill);
  } else {
    desk.fail(ticket, status);
  }
  return true;
}

// ---- Checksum ----

ChecksumJob::ChecksumJob(Ticket ticket, Desk& desk, Volume& volume, std::string path, link::ChecksumKind kind, PathLock lock)
    : FileJob(ticket, desk, volume), file(volume), path(std::move(path)), kind(kind), lock(std::move(lock)) {}

bool ChecksumJob::step() {
  if (!takeBuffer()) return end(Status::Busy);
  if (!file.isOpen()) {
    if (const Status status = file.open(path, CardFile::Mode::Read); status != Status::Ok) return end(status);
  }
  size_t got = 0;
  if (const Status status = file.read(buffer.get(), bufferSize, got); status != Status::Ok) return end(status);
  if (kind == link::ChecksumKind::Crc32) {
    crc = link::crc32(buffer.get(), got, crc);
  } else {
    sha.add(buffer.get(), got);
  }
  report(file.position(), file.size());
  if (got == bufferSize) return false;
  return end(Status::Ok, [this](link::ByteWriter& out) {
    out.u32(file.size());
    if (kind == link::ChecksumKind::Crc32) {
      out.u32(crc);
    } else {
      const Digest digest = sha.finish();
      out.bytes(digest.data(), digest.size());
    }
  });
}

// ---- The end of an upload ----

CommitJob::CommitJob(Ticket ticket, Desk& desk, Volume& volume, std::string partial, std::string target, bool isChecked, uint32_t expected, PathLock lock)
    : FileJob(ticket, desk, volume), file(volume), partial(std::move(partial)), target(std::move(target)), isChecked(isChecked), expected(expected), lock(std::move(lock)) {}

bool CommitJob::step() {
  if (isChecked) {
    if (!takeBuffer()) return end(Status::Busy);
    if (!file.isOpen()) {
      if (const Status status = file.open(partial, CardFile::Mode::Read); status != Status::Ok) return end(status);
    }
    size_t got = 0;
    if (const Status status = file.read(buffer.get(), bufferSize, got); status != Status::Ok) return end(status);
    crc = link::crc32(buffer.get(), got, crc);
    report(file.position(), file.size());
    if (got == bufferSize) return false;
    size = file.size();
    file.close();
    if (crc != expected) {
      volume.removeFile(partial);  // Continuing it would only repeat the damage.
      return end(Status::ChecksumMismatch);
    }
  } else {
    Entry entry;
    if (volume.stat(partial, entry) == Status::Ok) size = entry.size;
  }
  const Status status = SafeReplace(volume).move(partial, target);
  return end(status, [this](link::ByteWriter& out) { out.u32(size).u32(crc); });
}

// ---- Copying ----

CopyJob::CopyJob(Ticket ticket, Desk& desk, Volume& volume, std::string from, std::string to, bool isFolder, uint64_t total, PathLock source, PathLock target)
    : FileJob(ticket, desk, volume),
      from(std::move(from)),
      to(std::move(to)),
      isFolder(isFolder),
      total(total),
      source(std::move(source)),
      target(std::move(target)),
      input(volume),
      output(volume) {}

bool CopyJob::fail(Status status) {
  stop();
  return end(status);
}

void CopyJob::stop() {
  input.close();
  if (output.isOpen()) {
    output.close();
    volume.removeFile(outputPath);
  }
  levels.clear();
}

bool CopyJob::startFile(const std::string& source, const std::string& destination) {
  Status status = input.open(source, CardFile::Mode::Read);
  // A single file may replace another, so it is completed out of sight. In a new folder there is nothing to protect.
  outputPath = destination;
  if (!isFolder) {
    static uint16_t lastNumber = 0;  // One gadget can have several copies made at a time.
    char name[16];
    std::snprintf(name, sizeof(name), "COPY%04X.PRT", ++lastNumber);
    outputPath = paths::join(paths::partialFolder, name);
  }
  outputTarget = destination;
  if (status == Status::Ok && !isFolder) status = volume.makeFolder(std::string(paths::partialFolder), true);
  if (status == Status::Ok) status = output.open(outputPath, CardFile::Mode::Create);
  if (status != Status::Ok) fail(status);
  return status == Status::Ok;
}

bool CopyJob::step() {
  if (!takeBuffer()) return fail(Status::Busy);
  if (!hasStarted) {
    hasStarted = true;
    if (!isFolder) return !startFile(from, to);
    if (const Status status = volume.makeFolder(to, false); status != Status::Ok) return fail(status);
    levels.push_back({from, to, std::make_unique<CardFolder>(volume)});
    if (const Status status = levels.back().folder->open(from); status != Status::Ok) return fail(status);
    return false;
  }
  if (output.isOpen()) {
    size_t got = 0;
    Status status = input.read(buffer.get(), bufferSize, got);
    if (status == Status::Ok && got > 0) status = output.write(buffer.get(), got);
    if (status != Status::Ok) return fail(status);
    done += got;
    report(done, total);
    if (got == bufferSize) return false;
    input.close();
    status = output.close();
    if (status == Status::Ok && !isFolder) status = SafeReplace(volume).move(outputPath, outputTarget);
    if (status != Status::Ok) return fail(status);
    return isFolder ? false : end(Status::Ok);
  }
  if (levels.empty()) return end(Status::Ok);
  report(done, total);
  Entry entry;
  if (const Status status = levels.back().folder->next(entry); status != Status::Ok) return fail(status);
  if (entry.type == link::EntryType::None) {
    levels.pop_back();
    return false;
  }
  const std::string next = paths::join(levels.back().from, entry.name), copy = paths::join(levels.back().to, entry.name);
  if (next.size() > paths::longestPath || copy.size() > paths::longestPath) return fail(Status::InvalidPath);
  if (paths::isInSystemFolder(next)) return false;
  if (entry.type == link::EntryType::File) return !startFile(next, copy);
  if (levels.size() >= deepestFolder) return fail(Status::TooLarge);
  if (const Status status = volume.makeFolder(copy, false); status != Status::Ok) return fail(status);
  levels.push_back({next, copy, std::make_unique<CardFolder>(volume)});
  if (const Status status = levels.back().folder->open(next); status != Status::Ok) return fail(status);
  return false;
}

// ---- Removing a folder ----

RemoveFolderJob::RemoveFolderJob(Ticket ticket, Desk& desk, Volume& volume, std::string path, PathLock lock) : FileJob(ticket, desk, volume), lock(std::move(lock)) {
  levels.push_back({std::move(path), nullptr});
}

bool RemoveFolderJob::step() {
  Level& level = levels.back();
  if (!level.folder) {
    level.folder = std::make_unique<CardFolder>(volume);
    if (const Status status = level.folder->open(level.path); status != Status::Ok) return end(status);
  }
  Entry entry;
  if (const Status status = level.folder->next(entry); status != Status::Ok) return end(status);
  report(removed, 0);
  if (entry.type == link::EntryType::None) {
    level.folder.reset();
    if (const Status status = volume.removeEmptyFolder(level.path); status != Status::Ok) return end(status);
    ++removed;
    levels.pop_back();
    return levels.empty() ? end(Status::Ok, [this](link::ByteWriter& out) { out.u32(removed); }) : false;
  }
  std::string path = paths::join(level.path, entry.name);
  if (entry.type == link::EntryType::Folder) {
    if (levels.size() >= deepestFolder) return end(Status::TooLarge);
    levels.push_back({std::move(path), nullptr});
    return false;
  }
  if (const Status status = volume.removeFile(path); status != Status::Ok) return end(status);
  ++removed;
  return false;
}

}  // namespace cyborg
