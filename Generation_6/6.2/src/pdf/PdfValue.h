#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../core/Memory.h"

namespace cyborg::pdf {

using Bytes = LargeVector<uint8_t>;
using Text = std::basic_string<char, std::char_traits<char>, LargeAllocator<char>>;

enum class Kind : uint8_t { Null, Boolean, Integer, Real, Name, String, Array, Dictionary, Stream, Reference, Operator };

// Anything a PDF file is made of. Copies share what is inside, which never changes once it has been read.
class Value {
 public:
  Value() = default;
  static Value boolean(bool on);
  static Value integer(int32_t number);
  static Value real(float number);
  static Value name(std::string_view text);
  static Value string(Text text);
  static Value reference(uint32_t number, uint16_t generation);
  static Value operation(std::string_view text);
  static Value array(LargeVector<Value> items);
  static Value dictionary(LargeVector<std::pair<Text, Value>> entries);
  static Value stream(const Value& dictionary, uint32_t offset, uint32_t object, uint16_t generation);

  Kind kind() const { return type; }
  bool isNull() const { return type == Kind::Null; }
  bool isNumber() const { return type == Kind::Integer || type == Kind::Real; }
  bool isName() const { return type == Kind::Name; }
  bool isName(std::string_view wanted) const { return type == Kind::Name && text() == wanted; }
  bool isString() const { return type == Kind::String; }
  bool isArray() const { return type == Kind::Array; }
  bool isDictionary() const { return type == Kind::Dictionary || type == Kind::Stream; }  // A stream has one in front.
  bool isStream() const { return type == Kind::Stream; }
  bool isReference() const { return type == Kind::Reference; }
  bool isOperator() const { return type == Kind::Operator; }

  bool toBool(bool fallback = false) const { return type == Kind::Boolean ? number != 0 : fallback; }
  int toInt(int fallback = 0) const;
  float toFloat(float fallback = 0) const { return type == Kind::Integer ? static_cast<float>(number) : type == Kind::Real ? fraction : fallback; }
  std::string_view text() const;                         // Of names, strings and operators.
  size_t size() const;                                   // Of arrays and dictionaries.
  const Value& operator[](size_t index) const;           // Null beyond the end.
  const Value& operator[](std::string_view key) const;   // Null when it is missing.
  std::string_view keyAt(size_t index) const;
  const Value& valueAt(size_t index) const;

  uint32_t objectNumber() const { return type == Kind::Reference ? static_cast<uint32_t>(number) : body ? body->object : 0; }
  uint16_t generation() const { return type == Kind::Reference ? extra : body ? body->generation : 0; }
  uint32_t offset() const { return body ? body->offset : 0; }  // Of a stream's data in the file.
  const void* identity() const { return body.get(); }

 private:
  struct Body {
    Text text;
    LargeVector<Value> items;
    LargeVector<std::pair<Text, Value>> entries;
    uint32_t offset = 0, object = 0;
    uint16_t generation = 0;
  };
  static std::shared_ptr<Body> makeBody();

  Kind type = Kind::Null;
  uint16_t extra = 0;
  union {
    int32_t number = 0;
    float fraction;
    char letters[4];  // Of an operator; extra says how many. Pages have thousands of them, so they need no memory.
  };
  std::shared_ptr<const Body> body;
};

// Reads values from memory. Used for the file itself and for what draws the pages.
class Parser {
 public:
  explicit Parser(std::string_view data, size_t start = 0) : text(data), at(start) {}

  // Null values that are not written as "null" mean the end or nonsense; see isAtEnd().
  Value next(bool joinsReferences = true);
  void skipSpace();
  bool isAtEnd() const { return at >= text.size(); }
  bool ranOut() const { return hasRunOut; }  // Something was still open at the end.
  size_t position() const { return at; }
  void seek(size_t position) { at = std::min(position, text.size()); }
  std::string_view rest() const { return text.substr(std::min(at, text.size())); }

 private:
  Value readNumber();
  Value readName();
  Value readString();
  Value readHexString();
  Value read(int depth, bool joinsReferences);

  std::string_view text;
  size_t at;
  bool hasRunOut = false;
  bool isClosing = false;  // The last thing read ended an array or a dictionary.
};

bool isSpace(char c);
bool isDelimiter(char c);

}  // namespace cyborg::pdf
