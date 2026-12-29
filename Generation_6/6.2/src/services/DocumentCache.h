#pragma once

#include <string>
#include <vector>

#include "JsonStore.h"
#include "TimeService.h"

namespace cyborg {

// Keeps the last documents fetched from the internet, so that they can be read without a connection. When it is full,
// the entry that has not been used for longest makes room. Protected entries stay.
class DocumentCache {
 public:
  DocumentCache(JsonStore& jsonStore, TimeService& timeService, const char* cacheName, size_t mostEntries)
      : store(jsonStore), time(timeService), name(cacheName), capacity(mostEntries) {}

  void begin();  // Reads the index.

  bool load(const std::string& key, JsonDocument& document, int64_t* savedAtUtc = nullptr);
  bool contains(const std::string& key) const;
  void save(const std::string& key, const JsonDocument& document);
  void setProtected(const std::string& key, bool isProtected);
  void remove(const std::string& key);
  void clear(bool includingProtected = false);
  size_t count() const { return entries.size(); }

 private:
  struct Entry {
    std::string key;
    int slot;
    int64_t savedAtUtc;
    uint32_t lastUse;
    bool isProtected;
  };

  std::string slotName(int slot) const { return std::string(name) + "-" + std::to_string(slot); }
  std::vector<Entry>::iterator find(const std::string& key);
  void saveIndex() const;

  JsonStore& store;
  TimeService& time;
  const char* name;
  size_t capacity;
  std::vector<Entry> entries;
  uint32_t uses = 0;
};

}  // namespace cyborg
