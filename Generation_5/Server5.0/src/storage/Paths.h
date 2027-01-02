#pragma once

#include <string>
#include <string_view>

#include "../link/Protocol.h"

namespace cyborg::paths {

// Kept by the server: unfinished uploads and notes for recovering from a power cut. The name is a valid short name, so
// that FAT gives it no second one by which it could be reached.
inline constexpr std::string_view systemFolder = "/CYBORG.SYS";
inline constexpr std::string_view partialFolder = "/CYBORG.SYS/PARTIAL";
inline constexpr size_t longestPath = 255;

enum class Purpose : uint8_t { Look, Change };

// Brings a path from a gadget into its one accepted form: absolute, without "." and "..", without a slash at the end.
link::Status check(std::string_view path, link::Access access, Purpose purpose, std::string& clean);
bool isValidName(std::string_view name);
bool isInSystemFolder(std::string_view path);

std::string parentOf(std::string_view path);  // "/" for the top.
std::string_view nameOf(std::string_view path);
std::string join(std::string_view folder, std::string_view name);
bool isRoot(std::string_view path);

// FAT does not tell upper from lower case. Two paths are the same file exactly when these are equal.
std::string folded(std::string_view path);
bool isSameOrInside(std::string_view foldedPath, std::string_view foldedFolder);

}  // namespace cyborg::paths
