#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "MailMessage.h"

namespace cyborg::mail {

// One piece of what an IMAP server says: a word, a text or a list of further pieces.
struct ImapValue {
  enum class Kind : uint8_t { Nil, Word, Text, List } kind = Kind::Nil;
  std::string text;
  std::vector<ImapValue> items;

  bool isList() const { return kind == Kind::List; }
  bool is(std::string_view word) const { return kind == Kind::Word && isSameText(text, word); }
  uint32_t number() const;
  const ImapValue& at(size_t index) const;                    // An empty one beyond the end.
  const ImapValue* after(std::string_view word) const;        // What follows this word in a list of pairs.
};

// Puts the bytes of a response together until it is complete, literals included.
class ImapAssembler {
 public:
  static constexpr size_t largestResponse = 1024 * 1024;

  enum class State : uint8_t { Incomplete, Complete, Damaged };
  // Takes bytes from the front of input. After Complete, response() holds a line with everything that belongs to it.
  State take(std::string& input);
  ImapValue response();                                       // As a list, and makes room for the next one.

 private:
  std::string line;
  std::vector<std::string> literals;
  size_t literalLeft = 0;
  size_t total = 0;
  size_t scanned = 0;
};

// Files and texts of a message, from its BODYSTRUCTURE.
std::vector<Part> partsFrom(const ImapValue& structure);

std::string inQuotes(std::string_view text);                    // As IMAP wants it; only for what fits in quotation marks.
bool fitsInQuotes(std::string_view text);

}  // namespace cyborg::mail
