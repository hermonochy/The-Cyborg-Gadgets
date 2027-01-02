#include "Paths.h"

#include <ff.h>

namespace cyborg::paths {

namespace {

// Decodes one UTF-8 character and moves on. 0 for anything that is not valid.
uint32_t nextCharacter(std::string_view text, size_t& at) {
  const uint8_t first = static_cast<uint8_t>(text[at++]);
  if (first < 0x80) return first;
  const int more = first >= 0xF0 && first < 0xF5 ? 3 : first >= 0xE0 && first < 0xF0 ? 2 : first >= 0xC2 && first < 0xE0 ? 1 : 0;
  if (more == 0 || at + static_cast<size_t>(more) > text.size()) return 0;
  uint32_t value = first & (0x3F >> more);
  for (int index = 0; index < more; ++index) {
    const uint8_t next = static_cast<uint8_t>(text[at++]);
    if ((next & 0xC0) != 0x80) return 0;
    value = (value << 6) | (next & 0x3F);
  }
  const bool isOverlong = (more == 2 && value < 0x800) || (more == 3 && value < 0x10000);
  return isOverlong || (value >= 0xD800 && value < 0xE000) || value > 0x10FFFF ? 0 : value;
}

void append(std::string& text, uint32_t value) {
  if (value < 0x80) {
    text += static_cast<char>(value);
  } else if (value < 0x800) {
    text += static_cast<char>(0xC0 | (value >> 6));
    text += static_cast<char>(0x80 | (value & 0x3F));
  } else if (value < 0x10000) {
    text += static_cast<char>(0xE0 | (value >> 12));
    text += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (value & 0x3F));
  } else {
    text += static_cast<char>(0xF0 | (value >> 18));
    text += static_cast<char>(0x80 | ((value >> 12) & 0x3F));
    text += static_cast<char>(0x80 | ((value >> 6) & 0x3F));
    text += static_cast<char>(0x80 | (value & 0x3F));
  }
}

}  // namespace

bool isValidName(std::string_view name) {
  if (name.empty() || name == "." || name == "..") return false;
  if (name.back() == ' ' || name.back() == '.') return false;  // FAT would drop them and find another file.
  for (size_t at = 0; at < name.size();) {
    const uint32_t character = nextCharacter(name, at);
    if (character < 0x20 || character == 0x7F) return false;
    if (character < 0x80 && std::string_view("\"*:<>?|\\/").find(static_cast<char>(character)) != std::string_view::npos) return false;
  }
  return true;
}

link::Status check(std::string_view path, link::Access access, Purpose purpose, std::string& clean) {
  clean.clear();
  if (path.empty() || path.front() != '/' || path.size() > longestPath) return link::Status::InvalidPath;
  if (path.size() > 1 && path.back() == '/') path.remove_suffix(1);
  for (size_t at = 1; at < path.size();) {
    const size_t end = std::min(path.find('/', at), path.size());
    if (!isValidName(path.substr(at, end - at))) return link::Status::InvalidPath;
    at = end + 1;
  }
  clean = path;
  if (isInSystemFolder(path) && (access < link::Access::Owner || purpose == Purpose::Change)) return link::Status::PermissionDenied;
  return link::Status::Ok;
}

bool isInSystemFolder(std::string_view path) { return isSameOrInside(folded(path), systemFolder); }

std::string parentOf(std::string_view path) {
  const size_t slash = path.rfind('/');
  return std::string(slash == 0 || slash == std::string_view::npos ? "/" : path.substr(0, slash));
}

std::string_view nameOf(std::string_view path) { return path.substr(path.rfind('/') + 1); }

std::string join(std::string_view folder, std::string_view name) {
  std::string path(folder);
  if (path.empty() || path.back() != '/') path += '/';
  return path.append(name);
}

bool isRoot(std::string_view path) { return path == "/"; }

std::string folded(std::string_view path) {
  std::string result;
  result.reserve(path.size());
  for (size_t at = 0; at < path.size();) append(result, ff_wtoupper(nextCharacter(path, at)));
  return result;
}

bool isSameOrInside(std::string_view foldedPath, std::string_view foldedFolder) {
  if (foldedFolder == "/") return true;
  return foldedPath.starts_with(foldedFolder) && (foldedPath.size() == foldedFolder.size() || foldedPath[foldedFolder.size()] == '/');
}

}  // namespace cyborg::paths
