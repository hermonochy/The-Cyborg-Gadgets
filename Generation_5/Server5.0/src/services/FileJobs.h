#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../core/Sha256.h"
#include "../server/Desk.h"
#include "../storage/PathLocks.h"
#include "../storage/Volume.h"

namespace cyborg {

// What file jobs have in common: a buffer for contents and progress reports.
class FileJob : public Job {
 public:
  FileJob(Ticket ticket, Desk& desk, Volume& volume) : Job(ticket), desk(desk), volume(volume) {}

 protected:
  static constexpr size_t bufferSize = 4096;

  bool takeBuffer();
  void report(uint64_t done, uint64_t total);
  bool end(link::Status status, const Desk::Fill& fill = nullptr);  // Always true, for "return end(...)".

  Desk& desk;
  Volume& volume;
  std::unique_ptr<uint8_t[]> buffer;

 private:
  uint32_t reportedAtMs = 0;
};

// Calculates the checksum of a file as it stands on the card.
class ChecksumJob : public FileJob {
 public:
  ChecksumJob(Ticket ticket, Desk& desk, Volume& volume, std::string path, link::ChecksumKind kind, PathLock lock);
  bool step() override;

 private:
  CardFile file;
  std::string path;
  link::ChecksumKind kind;
  PathLock lock;
  uint32_t crc = 0;
  Sha256 sha;
};

// The end of an upload: reads back what has reached the card, compares it with what the gadget sent, and only then
// puts it in its place.
class CommitJob : public FileJob {
 public:
  CommitJob(Ticket ticket, Desk& desk, Volume& volume, std::string partial, std::string target, bool isChecked, uint32_t expected, PathLock lock);
  bool step() override;

 private:
  CardFile file;
  std::string partial, target;
  bool isChecked;
  uint32_t expected, crc = 0, size = 0;
  PathLock lock;
};

// Copies a file, or a folder with everything in it.
class CopyJob : public FileJob {
 public:
  CopyJob(Ticket ticket, Desk& desk, Volume& volume, std::string from, std::string to, bool isFolder, uint64_t total, PathLock source, PathLock target);
  bool step() override;
  void stop() override;

 private:
  struct Level {
    std::string from, to;
    std::unique_ptr<CardFolder> folder;
  };

  bool startFile(const std::string& from, const std::string& to);
  bool fail(link::Status status);

  std::string from, to;
  bool isFolder, hasStarted = false;
  uint64_t total, done = 0;
  PathLock source, target;
  CardFile input, output;
  std::string outputPath, outputTarget;
  std::vector<Level> levels;
};

// Removes a folder with everything in it.
class RemoveFolderJob : public FileJob {
 public:
  RemoveFolderJob(Ticket ticket, Desk& desk, Volume& volume, std::string path, PathLock lock);
  bool step() override;

 private:
  struct Level {
    std::string path;
    std::unique_ptr<CardFolder> folder;
  };

  std::vector<Level> levels;
  PathLock lock;
  uint32_t removed = 0;
};

}  // namespace cyborg
