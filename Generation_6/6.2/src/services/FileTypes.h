#pragma once

#include <cstdint>
#include <string>

namespace cyborg {

enum class FileError : uint8_t {
  None, NotFound, AlreadyExists, InvalidName, NameTooLong, NoSpace, InUse, IntoItself, NoVolume, IsProtected, TooLarge, Cancelled, Failed,
};

const char* describe(FileError error);

struct FileInfo {
  std::string path;
  bool isFolder = false;
  uint64_t size = 0;
  int64_t modifiedUtc = 0;
};

// Text helpers for absolute paths such as "/sdcard/Music/song.mp3".
namespace paths {

std::string join(const std::string& folder, const std::string& name);
std::string parent(const std::string& path);
std::string name(const std::string& path);
std::string stem(const std::string& path);       // Name without its extension.
std::string extension(const std::string& path);  // Lower case, without the dot.
bool isInside(const std::string& path, const std::string& folder);  // Also true when both are the same.
FileError validateName(const std::string& name);

}  // namespace paths

std::string formatBytes(uint64_t bytes);
std::string counted(size_t number, const char* singular, const char* plural);  // "1 file", "3 files"

}  // namespace cyborg
