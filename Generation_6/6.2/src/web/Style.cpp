#include "Style.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>
#include <unordered_map>

#include "../core/Rtos.h"
#include "Css.h"
#include "CssValues.h"

namespace cyborg::web {

static_assert(std::has_unique_object_representations_v<ComputedStyle>);

bool ComputedStyle::operator==(const ComputedStyle& other) const { return std::memcmp(this, &other, sizeof(*this)) == 0; }

inline namespace styling {  // Has a name, as Selector::Parts in the header is made of these.

constexpr float usualFontSize = 16;  // CSS pixels.
constexpr uint32_t linkColor = 0x0645AD;
constexpr size_t mostScopes = 3000;
constexpr size_t mostStyles = 6000;
constexpr int deepestVariable = 8;

struct Variable {
  uint32_t name;
  std::string_view value;
};
struct Scope {
  uint32_t parent = 0;
  std::vector<Variable> variables;
};

int listNumber(std::string_view text, int fallback) {
  const std::optional<float> number = parseNumber(text);
  return number ? static_cast<int>(*number) : fallback;
}

bool isBlockElement(Name n) {
  switch (n) {
    case Name::address: case Name::article: case Name::aside: case Name::blockquote: case Name::body: case Name::center: case Name::dd: case Name::details: case Name::dialog:
    case Name::dir: case Name::div: case Name::dl: case Name::dt: case Name::fieldset: case Name::figcaption: case Name::figure: case Name::footer: case Name::form:
    case Name::h1: case Name::h2: case Name::h3: case Name::h4: case Name::h5: case Name::h6: case Name::header: case Name::hgroup: case Name::hr: case Name::html:
    case Name::legend: case Name::listing: case Name::main: case Name::menu: case Name::nav: case Name::ol: case Name::optgroup: case Name::option: case Name::p:
    case Name::plaintext: case Name::pre: case Name::search: case Name::section: case Name::summary: case Name::ul: case Name::xmp: case Name::noscript: case Name::frame:
      return true;
    default:
      return false;
  }
}

bool isNeverShown(Name n) {
  switch (n) {
    case Name::head: case Name::title: case Name::meta: case Name::link: case Name::base: case Name::style: case Name::script: case Name::template_: case Name::param:
    case Name::source: case Name::track: case Name::col: case Name::colgroup: case Name::rp: case Name::noembed: case Name::noframes: case Name::basefont:
      return true;
    default:
      return false;
  }
}

}  // namespace styling

namespace {
// Until action returns false.
template <typename Action>
void forEachWord(std::string_view text, Action action) {
  for (size_t at = 0; at < text.size();) {
    while (at < text.size() && isSpace(text[at])) ++at;
    const size_t start = at;
    while (at < text.size() && !isSpace(text[at])) ++at;
    if (at > start && !action(text.substr(start, at - start))) return;
  }
}
}  // namespace

struct StyleEngine::Sheets {
  StyleSheets parsed;
};

inline namespace styling {

// Works through the document once for each calculation of styles.
class Calculator {
 public:
  Calculator(const Document& page, StyleSheets& styleSheets, const StyleEnvironment& surroundings, LargeVector<uint16_t>& numbers, LargeVector<ComputedStyle>& results)
      : document(page), sheets(styleSheets), environment(surroundings), styleNumbers(numbers), styles(results) {}

  void run() {
    sheets.sortKeys();
    for (size_t index = 1; index < sheets.media.size(); ++index) {
      MediaQuery& query = sheets.media[index];
      query.applies = sheets.media[query.outer].applies && mediaApplies(query.text, environment);
    }
    collectNames();
    scopes.assign(1, {});
    styles.clear();
    ComputedStyle initial;
    initial.fontSize = static_cast<uint16_t>(std::lround(usualFontSize * environment.scale * 16));
    rootFontSize = usualFontSize * environment.scale;
    initial.display = Display::Block;
    styleNumbers.assign(document.nodeCount(), 0);
    intern(initial);
    int sinceBreath = 0;
    for (NodeId id = document.root(); id != noNode;) {
      if (++sinceBreath % 32 == 0) breathe();
      const Node& node = document[id];
      const uint16_t parentNumber = styleNumbers[node.parent];
      if (node.kind == NodeKind::Text) {
        styleNumbers[id] = parentNumber;
        id = document.following(id, noNode);
        continue;
      }
      const ComputedStyle parent = styles[parentNumber];
      ComputedStyle style = compute(id, node, parent);
      styleNumbers[id] = intern(style);
      if (id == document.root()) rootFontSize = static_cast<float>(style.fontSize) / 16;
      id = document.following(id, noNode, style.display == Display::None);
    }
  }

  // Without collectNames() before, names are looked up in the document each time.
  bool matches(NodeId id, const Rule& rule) const { return matchesFrom(id, rule.firstCompound, rule.firstCompound + rule.compounds); }
  void collectNames();
  NodeId scope = noNode;  // What :scope means.

 private:
  ComputedStyle compute(NodeId id, const Node& node, const ComputedStyle& parent);
  void applyDefaults(NodeId id, Name name, ComputedStyle& style, const ComputedStyle& parent);
  void applyAttributes(NodeId id, Name name, ComputedStyle& style);
  void apply(const Declaration& item, ComputedStyle& style, const ComputedStyle& parent);
  bool applyKeyword(Property property, std::string_view value, ComputedStyle& style, const ComputedStyle& parent);
  void applyBorder(std::string_view value, ComputedStyle& style, int firstSide, int lastSide);
  void applyFont(std::string_view value, ComputedStyle& style, const ComputedStyle& parent);
  void setFontSize(float pixels, ComputedStyle& style) const;
  void setColor(std::string_view value, uint32_t& target, bool& isSet, const ComputedStyle& style) const;
  Measures measures(const ComputedStyle& style) const {
    return {environment.scale, static_cast<float>(style.fontSize) / 16, rootFontSize, static_cast<float>(environment.width), static_cast<float>(environment.height)};
  }
  std::string substituted(std::string_view value, uint32_t scope, int depth) const;
  bool matchesFrom(NodeId id, uint32_t compound, uint32_t end) const;
  bool matchesCompound(NodeId id, const Compound& compound) const;
  bool hasNames() const { return !firstClass.empty(); }
  bool hasClass(NodeId id, uint32_t hash) const;
  bool matchesPseudo(NodeId id, const PseudoTest& test) const;
  int positionOf(NodeId id, bool fromEnd, bool sameName) const;
  NodeId elementBefore(NodeId id) const;
  uint16_t intern(const ComputedStyle& style);

  const Document& document;
  StyleSheets& sheets;
  const StyleEnvironment& environment;
  LargeVector<uint16_t>& styleNumbers;
  LargeVector<ComputedStyle>& styles;
  std::unordered_multimap<uint32_t, uint16_t> known;
  std::vector<Scope> scopes;
  float rootFontSize = 23;
  LargeVector<uint32_t> firstClass;  // For each node, where its class names begin; one more at the end.
  LargeVector<uint32_t> classes;
  LargeVector<uint32_t> identifiers;

  struct Candidate {
    uint32_t rule;
    uint16_t specificity;
  };
  std::vector<Candidate> candidates;
  std::vector<Declaration> inlineDeclarations;
};

void Calculator::collectNames() {
  firstClass.assign(document.nodeCount() + 1, 0);
  identifiers.assign(document.nodeCount(), 0);
  classes.clear();
  for (NodeId id = 0; id < document.nodeCount(); ++id) {
    firstClass[id] = static_cast<uint32_t>(classes.size());
    if (!document.isElement(id)) continue;
    if (const std::string_view* identifier = document.attribute(id, Name::id)) identifiers[id] = hashName(trimmed(*identifier));
    forEachWord(document.attributeOr(id, Name::class_), [&](std::string_view word) {
      classes.push_back(hashName(word));
      return true;
    });
  }
  firstClass[document.nodeCount()] = static_cast<uint32_t>(classes.size());
}

bool Calculator::hasClass(NodeId id, uint32_t hash) const {
  if (hasNames()) {
    const uint32_t *begin = classes.data() + firstClass[id], *end = classes.data() + firstClass[id + 1];
    return std::find(begin, end, hash) != end;
  }
  bool isFound = false;
  forEachWord(document.attributeOr(id, Name::class_), [&](std::string_view word) { return !(isFound = hashName(word) == hash); });
  return isFound;
}

uint16_t Calculator::intern(const ComputedStyle& style) {
  const uint32_t hash = hashName({reinterpret_cast<const char*>(&style), sizeof(style)});
  const auto [first, last] = known.equal_range(hash);
  for (auto entry = first; entry != last; ++entry) {
    if (styles[entry->second] == style) return entry->second;
  }
  if (styles.size() >= mostStyles) return first != last ? first->second : 0;
  styles.push_back(style);
  known.emplace(hash, static_cast<uint16_t>(styles.size() - 1));
  return static_cast<uint16_t>(styles.size() - 1);
}

// ---- Matching ----

NodeId Calculator::elementBefore(NodeId id) const {
  do id = document[id].previous;
  while (id != noNode && document[id].kind != NodeKind::Element);
  return id;
}

int Calculator::positionOf(NodeId id, bool fromEnd, bool sameName) const {
  const Name name = document[id].name;
  int position = 1;
  for (NodeId other = fromEnd ? document[id].next : document[id].previous; other != noNode; other = fromEnd ? document[other].next : document[other].previous) {
    if (document[other].kind == NodeKind::Element && (!sameName || document[other].name == name)) ++position;
  }
  return position;
}

bool Calculator::matchesPseudo(NodeId id, const PseudoTest& test) const {
  const auto isNth = [&](int position) {
    if (test.step == 0) return position == test.start;
    const int distance = position - test.start;
    return distance % test.step == 0 && distance / test.step >= 0;
  };
  switch (test.kind) {
    case PseudoClass::FirstChild:
      return elementBefore(id) == noNode;
    case PseudoClass::LastChild:
      return positionOf(id, true, false) == 1;
    case PseudoClass::OnlyChild:
      return elementBefore(id) == noNode && positionOf(id, true, false) == 1;
    case PseudoClass::FirstOfType:
      return positionOf(id, false, true) == 1;
    case PseudoClass::LastOfType:
      return positionOf(id, true, true) == 1;
    case PseudoClass::NthChild:
      return isNth(positionOf(id, false, false));
    case PseudoClass::NthLastChild:
      return isNth(positionOf(id, true, false));
    case PseudoClass::NthOfType:
      return isNth(positionOf(id, false, true));
    case PseudoClass::Root:
      return id == document.root();
    case PseudoClass::Link:
      return document.is(id, Name::a) && document.has(id, Name::href);
    case PseudoClass::Checked:
      return document.has(id, Name::checked) || document.has(id, Name::selected);
    case PseudoClass::Disabled:
      return document.has(id, Name::disabled);
    case PseudoClass::Enabled:
      return !document.has(id, Name::disabled);
    case PseudoClass::Empty:
      return document[id].firstChild == noNode;
    case PseudoClass::Scope:
      return id == (scope == noNode ? document.root() : scope);
    case PseudoClass::AnyOf:
      for (uint32_t index = 0; index < test.choices; ++index) {
        if (matches(id, sheets.choices[test.firstChoice + index])) return true;
      }
      return false;
    case PseudoClass::Has: {
      int left = 200;  // Of a large element only the beginning is searched.
      for (NodeId inner = document.following(id, id); inner != noNode && left-- > 0; inner = document.following(inner, id)) {
        for (uint32_t index = 0; index < test.choices; ++index) {
          if (document.isElement(inner) && matches(inner, sheets.choices[test.firstChoice + index])) return true;
        }
      }
      return false;
    }
    case PseudoClass::Never:
      return false;
  }
  return false;
}

bool Calculator::matchesCompound(NodeId id, const Compound& compound) const {
  if (compound.element != Name::none && document[id].name != compound.element) return false;
  if (compound.id && (hasNames() ? identifiers[id] : hashName(trimmed(document.attributeOr(id, Name::id)))) != compound.id) return false;
  for (uint32_t index = 0; index < compound.classes; ++index) {
    if (!hasClass(id, sheets.classHashes[compound.firstClass + index])) return false;
  }
  for (uint32_t index = 0; index < compound.excludedClasses; ++index) {
    if (hasClass(id, sheets.classHashes[compound.firstClass + compound.classes + index])) return false;
  }
  for (uint32_t index = 0; index < compound.attributes; ++index) {
    const AttributeTest& test = sheets.attributeTests[compound.firstAttribute + index];
    const std::string_view* held = document.attribute(id, test.name);
    if (!held) return false;
    const std::string_view value = *held, wanted = test.value;
    bool fits = true;
    switch (test.kind) {
      case AttributeTest::Kind::Present:
        break;
      case AttributeTest::Kind::Equals:
        fits = value == wanted;
        break;
      case AttributeTest::Kind::Word: {
        fits = false;
        for (const std::string_view word : splitValue(value)) fits = fits || word == wanted;
        break;
      }
      case AttributeTest::Kind::Prefix:
        fits = value == wanted || (value.size() > wanted.size() && value.substr(0, wanted.size()) == wanted && value[wanted.size()] == '-');
        break;
      case AttributeTest::Kind::Start:
        fits = !wanted.empty() && value.substr(0, wanted.size()) == wanted;
        break;
      case AttributeTest::Kind::End:
        fits = !wanted.empty() && value.size() >= wanted.size() && value.substr(value.size() - wanted.size()) == wanted;
        break;
      case AttributeTest::Kind::Contains:
        fits = !wanted.empty() && value.find(wanted) != std::string_view::npos;
        break;
    }
    if (!fits) return false;
  }
  for (uint32_t index = 0; index < compound.pseudos; ++index) {
    const PseudoTest& test = sheets.pseudoTests[compound.firstPseudo + index];
    if (matchesPseudo(id, test) == test.isNegated) return false;
  }
  return true;
}

bool Calculator::matchesFrom(NodeId id, uint32_t index, uint32_t end) const {
  const Compound& compound = sheets.compounds[index];
  if (!matchesCompound(id, compound)) return false;
  if (index + 1 == end) return true;
  switch (compound.toNext) {
    case Combinator::Child: {
      const NodeId parent = document[id].parent;
      return parent != noNode && matchesFrom(parent, index + 1, end);
    }
    case Combinator::Descendant:
      for (NodeId parent = document[id].parent; parent != noNode; parent = document[parent].parent) {
        if (matchesFrom(parent, index + 1, end)) return true;
      }
      return false;
    case Combinator::Next: {
      const NodeId before = elementBefore(id);
      return before != noNode && matchesFrom(before, index + 1, end);
    }
    case Combinator::Later:
      for (NodeId before = elementBefore(id); before != noNode; before = elementBefore(before)) {
        if (matchesFrom(before, index + 1, end)) return true;
      }
      return false;
    case Combinator::None:
      return false;
  }
  return false;
}

// ---- Defaults ----

void Calculator::setFontSize(float pixels, ComputedStyle& style) const {
  style.fontSize = static_cast<uint16_t>(std::lround(std::clamp(pixels, 4.0f, 400.0f) * 16));
}

void Calculator::applyDefaults(NodeId id, Name name, ComputedStyle& style, const ComputedStyle& parent) {
  const float em = static_cast<float>(parent.fontSize) / 16;
  const auto spaceAround = [&](float above) { style.margin[Top] = style.margin[Bottom] = Extent::pixels(above); };
  const auto heading = [&](float size, float space) {
    setFontSize(em * size, style);
    spaceAround(em * size * space);
    style.isBold = true;
  };
  if (isBlockElement(name)) style.display = Display::Block;
  if (isNeverShown(name) || document.has(id, Name::hidden)) style.display = Display::None;
  switch (name) {
    case Name::body:
      style.margin[Top] = style.margin[Bottom] = Extent::pixels(8);
      style.margin[Left] = style.margin[Right] = Extent::pixels(12);
      break;
    case Name::h1: heading(1.7f, 0.5f); break;
    case Name::h2: heading(1.4f, 0.6f); break;
    case Name::h3: heading(1.2f, 0.7f); break;
    case Name::h4: heading(1.0f, 0.8f); break;
    case Name::h5: case Name::h6: heading(0.9f, 0.9f); break;
    case Name::p: case Name::dl: spaceAround(em * 0.7f); break;
    case Name::blockquote:
      spaceAround(em * 0.7f);
      style.margin[Left] = Extent::pixels(4);
      style.padding[Left] = Extent::pixels(12);
      style.border[Left] = 3;
      break;
    case Name::figure: spaceAround(em * 0.7f); break;
    case Name::figcaption: case Name::small: setFontSize(em * 0.85f, style); break;
    case Name::big: setFontSize(em * 1.2f, style); break;
    case Name::ul: case Name::menu: case Name::dir: case Name::ol:
      if (parent.display != Display::ListItem) spaceAround(em * 0.6f);
      style.padding[Left] = Extent::pixels(em * 1.1f);
      style.display = Display::Block;
      style.listStyle = name == Name::ol ? ListStyle::Decimal : parent.display == Display::ListItem ? ListStyle::Circle : ListStyle::Disc;
      break;
    case Name::li: style.display = Display::ListItem; break;
    case Name::dt: style.isBold = true; break;
    case Name::dd: style.margin[Left] = Extent::pixels(em); break;
    case Name::pre: case Name::listing: case Name::plaintext: case Name::xmp:
      style.isMono = true;
      style.whiteSpace = WhiteSpace::Pre;
      setFontSize(em * 0.85f, style);
      spaceAround(em * 0.6f);
      break;
    case Name::code: case Name::kbd: case Name::samp: case Name::tt:
      if (!parent.isMono) setFontSize(em * 0.9f, style);
      style.isMono = true;
      break;
    case Name::b: case Name::strong: style.isBold = true; break;
    case Name::i: case Name::em: case Name::cite: case Name::dfn: case Name::var: case Name::address: style.isItalic = true; break;
    case Name::u: case Name::ins: style.decoration |= decorationUnderline; break;
    case Name::s: case Name::strike: case Name::del: style.decoration |= decorationLineThrough; break;
    case Name::abbr: break;
    case Name::a:
      if (document.has(id, Name::href)) {
        style.color = linkColor;
        style.decoration |= decorationUnderline;
      }
      break;
    case Name::mark:
      style.background = 0xFFF176;
      style.hasBackground = true;
      style.color = 0;
      break;
    case Name::sub: case Name::sup:
      style.verticalAlign = name == Name::sub ? VerticalAlign::Sub : VerticalAlign::Super;
      setFontSize(em * 0.75f, style);
      break;
    case Name::center: style.textAlign = TextAlign::Center; break;
    case Name::hr:
      spaceAround(em * 0.5f);
      style.border[Top] = 1;
      style.borderColor = 0x909090;
      style.hasBorderColor = true;
      break;
    case Name::nobr: style.whiteSpace = WhiteSpace::NoWrap; break;
    case Name::table:
      style.display = Display::Table;
      style.margin[Bottom] = Extent::pixels(em * 0.4f);
      style.textAlign = TextAlign::Start;
      break;
    case Name::caption:
      style.display = Display::TableCaption;
      style.textAlign = TextAlign::Center;
      break;
    case Name::thead: case Name::tbody: case Name::tfoot: style.display = Display::TableRowGroup; break;
    case Name::tr: style.display = Display::TableRow; break;
    case Name::th: case Name::td:
      style.display = Display::TableCell;
      for (Extent& side : style.padding) side = Extent::pixels(3);
      style.verticalAlign = VerticalAlign::Middle;
      if (name == Name::th) {
        style.isBold = true;
        style.textAlign = TextAlign::Center;
      }
      break;
    case Name::fieldset:
      spaceAround(em * 0.4f);
      for (Extent& side : style.padding) side = Extent::pixels(8);
      for (uint8_t& side : style.border) side = 1;
      style.borderColor = 0x909090;
      style.hasBorderColor = true;
      break;
    case Name::summary: style.isBold = true; break;
    case Name::button: case Name::input: case Name::select: case Name::textarea: case Name::img: case Name::video: case Name::audio: case Name::iframe: case Name::object:
    case Name::embed: case Name::progress: case Name::meter: case Name::svg:
      style.display = Display::InlineBlock;
      style.textIndent = 0;
      style.transform = TextTransform::None;
      if (name == Name::button) style.textAlign = TextAlign::Center;
      break;
    case Name::rt: setFontSize(em * 0.6f, style); break;
    case Name::dialog:
      if (!document.has(id, Name::open)) style.display = Display::None;
      break;
    default:
      break;
  }
  if (name == Name::input && equalsIgnoringCase(document.attributeOr(id, Name::type), "hidden")) style.display = Display::None;
}

// What older pages say with attributes instead of style sheets.
void Calculator::applyAttributes(NodeId id, Name name, ComputedStyle& style) {
  if (document[id].attributeCount == 0) return;
  uint32_t color;
  float alpha;
  if (const std::string_view* value = document.attribute(id, Name::bgcolor)) {
    if (parseColor(*value, color, alpha)) style.background = color, style.hasBackground = true;
  }
  if (const std::string_view* value = name == Name::body ? document.attribute(id, Name::text) : name == Name::font ? document.attribute(id, Name::color) : nullptr) {
    if (parseColor(*value, color, alpha)) style.color = color;
  }
  if (name == Name::font) {
    if (const std::string_view* value = document.attribute(id, Name::size)) {
      static constexpr float sizes[] = {0.63f, 0.82f, 1.0f, 1.13f, 1.5f, 2.0f, 3.0f};
      const int number = listNumber(*value, 3), level = !value->empty() && ((*value)[0] == '+' || (*value)[0] == '-') ? 3 + number : number;
      setFontSize(usualFontSize * environment.scale * sizes[std::clamp(level, 1, 7) - 1], style);
    }
    if (const std::string_view* face = document.attribute(id, Name::face)) style.isMono = style.isMono || lowerCase(*face).find("courier") != std::string::npos;
  }
  if (const std::string_view* value = name == Name::img || name == Name::svg ? nullptr : document.attribute(id, Name::align)) {
    const std::string side = lowerCase(*value);
    if (name == Name::table) {
      if (side == "center") style.margin[Left] = style.margin[Right] = Extent{};
    } else if (side == "center" || side == "middle") {
      style.textAlign = TextAlign::Center;
    } else if (side == "right") {
      style.textAlign = TextAlign::End;
    } else if (side == "left") {
      style.textAlign = TextAlign::Start;
    }
  }
  if (name == Name::td || name == Name::th || name == Name::tr) {
    const std::string side = lowerCase(document.attributeOr(id, Name::valign));
    if (side == "top") style.verticalAlign = VerticalAlign::Top;
    if (side == "bottom") style.verticalAlign = VerticalAlign::Bottom;
    if (document.has(id, Name::nowrap)) style.whiteSpace = WhiteSpace::NoWrap;
  }
  if (name == Name::td || name == Name::th) {
    const NodeId table = document.ancestor(id, Name::table);
    if (table != noNode) {
      const int lines = listNumber(document.attributeOr(table, Name::border, "0"), 1);
      if (document.has(table, Name::border) && lines > 0) {
        for (uint8_t& side : style.border) side = 1;
        style.borderColor = 0x909090;
        style.hasBorderColor = true;
      }
      if (const std::string_view* padding = document.attribute(table, Name::cellpadding)) {
        for (Extent& side : style.padding) side = Extent::pixels(static_cast<float>(std::clamp(listNumber(*padding, 1), 0, 12)));
      }
    }
  }
  if (name == Name::table || name == Name::td || name == Name::th || name == Name::hr) {
    if (const std::string_view* value = document.attribute(id, Name::width)) {
      std::string text(*value);
      if (!text.empty() && std::isdigit(static_cast<unsigned char>(text.back()))) text += "px";
      if (const std::optional<Extent> width = parseExtent(text, measures(style))) style.width = *width;
    }
  }
}

// ---- Declarations ----

std::string Calculator::substituted(std::string_view value, uint32_t scope, int depth) const {
  std::string result;
  size_t at = 0;
  while (at < value.size()) {
    const size_t start = value.find("var(", at);
    if (start == std::string_view::npos || depth > deepestVariable) {
      result.append(value.substr(at));
      break;
    }
    result.append(value.substr(at, start - at));
    size_t end = start + 4;
    int brackets = 1;
    size_t comma = std::string_view::npos;
    for (; end < value.size() && brackets > 0; ++end) {
      if (value[end] == '(') ++brackets;
      if (value[end] == ')') --brackets;
      if (value[end] == ',' && brackets == 1 && comma == std::string_view::npos) comma = end;
    }
    const size_t close = brackets == 0 ? end - 1 : end;
    const uint32_t name = hashName(trimmed(value.substr(start + 4, std::min(comma, close) - start - 4)));
    const std::string_view* found = nullptr;
    for (uint32_t current = scope;; current = scopes[current].parent) {
      const std::vector<Variable>& list = scopes[current].variables;
      for (size_t index = list.size(); index-- > 0 && !found;) {
        if (list[index].name == name) found = &list[index].value;
      }
      if (found || current == 0) break;
    }
    if (found && !equalsIgnoringCase(*found, "initial")) {
      result += substituted(*found, scope, depth + 1);
    } else if (comma != std::string_view::npos) {
      result += substituted(value.substr(comma + 1, close - comma - 1), scope, depth + 1);
    }
    if (result.size() > 2000) break;
    at = end;
  }
  return result;
}

void Calculator::setColor(std::string_view value, uint32_t& target, bool& isSet, const ComputedStyle& style) const {
  if (equalsIgnoringCase(value, "currentcolor")) {
    target = style.color;
    isSet = true;
    return;
  }
  uint32_t color;
  float alpha;
  if (!parseColor(value, color, alpha)) return;
  isSet = alpha > 0.15f;  // Faint tints would come out as solid colours.
  target = color;
}

void Calculator::applyBorder(std::string_view value, ComputedStyle& style, int firstSide, int lastSide) {
  int width = 2;
  bool isDrawn = false;
  for (const std::string_view part : splitValue(value)) {
    const std::string word = lowerCase(part);
    if (word == "none" || word == "hidden") {
      isDrawn = false;
      width = 0;
      break;
    }
    if (word == "solid" || word == "dashed" || word == "dotted" || word == "double" || word == "groove" || word == "ridge" || word == "inset" || word == "outset") {
      isDrawn = true;
    } else if (word == "thin") {
      width = 1;
    } else if (word == "thick") {
      width = 4;
    } else if (const std::optional<Amount> amount = parseAmount(word, measures(style))) {
      width = amount->pixels > 0 ? std::max(1, static_cast<int>(amount->pixels / environment.scale + 0.5f)) : 0;
    } else {
      setColor(part, style.borderColor, style.hasBorderColor, style);
      uint32_t color;
      float alpha;
      if (parseColor(part, color, alpha) && alpha <= 0.05f) width = 0;
    }
  }
  for (int side = firstSide; side <= lastSide; ++side) style.border[side] = static_cast<uint8_t>(isDrawn ? std::min(width, 12) : 0);
}

void Calculator::applyFont(std::string_view value, ComputedStyle& style, const ComputedStyle& parent) {
  bool hasSize = false;
  for (const std::string_view part : splitValue(value)) {
    if (hasSize) break;
    const std::string word = lowerCase(part);
    if (word == "bold" || word == "bolder" || word == "700" || word == "600" || word == "800" || word == "900") {
      style.isBold = true;
    } else if (word == "italic" || word == "oblique") {
      style.isItalic = true;
    } else if (word == "normal") {
      style.isBold = style.isItalic = false;
    } else {
      const size_t slash = word.find('/');
      const std::string size = word.substr(0, slash);
      if (!parseAmount(size, measures(parent))) continue;
      hasSize = true;
      apply({Property::FontSize, false, 0, size}, style, parent);
      if (slash != std::string::npos) apply({Property::LineHeight, false, 0, std::string_view(word).substr(slash + 1)}, style, parent);
    }
  }
  apply({Property::FontFamily, false, 0, value}, style, parent);
}

// Values that every property understands.
bool Calculator::applyKeyword(Property property, std::string_view value, ComputedStyle& style, const ComputedStyle& parent) {
  const bool inherits = equalsIgnoringCase(value, "inherit");
  const bool isUnset = equalsIgnoringCase(value, "unset") || equalsIgnoringCase(value, "revert") || equalsIgnoringCase(value, "revert-layer");
  if (!inherits && !isUnset && !equalsIgnoringCase(value, "initial")) return false;
  static const ComputedStyle initial;
  const ComputedStyle& source = inherits ? parent : initial;
  const ComputedStyle& handedDown = inherits || isUnset ? parent : initial;  // For properties that are inherited anyway.
  switch (property) {
    case Property::Color: style.color = handedDown.color; break;
    case Property::BackgroundColor: case Property::Background: style.background = source.background, style.hasBackground = source.hasBackground; break;
    case Property::FontSize: style.fontSize = parent.fontSize; break;
    case Property::FontWeight: style.isBold = handedDown.isBold; break;
    case Property::FontStyle: style.isItalic = handedDown.isItalic; break;
    case Property::FontFamily: style.isMono = handedDown.isMono; break;
    case Property::Font: style.fontSize = parent.fontSize, style.isBold = handedDown.isBold, style.isItalic = handedDown.isItalic, style.isMono = handedDown.isMono; break;
    case Property::TextAlign: style.textAlign = handedDown.textAlign; break;
    case Property::TextDecoration: style.decoration = source.decoration; break;
    case Property::WhiteSpace: style.whiteSpace = handedDown.whiteSpace; break;
    case Property::LineHeight: style.lineHeight = handedDown.lineHeight; break;
    case Property::ListStyle: style.listStyle = handedDown.listStyle; break;
    case Property::TextTransform: style.transform = handedDown.transform; break;
    case Property::Width: style.width = source.width; break;
    case Property::MaxWidth: style.maxWidth = source.maxWidth; break;
    case Property::Height: style.height = source.height; break;
    case Property::Margin: std::copy(source.margin, source.margin + 4, style.margin); break;
    case Property::Padding: std::copy(source.padding, source.padding + 4, style.padding); break;
    case Property::Border: std::copy(source.border, source.border + 4, style.border); break;
    case Property::Position: style.position = source.position; break;
    case Property::Float: style.floating = source.floating; break;
    case Property::Display: if (inherits) style.display = parent.display; break;
    default: break;
  }
  return true;
}

void Calculator::apply(const Declaration& item, ComputedStyle& style, const ComputedStyle& parent) {
  std::string resolved;
  std::string_view value = item.value;
  if (value.find("var(") != std::string_view::npos) {
    resolved = substituted(value, style.variables, 0);
    value = trimmed(resolved);
    if (value.empty()) return;
  }
  if (applyKeyword(item.property, value, style, parent)) return;
  const Measures relative = measures(style);
  const auto word = [&] { return lowerCase(value); };
  const auto setSide = [&](Extent& target, std::string_view text, bool mayBeAuto) {
    const std::optional<Extent> extent = parseExtent(text, relative);
    if (extent && (mayBeAuto || !extent->isAuto())) target = *extent;
  };
  const auto setSides = [&](Extent (&target)[4], bool mayBeAuto) {
    const std::vector<std::string_view> parts = splitValue(value);
    if (parts.empty() || parts.size() > 4) return;
    setSide(target[Top], parts[0], mayBeAuto);
    setSide(target[Right], parts[parts.size() > 1 ? 1 : 0], mayBeAuto);
    setSide(target[Bottom], parts[parts.size() > 2 ? 2 : 0], mayBeAuto);
    setSide(target[Left], parts[parts.size() > 3 ? 3 : parts.size() > 1 ? 1 : 0], mayBeAuto);
  };
  const auto setPair = [&](Extent& first, Extent& second, bool mayBeAuto) {
    const std::vector<std::string_view> parts = splitValue(value);
    if (parts.empty()) return;
    setSide(first, parts[0], mayBeAuto);
    setSide(second, parts.back(), mayBeAuto);
  };
  switch (item.property) {
    case Property::Display: {
      const std::string kind = word();
      if (kind == "none") style.display = Display::None;
      else if (kind == "block" || kind == "flow-root" || kind == "grid" || kind == "-webkit-box") style.display = Display::Block;
      else if (kind == "inline" || kind == "contents" || kind == "ruby") style.display = Display::Inline;
      else if (kind == "inline-block" || kind == "inline-flex" || kind == "inline-grid" || kind == "inline-table") style.display = Display::InlineBlock;
      else if (kind == "flex") style.display = Display::Flex;
      else if (kind == "list-item") style.display = Display::ListItem;
      else if (kind == "table") style.display = Display::Table;
      else if (kind == "table-row") style.display = Display::TableRow;
      else if (kind == "table-cell") style.display = Display::TableCell;
      else if (kind == "table-row-group" || kind == "table-header-group" || kind == "table-footer-group") style.display = Display::TableRowGroup;
      else if (kind == "table-caption") style.display = Display::TableCaption;
      break;
    }
    case Property::Color: {
      bool isSet = false;
      const uint32_t before = style.color;
      setColor(value, style.color, isSet, parent);
      if (!isSet) style.color = before;  // Text that is meant to be invisible usually replaces a picture that is not drawn.
      break;
    }
    case Property::BackgroundColor: setColor(value, style.background, style.hasBackground, style); break;
    case Property::Background: {
      style.hasBackground = false;
      for (const std::string_view part : splitValue(value)) setColor(part, style.background, style.hasBackground, style);
      break;
    }
    case Property::FontSize: {
      static constexpr struct {
        const char* name;
        float size;
      } sizes[] = {{"xx-small", 0.6f}, {"x-small", 0.75f}, {"small", 0.89f}, {"medium", 1}, {"large", 1.2f}, {"x-large", 1.5f}, {"xx-large", 2}, {"xxx-large", 3}};
      const std::string text = word();
      const float inherited = static_cast<float>(parent.fontSize) / 16;
      if (text == "smaller") return setFontSize(inherited / 1.2f, style);
      if (text == "larger") return setFontSize(inherited * 1.2f, style);
      for (const auto& size : sizes) {
        if (text == size.name) return setFontSize(usualFontSize * environment.scale * size.size, style);
      }
      Measures ofParent = relative;
      ofParent.fontSize = inherited;
      if (const std::optional<Amount> amount = parseAmount(value, ofParent)) {
        const float size = amount->pixels + amount->percent * inherited / 100;
        if (size >= 1) setFontSize(size, style);  // Zero is a trick to hide gaps between elements.
      }
      break;
    }
    case Property::FontWeight: {
      const std::string text = word();
      style.isBold = text == "bold" || text == "bolder" || (std::isdigit(static_cast<unsigned char>(text[0])) && std::atoi(text.c_str()) >= 600);
      break;
    }
    case Property::FontStyle: style.isItalic = value.find("ital") != std::string_view::npos || value.find("obliq") != std::string_view::npos; break;
    case Property::FontFamily: {
      const std::string text = word();
      style.isMono = text.find("monospace") != std::string::npos || text.find("courier") != std::string::npos || text.find("consolas") != std::string::npos || text.find("menlo") != std::string::npos;
      break;
    }
    case Property::Font: applyFont(value, style, parent); break;
    case Property::TextAlign: {
      const std::string side = word();
      style.textAlign = side == "center" || side == "-webkit-center" ? TextAlign::Center : side == "right" || side == "end" ? TextAlign::End : side == "justify" ? TextAlign::Justify : TextAlign::Start;
      break;
    }
    case Property::TextDecoration: {
      const std::string text = word();
      style.decoration = 0;
      if (text.find("underline") != std::string::npos) style.decoration |= decorationUnderline;
      if (text.find("line-through") != std::string::npos) style.decoration |= decorationLineThrough;
      if (text.find("overline") != std::string::npos) style.decoration |= decorationOverline;
      break;
    }
    case Property::TextTransform: {
      const std::string text = word();
      style.transform = text == "uppercase" ? TextTransform::Upper : text == "lowercase" ? TextTransform::Lower : text == "capitalize" ? TextTransform::Capitalize : TextTransform::None;
      break;
    }
    case Property::WhiteSpace: {
      const std::string text = word();
      style.whiteSpace = text == "nowrap" ? WhiteSpace::NoWrap : text == "pre" ? WhiteSpace::Pre : text == "pre-wrap" || text == "break-spaces" ? WhiteSpace::PreWrap : text == "pre-line" ? WhiteSpace::PreLine : WhiteSpace::Normal;
      break;
    }
    case Property::LineHeight: {
      if (const std::optional<float> factor = parseNumber(value)) {
        style.lineHeight = static_cast<uint16_t>(std::clamp(*factor, 0.8f, 3.0f) * 100);
      } else if (const std::optional<Amount> amount = parseAmount(value, relative)) {
        const float factor = amount->isPercent() ? amount->percent / 100 : amount->pixels / relative.fontSize;
        style.lineHeight = static_cast<uint16_t>(std::clamp(factor, 0.8f, 3.0f) * 100);
      } else {
        style.lineHeight = 0;
      }
      break;
    }
    case Property::TextIndent:
      if (const std::optional<Amount> amount = parseAmount(value, relative)) style.textIndent = static_cast<int16_t>(std::fabs(amount->pixels) > 200 ? 0 : amount->pixels);
      break;
    case Property::ListStyle: {
      const std::string text = word();
      static constexpr struct {
        const char* name;
        ListStyle style;
      } kinds[] = {{"none", ListStyle::None}, {"disc", ListStyle::Disc}, {"circle", ListStyle::Circle}, {"square", ListStyle::Square}, {"decimal", ListStyle::Decimal},
                   {"lower-alpha", ListStyle::LowerAlpha}, {"lower-latin", ListStyle::LowerAlpha}, {"upper-alpha", ListStyle::UpperAlpha}, {"upper-latin", ListStyle::UpperAlpha},
                   {"lower-roman", ListStyle::LowerRoman}, {"upper-roman", ListStyle::UpperRoman}};
      for (const auto& kind : kinds) {
        if (text.find(kind.name) != std::string::npos) style.listStyle = kind.style;
      }
      break;
    }
    case Property::VerticalAlign: {
      const std::string text = word();
      style.verticalAlign = text == "sub" ? VerticalAlign::Sub : text == "super" ? VerticalAlign::Super : text == "top" || text == "text-top" ? VerticalAlign::Top
                            : text == "middle" ? VerticalAlign::Middle : text == "bottom" || text == "text-bottom" ? VerticalAlign::Bottom : VerticalAlign::Baseline;
      break;
    }
    case Property::Visibility: style.isHidden = !equalsIgnoringCase(value, "visible"); break;
    case Property::Opacity:
      if (const std::optional<float> amount = parseNumber(value)) style.opacity = static_cast<uint8_t>(std::clamp(*amount, 0.0f, 1.0f) * 100);
      break;
    case Property::Overflow: style.clipsOverflow = !equalsIgnoringCase(splitValue(value).empty() ? value : splitValue(value).back(), "visible"); break;
    case Property::Position: {
      const std::string text = word();
      style.position = text == "relative" ? Position::Relative : text == "absolute" ? Position::Absolute : text == "fixed" ? Position::Fixed : Position::Static;
      break;
    }
    case Property::Float: style.floating = equalsIgnoringCase(value, "left") || equalsIgnoringCase(value, "inline-start") ? Float::Left : equalsIgnoringCase(value, "right") || equalsIgnoringCase(value, "inline-end") ? Float::Right : Float::None; break;
    case Property::Clear: style.clearsFloats = !equalsIgnoringCase(value, "none"); break;
    case Property::FlexDirection: style.isColumn = startsWithIgnoringCase(value, "column"); break;
    case Property::FlexWrap: style.wraps = startsWithIgnoringCase(value, "wrap"); break;
    case Property::FlexFlow:
      style.isColumn = value.find("column") != std::string_view::npos;
      style.wraps = value.find("wrap") != std::string_view::npos && value.find("nowrap") == std::string_view::npos;
      break;
    case Property::FlexGrow:
      if (const std::optional<float> amount = parseNumber(value)) style.flexGrow = static_cast<uint8_t>(std::clamp(*amount, 0.0f, 25.0f) * 10);
      break;
    case Property::FlexShrink:
      if (const std::optional<float> amount = parseNumber(value)) style.flexShrink = *amount > 0;
      break;
    case Property::FlexBasis: setSide(style.flexBasis, value, true); break;
    case Property::Flex: {
      const std::vector<std::string_view> parts = splitValue(value);
      style.flexGrow = equalsIgnoringCase(value, "none") ? 0 : 10;
      style.flexBasis = equalsIgnoringCase(value, "auto") || equalsIgnoringCase(value, "none") ? Extent{} : Extent::pixels(0);
      int numbers = 0;
      for (const std::string_view part : parts) {
        if (const std::optional<float> number = parseNumber(part); number && numbers < 2) {
          if (numbers++ == 0) style.flexGrow = static_cast<uint8_t>(std::clamp(*number, 0.0f, 25.0f) * 10);
          else style.flexShrink = *number > 0;
        } else {
          setSide(style.flexBasis, part, true);
        }
      }
      break;
    }
    case Property::JustifyContent: {
      const std::string text = word();
      style.justify = text == "center" ? Justify::Center : text == "flex-end" || text == "end" || text == "right" ? Justify::End : text == "space-between" ? Justify::Between
                      : text == "space-around" || text == "space-evenly" ? Justify::Around : Justify::Start;
      break;
    }
    case Property::AlignItems: {
      const std::string text = word();
      style.alignItems = text == "center" ? AlignItems::Center : text == "flex-end" || text == "end" ? AlignItems::End : text == "stretch" || text == "normal" ? AlignItems::Stretch : AlignItems::Start;
      break;
    }
    case Property::Gap:
      if (const std::vector<std::string_view> parts = splitValue(value); !parts.empty()) {
        if (const std::optional<Amount> amount = parseAmount(parts.back(), relative)) style.gap = static_cast<int16_t>(std::clamp(amount->pixels, 0.0f, 60.0f));
      }
      break;
    case Property::Width: setSide(style.width, value, true); break;
    case Property::Height: setSide(style.height, value, true); break;
    case Property::MinWidth: setSide(style.minWidth, value, true); break;
    case Property::MaxWidth: setSide(style.maxWidth, value, true); break;
    case Property::MinHeight: setSide(style.minHeight, value, true); break;
    case Property::MaxHeight: setSide(style.maxHeight, value, true); break;
    case Property::Margin: setSides(style.margin, true); break;
    case Property::MarginTop: setSide(style.margin[Top], value, true); break;
    case Property::MarginRight: setSide(style.margin[Right], value, true); break;
    case Property::MarginBottom: setSide(style.margin[Bottom], value, true); break;
    case Property::MarginLeft: setSide(style.margin[Left], value, true); break;
    case Property::MarginInline: setPair(style.margin[Left], style.margin[Right], true); break;
    case Property::MarginBlock: setPair(style.margin[Top], style.margin[Bottom], true); break;
    case Property::Padding: setSides(style.padding, false); break;
    case Property::PaddingTop: setSide(style.padding[Top], value, false); break;
    case Property::PaddingRight: setSide(style.padding[Right], value, false); break;
    case Property::PaddingBottom: setSide(style.padding[Bottom], value, false); break;
    case Property::PaddingLeft: setSide(style.padding[Left], value, false); break;
    case Property::PaddingInline: setPair(style.padding[Left], style.padding[Right], false); break;
    case Property::PaddingBlock: setPair(style.padding[Top], style.padding[Bottom], false); break;
    case Property::Top: setSide(style.offset[Top], value, true); break;
    case Property::Right: setSide(style.offset[Right], value, true); break;
    case Property::Bottom: setSide(style.offset[Bottom], value, true); break;
    case Property::Left: setSide(style.offset[Left], value, true); break;
    case Property::Border: applyBorder(value, style, Top, Left); break;
    case Property::BorderTop: applyBorder(value, style, Top, Top); break;
    case Property::BorderRight: applyBorder(value, style, Right, Right); break;
    case Property::BorderBottom: applyBorder(value, style, Bottom, Bottom); break;
    case Property::BorderLeft: applyBorder(value, style, Left, Left); break;
    case Property::BorderWidth: {
      const std::vector<std::string_view> parts = splitValue(value);
      static constexpr int from[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 1, 2, 1}, {0, 1, 2, 3}};
      if (parts.empty() || parts.size() > 4) break;
      for (int side = 0; side < 4; ++side) {
        const std::optional<Amount> amount = parseAmount(parts[static_cast<size_t>(from[parts.size()][side])], relative);
        if (amount && (style.border[side] > 0 || amount->pixels == 0)) style.border[side] = static_cast<uint8_t>(amount->pixels > 0 ? std::clamp(amount->pixels / environment.scale, 1.0f, 12.0f) : 0);
      }
      break;
    }
    case Property::BorderStyle:
      for (uint8_t& side : style.border) side = equalsIgnoringCase(value, "none") || equalsIgnoringCase(value, "hidden") ? 0 : std::max<uint8_t>(side, 1);
      break;
    case Property::BorderColor: {
      const std::vector<std::string_view> parts = splitValue(value);
      if (!parts.empty()) setColor(parts[0], style.borderColor, style.hasBorderColor, style);
      break;
    }
    case Property::BorderRadius:
      if (const std::vector<std::string_view> parts = splitValue(value); !parts.empty()) {
        if (const std::optional<Amount> amount = parseAmount(parts[0], relative)) style.radius = static_cast<uint8_t>(amount->isPercent() ? 200 : std::clamp(amount->pixels, 0.0f, 200.0f));
      }
      break;
    case Property::Clip: case Property::ClipPath:
      // How texts for screen readers are hidden from sight.
      if (value.find("rect(") != std::string_view::npos || value.find("inset(50%") != std::string_view::npos || value.find("inset(100%") != std::string_view::npos) {
        if (style.position != Position::Static || item.property == Property::ClipPath) style.opacity = 0;
      }
      break;
    case Property::Variable: case Property::Unknown:
      break;
  }
}

ComputedStyle Calculator::compute(NodeId id, const Node& node, const ComputedStyle& parent) {
  ComputedStyle style;
  style.color = parent.color;
  style.variables = parent.variables;
  style.fontSize = parent.fontSize;
  style.lineHeight = parent.lineHeight;
  style.isBold = parent.isBold;
  style.isItalic = parent.isItalic;
  style.isMono = parent.isMono;
  style.isHidden = parent.isHidden;
  style.textAlign = parent.textAlign;
  style.textIndent = parent.textIndent;
  style.transform = parent.transform;
  style.whiteSpace = parent.whiteSpace;
  style.listStyle = parent.listStyle;
  if (parent.display == Display::Inline || parent.display == Display::InlineBlock) style.decoration = parent.decoration;
  applyDefaults(id, node.name, style, parent);
  applyAttributes(id, node.name, style);

  if (environment.usesPageStyles) {
    candidates.clear();
    const auto consider = [&](uint32_t number) {
      const Rule& rule = sheets.rules[number];
      if (sheets.media[rule.media].applies && matches(id, rule)) candidates.push_back({number, rule.specificity});
    };
    const auto considerKey = [&](uint32_t hash) {
      auto entry = std::lower_bound(sheets.byKey.begin(), sheets.byKey.end(), hash, [](const StyleSheets::Key& key, uint32_t wanted) { return key.hash < wanted; });
      for (; entry != sheets.byKey.end() && entry->hash == hash; ++entry) consider(entry->rule);
    };
    if (identifiers[id]) considerKey(identifiers[id] ^ 0x55555555u);
    for (uint32_t index = firstClass[id]; index < firstClass[id + 1]; ++index) considerKey(classes[index]);
    considerKey(static_cast<uint32_t>(node.name));
    for (const uint32_t number : sheets.forAll) consider(number);
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& first, const Candidate& second) {
      return first.specificity != second.specificity ? first.specificity < second.specificity : first.rule < second.rule;
    });
    candidates.erase(std::unique(candidates.begin(), candidates.end(), [](const Candidate& first, const Candidate& second) { return first.rule == second.rule; }), candidates.end());
    inlineDeclarations.clear();
    if (const std::string_view* text = document.attribute(id, Name::style)) sheets.parseDeclarations(*text, inlineDeclarations);

