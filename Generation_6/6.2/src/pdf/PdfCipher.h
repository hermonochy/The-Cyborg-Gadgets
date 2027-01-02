#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "PdfValue.h"

namespace cyborg::pdf {

class File;

// Many files are protected against changes only. They open without a password, but their contents are still encrypted.
// Returns the key of the file, or nothing when it takes a password or a method that is not known here.
std::string keyWithoutPassword(File& file, const Value& rules, std::string_view fileIdentifier, bool& usesAes);
std::string objectKey(const std::string& fileKey, uint32_t object, uint16_t generation, bool usesAes);

class StreamUnlocker {
 public:
  virtual ~StreamUnlocker() = default;
  virtual size_t run(uint8_t* data, size_t length, bool isLast) = 0;  // In place. Returns how much is left of it.
};
std::unique_ptr<StreamUnlocker> makeStreamUnlocker(bool usesAes, const std::string& key);

std::string md5(std::string_view data);

}  // namespace cyborg::pdf
