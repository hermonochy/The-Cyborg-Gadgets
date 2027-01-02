#pragma once

#include <ff.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../hardware/SdCard.h"
#include "../link/Protocol.h"

namespace cyborg {

struct Entry {
  link::EntryType type = link::EntryType::None;
  std::string name;
  uint32_t size = 0;
  uint32_t modifiedUtc = 0;  // 0 if the server did not know the time then.
  uint8_t attributes = 0;    // 1 read-only, 2 hidden, 4 system: as FAT has them.
};

// The file system of the card. Finds out when the card is gone, and takes it up again when it is back. Paths are those
// that paths::check() has let through.
class Volume {
 public:
  using Status = link::Status;
  static constexpr int mostOpenFiles = 5;  // Each needs 4 KB.

  explicit Volume(SdCard& card) : card(card) {}

  std::function<void(link::StorageState)> stateChanged;

  link::StorageState state() const { return current; }
  bool isReady() const { return current == link::StorageState::Ready; }
  Status prepare();            // Ok when the card can be used. Tries to mount it, but not at every call.
  Status mount();              // Tries now.
  void verify();               // Whether the card is still there.
  void unmount();              // Before deep sleep or a restart.
  uint32_t lastUseMs() const { return usedAtMs; }
  // Grows whenever the card goes away. Files that were opened before are void.
  uint32_t generation() const { return mountCount; }

  Status stat(const std::string& path, Entry& entry);
  bool exists(const std::string& path);
  // FAT finds a file by its short name too, such as LONGNA~1.TXT. Locks and rules know only the real one.
  bool isShortName(const std::string& path);
  Status makeFolder(const std::string& path, bool withParents);
  Status removeFile(const std::string& path);
  Status removeEmptyFolder(const std::string& path);
  Status rename(const std::string& from, const std::string& to);  // Within the card, also between folders.
  Status space(uint64_t& total, uint64_t& free);
  Status hide(const std::string& path);

  // Turns an answer of the FAT library into a status, and notices when the card has failed.
  Status translate(FRESULT result);
  std::string native(const std::string& path) const;
  static Entry toEntry(const FILINFO& info);

 private:
  void change(link::StorageState state);
  Status finishReplacement();

  friend class SafeReplace;
  SdCard& card;
  link::StorageState current = link::StorageState::Missing;
  uint32_t usedAtMs = 0, triedAtMs = 0, retryAfterMs = 0;
  uint32_t mountCount = 1;
};

// An open file. Closes itself.
class CardFile {
 public:
  enum class Mode : uint8_t { Read, Create, Append, Rewrite };

  explicit CardFile(Volume& volume) : volume(volume) {}
  ~CardFile() { close(); }
  CardFile(const CardFile&) = delete;
  CardFile& operator=(const CardFile&) = delete;

  link::Status open(const std::string& path, Mode mode);
  bool isOpen() const { return file != nullptr; }
  link::Status read(void* target, size_t length, size_t& got);
  link::Status write(const void* data, size_t length);  // All of it or an error.
  link::Status seek(uint32_t position);
  link::Status flush();
  link::Status close();
  uint32_t size() const { return file ? static_cast<uint32_t>(f_size(file.get())) : 0; }
  uint32_t position() const { return file ? static_cast<uint32_t>(f_tell(file.get())) : 0; }
  uint32_t firstCluster() const { return file ? file->obj.sclust : 0; }

  // Lets go of the contents without freeing them, because another entry has them too. See SafeReplace.
  link::Status detachContents();

  static int openCount();

 private:
  Volume& volume;
  std::unique_ptr<FIL> file;
  uint32_t generation = 0;
};

// Goes through a folder entry by entry.
class CardFolder {
 public:
  explicit CardFolder(Volume& volume) : volume(volume) {}
  ~CardFolder() { close(); }
  CardFolder(const CardFolder&) = delete;
  CardFolder& operator=(const CardFolder&) = delete;

  link::Status open(const std::string& path);
  bool isOpen() const { return isValid && generation == volume.generation(); }
  link::Status next(Entry& entry);  // Type None at the end.
  void close();

 private:
  Volume& volume;
  FF_DIR folder{};
  bool isValid = false;
  uint32_t generation = 0;
};

}  // namespace cyborg
