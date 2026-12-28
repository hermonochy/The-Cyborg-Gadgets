#pragma once

#include <cstdint>
#include <string>

#include "../core/Memory.h"

namespace cyborg {

enum class SortOrder : uint8_t { Name, Size, Type, Modified };

// Entries of one folder. Names share a single block of PSRAM, so a folder with thousands of files costs
// a few dozen bytes per file and no internal RAM.
class DirectoryListing {
 public:
  static constexpr size_t maximumEntries = 4000;

  struct Entry {
    uint32_t nameOffset;
    bool isFolder;
    uint32_t size;
    int64_t modifiedUtc;
  };

  void add(const char* name, bool isFolder, uint64_t size, int64_t modifiedUtc);
  void sort(SortOrder order, bool descending);
  size_t size() const { return entries.size(); }
  bool isFull() const { return entries.size() >= maximumEntries; }
  const Entry& operator[](size_t index) const { return entries[index]; }
  const char* nameOf(size_t index) const { return names.data() + entries[index].nameOffset; }
  int indexOf(const std::string& name) const;

 private:
  LargeVector<Entry> entries;
  LargeVector<char> names;
};

}  // namespace cyborg