    const auto forEach = [&](bool important, auto action) {
      for (const Candidate& candidate : candidates) {
        const Rule& rule = sheets.rules[candidate.rule];
        for (uint32_t index = 0; index < rule.declarations; ++index) {
          const Declaration& item = sheets.declarations[rule.firstDeclaration + index];
          if (item.isImportant == important) action(item);
        }
      }
      for (const Declaration& item : inlineDeclarations) {
        if (item.isImportant == important) action(item);
      }
    };
    // Custom properties and the font size come first, because everything else may be measured by them.
    std::vector<Variable> variables;
    for (const bool important : {false, true}) {
      forEach(important, [&](const Declaration& item) {
        if (item.property == Property::Variable) variables.push_back({item.variable, item.value});
      });
    }
    if (!variables.empty() && scopes.size() < mostScopes) {
      scopes.push_back({parent.variables, std::move(variables)});
      style.variables = static_cast<uint32_t>(scopes.size() - 1);
    }
    for (const bool important : {false, true}) {
      forEach(important, [&](const Declaration& item) {
        if (item.property == Property::FontSize || item.property == Property::Font) apply(item, style, parent);
      });
    }
    for (const bool important : {false, true}) {
      forEach(important, [&](const Declaration& item) {
        if (item.property != Property::Variable && item.property != Property::FontSize && item.property != Property::Font) apply(item, style, parent);
      });
    }
  }

  // ---- What the parts mean together ----
  if (isNeverShown(node.name)) style.display = Display::None;
  if (!style.hasBorderColor) style.borderColor = style.color;
  const bool isOutOfFlow = style.position == Position::Absolute || style.position == Position::Fixed;
  const bool isWholePage = node.name == Name::html || node.name == Name::body;
  if (isWholePage) {
    style.isHidden = false;  // Pages that wait for a script to reveal them.
    style.position = Position::Static;
    if (style.display == Display::None) style.display = Display::Block;
  }
  if (isOutOfFlow && !isWholePage) {
    // Menus that open on hovering, links for keyboards and texts for screen readers.
    const auto isFarAway = [](const Extent& extent) { return extent.unit == Extent::Unit::Pixels ? extent.value < -400 : extent.unit == Extent::Unit::Percent && extent.value <= -9900; };
    const bool isTiny = style.width.unit == Extent::Unit::Pixels && style.width.value <= 3 && style.height.unit == Extent::Unit::Pixels && style.height.value <= 3;
    if (isFarAway(style.offset[Top]) || isFarAway(style.offset[Left]) || isFarAway(style.offset[Right]) || isTiny || style.opacity == 0 || style.isHidden) style.display = Display::None;
  }
  if (style.clipsOverflow && (style.maxHeight.unit == Extent::Unit::Pixels ? style.maxHeight.value <= 1 : false)) style.display = Display::None;  // Folded away.
  if (style.clipsOverflow && style.height.unit == Extent::Unit::Pixels && style.height.value <= 1) style.display = Display::None;
  const bool isForcedToBlock = style.floating != Float::None || isOutOfFlow || parent.display == Display::Flex;
  if (isForcedToBlock && (style.display == Display::Inline || style.display == Display::InlineBlock)) {
    const bool isReplaced = node.name == Name::img || node.name == Name::input || node.name == Name::button || node.name == Name::select || node.name == Name::textarea || node.name == Name::video;
    if (!isReplaced) style.display = Display::Block;
  }
  return style;
}

}  // namespace styling

