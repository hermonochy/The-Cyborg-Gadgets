#include "FileService.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <utility>

#include "../core/InternalStack.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr int deepestFolder = 24;
constexpr size_t longestPath = 250;
constexpr size_t copyBlockBytes = 16384;
constexpr const char* internalFilesFolder = "/files";
constexpr const char* internalSystemFolder = "/system";
constexpr const char* temporarySuffix = ".new~";
constexpr const char* backupSuffix = ".old~";
constexpr uint64_t spareBytes = 64 * 1024;

bool isOnFlash(const std::string& path) { return !paths::isInside(path, SdCard::mountPoint); }

// Every call into a filesystem goes through here. The card may be used from any stack, the internal flash may not.
template <typename Call>
auto calling(bool usesFlash, Call call) {
  if (!usesFlash) return call();
  decltype(call()) result{};
  onInternalStack([&] { result = call(); });
  return result;
}

int removeFile(const std::string& path) {
  return calling(isOnFlash(path), [&] { return unlink(path.c_str()); });
}
int moveFile(const std::string& from, const std::string& to) {
  return calling(isOnFlash(from), [&] { return ::rename(from.c_str(), to.c_str()); });
}
int makeFolder(const std::string& path) {
  return calling(isOnFlash(path), [&] { return mkdir(path.c_str(), 0775); });
}
int removeFolder(const std::string& path) {
  return calling(isOnFlash(path), [&] { return rmdir(path.c_str()); });
}
int look(const std::string& path, struct stat& status) {
  return calling(isOnFlash(path), [&] { return stat(path.c_str(), &status); });
}

class Folder {
 public:
  explicit Folder(const std::string& path) : usesFlash(isOnFlash(path)), handle(calling(usesFlash, [&] { return opendir(path.c_str()); })) {}
  ~Folder() {
    if (handle) calling(usesFlash, [&] { return closedir(handle); });
  }
  Folder(const Folder&) = delete;
  Folder& operator=(const Folder&) = delete;
  explicit operator bool() const { return handle != nullptr; }

  const dirent* next() {
    while (const dirent* entry = calling(usesFlash, [&] { return readdir(handle); })) {
      const std::string name = entry->d_name;
      if (name != "." && name != "..") return entry;
    }
    return nullptr;
  }

 private:
  bool usesFlash;
  DIR* handle;
};

bool containsIgnoringCase(const std::string& text, const std::string& part) {
  return std::search(text.begin(), text.end(), part.begin(), part.end(), [](unsigned char a, unsigned char b) {
           return std::tolower(a) == std::tolower(b);
         }) != text.end();
}

bool isRequested(const FileService::CancelFlag* flag) { return flag && *flag; }

}  // namespace

OpenFile& OpenFile::operator=(OpenFile&& other) noexcept {
  if (this != &other) {
    close();
    service = other.service;
    path = std::move(other.path);
    length = other.length;
    usesFlash = other.usesFlash;
    descriptor = std::exchange(other.descriptor, -1);
  }
  return *this;
}

size_t OpenFile::read(void* buffer, size_t count) {
  if (descriptor < 0) return 0;
  return calling(usesFlash, [&] {
    size_t total = 0;
    while (total < count) {
      const ssize_t received = ::read(descriptor, static_cast<char*>(buffer) + total, count - total);
      if (received <= 0) break;
      total += static_cast<size_t>(received);
    }
    return total;
  });
}

bool OpenFile::write(const void* data, size_t count) {
  if (descriptor < 0) return false;
  return calling(usesFlash, [&] { return ::write(descriptor, data, count); }) == static_cast<ssize_t>(count);
}

bool OpenFile::seek(uint32_t position) {
  return descriptor >= 0 && calling(usesFlash, [&] { return lseek(descriptor, position, SEEK_SET); }) == static_cast<off_t>(position);
}

uint32_t OpenFile::position() const {
  return descriptor < 0 ? 0 : static_cast<uint32_t>(calling(usesFlash, [&] { return lseek(descriptor, 0, SEEK_CUR); }));
}

bool OpenFile::flush() {
  return descriptor >= 0 && calling(usesFlash, [&] { return fsync(descriptor); }) == 0;
}

