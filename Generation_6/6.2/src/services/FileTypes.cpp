#include "FileTypes.h"

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>

namespace cyborg {

const char* describe(FileError error) {
  switch (error) {
    case FileError::None:
      return "Done";
    case FileError::NotFound:
      return "The file or folder no longer exists.";
    case FileError::AlreadyExists:
      return "That name is already in use here.";
    case FileError::InvalidName:
      return "Names cannot be empty, end in a dot or space, or contain \\ / : * ? \" < > |";
    case FileError::NameTooLong:
      return "That name or path is too long.";
    case FileError::NoSpace:
      return "There is not enough free space.";
    case FileError::InUse:
      return "The file is open in another application.";
    case FileError::IntoItself:
      return "A folder cannot be placed inside itself.";
    case FileError::NoVolume:
      return "The storage is not available.";
    case FileError::IsProtected:
      return "This folder is used by the system.";
    case FileError::TooLarge:
      return "The file is too large.";
    case FileError::Cancelled:
      return "Cancelled";
    case FileError::Failed:
      break;
  }
  return "The storage reported an error.";
}

namespace paths {

namespace {
constexpr size_t longestName = 200;  // FAT allows 255 UTF-16 units; this leaves room for "(2)" suffixes.
}

std::string join(const std::string& folder, const std::string& name) {
  return !folder.empty() && folder.back() == '/' ? folder + name : folder + "/" + name;
}

std::string parent(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  if (slash == std::string::npos || slash == 0) return "/";
  return path.substr(0, slash);
}

std::string name(const std::string& path) {
  const size_t slash = path.find_last_of('/');
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string stem(const std::string& path) {
  const std::string file = name(path);
  const size_t dot = file.find_last_of('.');
  return dot == std::string::npos || dot == 0 ? file : file.substr(0, dot);
}

std::string extension(const std::string& path) {
  const std::string file = name(path);
  const size_t dot = file.find_last_of('.');
  if (dot == std::string::npos || dot == 0) return "";
  std::string result = file.substr(dot + 1);
  std::transform(result.begin(), result.end(), result.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return result;
}

bool isInside(const std::string& path, const std::string& folder) {
  // FAT ignores case, so "/sdcard/Music" and "/sdcard/music" are the same folder.
  if (strncasecmp(path.c_str(), folder.c_str(), folder.size()) != 0) return false;
  return path.size() == folder.size() || path[folder.size()] == '/' || (!folder.empty() && folder.back() == '/');
}

FileError validateName(const std::string& name) {
  if (name.empty() || name == "." || name == "..") return FileError::InvalidName;
  if (name.size() > longestName) return FileError::NameTooLong;
  if (name.back() == '.' || name.back() == ' ' || name.front() == ' ') return FileError::InvalidName;
  for (const unsigned char c : name) {
    if (c < 0x20 || c == 0x7F || std::strchr("\\/:*?\"<>|", c)) return FileError::InvalidName;
  }
  return FileError::None;
}

}  // namespace paths

std::string formatBytes(uint64_t bytes) {
  static constexpr const char* units[] = {"bytes", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024 && unit < 4) {
    value /= 1024;
    ++unit;
  }
  char text[32];
  snprintf(text, sizeof(text), unit == 0 || value >= 100 ? "%.0f %s" : "%.1f %s", value, units[unit]);
  return text;
}

std::string counted(size_t number, const char* singular, const char* plural) { return std::to_string(number) + " " + (number == 1 ? singular : plural); }

}  // namespace cyborg
