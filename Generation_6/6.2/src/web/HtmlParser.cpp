#include "HtmlParser.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <utility>

#include "../core/Rtos.h"

namespace cyborg::web {

namespace {

constexpr size_t longestTag = 200 * 1024;       // Pictures written into the page make tags this long.
constexpr size_t longestAttribute = 120 * 1024;
constexpr size_t longestOrdinaryAttribute = 4096;
constexpr size_t longestTextPiece = 16384;
constexpr size_t mostInterrupted = 8;

struct Entity {
  const char* name;
  const char* text;
  bool mayLackSemicolon;
};
constexpr Entity entities[] = {
#include "Entities.inc.h"
};

template <typename... Names>
constexpr bool isOneOf(Name name, Names... names) {
  return ((name == names) || ...);
}

bool isVoid(Name n) {
  return isOneOf(n, Name::br, Name::img, Name::input, Name::hr, Name::meta, Name::link, Name::base, Name::col, Name::embed, Name::param, Name::source,
                 Name::track, Name::wbr, Name::basefont, Name::frame);
}

bool isFormatting(Name n) {
  return isOneOf(n, Name::a, Name::b, Name::big, Name::code, Name::em, Name::font, Name::i, Name::nobr, Name::s, Name::small, Name::strike, Name::strong, Name::tt, Name::u);
}

bool belongsInHead(Name n) {
  return isOneOf(n, Name::title, Name::meta, Name::link, Name::base, Name::basefont, Name::style, Name::script, Name::noscript, Name::template_, Name::head);
}

bool closesParagraph(Name n) {
  return isOneOf(n, Name::address, Name::article, Name::aside, Name::blockquote, Name::center, Name::details, Name::dialog, Name::dir, Name::div, Name::dl, Name::fieldset,
                 Name::figcaption, Name::figure, Name::footer, Name::form, Name::h1, Name::h2, Name::h3, Name::h4, Name::h5, Name::h6, Name::header, Name::hgroup, Name::hr) ||
         isOneOf(n, Name::main, Name::menu, Name::nav, Name::ol, Name::p, Name::pre, Name::search, Name::section, Name::summary, Name::table, Name::ul, Name::li, Name::dd,
                 Name::dt, Name::listing, Name::plaintext, Name::xmp);
}

bool isHeading(Name n) { return isOneOf(n, Name::h1, Name::h2, Name::h3, Name::h4, Name::h5, Name::h6); }
bool isCell(Name n) { return n == Name::td || n == Name::th; }
bool isRowGroup(Name n) { return isOneOf(n, Name::tbody, Name::thead, Name::tfoot); }
bool isTablePart(Name n) { return isOneOf(n, Name::table, Name::tbody, Name::thead, Name::tfoot, Name::tr, Name::caption, Name::colgroup, Name::col) || isCell(n); }
bool isRaw(Name n) { return isOneOf(n, Name::script, Name::style, Name::textarea, Name::title, Name::xmp, Name::iframe, Name::noembed, Name::noframes); }

bool isNameCharacter(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == ':' || c == '.' || static_cast<uint8_t>(c) >= 0x80; }

uint32_t fromWindows1252(uint32_t code) {
  // Numbers 128 to 159 mean control characters, but pages that use them mean these.
  static constexpr uint16_t table[32] = {0x20AC, 0x81,   0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D,   0x017D, 0x8F,
                                         0x90,   0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D,   0x017E, 0x0178};
  return code >= 0x80 && code < 0xA0 ? table[code - 0x80] : code;
}

// Decodes what starts at the "&". Returns how many characters it took, or zero.
size_t decodeOne(std::string_view text, bool inAttribute, std::string& output) {
  if (text.size() < 3) return 0;
  if (text[1] == '#') {
    const bool isHex = text[2] == 'x' || text[2] == 'X';
    size_t at = isHex ? 3 : 2;
    const size_t start = at;
    uint32_t code = 0;
    while (at < text.size() && (isHex ? std::isxdigit(static_cast<unsigned char>(text[at])) : std::isdigit(static_cast<unsigned char>(text[at])))) {
      const char c = text[at++];
      const int digit = c <= '9' ? c - '0' : (c | 32) - 'a' + 10;
      code = std::min<uint32_t>(0x110000, code * (isHex ? 16 : 10) + static_cast<uint32_t>(digit));
    }
    if (at == start) return 0;
    appendUtf8(output, fromWindows1252(code));
    return at < text.size() && text[at] == ';' ? at + 1 : at;
  }
  size_t end = 1;
  while (end < text.size() && end < 33 && std::isalnum(static_cast<unsigned char>(text[end]))) ++end;
  const bool hasSemicolon = end < text.size() && text[end] == ';';
  // Without a semicolon the longest name that is allowed to lack one counts.
  for (size_t length = end - 1; length >= 2; --length) {
    const std::string_view name = text.substr(1, length);
    const auto* found = std::lower_bound(std::begin(entities), std::end(entities), name, [](const Entity& item, std::string_view wanted) { return item.name < wanted; });
    const bool isWhole = length == end - 1;
    if (found != std::end(entities) && found->name == name && ((isWhole && hasSemicolon) || found->mayLackSemicolon)) {
      const size_t used = 1 + length + (isWhole && hasSemicolon ? 1 : 0);
      if (inAttribute && !(isWhole && hasSemicolon) && used < text.size() && (text[used] == '=' || std::isalnum(static_cast<unsigned char>(text[used])))) return 0;
      output += found->text;
      return used;
    }
  }
  return 0;
}

}  // namespace

std::string decodeEntities(std::string_view text, bool inAttribute) {
  std::string result;
  result.reserve(text.size());
  for (size_t at = 0; at < text.size();) {
    const size_t ampersand = std::min(text.find('&', at), text.size());
    result.append(text.substr(at, ampersand - at));
    at = ampersand;
    if (at == text.size()) break;
    const size_t used = decodeOne(text.substr(at), inAttribute, result);
    if (used == 0) result += text[at];
    at += std::max<size_t>(1, used);
  }
  return result;
}

HtmlParser::HtmlParser(Document& target, const ParserLimits& parserLimits) : document(target), limits(parserLimits) {
  html = document.createElement(Name::html);
  head = document.createElement(Name::head);
  body = document.createElement(Name::body);
  document.append(noNode, html);
  document.append(html, head);
  document.append(html, body);
  document.setPlaces(head, body);
  open = {html, head};
}

void HtmlParser::parseInto(Document& document, NodeId parent, std::string_view source) {
  const NodeId keptHead = document.head(), keptBody = document.body();
  ParserLimits limits;
  limits.largestScripts = source.size();
  HtmlParser parser(document, limits);
  document.remove(parser.html);  // A fragment has no use for the elements every page has.
  document.setPlaces(keptHead, keptBody);
  parser.isFragment = true;
  parser.headIsOpen = false;
  parser.open = {parent};
  parser.body = parent;
  parser.parse(source, true);
}

void HtmlParser::checkLimits() {
  if (document.nodeCount() > limits.mostNodes || document.bytes() > limits.largestMemory) truncated = true;
}

void HtmlParser::feed(std::string_view input) {
  if (truncated) return;
  // Working through what is waiting from the start each time would be slow for one long tag, so small pieces gather first.
  pending.append(input);
  const size_t used = parse(pending, false);
  pending.erase(0, used);
  breathe();
}

void HtmlParser::finish() {
  if (!truncated) parse(pending, true);
  pending = {};
  open = {html};
  interrupted.clear();
}

size_t HtmlParser::parse(std::string_view input, bool isLast) {
  size_t at = 0;
  while (at < input.size() && !truncated) {
    checkLimits();
    const std::string_view rest = input.substr(at);
    if (rawElement != Name::none) {
      // Text up to the matching end tag, which has to be complete to be recognised.
      const std::string end = "</" + std::string(document.names.textOf(rawElement));
      size_t close = std::min(rawSearched, rest.size());
      for (;; ++close) {
        close = rest.find('<', close);
        if (close == std::string_view::npos) break;
        const std::string_view candidate = rest.substr(close);
        if (!startsWithIgnoringCase(candidate, end) || (candidate.size() > end.size() && isNameCharacter(candidate[end.size()]))) continue;
        // An old habit hides scripts in comments, and there a script may contain another.
        const std::string_view before = rest.substr(0, close);
        const size_t comment = rawElement == Name::script && !dropsRaw ? before.rfind("<!--") : std::string_view::npos;
        const bool isNested = comment != std::string_view::npos && before.find("-->", comment) == std::string_view::npos && before.rfind("<script") != std::string_view::npos &&
                              before.rfind("<script") > comment && (before.rfind("</script") == std::string_view::npos || before.rfind("</script") < before.rfind("<script"));
        if (!isNested) break;
      }
      if (close == std::string_view::npos) {
        if (!isLast) {
          rawSearched = rest.size() - std::min(rest.size(), end.size());
          if (dropsRaw) at += std::exchange(rawSearched, 0);
          return at;
        }
        close = rest.size();
      }
      const bool isScript = rawElement == Name::script;
      if (isScript && scriptBytes + close > limits.largestScripts) dropsRaw = true;
      if (isScript && !dropsRaw) scriptBytes += close;
      if (!dropsRaw) addText(rest.substr(0, close), rawElement == Name::title || rawElement == Name::textarea);
      at += close;
      rawSearched = 0;
      const Name closed = rawElement;
      rawElement = Name::none;
      if (close == rest.size()) endTag(closed);
      continue;
    }
    const size_t bracket = rest.find('<');
    if (bracket != 0) {
      size_t length = std::min(bracket, rest.size());
      if (bracket == std::string_view::npos && !isLast) {
        if (length < longestTextPiece) return at;  // More may follow, and words should not be torn.
        const size_t ampersand = rest.rfind('&');  // Nor characters that are written as names.
        if (ampersand != std::string_view::npos && rest.size() - ampersand < 34) length = ampersand;
        const size_t space = rest.substr(0, length).rfind(' ');
        if (space != std::string_view::npos) length = space;
        if (length == 0) return at;
      }
      addText(rest.substr(0, length), true);
      at += length;
      continue;
    }
    if (rest.size() < 2 && !isLast) return at;
    const char next = rest.size() > 1 ? rest[1] : ' ';
    if (next == '!' || next == '?') {
      if (rest.size() < 4 && !isLast) return at;
      const bool isComment = rest.substr(0, 4) == "<!--", isData = rest.substr(0, 9) == "<![CDATA[";
      const std::string_view end = isComment ? "-->" : isData ? "]]>" : ">";
      const size_t close = rest.find(end, isComment ? 2 : 1);
      if (close == std::string_view::npos) {
        if (!isLast) return at;
        return input.size();
      }
      at += close + end.size();
      continue;
    }
    const char letter = next == '/' && rest.size() > 2 ? rest[2] : next;
    if (next == '/' && rest.size() < 3 && !isLast) return at;
    if (!std::isalpha(static_cast<unsigned char>(letter))) {  // Just a "<" in the text, or nonsense that browsers drop too.
      if (next == '/') {
        const size_t close = rest.find('>');
        if (close == std::string_view::npos && !isLast) return at;
        at += close == std::string_view::npos ? rest.size() : close + 1;
      } else {
        addText("<", false);
        ++at;
      }
      continue;
    }
    // The tag ends at the first ">" that is not inside quotes.
    size_t close = 1;
    char quote = 0;
    bool afterEquals = false;
    for (; close < rest.size(); ++close) {
      const char c = rest[close];
      if (quote) {
        if (c == quote) quote = 0;
      } else if ((c == '"' || c == '\'') && afterEquals) {
        quote = c;
      } else if (c == '>') {
        break;
      }
      if (!isSpace(c)) afterEquals = c == '=';
    }
    if (close == rest.size()) {
      if (!isLast && rest.size() < longestTag) return at;
      // An unclosed quote would swallow the rest of the page; browsers do the same, but here the text is worth more.
      const size_t simple = rest.find('>');
      if (simple == std::string_view::npos) return input.size();
      close = simple;
    }
    Tag tag;
    const bool isKnown = readTag(rest.substr(1, close - 1), tag);
    at += close + 1;
    if (!isKnown) continue;
    if (ignoredDepth > 0) {
      if (tag.name == ignoredName) ignoredDepth += tag.isEnd ? -1 : tag.isSelfClosing ? 0 : 1;
      if (ignoredDepth == 0 && currentName() == ignoredName) pop();
      continue;
    }
    if (tag.isEnd) {
      endTag(tag.name);
    } else {
      startTag(tag);
    }
  }
  return truncated ? input.size() : at;
}

bool HtmlParser::readTag(std::string_view text, Tag& tag) {
  if (!text.empty() && text.front() == '/') {
    tag.isEnd = true;
    text.remove_prefix(1);
  }
  size_t at = 0;
  while (at < text.size() && !isSpace(text[at]) && text[at] != '/') ++at;
  if (at == 0 || at > 60) return false;
  tag.name = document.names.add(lowerCase(text.substr(0, at)));
  if (tag.isEnd) return true;
  while (at < text.size()) {
    while (at < text.size() && (isSpace(text[at]) || text[at] == '/')) {
      if (text[at] == '/' && at + 1 == text.size()) tag.isSelfClosing = true;
      ++at;
    }
    const size_t nameStart = at;
    while (at < text.size() && !isSpace(text[at]) && text[at] != '=' && text[at] != '/') ++at;
    if (at == nameStart) {
      ++at;
      continue;
    }
    const std::string_view name = text.substr(nameStart, at - nameStart);
    while (at < text.size() && isSpace(text[at])) ++at;
    std::string_view value;
    if (at < text.size() && text[at] == '=') {
      ++at;
      while (at < text.size() && isSpace(text[at])) ++at;
      if (at < text.size() && (text[at] == '"' || text[at] == '\'')) {
        const size_t end = std::min(text.find(text[at], at + 1), text.size());
        value = text.substr(at + 1, end - at - 1);
        at = std::min(text.size(), end + 1);
      } else {
        const size_t valueStart = at;
        while (at < text.size() && !isSpace(text[at])) ++at;
        value = text.substr(valueStart, at - valueStart);
      }
    }
    if (name.size() > 60 || tag.attributes.size() >= 60) continue;
    const Name attributeName = document.names.add(lowerCase(name));
    const bool isLong = isOneOf(attributeName, Name::src, Name::href, Name::srcset, Name::style, Name::content, Name::dataSrc, Name::value);
    if (value.size() > (isLong ? longestAttribute : longestOrdinaryAttribute)) continue;
    const bool isRepeated = std::any_of(tag.attributes.begin(), tag.attributes.end(), [attributeName](const Attribute& item) { return item.name == attributeName; });
    if (!isRepeated) tag.attributes.push_back({attributeName, decoded(value, true)});
  }
  return true;
}

std::string_view HtmlParser::decoded(std::string_view raw, bool inAttribute) {
  if (raw.find('&') == std::string_view::npos) return document.texts.store(raw);
  return document.texts.store(decodeEntities(raw, inAttribute));
}

// ---- The tree ----

void HtmlParser::push(NodeId element) {
  if (static_cast<int>(open.size()) < limits.deepest) open.push_back(element);
}

void HtmlParser::pop() {
  if (open.size() > 1) open.pop_back();
}

bool HtmlParser::isOpen(Name name, bool stopsAtCells) const {
  for (size_t index = open.size(); index-- > 1;) {
    const Name candidate = document[open[index]].name;
    if (candidate == name) return true;
    if (candidate == Name::table || (stopsAtCells && (isCell(candidate) || candidate == Name::caption))) return false;
  }
  return false;
}

void HtmlParser::popUntil(Name name) {
  while (open.size() > 1) {
    const NodeId element = current();
    const Name popped = document[element].name;
    pop();
    if (popped == name) return;
    if (isFormatting(popped) && interrupted.size() < mostInterrupted) interrupted.insert(interrupted.begin(), element);
  }
}

void HtmlParser::reopenFormatting() {
  if (interrupted.empty() || isTablePart(currentName())) {
    if (!isCell(currentName()) && currentName() != Name::caption) return;
    interrupted.clear();
    return;
  }
  std::vector<NodeId> again;
  std::swap(again, interrupted);
  for (const NodeId element : again) {
    const NodeId copy = document.createElement(document[element].name);
    // The copy shares the attributes of the original.
    for (const Name name : {Name::href, Name::style, Name::class_, Name::color, Name::size}) {
      if (const std::string_view* value = document.attribute(element, name)) document.setAttribute(copy, name, *value);
    }
    document.append(current(), copy);
    push(copy);
  }
}

void HtmlParser::ensureBody() {
  if (!headIsOpen) return;
  headIsOpen = false;
  open = {html, body};
}

void HtmlParser::addText(std::string_view raw, bool decodesEntities) {
  if (ignoredDepth > 0 || raw.empty()) return;
  if (dropsNewline) {
    dropsNewline = false;
    if (raw.front() == '\r') raw.remove_prefix(1);
    if (!raw.empty() && raw.front() == '\n') raw.remove_prefix(1);
    if (raw.empty()) return;
  }
  const bool isBlank = std::all_of(raw.begin(), raw.end(), isSpace);
  const bool isInHeadElement = headIsOpen && open.size() > 2;
  if (headIsOpen && !isInHeadElement) {
    if (isBlank) return;
    ensureBody();
  }
  if (currentName() == Name::script || currentName() == Name::style) {
    document.append(current(), document.createText(document.texts.store(raw)));
    return;
  }
  const Name parent = currentName();
  const bool isMisplaced = parent == Name::table || isRowGroup(parent) || parent == Name::tr || parent == Name::colgroup;
  if (isBlank && (isMisplaced || (document[current()].firstChild == noNode && closesParagraph(parent) && parent != Name::pre))) return;
  if (!isBlank) reopenFormatting();
  const NodeId text = document.createText(decodesEntities ? decoded(raw, false) : document.texts.store(raw));
  if (!isMisplaced) {
    document.append(current(), text);
    return;
  }
  for (size_t index = open.size(); index-- > 1;) {  // Text between the cells of a table goes in front of the table.
    if (document[open[index]].name != Name::table) continue;
    document.insertBefore(document[open[index]].parent, text, open[index]);
    return;
  }
  document.append(current(), text);
}

NodeId HtmlParser::insert(Name name, const std::vector<Attribute>& attributes) {
  const NodeId element = document.createElement(name, attributes);
  const Name parent = currentName();
  const bool isMisplaced = !isTablePart(name) && (parent == Name::table || isRowGroup(parent) || parent == Name::tr) && !isOneOf(name, Name::script, Name::style, Name::form, Name::input);
  if (isMisplaced) {
    for (size_t index = open.size(); index-- > 1;) {
      if (document[open[index]].name != Name::table) continue;
      document.insertBefore(document[open[index]].parent, element, open[index]);
      return element;
    }
  }
  document.append(current(), element);
  return element;
}

void HtmlParser::closeImplied(Name incoming) {
  if (closesParagraph(incoming) && isOpen(Name::p, true)) popUntil(Name::p);
  if (isHeading(incoming) && isHeading(currentName())) pop();
  const auto closeItem = [&](Name item, Name other, Name listEnd) {
    for (size_t index = open.size(); index-- > 1;) {
      const Name name = document[open[index]].name;
      if (name == item || name == other) return popUntil(name);
      if (isOneOf(name, Name::ul, Name::ol, Name::dl, Name::table, Name::menu) || isCell(name) || name == listEnd) return;
    }
  };
  if (incoming == Name::li) closeItem(Name::li, Name::li, Name::ul);
  if (incoming == Name::dd || incoming == Name::dt) closeItem(Name::dd, Name::dt, Name::dl);
  if (incoming == Name::option && currentName() == Name::option) pop();
  if (incoming == Name::optgroup) {
    if (currentName() == Name::option) pop();
    if (currentName() == Name::optgroup) pop();
  }
  if (isOneOf(incoming, Name::rt, Name::rp) && isOneOf(currentName(), Name::rt, Name::rp)) pop();
  if (incoming == Name::a && isOpen(Name::a, true)) popUntil(Name::a);
  if (incoming == Name::button && isOpen(Name::button, true)) popUntil(Name::button);
  if (!isTablePart(incoming) || incoming == Name::table) return;

  // Rows, cells and groups close whatever part of the same table is still open.
  const auto closeInTable = [&](auto matches) {
    for (size_t index = open.size(); index-- > 1;) {
      const Name name = document[open[index]].name;
      if (name == Name::table) return;
      if (matches(name)) {
        popUntil(name);
        interrupted.clear();
        return;
      }
    }
  };
  if (!isOpen(Name::table, false)) return;
  closeInTable([](Name name) { return isCell(name) || name == Name::caption || name == Name::colgroup; });
  if (isCell(incoming)) return;
  closeInTable([](Name name) { return name == Name::tr; });
  if (incoming != Name::tr) closeInTable(isRowGroup);
}

void HtmlParser::startTag(Tag& tag) {
  const Name name = tag.name;
  if (name == Name::html || name == Name::body || name == Name::head) {
    if (isFragment) return;
    if (name == Name::body) ensureBody();
    const NodeId target = name == Name::html ? html : name == Name::body ? body : head;
    for (const Attribute& item : tag.attributes) {
      if (!document.has(target, item.name)) document.setAttribute(target, item.name, item.value);
    }
    return;
  }
  if (headIsOpen && !belongsInHead(name)) ensureBody();
  if (isOpen(Name::select, false) && !isOneOf(name, Name::option, Name::optgroup, Name::script, Name::hr)) {
    if (!isOneOf(name, Name::input, Name::select, Name::textarea, Name::button)) return;
    popUntil(Name::select);
    if (name == Name::select) return;
  }
  closeImplied(name);
  if (isCell(name) && isOpen(Name::table, false) && currentName() != Name::tr) push(insert(Name::tr, {}));
  if (!closesParagraph(name) && !isTablePart(name) && !belongsInHead(name)) reopenFormatting();
  const NodeId element = insert(name, tag.attributes);
  if (isVoid(name)) return;
  if (isOneOf(name, Name::svg, Name::math) || (name == Name::template_ && (limits.largestScripts == 0 || headIsOpen))) {
    if (tag.isSelfClosing) return;
    ignoredDepth = 1;
    ignoredName = name;
    open.push_back(element);
    return;
  }
  if (isRaw(name)) {
    rawElement = name;
    dropsRaw = name == Name::script && (limits.largestScripts == 0 || document.has(element, Name::src) || equalsIgnoringCase(document.attributeOr(element, Name::type), "application/ld+json"));
    open.push_back(element);  // Even at the deepest level, or its end tag would close something else.
    return;
  }
  dropsNewline = name == Name::pre || name == Name::textarea || name == Name::listing;
  push(element);
}

void HtmlParser::endTag(Name name) {
  if (name == Name::head) return ensureBody();
  if (isOneOf(name, Name::html, Name::body) || isVoid(name)) {
    if (name == Name::br) {
      Tag again;
      again.name = Name::br;
      startTag(again);
    }
    return;
  }
  if (name == Name::p && !isOpen(Name::p, true)) {
    ensureBody();
    insert(Name::p, {});  // Browsers make an empty paragraph of a stray end tag.
    return;
  }
  if (isHeading(name)) {  // An end tag for any level closes whichever heading is open.
    for (size_t index = open.size(); index-- > 1;) {
      const Name candidate = document[open[index]].name;
      if (isHeading(candidate)) {
        name = candidate;
        break;
      }
      if (isCell(candidate) || candidate == Name::table) return;
    }
  }
  const bool isForTable = isTablePart(name);
  if (!isOpen(name, !isForTable)) {
    interrupted.erase(std::remove_if(interrupted.begin(), interrupted.end(), [&](NodeId element) { return document[element].name == name; }), interrupted.end());
    return;
  }
  if (isFormatting(name)) {
    // Closed in the wrong order: whatever was opened inside goes on after it.
    popUntil(name);
    return;
  }
  // The end of an inline element does not close the blocks inside it.
  if (!closesParagraph(name) && !isForTable) {
    for (size_t index = open.size(); index-- > 1 && document[open[index]].name != name;) {
      if (closesParagraph(document[open[index]].name)) return;
    }
  }
  popUntil(name);
  if (isForTable) interrupted.clear();
}

}  // namespace cyborg::web