void OpenFile::close() {
  if (descriptor < 0) return;
  calling(usesFlash, [&] { return ::close(descriptor); });
  descriptor = -1;
  if (!usesFlash) --service->openCardFiles;
}

FileService::Lease& FileService::Lease::operator=(Lease&& other) noexcept {
  if (this != &other) {
    release();
    service = std::exchange(other.service, nullptr);
    path = std::move(other.path);
  }
  return *this;
}

void FileService::Lease::release() {
  if (!service) return;
  LockGuard guard(service->leaseMutex);
  const auto found = std::find(service->leases.begin(), service->leases.end(), path);
  if (found != service->leases.end()) service->leases.erase(found);
  service = nullptr;
}

// State carried through one copy, move or delete.
struct FileService::Batch {
  FileProgress& progress;
  const ConflictHandler& askConflict;
  HeapArray<char> buffer;
  bool hasStandingAnswer = false;
  ConflictChoice standingAnswer = ConflictChoice::Cancel;

  bool isCancelled() const { return progress.cancelled; }
};

FileService::FileService(EventBus& eventBus, SdCard& sdCard, InternalFlash& internalFlash) : events(eventBus), card(sdCard), flash(internalFlash) {}

void FileService::begin() {
  if (flash.mount()) {
    makeFolder(internalFolder());
    makeFolder(std::string(InternalFlash::mountPoint) + internalSystemFolder);
  }
  cardAvailable = card.mount();
  if (!cardAvailable) logInfo("files", "no SD card");
}

void FileService::pollCard() {
  if (cardAvailable) {
    // Two failures in a row, so that one bus error under load does not look like a removal.
    failedProbes = card.probe() ? 0 : failedProbes + 1;
    if (failedProbes < 2) return;
    failedProbes = 0;
    cardAvailable = false;
    logWarning("files", "SD card removed");
    events.post({EventType::StorageChanged});
    return;
  }
  // Unmounting frees the driver's buffers, so it waits until players and editors have let go.
  if (card.isMounted()) {
    if (openCardFiles > 0) return;
    card.unmount();
  }
  if (card.mount()) {
    cardAvailable = true;
    events.post({EventType::StorageChanged});
  }
}

void FileService::unmountCard() {
  if (cardAvailable.exchange(false)) events.post({EventType::StorageChanged});  // Whoever has a file open lets go of it.
  if (openCardFiles == 0) card.unmount();
}

std::vector<StorageVolume> FileService::volumes() const {
  std::vector<StorageVolume> result;
  if (cardAvailable) result.push_back({"SD card", SdCard::mountPoint, true});
  if (flash.isMounted()) result.push_back({"Internal", internalFolder(), false});
  return result;
}

const StorageVolume* FileService::volumeOf(const std::string& path) const {
  static const StorageVolume cardVolume{"SD card", SdCard::mountPoint, true};
  static const StorageVolume flashVolume{"Internal", internalFolder(), false};
  if (paths::isInside(path, cardVolume.root)) return &cardVolume;
  if (paths::isInside(path, flashVolume.root)) return &flashVolume;
  return nullptr;
}

bool FileService::isAvailable(const std::string& path) const {
  return paths::isInside(path, SdCard::mountPoint) ? cardAvailable.load() : flash.isMounted();
}

VolumeSpace FileService::spaceOf(const std::string& path) const {
  if (!isAvailable(path)) return {};
  return calling(isOnFlash(path), [&] { return isOnFlash(path) ? flash.space() : card.space(); });
}

std::string FileService::defaultFolder() const {
  return cardAvailable ? SdCard::mountPoint : internalFolder();
}

std::string FileService::internalFolder() { return std::string(InternalFlash::mountPoint) + internalFilesFolder; }
std::string FileService::systemFolder() { return std::string(InternalFlash::mountPoint) + internalSystemFolder; }

bool FileService::isVolumeRoot(const std::string& path) const {
  const StorageVolume* volume = volumeOf(path);
  return !volume || path.size() <= volume->root.size();
}

FileError FileService::lastError() const {
  switch (errno) {
    case ENOENT:
      return FileError::NotFound;
    case EEXIST:
      return FileError::AlreadyExists;
    case ENOSPC:
      return FileError::NoSpace;
    case ENAMETOOLONG:
      return FileError::NameTooLong;
    case EINVAL:
      return FileError::InvalidName;
    default:
      return FileError::Failed;
  }
}

