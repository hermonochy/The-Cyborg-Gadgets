#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace cyborg {

// Small values in the flash memory of the chip. They stay through updates and without power. The flash is not
// encrypted: whoever opens the case can read them.
class FlashStore {
 public:
  explicit FlashStore(const char* space) : space(space) {}  // At most 15 characters, as is every key.

  std::optional<std::string> text(const char* key) const;
  std::optional<uint32_t> number(const char* key) const;
  std::vector<uint8_t> bytes(const char* key) const;
  bool putText(const char* key, const std::string& value);
  bool putNumber(const char* key, uint32_t value);
  bool putBytes(const char* key, const void* data, size_t length);
  void remove(const char* key);
  void clear();

 private:
  const char* space;
};

}  // namespace cyborg