StyleEngine::StyleEngine(const Document& page, const StyleLimits& styleLimits) : document(page), sheets(std::make_unique<Sheets>()) {
  sheets->parsed.document = &page;
  sheets->parsed.limits = styleLimits;
}

StyleEngine::~StyleEngine() = default;

std::vector<std::string> StyleEngine::addSheet(std::string_view css, std::string_view media) { return sheets->parsed.parse(css, media); }

bool StyleEngine::isTruncated() const { return sheets->parsed.truncated; }

void StyleEngine::compute(const StyleEnvironment& environment) { Calculator(document, sheets->parsed, environment, styleNumbers, styles).run(); }

struct Selector::Parts {
  explicit Parts(const Document& page) : calculator(page, sheets, environment, numbers, styles) { sheets.document = &page; }
  StyleSheets sheets;
  StyleEnvironment environment;
  LargeVector<uint16_t> numbers;
  LargeVector<ComputedStyle> styles;
  Calculator calculator;
  std::vector<Rule> rules;
};

Selector::Selector(const Document& page, std::string_view text) : parts(std::make_unique<Parts>(page)) {
  for (const std::string_view part : splitValue(text, ',')) {
    Rule rule{};
    if (!parts->sheets.parseSelector(trimmed(part), rule)) {
      parts->rules.clear();
      return;
    }
    parts->rules.push_back(rule);
  }
}

Selector::~Selector() = default;

bool Selector::isValid() const { return !parts->rules.empty(); }

bool Selector::matches(NodeId element, NodeId scope) const {
  parts->calculator.scope = scope;
  return std::any_of(parts->rules.begin(), parts->rules.end(), [&](const Rule& rule) { return parts->calculator.matches(element, rule); });
}

size_t StyleEngine::bytes() const {
  const StyleSheets& held = sheets->parsed;
  return held.texts.bytes() + held.rules.bytes() + held.compounds.bytes() + held.classHashes.bytes() + held.declarations.bytes() + held.byKey.size() * sizeof(StyleSheets::Key) +
         styleNumbers.size() * sizeof(uint16_t) + styles.size() * sizeof(ComputedStyle);
}

}  // namespace cyborg::web
