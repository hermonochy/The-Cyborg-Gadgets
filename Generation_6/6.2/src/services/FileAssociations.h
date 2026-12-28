#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cyborg {

enum class FileKind : uint8_t { Folder, Text, Image, Audio, Video, Other };

FileKind kindOfFile(const std::string& nameOrPath);
const char* iconOf(FileKind kind);

// Which application opens which extension. Applications register themselves; see AppDescriptor::fileExtensions.
class FileAssociations {
 public:
  static FileAssociations& instance();

  void add(const char* extension, const char* appId, FileKind kind);
  const char* appFor(const std::string& path) const;  // nullptr when nothing can open the file.
  FileKind kindFor(const std::string& extension) const;

 private:
  struct Entry {
    std::string extension;
    const char* appId;
    FileKind kind;
  };
  std::vector<Entry> entries;
};

}  // namespace cyborg