FileError FileService::list(const std::string& folder, DirectoryListing& result, const CancelFlag* cancelled) const {
  if (!isAvailable(folder)) return FileError::NoVolume;
  Folder directory(folder);
  if (!directory) return lastError();
  while (const dirent* entry = directory.next()) {
    if (isRequested(cancelled)) return FileError::Cancelled;
    struct stat status = {};
    if (look(paths::join(folder, entry->d_name), status) != 0) continue;
    result.add(entry->d_name, S_ISDIR(status.st_mode), static_cast<uint64_t>(status.st_size), status.st_mtime);
    if (result.isFull()) break;
  }
  return FileError::None;
}

FileError FileService::info(const std::string& path, FileInfo& result) const {
  if (!isAvailable(path)) return FileError::NoVolume;
  result.path = path;
  // FAT cannot stat its own root. The system's own files on internal storage belong to no volume.
  if (volumeOf(path) && isVolumeRoot(path)) {
    result.isFolder = true;
    return FileError::None;
  }
  struct stat status = {};
  if (look(path, status) != 0) return lastError();
  result.isFolder = S_ISDIR(status.st_mode);
  result.size = static_cast<uint64_t>(status.st_size);
  result.modifiedUtc = status.st_mtime;
  return FileError::None;
}

bool FileService::exists(const std::string& path) const {
  FileInfo ignored;
  return info(path, ignored) == FileError::None;
}

FileError FileService::addTotals(const std::string& path, FolderTotals& result, const CancelFlag* cancelled, int depth) const {
  if (isRequested(cancelled)) return FileError::Cancelled;
  FileInfo item;
  const FileError error = info(path, item);
  if (error != FileError::None) return error;
  if (!item.isFolder) {
    ++result.files;
    result.bytes += item.size;
    return FileError::None;
  }
  ++result.folders;
  if (depth >= deepestFolder) return FileError::NameTooLong;
  std::vector<std::string> children;
  {
    Folder directory(path);
    if (!directory) return lastError();
    while (const dirent* entry = directory.next()) children.push_back(entry->d_name);
  }
  for (const std::string& child : children) {
    const FileError childError = addTotals(paths::join(path, child), result, cancelled, depth + 1);
    if (childError != FileError::None) return childError;
  }
  return FileError::None;
}

FileError FileService::totals(const std::string& path, FolderTotals& result, const CancelFlag* cancelled) const {
  return addTotals(path, result, cancelled, 0);
}

FileError FileService::search(const std::string& folder, const std::string& text, std::vector<FileInfo>& results, size_t limit,
                              const CancelFlag* cancelled) const {
  if (!isAvailable(folder)) return FileError::NoVolume;
  std::vector<std::string> waiting{folder};
  while (!waiting.empty() && results.size() < limit) {
    const std::string current = std::move(waiting.back());
    waiting.pop_back();
    Folder directory(current);
    if (!directory) continue;
    while (const dirent* entry = directory.next()) {
      if (isRequested(cancelled)) return FileError::Cancelled;
      const std::string path = paths::join(current, entry->d_name);
      const bool isFolder = entry->d_type == DT_DIR;
      if (isFolder && path.size() < longestPath) waiting.push_back(path);
      if (!containsIgnoringCase(entry->d_name, text)) continue;
      FileInfo match;
      if (info(path, match) == FileError::None) results.push_back(std::move(match));
      if (results.size() >= limit) break;
    }
  }
  return FileError::None;
}

FileError FileService::createFolder(const std::string& folder, const std::string& name) {
  const FileError invalid = paths::validateName(name);
  if (invalid != FileError::None) return invalid;
  if (!isAvailable(folder)) return FileError::NoVolume;
  const std::string path = paths::join(folder, name);
  if (path.size() > longestPath) return FileError::NameTooLong;
  return makeFolder(path) == 0 ? FileError::None : lastError();
}

bool FileService::createFolders(const std::string& path) {
  if (exists(path)) return true;
  return !isVolumeRoot(path) && createFolders(paths::parent(path)) && createFolder(paths::parent(path), paths::name(path)) == FileError::None;
}

