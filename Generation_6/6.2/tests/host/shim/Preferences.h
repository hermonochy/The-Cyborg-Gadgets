#pragma once
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
// In-memory NVS shared by every instance.
class Preferences {
 public:
  struct Text : std::string {
    using std::string::string;
    Text(const std::string& s) : std::string(s) {}
  };
  static std::map<std::string, std::map<std::string, std::string>>& store() {
    static std::map<std::string, std::map<std::string, std::string>> data;
    return data;
  }
  static int& writes() {
    static int count = 0;
    return count;
  }
  bool begin(const char* name, bool readOnly) {
    space = name;
    return !readOnly || store().count(space);
  }
  void end() {}
  void clear() { store()[space].clear(); }
  bool isKey(const char* key) { return store()[space].count(key); }
  Text getString(const char* key) { return isKey(key) ? Text(store()[space][key]) : Text(); }
  void remove(const char* key) { store()[space].erase(key); }
  void putString(const char* key, const char* value) { check(key), store()[space][key] = value; }
  uint16_t getUShort(const char* key) { return isKey(key) ? static_cast<uint16_t>(std::stoi(store()[space][key])) : 0; }
  void putUShort(const char* key, uint16_t value) { check(key), store()[space][key] = std::to_string(value); }
  size_t getBytesLength(const char* key) { return isKey(key) ? store()[space][key].size() : 0; }
  size_t getBytes(const char* key, void* data, size_t length) {
    if (getBytesLength(key) == 0 || getBytesLength(key) > length) return 0;
    return std::memcpy(data, store()[space][key].data(), getBytesLength(key)), getBytesLength(key);
  }
  void putBytes(const char* key, const void* data, size_t length) { check(key), store()[space][key] = std::string(static_cast<const char*>(data), length); }

 private:
  void check(const char* key) {
    if (std::strlen(key) > 15) std::abort();  // NVS would refuse it.
    ++writes();
  }
  std::string space;
};
