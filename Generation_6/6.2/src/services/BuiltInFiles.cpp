#include "BuiltInFiles.h"

#include <algorithm>
#include <cstring>

#include "../core/Log.h"
#include "FileService.h"
#include "JsonStore.h"

namespace cyborg {

namespace {

#include "BuiltInFiles.inc.h"

constexpr const char* recordName = "builtin";
constexpr size_t largestFile = 512 * 1024;

uint32_t checksumOf(const uint8_t* bytes, size_t size) {
  uint32_t sum = 2166136261u;
  for (size_t index = 0; index < size; ++index) sum = (sum ^ bytes[index]) * 16777619u;
  return sum;
}

std::string placeOf(const BuiltInFile& file) { return paths::join(FileService::internalFolder(), file.path); }

// 0 when there is no such file.
uint32_t checksumAt(FileService& files, const std::string& path) {
  LargeVector<char> content;
  if (!files.exists(path) || files.read(path, content, largestFile) != FileError::None) return files.exists(path) ? 1 : 0;
  return checksumOf(reinterpret_cast<const uint8_t*>(content.data()), content.size());
}

bool write(FileService& files, const BuiltInFile& file) {
  const std::string path = placeOf(file);
  if (!files.createFolders(paths::parent(path))) return false;
  const FileError error = files.replaceContent(path, reinterpret_cast<const char*>(file.content), file.size);
  if (error != FileError::None) logWarning("files", "%s was not written: %s", file.path, describe(error));
  return error == FileError::None;
}

}  // namespace

const std::vector<BuiltInFile>& builtInFiles() {
  static const std::vector<BuiltInFile> all(std::begin(packedFiles), std::end(packedFiles));
  return all;
}

const BuiltInFile* findBuiltInFile(const std::string& path) {
  for (const BuiltInFile& file : builtInFiles()) {
    if (path == file.path) return &file;
  }
  return nullptr;
}

void installBuiltInFiles(FileService& files, JsonStore& store) {
  if (!files.isAvailable(FileService::internalFolder())) return;
  uint32_t version = 2166136261u;
  for (const BuiltInFile& file : builtInFiles()) version = (version ^ file.checksum) * 16777619u;
  JsonDocument record(LargeJsonAllocator::instance());
  store.load(recordName, record);
  if (record["version"] == version) return;
  bool isComplete = true;
  for (const BuiltInFile& file : builtInFiles()) {
    const uint32_t before = record["files"][file.path] | 0u;
    if (before == file.checksum) continue;
    const uint32_t present = checksumAt(files, placeOf(file));
    const bool wasDeleted = present == 0 && before != 0, isOwn = present != 0 && present != before;
    if (!wasDeleted && !isOwn && !write(files, file)) {
      isComplete = false;
      continue;
    }
    record["files"][file.path] = file.checksum;
  }
  if (isComplete) record["version"] = version;
  store.saveNow(recordName, record);
  logInfo("files", "%u files of the system are on internal storage", static_cast<unsigned>(builtInFiles().size()));
}

int restoreBuiltInFiles(FileService& files) {
  int written = 0;
  for (const BuiltInFile& file : builtInFiles()) {
    if (files.exists(placeOf(file))) continue;
    if (!write(files, file)) return -1;
    ++written;
  }
  return written;
}

bool restoreBuiltInFile(FileService& files, const BuiltInFile& file) { return write(files, file); }

bool isUnchanged(FileService& files, const BuiltInFile& file) { return checksumAt(files, placeOf(file)) == file.checksum; }

}  // namespace cyborg
