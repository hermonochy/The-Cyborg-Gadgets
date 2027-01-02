#pragma once

#include <atomic>
#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/Memory.h"
#include "../hardware/Volumes.h"
#include "DirectoryListing.h"
#include "FileTypes.h"

namespace cyborg {

class FileService;

// An open file that closes itself. Reads and writes are unbuffered; use blocks of several kilobytes.
class OpenFile {
 public:
  OpenFile() = default;
  OpenFile(OpenFile&& other) noexcept { *this = std::move(other); }
  OpenFile& operator=(OpenFile&& other) noexcept;
  ~OpenFile() { close(); }

  explicit operator bool() const { return descriptor >= 0; }
  size_t read(void* buffer, size_t length);
  bool write(const void* data, size_t length);
  bool seek(uint32_t position);
  uint32_t position() const;
  uint32_t size() const { return length; }
  bool flush();
  void close();

 private:
  friend class FileService;
  FileService* service = nullptr;
  std::string path;
  int descriptor = -1;
  uint32_t length = 0;
  bool usesFlash = false;
};

struct StorageVolume {
  const char* name;
  std::string root;
  bool isRemovable;
};

std::string describeSpace(const VolumeSpace& space);  // "3.1 GB free of 29.7 GB"

struct FolderTotals {
  uint32_t files = 0;
  uint32_t folders = 0;
  uint64_t bytes = 0;
};

enum class FileAction : uint8_t { Copy, Move, Delete };
enum class ConflictChoice : uint8_t { Overwrite, Rename, Skip, Cancel };

struct ConflictAnswer {
  ConflictChoice choice = ConflictChoice::Cancel;
  bool applyToAll = false;
};

// Shared between the interface, which reads it, and the worker, which writes it.
struct FileProgress {
  std::atomic<uint32_t> itemsDone{0};
  std::atomic<uint32_t> itemsTotal{0};
  std::atomic<uint64_t> bytesDone{0};
  std::atomic<uint64_t> bytesTotal{0};
  std::atomic<bool> cancelled{false};
};

// The only route to the filesystems, open to every task wherever its stack is. Calls block, so run anything longer than a quick check on the file
// JobRunner. Structural changes all run there, which keeps them in order.
class FileService {
 public:
  using CancelFlag = std::atomic<bool>;
  using ConflictHandler = std::function<ConflictAnswer(const std::string& path)>;

  // Marks a file as being edited or played, so it cannot be deleted, renamed or moved meanwhile.
  class Lease {
   public:
    Lease() = default;
    Lease(FileService* owner, std::string leasedPath) : service(owner), path(std::move(leasedPath)) {}
    Lease(Lease&& other) noexcept { *this = std::move(other); }
    Lease& operator=(Lease&& other) noexcept;
    ~Lease() { release(); }
    void release();

   private:
    FileService* service = nullptr;
    std::string path;
  };

  FileService(EventBus& eventBus, SdCard& sdCard, InternalFlash& internalFlash);

  void begin();
  void pollCard();  // Notices insertion and removal; slow when no card answers.
  void unmountCard();

  std::vector<StorageVolume> volumes() const;
  const StorageVolume* volumeOf(const std::string& path) const;
  bool isAvailable(const std::string& path) const;
  bool isCardAvailable() const { return cardAvailable; }
  VolumeSpace spaceOf(const std::string& path) const;
  std::string defaultFolder() const;  // The card when present, otherwise internal storage.
  static std::string internalFolder();
  static std::string systemFolder();  // For the system's own data, which the user does not see.

  FileError list(const std::string& folder, DirectoryListing& result, const CancelFlag* cancelled = nullptr) const;
  FileError info(const std::string& path, FileInfo& result) const;
  bool exists(const std::string& path) const;
  FileError totals(const std::string& path, FolderTotals& result, const CancelFlag* cancelled = nullptr) const;
  FileError search(const std::string& folder, const std::string& text, std::vector<FileInfo>& results, size_t limit,
                   const CancelFlag* cancelled = nullptr) const;

  FileError createFolder(const std::string& folder, const std::string& name);
  bool createFolders(const std::string& path);  // With all that lead to it. True when it exists afterwards.
  FileError createFile(const std::string& folder, const std::string& name);
  FileError rename(const std::string& path, const std::string& newName);
  FileError perform(FileAction action, const std::vector<std::string>& sources, const std::string& destination, FileProgress& progress,
                    const ConflictHandler& askConflict);
  FileError eraseVolume(const std::string& root, FileProgress& progress);

  OpenFile open(const std::string& path, bool forWriting = false);
  FileError read(const std::string& path, LargeVector<char>& content, size_t limit);
  FileError remove(const std::string& path);  // One file, whatever it is; perform() is for what the user deletes.
  // Writes a temporary file and swaps it in, so a power cut leaves either the old or the new content.
  FileError replaceContent(const std::string& path, const char* data, size_t length);
  FileError replaceContent(const std::string& path, const std::function<bool(OpenFile&)>& write);

  Lease lease(const std::string& path);
  bool isLeased(const std::string& path) const;  // Also true for a folder that holds a leased file.
  std::string unusedName(const std::string& folder, const std::string& name) const;

 private:
  friend class OpenFile;
  struct Batch;

  bool isVolumeRoot(const std::string& path) const;
  FileError removeTree(const std::string& path, Batch& batch, int depth);
  FileError copyTree(const std::string& source, const std::string& target, Batch& batch, int depth, bool removeSource);
  FileError copyFile(const std::string& source, const std::string& target, Batch& batch);
  FileError resolveConflict(std::string& target, bool sourceIsFolder, Batch& batch, bool& skip, bool& merge);
  FileError addTotals(const std::string& path, FolderTotals& result, const CancelFlag* cancelled, int depth) const;
  FileError lastError() const;

  EventBus& events;
  SdCard& card;
  InternalFlash& flash;
  std::atomic<bool> cardAvailable{false};
  std::atomic<int> openCardFiles{0};
  mutable Mutex leaseMutex;
  std::vector<std::string> leases;
  int failedProbes = 0;
};

}  // namespace cyborg