FileError FileService::createFile(const std::string& folder, const std::string& name) {
  const FileError invalid = paths::validateName(name);
  if (invalid != FileError::None) return invalid;
  const std::string path = paths::join(folder, name);
  if (path.size() > longestPath) return FileError::NameTooLong;
  if (exists(path)) return FileError::AlreadyExists;
  return replaceContent(path, "", 0);
}

FileError FileService::rename(const std::string& path, const std::string& newName) {
  const FileError invalid = paths::validateName(newName);
  if (invalid != FileError::None) return invalid;
  if (!isAvailable(path)) return FileError::NoVolume;
  if (isVolumeRoot(path)) return FileError::IsProtected;
  if (isLeased(path)) return FileError::InUse;
  const std::string target = paths::join(paths::parent(path), newName);
  if (target.size() > longestPath) return FileError::NameTooLong;
  if (target == path) return FileError::None;
  const bool onlyCaseDiffers = strcasecmp(target.c_str(), path.c_str()) == 0;
  if (!onlyCaseDiffers && exists(target)) return FileError::AlreadyExists;
  return moveFile(path, target) == 0 ? FileError::None : lastError();
}

std::string FileService::unusedName(const std::string& folder, const std::string& name) const {
  if (!exists(paths::join(folder, name))) return name;
  const size_t dot = name.find_last_of('.');
  const bool hasExtension = dot != std::string::npos && dot > 0;
  const std::string base = hasExtension ? name.substr(0, dot) : name;
  const std::string extension = hasExtension ? name.substr(dot) : "";
  for (int number = 2;; ++number) {
    const std::string candidate = base + " (" + std::to_string(number) + ")" + extension;
    if (!exists(paths::join(folder, candidate))) return candidate;
  }
}

FileError FileService::removeTree(const std::string& path, Batch& batch, int depth) {
  if (batch.isCancelled()) return FileError::Cancelled;
  FileInfo item;
  const FileError error = info(path, item);
  if (error != FileError::None) return error;
  if (item.isFolder) {
    if (depth >= deepestFolder) return FileError::NameTooLong;
    std::vector<std::string> children;
    {
      Folder directory(path);
      if (!directory) return lastError();
      while (const dirent* entry = directory.next()) children.push_back(entry->d_name);
    }
    for (const std::string& child : children) {
      const FileError childError = removeTree(paths::join(path, child), batch, depth + 1);
      if (childError != FileError::None) return childError;
    }
    if (removeFolder(path) != 0) return lastError();
  } else if (removeFile(path) != 0) {
    return lastError();
  }
  ++batch.progress.itemsDone;
  return FileError::None;
}

FileError FileService::copyFile(const std::string& source, const std::string& target, Batch& batch) {
  const std::string temporary = target + temporarySuffix;
  FileError result = FileError::None;
  {
    OpenFile input = open(source);
    if (!input) return FileError::Failed;
    OpenFile output = open(temporary, true);
    if (!output) return FileError::Failed;
    while (result == FileError::None) {
      if (batch.isCancelled()) {
        result = FileError::Cancelled;
        break;
      }
      const size_t received = input.read(batch.buffer.get(), copyBlockBytes);
      if (received == 0) break;
      errno = 0;
      if (!output.write(batch.buffer.get(), received)) result = errno == ENOSPC || errno == 0 ? FileError::NoSpace : FileError::Failed;
      batch.progress.bytesDone += received;
    }
    // A read error ends the loop just like the end of the file does.
    if (result == FileError::None && (output.position() != input.size() || !output.flush())) result = FileError::Failed;
  }
  if (result == FileError::None) {
    removeFile(target);
    if (moveFile(temporary, target) != 0) result = lastError();
  }
  if (result != FileError::None) removeFile(temporary);
  return result;
}

