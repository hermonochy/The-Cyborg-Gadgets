#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace cyborg::web {

// Turns the bytes of a page into UTF-8, piece by piece. Knows UTF-8, UTF-16 and the single-byte encodings of Western,
// Central European, Cyrillic and Greek pages. East Asian encodings are recognised but cannot be read.
class TextDecoder {
 public:
  enum class Encoding : uint8_t { Unknown, Utf8, Latin1, CentralEuropean, Cyrillic, Koi8, Greek, Utf16Little, Utf16Big, Unsupported };

  static Encoding encodingFrom(std::string_view label);          // From names such as "iso-8859-1".
  static std::string_view charsetIn(std::string_view contentType);  // What follows "charset=".

  void setEncoding(Encoding chosen) { encoding = chosen; }       // From the server, which outranks the page.
  Encoding current() const { return encoding; }

  std::string decode(std::string_view bytes, bool isLast);

 private:
  void guess(std::string_view start);

  Encoding encoding = Encoding::Unknown;
  std::string held;
  bool hasStarted = false;
};

}  // namespace cyborg::web
