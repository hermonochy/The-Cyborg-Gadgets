#include "PdfValue.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cyborg::pdf {

namespace {
constexpr int deepest = 60;
constexpr size_t longestString = 1024 * 1024, mostItems = 400000;

int hexDigit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

const Value& nothing() {
  static const Value null;
  return null;
}
}  // namespace

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }
bool isDelimiter(char c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }

std::shared_ptr<Value::Body> Value::makeBody() { return std::allocate_shared<Body>(LargeAllocator<Body>()); }

Value Value::boolean(bool on) {
  Value value;
  value.type = Kind::Boolean;
  value.number = on;
  return value;
}
Value Value::integer(int32_t number) {
  Value value;
  value.type = Kind::Integer;
  value.number = number;
  return value;
}
Value Value::real(float number) {
  Value value;
  value.type = Kind::Real;
  value.fraction = std::isfinite(number) ? number : 0;
  return value;
}
Value Value::name(std::string_view text) {
  const auto body = makeBody();
  body->text.assign(text);
  Value value;
  value.type = Kind::Name;
  value.body = body;
  return value;
}
Value Value::string(Text text) {
  const auto body = makeBody();
  body->text = std::move(text);
  Value value;
  value.type = Kind::String;
  value.body = body;
  return value;
}
Value Value::operation(std::string_view text) {
  Value value;
  if (text.size() > sizeof(value.letters)) value = name(text);
  value.type = Kind::Operator;
  if (text.size() > sizeof(value.letters)) return value;
  value.extra = static_cast<uint16_t>(text.size());
  std::copy(text.begin(), text.end(), value.letters);
  return value;
}
Value Value::reference(uint32_t number, uint16_t generation) {
  Value value;
  value.type = Kind::Reference;
  value.number = static_cast<int32_t>(number);
  value.extra = generation;
  return value;
}
Value Value::array(LargeVector<Value> items) {
  const auto body = makeBody();
  body->items = std::move(items);
  Value value;
  value.type = Kind::Array;
  value.body = body;
  return value;
}
Value Value::dictionary(LargeVector<std::pair<Text, Value>> entries) {
  const auto body = makeBody();
  body->entries = std::move(entries);
  Value value;
  value.type = Kind::Dictionary;
  value.body = body;
  return value;
}
Value Value::stream(const Value& dictionary, uint32_t offset, uint32_t object, uint16_t generation) {
  const auto body = makeBody();
  if (dictionary.body) body->entries = dictionary.body->entries;
  body->offset = offset;
  body->object = object;
  body->generation = generation;
  Value value;
  value.type = Kind::Stream;
  value.body = body;
  return value;
}

int Value::toInt(int fallback) const {
  if (type == Kind::Integer) return number;
  if (type == Kind::Real) return static_cast<int>(std::clamp(fraction, -2.0e9f, 2.0e9f));
  return fallback;
}
std::string_view Value::text() const {
  if (type == Kind::Operator && !body) return {letters, extra};
  return body && (type == Kind::Name || type == Kind::String || type == Kind::Operator) ? std::string_view(body->text.data(), body->text.size()) : std::string_view();
}
size_t Value::size() const { return !body ? 0 : type == Kind::Array ? body->items.size() : isDictionary() ? body->entries.size() : 0; }
const Value& Value::operator[](size_t index) const { return type == Kind::Array && index < body->items.size() ? body->items[index] : nothing(); }
const Value& Value::operator[](std::string_view key) const {
  if (!isDictionary()) return nothing();
  for (const auto& [name, value] : body->entries) {
    if (std::string_view(name.data(), name.size()) == key) return value;
  }
  return nothing();
}
std::string_view Value::keyAt(size_t index) const { return isDictionary() && index < body->entries.size() ? std::string_view(body->entries[index].first.data(), body->entries[index].first.size()) : std::string_view(); }
const Value& Value::valueAt(size_t index) const { return isDictionary() && index < body->entries.size() ? body->entries[index].second : nothing(); }

// ---- Reading ----