FileError FileService::resolveConflict(std::string& target, bool sourceIsFolder, Batch& batch, bool& skip, bool& merge) {
  FileInfo existing;
  if (info(target, existing) != FileError::None) return FileError::None;
  ConflictAnswer answer{batch.standingAnswer, true};
  if (!batch.hasStandingAnswer) {
    answer = batch.askConflict ? batch.askConflict(target) : ConflictAnswer{};
    batch.hasStandingAnswer = answer.applyToAll;
    batch.standingAnswer = answer.choice;
  }
  switch (answer.choice) {
    case ConflictChoice::Cancel:
      return FileError::Cancelled;
    case ConflictChoice::Skip:
      skip = true;
      return FileError::None;
    case ConflictChoice::Rename:
      target = paths::join(paths::parent(target), unusedName(paths::parent(target), paths::name(target)));
      return FileError::None;
    case ConflictChoice::Overwrite:
      if (existing.isFolder != sourceIsFolder) return FileError::AlreadyExists;
      if (isLeased(target)) return FileError::InUse;
      merge = existing.isFolder;
      return FileError::None;
  }
  return FileError::Failed;
}

FileError FileService::copyTree(const std::string& source, const std::string& requestedTarget, Batch& batch, int depth, bool removeSource) {
  if (batch.isCancelled()) return FileError::Cancelled;
  if (depth >= deepestFolder || requestedTarget.size() > longestPath) return FileError::NameTooLong;
  FileInfo item;
  FileError error = info(source, item);
  if (error != FileError::None) return error;

  std::string target = requestedTarget;
  bool skip = false, merge = false;
  error = resolveConflict(target, item.isFolder, batch, skip, merge);
  if (error != FileError::None || skip) return error;

  if (removeSource && !merge && volumeOf(source) == volumeOf(target)) {
    if (!item.isFolder) removeFile(target);
    if (moveFile(source, target) != 0) return lastError();
    ++batch.progress.itemsDone;
    batch.progress.bytesDone += item.size;
    return FileError::None;
  }

  if (!item.isFolder) {
    error = copyFile(source, target, batch);
    if (error == FileError::None && removeSource && removeFile(source) != 0) error = lastError();
    ++batch.progress.itemsDone;
    return error;
  }

  if (!merge && makeFolder(target) != 0) return lastError();
  std::vector<std::string> children;
  {
    Folder directory(source);
    if (!directory) return lastError();
    while (const dirent* entry = directory.next()) children.push_back(entry->d_name);
  }
  for (const std::string& child : children) {
    error = copyTree(paths::join(source, child), paths::join(target, child), batch, depth + 1, removeSource);
    if (error != FileError::None) return error;
  }
  // Fails harmlessly when a skipped file is still inside.
  if (removeSource) removeFolder(source);
  ++batch.progress.itemsDone;
  return FileError::None;
}

FileError FileService::perform(FileAction action, const std::vector<std::string>& sources, const std::string& destination,
                               FileProgress& progress, const ConflictHandler& askConflict) {
  Batch batch{progress, askConflict, {}};
  FolderTotals total;
  for (const std::string& source : sources) {
    if (!isAvailable(source)) return FileError::NoVolume;
    if (isVolumeRoot(source)) return FileError::IsProtected;
    if (action != FileAction::Copy && isLeased(source)) return FileError::InUse;
    if (action != FileAction::Delete && paths::isInside(destination, source)) return FileError::IntoItself;
    const FileError error = totals(source, total, &progress.cancelled);
    if (error != FileError::None) return error;
  }
  progress.itemsTotal = total.files + total.folders;
  progress.bytesTotal = action == FileAction::Delete ? 0 : total.bytes;

  if (action != FileAction::Delete) {
    if (!isAvailable(destination)) return FileError::NoVolume;
    const bool needsSpace = action == FileAction::Copy || volumeOf(sources.front()) != volumeOf(destination);
    const VolumeSpace space = spaceOf(destination);
    if (needsSpace && space.usedBytes + total.bytes + spareBytes > space.totalBytes) return FileError::NoSpace;
    batch.buffer = allocateFast<char>(copyBlockBytes);
    if (!batch.buffer) return FileError::Failed;
  }

  FileError result = FileError::None;
  for (const std::string& source : sources) {
    if (action == FileAction::Delete) {
      result = removeTree(source, batch, 0);
    } else {
      const bool sameFolder = strcasecmp(paths::parent(source).c_str(), destination.c_str()) == 0;
      if (sameFolder && action == FileAction::Move) continue;
      // Pasting into the folder it came from makes a numbered copy instead of asking.
      const std::string name = sameFolder ? unusedName(destination, paths::name(source)) : paths::name(source);
      result = copyTree(source, paths::join(destination, name), batch, 0, action == FileAction::Move);
    }
    if (result != FileError::None) break;
  }
  events.post({EventType::FilesChanged});
  return result;
}

