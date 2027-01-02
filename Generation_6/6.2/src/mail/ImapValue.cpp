#include "ImapValue.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace cyborg::mail {

namespace {

constexpr int deepest = 24;
constexpr size_t mostValues = 20000, mostParts = 60;

class Parser {
 public:
  Parser(std::string_view source, std::vector<std::string>& texts) : line(source), literals(texts) {}

  void readList(ImapValue& target, char end, int depth) {
    target.kind = ImapValue::Kind::List;
    while (at < line.size()) {
      const char letter = line[at];
      if (letter == ' ' || letter == '\r' || letter == '\n') {
        ++at;
        continue;
      }
      if (letter == end && end != 0) {
        ++at;
        return;
      }
      if (letter == ')' || ++count > mostValues) {
        ++at;
        if (count > mostValues) return;
        continue;
      }
      ImapValue value;
      if (letter == '(') {
        ++at;
        if (depth >= deepest) return;
        readList(value, ')', depth + 1);
      } else if (letter == '"') {
        readQuoted(value);
      } else if (letter == '{') {
        readLiteral(value);
      } else {
        readWord(value);
      }
      target.items.push_back(std::move(value));
    }
  }

 private:
  void readQuoted(ImapValue& value) {
    value.kind = ImapValue::Kind::Text;
    for (++at; at < line.size() && line[at] != '"'; ++at) {
      if (line[at] == '\\' && at + 1 < line.size()) ++at;
      value.text += line[at];
    }
    ++at;
  }

  void readLiteral(ImapValue& value) {
    value.kind = ImapValue::Kind::Text;
    const size_t end = line.find('}', at);
    at = end == std::string_view::npos ? line.size() : end + 1;
    if (used < literals.size()) value.text = std::move(literals[used++]);
  }

  // A word may hold brackets with blanks and lists in them, such as BODY[HEADER.FIELDS (FROM TO)].
  void readWord(ImapValue& value) {
    value.kind = ImapValue::Kind::Word;
    int brackets = 0;
    for (; at < line.size(); ++at) {
      const char letter = line[at];
      if (letter == '[') ++brackets;
      if (letter == ']') brackets = std::max(0, brackets - 1);
      if (brackets == 0 && (letter == ' ' || letter == '(' || letter == ')' || letter == '\r' || letter == '\n')) break;
      value.text += letter;
    }
    if (isSameText(value.text, "NIL")) value = {};
  }

  std::string_view line;
  std::vector<std::string>& literals;
  size_t at = 0, used = 0, count = 0;
};

std::string pairValue(const ImapValue& list, std::string_view name) {
  // Long names come in pieces, so they are put into the form of a header and read like one.
  std::string header;
  for (size_t index = 0; index + 1 < list.items.size(); index += 2) {
    std::string value;
    for (const char letter : list.items[index + 1].text) value += letter == '"' || letter == '\\' ? std::string("\\") + letter : std::string(1, letter);
    header += "; " + list.items[index].text + "=\"" + value + "\"";
  }
  return parameter(header, name);
}

std::string lowerCase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char letter) { return static_cast<char>(std::tolower(letter)); });
  return text;
}

