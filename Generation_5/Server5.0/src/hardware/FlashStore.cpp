#include "FlashStore.h"

#include <Preferences.h>

namespace cyborg {

namespace {

// Opened for each access, so that nothing is left open when the chip sleeps or restarts.
class Opened {
 public:
  Opened(const char* space, bool isReadOnly) : isOpen(preferences.begin(space, isReadOnly)) {}
  ~Opened() {
    if (isOpen) preferences.end();
  }
  Preferences preferences;
  const bool isOpen;
};

}  // namespace

std::optional<std::string> FlashStore::text(const char* key) const {
  Opened store(space, true);
  if (!store.isOpen || store.preferences.getType(key) != PT_STR) return std::nullopt;
  return std::string(store.preferences.getString(key).c_str());
}

std::optional<uint32_t> FlashStore::number(const char* key) const {
  Opened store(space, true);
  if (!store.isOpen || store.preferences.getType(key) != PT_U32) return std::nullopt;
  return store.preferences.getUInt(key);
}

std::vector<uint8_t> FlashStore::bytes(const char* key) const {
  Opened store(space, true);
  if (!store.isOpen || store.preferences.getType(key) != PT_BLOB) return {};
  std::vector<uint8_t> data(store.preferences.getBytesLength(key));
  data.resize(store.preferences.getBytes(key, data.data(), data.size()));
  return data;
}

bool FlashStore::putText(const char* key, const std::string& value) {
  Opened store(space, false);
  return store.isOpen && (store.preferences.putString(key, value.c_str()) == value.size());
}

bool FlashStore::putNumber(const char* key, uint32_t value) {
  Opened store(space, false);
  return store.isOpen && store.preferences.putUInt(key, value) == sizeof(value);
}

bool FlashStore::putBytes(const char* key, const void* data, size_t length) {
  Opened store(space, false);
  return store.isOpen && store.preferences.putBytes(key, data, length) == length;
}

void FlashStore::remove(const char* key) {
  Opened store(space, false);
  if (store.isOpen && store.preferences.isKey(key)) store.preferences.remove(key);
}

void FlashStore::clear() {
  Opened store(space, false);
  if (store.isOpen) store.preferences.clear();
}

}  // namespace cyborg
