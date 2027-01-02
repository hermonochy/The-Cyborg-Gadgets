#include "RemoteFileSystem.h"

#include <FSImpl.h>

#include <cstring>

#include "RemoteFile.h"

namespace cyborg {

namespace {

std::string nameOf(const std::string& path) { return path.size() > 1 ? path.substr(path.rfind('/') + 1) : path; }
std::string join(const std::string& folder, const std::string& name) { return folder == "/" ? folder + name : folder + "/" + name; }

// Also stands for folders, as the core wants it.
class RemoteEntryImpl : public fs::FileImpl {
 public:
  RemoteEntryImpl(ServerClient& client, std::string path, const RemoteEntry& entry) : client(client), fullPath(std::move(path)), shortName(nameOf(fullPath)), entry(entry), isValid(true) {}

  bool openFile(link::OpenMode mode, FileFlags flags) { return isValid = client.open(fullPath, mode, file, flags) == Status::Ok; }

  size_t write(const uint8_t* data, size_t size) override { return file.write(data, size); }
  size_t read(uint8_t* data, size_t size) override { return file.read(data, size); }
  void flush() override { file.flush(); }
  bool seek(uint32_t position, SeekMode mode) override {
    return file.seek(mode == SeekCur ? file.position() + position : mode == SeekEnd ? file.size() - position : position);
  }
  size_t position() const override { return file.position(); }
  size_t size() const override { return entry.isFolder ? 0 : file.isOpen() ? file.size() : entry.size; }
  bool setBufferSize(size_t) override { return false; }  // It is as large as one message.
  void close() override {
    file.close();
    isValid = false;
  }
  time_t getLastWrite() override { return static_cast<time_t>(file.isOpen() && file.modifiedUtc() ? file.modifiedUtc() : entry.modifiedUtc); }
  const char* path() const override { return fullPath.c_str(); }
  const char* name() const override { return shortName.c_str(); }
  boolean isDirectory() override { return entry.isFolder; }
  operator bool() override { return isValid; }

  fs::FileImplPtr openNextFile(const char*) override {
    RemoteEntry found;
    if (!nextEntry(found)) return nullptr;
    auto next = std::make_shared<RemoteEntryImpl>(client, join(fullPath, found.name), found);
    if (!found.isFolder && !next->openFile(link::OpenMode::Read, {})) return nullptr;
    return next;
  }
  String getNextFileName() override { return getNextFileName(nullptr); }
  String getNextFileName(bool* isFolder) override {
    RemoteEntry found;
    if (!nextEntry(found)) return "";
    if (isFolder) *isFolder = found.isFolder;
    return join(fullPath, found.name).c_str();
  }
  void rewindDirectory() override {
    page.clear();
    pageAt = 0;
    nextPage = 0;
    hasEnded = false;
  }
  boolean seekDir(long position) override {
    rewindDirectory();
    RemoteEntry skipped;
    for (long index = 0; index < position; ++index) {
      if (!nextEntry(skipped)) return false;
    }
    return true;
  }

 private:
  bool nextEntry(RemoteEntry& found) {
    if (!entry.isFolder) return false;
    if (pageAt == page.size()) {
      if (hasEnded || client.listPage(fullPath, nextPage, page) != Status::Ok) return false;
      pageAt = 0;
      hasEnded = nextPage == 0;
      if (page.empty()) return false;
    }
    found = page[pageAt++];
    return true;
  }

  ServerClient& client;
  std::string fullPath, shortName;
  RemoteEntry entry;
  RemoteFile file;
  bool isValid;
  std::vector<RemoteEntry> page;
  size_t pageAt = 0;
  uint32_t nextPage = 0;
  bool hasEnded = false;
};

class RemoteFileSystemImpl : public fs::FSImpl {
 public:
  explicit RemoteFileSystemImpl(ServerClient& client) : client(client) {}

  fs::FileImplPtr open(const char* path, const char* mode, const bool create) override {
    const bool isReading = std::strcmp(mode, "r") == 0, isAppending = std::strcmp(mode, "a") == 0;
    if (!isReading && !isAppending && std::strcmp(mode, "w") != 0) return nullptr;
    RemoteEntry entry;
    if (isReading && client.stat(path, entry) != Status::Ok) return nullptr;
    auto file = std::make_shared<RemoteEntryImpl>(client, path, entry);
    if (entry.isFolder) return file;
    const link::OpenMode how = isReading ? link::OpenMode::Read : isAppending ? link::OpenMode::Append : link::OpenMode::Write;
    const FileFlags flags = isReading ? FileFlags() : create ? overwrite | makeFolders : overwrite;
    return file->openFile(how, flags) ? file : nullptr;
  }
  bool exists(const char* path) override { return client.exists(path); }
  bool rename(const char* from, const char* to) override { return client.move(from, to) == Status::Ok; }
  bool remove(const char* path) override { return client.deleteFile(path) == Status::Ok; }
  bool mkdir(const char* path) override { return client.makeDirectory(path) == Status::Ok; }
  bool rmdir(const char* path) override { return client.removeDirectory(path) == Status::Ok; }

 private:
  ServerClient& client;
};

}  // namespace

fs::FS remoteFileSystem(ServerClient& client) { return fs::FS(std::make_shared<RemoteFileSystemImpl>(client)); }

}  // namespace cyborg
