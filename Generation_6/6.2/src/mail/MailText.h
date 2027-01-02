#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The ways in which mail packs text and files into lines of plain letters, and reads them back. Everything that arrives
// is untrusted: damaged input gives less text, never an error.
namespace cyborg::mail {

// ---- Bodies ----

enum class Encoding : uint8_t { Plain, QuotedPrintable, Base64 };
Encoding encodingFrom(std::string_view name);
const char* nameOf(Encoding encoding);

// Unpacks a body that arrives in pieces.
class BodyDecoder {
 public:
  explicit BodyDecoder(Encoding bodyEncoding) : encoding(bodyEncoding) {}
  std::string decode(std::string_view piece, bool isLast = false);

 private:
  std::string fromBase64(std::string_view piece);
  std::string fromQuotedPrintable(std::string_view piece, bool isLast);

  Encoding encoding;
  uint32_t bits = 0;
  int bitCount = 0;
  bool hasEnded = false;
  std::string held;
};

std::string encodeBase64(std::string_view data);                    // In one line.
std::string decodeBase64(std::string_view text);
std::string encodeQuotedPrintable(std::string_view text);           // Lines end with CR LF and stay short.
// The text in UTF-8, whatever letters the sender used. Without control characters that would upset the screen.
std::string readableText(std::string_view bytes, std::string_view charset);

// ---- Headers ----

struct Address {
  std::string name;     // May be empty.
  std::string address;

  const std::string& shown() const { return name.empty() ? address : name; }
  bool operator==(const Address& other) const;  // The same mailbox, whatever the name.
};

std::string decodeHeader(std::string_view value);                   // Words such as =?utf-8?q?...?=, and folded lines.
std::string encodeHeader(std::string_view text);                    // Only what needs it. Folds long text.
std::vector<Address> parseAddresses(std::string_view value);
std::string formatAddress(const Address& address);                  // As a header wants it.
bool isMailAddress(std::string_view text);

// The value before the first ";", in lower case, and one of the parameters after it (RFC 2045 and 2231).
std::string mainValue(std::string_view header);
std::string parameter(std::string_view header, std::string_view name);

int64_t parseDate(std::string_view text);                           // Seconds since 1970, or zero.
std::string formatDate(int64_t utcSeconds);                         // In UTC, which says nothing about where the sender is.

// The header lines at the start of a message, unfolded.
class Headers {
 public:
  Headers() = default;
  explicit Headers(std::string_view block);
  std::string get(std::string_view name) const;                     // Raw; empty when it is missing.
  std::string text(std::string_view name) const { return decodeHeader(get(name)); }

 private:
  std::vector<std::pair<std::string, std::string>> fields;          // Names in lower case.
};

// ---- Folder names ----

std::string decodeFolderName(std::string_view name);                // From the odd UTF-7 of IMAP.
std::string encodeFolderName(std::string_view name);

bool isSameText(std::string_view a, std::string_view b);            // Apart from capitals.
std::string trimmed(std::string_view text);

}  // namespace cyborg::mail