void Parser::skipSpace() {
  while (at < text.size()) {
    if (isSpace(text[at])) {
      ++at;
    } else if (text[at] == '%') {
      while (at < text.size() && text[at] != '\n' && text[at] != '\r') ++at;
    } else {
      return;
    }
  }
}

Value Parser::next(bool joinsReferences) {
  isClosing = false;
  for (;;) {
    Value value = read(0, joinsReferences);
    if (!isClosing) return value;
    isClosing = false;  // A bracket that was never opened.
  }
}

Value Parser::readNumber() {
  const size_t start = at;
  bool isNegative = false, isReal = false;
  while (at < text.size() && (text[at] == '+' || text[at] == '-')) isNegative = text[at++] == '-' || isNegative;
  double whole = 0, part = 0, unit = 1;
  bool hasDigits = false;
  while (at < text.size()) {
    const char c = text[at];
    if (c >= '0' && c <= '9') {
      hasDigits = true;
      if (isReal) {
        unit /= 10;
        part += (c - '0') * unit;
      } else {
        whole = whole * 10 + (c - '0');
      }
    } else if (c == '.' && !isReal) {
      isReal = true;
    } else if (c != '-') {  // Some writers leave a minus in the middle of a number. It means nothing.
      break;
    } else if (!hasDigits) {
      isNegative = true;
    }
    ++at;
  }
  if (at == start) ++at;
  const double number = (isNegative ? -1 : 1) * (whole + part);
  // Some write a set of 32 bits, such as the permissions, without its sign.
  if (!isReal && number > 2147483647.0 && number <= 4294967295.0) return Value::integer(static_cast<int32_t>(static_cast<uint32_t>(number)));
  if (isReal || std::abs(number) > 2147483647.0) return Value::real(static_cast<float>(std::clamp(number, -3.0e30, 3.0e30)));
  return Value::integer(static_cast<int32_t>(number));
}

Value Parser::readName() {
  ++at;
  char kept[128];
  size_t length = 0;
  Text longer;
  while (at < text.size() && !isSpace(text[at]) && !isDelimiter(text[at])) {
    char c = text[at++];
    if (c == '#' && at + 1 < text.size() && hexDigit(text[at]) >= 0 && hexDigit(text[at + 1]) >= 0) {
      c = static_cast<char>(hexDigit(text[at]) << 4 | hexDigit(text[at + 1]));
      at += 2;
    }
    if (length < sizeof(kept)) {
      kept[length++] = c;
    } else {
      if (longer.empty()) longer.assign(kept, length);
      if (longer.size() < 4096) longer += c;
    }
  }
  if (at >= text.size()) hasRunOut = true;
  return Value::name(longer.empty() ? std::string_view(kept, length) : std::string_view(longer.data(), longer.size()));
}

Value Parser::readString() {
  ++at;
  Text result;
  int depth = 1;
  while (at < text.size() && result.size() < longestString) {
    char c = text[at++];
    if (c == '(') ++depth;
    if (c == ')' && --depth == 0) return Value::string(std::move(result));
    if (c == '\\' && at < text.size()) {
      c = text[at++];
      if (c >= '0' && c <= '7') {
        int code = c - '0';
        for (int digits = 1; digits < 3 && at < text.size() && text[at] >= '0' && text[at] <= '7'; ++digits) code = code * 8 + (text[at++] - '0');
        c = static_cast<char>(code);
      } else if (c == '\r' || c == '\n') {
        if (c == '\r' && at < text.size() && text[at] == '\n') ++at;
        continue;
      } else {
        c = c == 'n' ? '\n' : c == 'r' ? '\r' : c == 't' ? '\t' : c == 'b' ? '\b' : c == 'f' ? '\f' : c;
      }
    }
    result += c;
  }
  hasRunOut = true;
  return Value::string(std::move(result));
}

Value Parser::readHexString() {
  ++at;
  Text result;
  int high = -1;
  while (at < text.size() && result.size() < longestString) {
    const char c = text[at++];
    if (c == '>') {
      if (high >= 0) result += static_cast<char>(high << 4);
      return Value::string(std::move(result));
    }
    const int digit = hexDigit(c);
    if (digit < 0) continue;
    if (high < 0) {
      high = digit;
    } else {
      result += static_cast<char>(high << 4 | digit);
      high = -1;
    }
  }
  hasRunOut = true;
  return Value::string(std::move(result));
}

