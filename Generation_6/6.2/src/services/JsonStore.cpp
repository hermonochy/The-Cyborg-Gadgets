#include "JsonStore.h"

#include <unistd.h>

#include <memory>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr size_t largestDocument = 256 * 1024;
constexpr const char* systemFolder = "/system";

}  // namespace

LargeJsonAllocator* LargeJsonAllocator::instance() {
  static LargeJsonAllocator allocator;
  return &allocator;
}

std::string JsonStore::pathOf(const char* name) { return std::string(InternalFlash::mountPoint) + systemFolder + "/" + name + ".json"; }

bool JsonStore::load(const char* name, JsonDocument& document) {
  LargeVector<char> content;
  if (files.read(pathOf(name), content, largestDocument) != FileError::None) return false;
  const DeserializationError error = deserializeJson(document, content.data(), content.size());
  if (error) logWarning("store", "%s.json is damaged: %s", name, error.c_str());
  return !error;
}

void JsonStore::save(const char* name, const JsonDocument& document) {
  auto text = std::make_shared<std::string>();
  serializeJson(document, *text);
  jobs.submit([this, path = pathOf(name), text] {
    const FileError error = files.replaceContent(path, text->data(), text->size());
    if (error != FileError::None) logError("store", "%s: %s", path.c_str(), describe(error));
  });
}

void JsonStore::saveNow(const char* name, const JsonDocument& document) {
  std::string text;
  serializeJson(document, text);
  files.replaceContent(pathOf(name), text.data(), text.size());
}

bool JsonStore::contains(const char* name) const { return access(pathOf(name).c_str(), F_OK) == 0; }

void JsonStore::erase(const char* name) {
  jobs.submit([path = pathOf(name)] { unlink(path.c_str()); });
}

void JsonStore::eraseAll() {
  DirectoryListing listing;
  const std::string folder = std::string(InternalFlash::mountPoint) + systemFolder;
  if (files.list(folder, listing) != FileError::None) return;
  for (size_t index = 0; index < listing.size(); ++index) unlink(paths::join(folder, listing.nameOf(index)).c_str());
}

}  // namespace cyborg