FileError FileService::eraseVolume(const std::string& root, FileProgress& progress) {
  if (isLeased(root)) return FileError::InUse;
  DirectoryListing listing;
  const FileError error = list(root, listing);
  if (error != FileError::None) return error;
  Batch batch{progress, nullptr, {}};
  progress.itemsTotal = static_cast<uint32_t>(listing.size());
  for (size_t index = 0; index < listing.size(); ++index) {
    const FileError itemError = removeTree(paths::join(root, listing.nameOf(index)), batch, 0);
    if (itemError != FileError::None) return itemError;
  }
  events.post({EventType::FilesChanged});
  return FileError::None;
}

OpenFile FileService::open(const std::string& path, bool forWriting) {
  OpenFile file;
  if (!isAvailable(path)) return file;
  file.usesFlash = isOnFlash(path);
  struct stat status = {};
  file.descriptor = calling(file.usesFlash, [&] {
    const int descriptor = ::open(path.c_str(), forWriting ? O_WRONLY | O_CREAT | O_TRUNC : O_RDONLY, 0664);
    if (descriptor >= 0 && !forWriting) fstat(descriptor, &status);
    return descriptor;
  });
  if (!file) return file;
  file.service = this;
  file.path = path;
  file.length = static_cast<uint32_t>(status.st_size);
  if (!file.usesFlash) ++openCardFiles;
  return file;
}

FileError FileService::read(const std::string& path, LargeVector<char>& content, size_t limit) {
  if (!isAvailable(path)) return FileError::NoVolume;
  // Finishes a swap that a power cut interrupted between its two renames.
  if (!exists(path) && exists(path + backupSuffix)) moveFile(path + backupSuffix, path);
  OpenFile file = open(path);
  if (!file) return FileError::NotFound;
  if (file.size() > limit) return FileError::TooLarge;
  try {
    content.resize(file.size());
  } catch (const std::bad_alloc&) {
    return FileError::TooLarge;
  }
  return file.read(content.data(), content.size()) == content.size() ? FileError::None : FileError::Failed;
}

FileError FileService::remove(const std::string& path) {
  if (!isAvailable(path)) return FileError::NoVolume;
  return removeFile(path) == 0 ? FileError::None : lastError();
}

FileError FileService::replaceContent(const std::string& path, const char* data, size_t length) {
  return replaceContent(path, [data, length](OpenFile& file) { return file.write(data, length); });
}

FileError FileService::replaceContent(const std::string& path, const std::function<bool(OpenFile&)>& write) {
  if (!isAvailable(path)) return FileError::NoVolume;
  const std::string temporary = path + temporarySuffix;
  {
    OpenFile file = open(temporary, true);
    if (!file) return lastError();
    errno = 0;
    if (!write(file) || !file.flush()) {
      const FileError error = errno == ENOSPC || errno == 0 ? FileError::NoSpace : FileError::Failed;
      file.close();
      removeFile(temporary);
      return error;
    }
  }
  // LittleFS replaces atomically. FAT refuses to rename onto an existing file and needs the extra step.
  if (moveFile(temporary, path) == 0) return FileError::None;
  const std::string backup = path + backupSuffix;
  removeFile(backup);
  if (moveFile(path, backup) != 0 || moveFile(temporary, path) != 0) return lastError();
  removeFile(backup);
  return FileError::None;
}

FileService::Lease FileService::lease(const std::string& path) {
  LockGuard guard(leaseMutex);
  leases.push_back(path);
  return Lease(this, path);
}

bool FileService::isLeased(const std::string& path) const {
  LockGuard guard(leaseMutex);
  return std::any_of(leases.begin(), leases.end(), [&path](const std::string& leased) { return paths::isInside(leased, path); });
}

std::string describeSpace(const VolumeSpace& space) {
  return formatBytes(space.totalBytes - space.usedBytes) + " free of " + formatBytes(space.totalBytes);
}

}  // namespace cyborg