Value Parser::read(int depth, bool joinsReferences) {
  skipSpace();
  if (at >= text.size()) {
    hasRunOut = true;
    return {};
  }
  const char c = text[at];
  if (c == '/') return readName();
  if (c == '(') return readString();
  if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') {
    Value number = readNumber();
    if (at >= text.size()) hasRunOut = true;
    if (!joinsReferences || number.kind() != Kind::Integer || number.toInt() < 0) return number;
    // "12 0 R" points to another object.
    size_t ahead = at;
    while (ahead < text.size() && isSpace(text[ahead])) ++ahead;
    const size_t digits = ahead;
    int generation = 0;
    while (ahead < text.size() && ahead - digits < 5 && text[ahead] >= '0' && text[ahead] <= '9') generation = generation * 10 + (text[ahead++] - '0');
    if (ahead == digits) return number;
    const size_t space = ahead;
    while (ahead < text.size() && isSpace(text[ahead])) ++ahead;
    if (ahead >= text.size()) hasRunOut = true;
    if (ahead == space || ahead >= text.size() || text[ahead] != 'R' || (ahead + 1 < text.size() && !isSpace(text[ahead + 1]) && !isDelimiter(text[ahead + 1]))) return number;
    at = ahead + 1;
    return Value::reference(static_cast<uint32_t>(number.toInt()), static_cast<uint16_t>(generation));
  }
  if (c == '<') {
    if (at + 1 < text.size() && text[at + 1] != '<') return readHexString();
    at += 2;
    LargeVector<std::pair<Text, Value>> entries;
    if (depth >= deepest) return {};
    while (entries.size() < mostItems) {
      skipSpace();
      if (at >= text.size()) break;
      if (text[at] == '>') {
        at += at + 1 < text.size() && text[at + 1] == '>' ? 2 : 1;
        return Value::dictionary(std::move(entries));
      }
      const Value key = read(depth + 1, true);
      if (!key.isName()) {
        if (std::exchange(isClosing, false)) continue;
        if (key.isOperator() && (key.text() == "endobj" || key.text() == "stream")) {  // The end is missing.
          at -= key.text().size();
          return Value::dictionary(std::move(entries));
        }
        continue;
      }
      Value value = read(depth + 1, true);
      if (std::exchange(isClosing, false)) {
        --at;  // A key without a value.
        value = {};
      }
      entries.emplace_back(Text(key.text()), std::move(value));
    }
    hasRunOut = true;
    return Value::dictionary(std::move(entries));
  }
  if (c == '[') {
    ++at;
    LargeVector<Value> items;
    if (depth >= deepest) return {};
    while (items.size() < mostItems) {
      skipSpace();
      if (at >= text.size()) break;
      if (text[at] == ']') {
        ++at;
        return Value::array(std::move(items));
      }
      Value value = read(depth + 1, joinsReferences);
      if (std::exchange(isClosing, false)) {
        if (text[at - 1] == '>') --at;
        return Value::array(std::move(items));
      }
      if (value.isOperator() && value.text() == "endobj") return Value::array(std::move(items));
      items.push_back(std::move(value));
    }
    hasRunOut = true;
    return Value::array(std::move(items));
  }
  if (c == ']' || c == '>' || c == ')') {
    ++at;
    isClosing = true;
    return {};
  }
  if (c == '{' || c == '}') {
    ++at;
    return Value::operation(std::string_view(&text[at - 1], 1));
  }
  const size_t start = at;
  while (at < text.size() && !isSpace(text[at]) && !isDelimiter(text[at])) ++at;
  if (at >= text.size()) hasRunOut = true;
  const std::string_view word = text.substr(start, at - start);
  if (word == "true") return Value::boolean(true);
  if (word == "false") return Value::boolean(false);
  if (word == "null") return {};
  return Value::operation(word);
}

}  // namespace cyborg::pdf
