#include "FileAssociations.h"

#include <algorithm>

#include "../config/Icons.h"
#include "FileTypes.h"

namespace cyborg {

FileAssociations& FileAssociations::instance() {
  static FileAssociations associations;
  return associations;
}

void FileAssociations::add(const char* extension, const char* appId, FileKind kind) {
  const auto existing = std::find_if(entries.begin(), entries.end(), [extension](const Entry& entry) { return entry.extension == extension; });
  if (existing != entries.end()) {
    *existing = {extension, appId, kind};
  } else {
    entries.push_back({extension, appId, kind});
  }
}

void FileAssociations::addEditor(const char* extension, const char* appId) { editors.push_back({extension, appId, FileKind::Other}); }

const char* FileAssociations::editorFor(const std::string& path) const {
  const std::string extension = paths::extension(path);
  const auto found = std::find_if(editors.begin(), editors.end(), [&extension](const Entry& entry) { return entry.extension == extension; });
  return found == editors.end() ? nullptr : found->appId;
}

const char* FileAssociations::appFor(const std::string& path) const {
  const std::string extension = paths::extension(path);
  for (const Entry& entry : entries) {
    if (entry.extension == extension) return entry.appId;
  }
  return nullptr;
}

FileKind FileAssociations::kindFor(const std::string& extension) const {
  for (const Entry& entry : entries) {
    if (entry.extension == extension) return entry.kind;
  }
  return FileKind::Other;
}

FileKind kindOfFile(const std::string& nameOrPath) { return FileAssociations::instance().kindFor(paths::extension(nameOrPath)); }

const char* iconOf(FileKind kind) {
  switch (kind) {
    case FileKind::Folder:
      return icons::folder;
    case FileKind::Text:
      return icons::fileText;
    case FileKind::Image:
      return icons::photo;
    case FileKind::Audio:
      return icons::music;
    case FileKind::Video:
      return icons::movie;
    case FileKind::Document:
      return icons::filePdf;
    case FileKind::Other:
      break;
  }
  return icons::file;
}

}  // namespace cyborg
