#include "DocumentCache.h"

#include <algorithm>

namespace cyborg {

void DocumentCache::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!store.load(name, document)) return;
  for (const JsonObjectConst item : document["entries"].as<JsonArrayConst>()) {
    if (entries.size() >= capacity) break;
    Entry entry{item["key"] | "", item["slot"] | -1, item["saved"] | static_cast<int64_t>(0), item["use"] | 0u, item["keep"] | false};
    if (entry.key.empty() || entry.slot < 0) continue;
    uses = std::max(uses, entry.lastUse);
    entries.push_back(std::move(entry));
  }
}

std::vector<DocumentCache::Entry>::iterator DocumentCache::find(const std::string& key) {
  return std::find_if(entries.begin(), entries.end(), [&key](const Entry& entry) { return entry.key == key; });
}

bool DocumentCache::contains(const std::string& key) const {
  return std::any_of(entries.begin(), entries.end(), [&key](const Entry& entry) { return entry.key == key; });
}

bool DocumentCache::load(const std::string& key, JsonDocument& document, int64_t* savedAtUtc) {
  const auto entry = find(key);
  if (entry == entries.end() || !store.load(slotName(entry->slot).c_str(), document)) return false;
  entry->lastUse = ++uses;  // Written with the next change; not worth a flash write of its own.
  if (savedAtUtc) *savedAtUtc = entry->savedAtUtc;
  return true;
}

void DocumentCache::save(const std::string& key, const JsonDocument& document) {
  auto entry = find(key);
  if (entry == entries.end()) {
    int slot = 0;
    if (entries.size() >= capacity) {
      const auto oldest = std::min_element(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.isProtected != b.isProtected ? b.isProtected : a.lastUse < b.lastUse;
      });
      slot = oldest->slot;
      entries.erase(oldest);
    } else {
      while (std::any_of(entries.begin(), entries.end(), [slot](const Entry& item) { return item.slot == slot; })) ++slot;
    }
    entries.push_back({key, slot, 0, 0, false});
    entry = entries.end() - 1;
  }
  entry->savedAtUtc = time.nowUtc();
  entry->lastUse = ++uses;
  store.save(slotName(entry->slot).c_str(), document);
  saveIndex();
}

void DocumentCache::setProtected(const std::string& key, bool isProtected) {
  const auto entry = find(key);
  if (entry == entries.end() || entry->isProtected == isProtected) return;
  entry->isProtected = isProtected;
  saveIndex();
}

void DocumentCache::remove(const std::string& key) {
  const auto entry = find(key);
  if (entry == entries.end()) return;
  store.erase(slotName(entry->slot).c_str());
  entries.erase(entry);
  saveIndex();
}

void DocumentCache::clear(bool includingProtected) {
  for (auto entry = entries.begin(); entry != entries.end();) {
    if (entry->isProtected && !includingProtected) {
      ++entry;
      continue;
    }
    store.erase(slotName(entry->slot).c_str());
    entry = entries.erase(entry);
  }
  saveIndex();
}

void DocumentCache::saveIndex() const {
  JsonDocument document(LargeJsonAllocator::instance());
  document["entries"].to<JsonArray>();
  for (const Entry& entry : entries) {
    const JsonObject item = document["entries"].add<JsonObject>();
    item["key"] = entry.key;
    item["slot"] = entry.slot;
    item["saved"] = entry.savedAtUtc;
    item["use"] = entry.lastUse;
    item["keep"] = entry.isProtected;
  }
  store.save(name, document);
}

}  // namespace cyborg
