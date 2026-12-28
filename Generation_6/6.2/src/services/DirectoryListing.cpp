#include "DirectoryListing.h"

#include <strings.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace cyborg {

namespace {

// Compares runs of digits by value, so "track 9" sorts before "track 10".
int compareNatural(const char* left, const char* right) {
  while (*left && *right) {
    if (std::isdigit(static_cast<unsigned char>(*left)) && std::isdigit(static_cast<unsigned char>(*right))) {
      while (*left == '0') ++left;
      while (*right == '0') ++right;
      const char *leftEnd = left, *rightEnd = right;
      while (std::isdigit(static_cast<unsigned char>(*leftEnd))) ++leftEnd;
      while (std::isdigit(static_cast<unsigned char>(*rightEnd))) ++rightEnd;
      const auto leftLength = leftEnd - left, rightLength = rightEnd - right;
      if (leftLength != rightLength) return leftLength < rightLength ? -1 : 1;
      const int order = std::strncmp(left, right, leftLength);
      if (order != 0) return order;
      left = leftEnd;
      right = rightEnd;
      continue;
    }
    const int a = std::tolower(static_cast<unsigned char>(*left)), b = std::tolower(static_cast<unsigned char>(*right));
    if (a != b) return a < b ? -1 : 1;
    ++left;
    ++right;
  }
  return *left ? 1 : *right ? -1 : 0;
}

const char* extensionOf(const char* name) {
  const char* dot = std::strrchr(name, '.');
  return dot && dot != name ? dot + 1 : "";
}

}  // namespace

void DirectoryListing::add(const char* name, bool isFolder, uint64_t size, int64_t modifiedUtc) {
  if (isFull()) return;
  const auto offset = static_cast<uint32_t>(names.size());
  names.insert(names.end(), name, name + std::strlen(name) + 1);
  entries.push_back({offset, isFolder, static_cast<uint32_t>(std::min<uint64_t>(size, UINT32_MAX)), modifiedUtc});
}

void DirectoryListing::sort(SortOrder order, bool descending) {
  std::sort(entries.begin(), entries.end(), [this, order, descending](const Entry& a, const Entry& b) {
    if (a.isFolder != b.isFolder) return a.isFolder;
    const char *nameA = names.data() + a.nameOffset, *nameB = names.data() + b.nameOffset;
    int comparison = 0;
    switch (order) {
      case SortOrder::Name:
        break;
      case SortOrder::Size:
        comparison = a.size < b.size ? -1 : a.size > b.size ? 1 : 0;
        break;
      case SortOrder::Type:
        comparison = strcasecmp(extensionOf(nameA), extensionOf(nameB));
        break;
      case SortOrder::Modified:
        comparison = a.modifiedUtc < b.modifiedUtc ? -1 : a.modifiedUtc > b.modifiedUtc ? 1 : 0;
        break;
    }
    if (comparison == 0) comparison = compareNatural(nameA, nameB);
    return descending ? comparison > 0 : comparison < 0;
  });
}

int DirectoryListing::indexOf(const std::string& name) const {
  for (size_t index = 0; index < entries.size(); ++index) {
    if (name == nameOf(index)) return static_cast<int>(index);
  }
  return -1;
}

}  // namespace cyborg