void addParts(const ImapValue& body, const std::string& section, std::vector<Part>& parts, int depth) {
  if (!body.isList() || depth > deepest || parts.size() >= mostParts) return;
  if (body.at(0).isList()) {
    for (size_t index = 0; index < body.items.size() && body.items[index].isList(); ++index) addParts(body.items[index], (section.empty() ? "" : section + ".") + std::to_string(index + 1), parts, depth + 1);
    return;
  }
  Part part;
  part.section = section.empty() ? "1" : section;
  part.type = lowerCase(body.at(0).text) + "/" + lowerCase(body.at(1).text);
  part.charset = pairValue(body.at(2), "charset");
  part.name = pairValue(body.at(2), "name");
  part.encoding = encodingFrom(body.at(5).text);
  part.size = body.at(6).number();
  // The rest depends on the type; the disposition is a list that starts with a text and goes on with a list.
  bool isMarked = false;
  for (size_t index = 7; index < body.items.size(); ++index) {
    const ImapValue& item = body.items[index];
    if (item.kind == ImapValue::Kind::Text && mainValue(item.text) == "attachment") {  // Not as the standard wants it, but clear enough.
      isMarked = true;
      if (const std::string name = parameter(item.text, "filename"); !name.empty()) part.name = name;
      break;
    }
    if (!item.isList() || item.at(0).kind != ImapValue::Kind::Text) continue;
    const std::string kind = lowerCase(item.at(0).text);
    if (kind != "attachment" && kind != "inline") continue;
    isMarked = kind == "attachment";
    const std::string name = pairValue(item.at(1), "filename");
    if (!name.empty()) part.name = name;
    break;
  }
  part.isAttachment = isMarked || !part.type.starts_with("text/") || !part.name.empty();
  parts.push_back(std::move(part));
}

}  // namespace

uint32_t ImapValue::number() const { return static_cast<uint32_t>(std::strtoul(text.c_str(), nullptr, 10)); }

const ImapValue& ImapValue::at(size_t index) const {
  static const ImapValue nothing;
  return index < items.size() ? items[index] : nothing;
}

const ImapValue* ImapValue::after(std::string_view word) const {
  for (size_t index = 0; index + 1 < items.size(); ++index) {
    if (items[index].is(word)) return &items[index + 1];
  }
  return nullptr;
}

ImapAssembler::State ImapAssembler::take(std::string& input) {
  for (;;) {
    if (literalLeft > 0) {
      const size_t count = std::min(literalLeft, input.size());
      literals.back().append(input, 0, count);
      input.erase(0, count);
      literalLeft -= count;
      if (literalLeft > 0) return State::Incomplete;
    }
    const size_t end = input.find('\n', scanned);
    if (end == std::string::npos) {
      scanned = input.size();
      return total + input.size() > largestResponse ? State::Damaged : State::Incomplete;
    }
    scanned = 0;
    std::string piece = input.substr(0, end);
    input.erase(0, end + 1);
    if (!piece.empty() && piece.back() == '\r') piece.pop_back();
    total += piece.size();
    if (total > largestResponse) return State::Damaged;
    // A line that ends with {123} goes on after so many bytes of anything.
    size_t open = piece.empty() || piece.back() != '}' ? std::string::npos : piece.rfind('{');
    if (open != std::string::npos && (open + 2 >= piece.size() || !std::all_of(piece.begin() + static_cast<std::ptrdiff_t>(open) + 1, piece.end() - 1, [](unsigned char letter) { return std::isdigit(letter); }))) open = std::string::npos;
    line += piece;
    if (open == std::string::npos) return State::Complete;
    const unsigned long length = std::strtoul(piece.c_str() + open + 1, nullptr, 10);
    total += length;
    if (length > largestResponse || total > largestResponse) return State::Damaged;
    literals.emplace_back();
    literals.back().reserve(length);
    literalLeft = length;
    if (length == 0) continue;
  }
}

ImapValue ImapAssembler::response() {
  ImapValue result;
  Parser(line, literals).readList(result, 0, 0);
  line.clear();
  literals.clear();
  total = scanned = 0;
  return result;
}

std::vector<Part> partsFrom(const ImapValue& structure) {
  std::vector<Part> parts;
  addParts(structure, "", parts, 0);
  return parts;
}

bool fitsInQuotes(std::string_view text) {
  return std::all_of(text.begin(), text.end(), [](char letter) { return static_cast<uint8_t>(letter) >= 32 && static_cast<uint8_t>(letter) < 127; });
}

std::string inQuotes(std::string_view text) {
  std::string result = "\"";
  for (const char letter : text) {
    if (letter == '\r' || letter == '\n' || letter == '\0') continue;  // Would end the command and start another.
    if (letter == '"' || letter == '\\') result += '\\';
    result += letter;
  }
  return result + "\"";
}

}  // namespace cyborg::mail
