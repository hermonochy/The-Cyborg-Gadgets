#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>

#include "../core/Rtos.h"
#include "Css.h"
#include "CssValues.h"

namespace cyborg::web {

namespace {

constexpr int mostCompounds = 12;
constexpr int deepestBlock = 6;

struct PropertyName {
  const char* name;
  Property property;
};
// Sorted by name.
constexpr PropertyName propertyNames[] = {
    {"align-items", Property::AlignItems}, {"background", Property::Background}, {"background-color", Property::BackgroundColor}, {"border", Property::Border},
    {"border-bottom", Property::BorderBottom}, {"border-color", Property::BorderColor}, {"border-left", Property::BorderLeft}, {"border-radius", Property::BorderRadius},
    {"border-right", Property::BorderRight}, {"border-style", Property::BorderStyle}, {"border-top", Property::BorderTop}, {"border-width", Property::BorderWidth},
    {"bottom", Property::Bottom}, {"clear", Property::Clear}, {"clip", Property::Clip}, {"clip-path", Property::ClipPath}, {"color", Property::Color},
    {"column-gap", Property::Gap}, {"display", Property::Display}, {"flex", Property::Flex}, {"flex-basis", Property::FlexBasis}, {"flex-direction", Property::FlexDirection},
    {"flex-flow", Property::FlexFlow}, {"flex-grow", Property::FlexGrow}, {"flex-shrink", Property::FlexShrink}, {"flex-wrap", Property::FlexWrap}, {"float", Property::Float},
    {"font", Property::Font}, {"font-family", Property::FontFamily}, {"font-size", Property::FontSize}, {"font-style", Property::FontStyle}, {"font-weight", Property::FontWeight},
    {"gap", Property::Gap}, {"grid-gap", Property::Gap}, {"height", Property::Height}, {"justify-content", Property::JustifyContent}, {"left", Property::Left},
    {"line-height", Property::LineHeight}, {"list-style", Property::ListStyle}, {"list-style-type", Property::ListStyle}, {"margin", Property::Margin},
    {"margin-block", Property::MarginBlock}, {"margin-block-end", Property::MarginBottom}, {"margin-block-start", Property::MarginTop}, {"margin-bottom", Property::MarginBottom},
    {"margin-inline", Property::MarginInline}, {"margin-inline-end", Property::MarginRight}, {"margin-inline-start", Property::MarginLeft}, {"margin-left", Property::MarginLeft},
    {"margin-right", Property::MarginRight}, {"margin-top", Property::MarginTop}, {"max-height", Property::MaxHeight}, {"max-width", Property::MaxWidth},
    {"min-height", Property::MinHeight}, {"min-width", Property::MinWidth}, {"opacity", Property::Opacity}, {"overflow", Property::Overflow}, {"overflow-y", Property::Overflow},
    {"padding", Property::Padding}, {"padding-block", Property::PaddingBlock}, {"padding-bottom", Property::PaddingBottom}, {"padding-inline", Property::PaddingInline},
    {"padding-inline-start", Property::PaddingLeft}, {"padding-left", Property::PaddingLeft}, {"padding-right", Property::PaddingRight}, {"padding-top", Property::PaddingTop},
    {"position", Property::Position}, {"right", Property::Right}, {"text-align", Property::TextAlign}, {"text-decoration", Property::TextDecoration},
    {"text-decoration-line", Property::TextDecoration}, {"text-indent", Property::TextIndent}, {"text-transform", Property::TextTransform}, {"top", Property::Top},
    {"vertical-align", Property::VerticalAlign}, {"visibility", Property::Visibility}, {"white-space", Property::WhiteSpace}, {"width", Property::Width},
};

bool isIdentifier(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || static_cast<uint8_t>(c) >= 0x80 || c == '\\'; }

// Where the string, bracket or block that starts at "at" ends; past the end when it does not.
size_t skipNested(std::string_view text, size_t at) {
  const char first = text[at];
  if (first == '"' || first == '\'') {
    for (++at; at < text.size() && text[at] != first; ++at) {
      if (text[at] == '\\') ++at;
    }
    return std::min(text.size(), at + 1);
  }
  const char close = first == '(' ? ')' : first == '[' ? ']' : '}';
  int depth = 0;
  while (at < text.size()) {
    const char c = text[at];
    if (c == '"' || c == '\'') {
      at = skipNested(text, at);
      continue;
    }
    if (c == '\\') ++at;
    if (c == first) ++depth;
    if (c == close && --depth == 0) return at + 1;
    ++at;
  }
  return text.size();
}

size_t findOutside(std::string_view text, std::string_view wanted, size_t at = 0) {
  while (at < text.size() && wanted.find(text[at]) == std::string_view::npos) {
    const char c = text[at];
    if (c == '"' || c == '\'' || c == '(' || c == '[') {
      at = skipNested(text, at);
    } else {
      at += c == '\\' ? 2 : 1;
    }
  }
  return std::min(at, text.size());
}

std::string withoutComments(std::string_view css) {
  std::string result;
  result.reserve(css.size());
  size_t at = 0;
  while (at < css.size()) {
    const size_t start = css.find("/*", at);
    result.append(css.substr(at, start == std::string_view::npos ? std::string_view::npos : start - at));
    if (start == std::string_view::npos) break;
    const size_t end = css.find("*/", start + 2);
    if (end == std::string_view::npos) break;
    at = end + 2;
  }
  return result;
}

std::string_view takeIdentifier(std::string_view& text) {
  size_t length = 0;
  while (length < text.size() && isIdentifier(text[length])) length += text[length] == '\\' ? 2 : 1;
  length = std::min(length, text.size());
  const std::string_view result = text.substr(0, length);
  text.remove_prefix(length);
  return result;
}

uint32_t hashEscaped(std::string_view text) {
  if (text.find('\\') == std::string_view::npos) return hashName(text);
  std::string plain;
  for (size_t at = 0; at < text.size(); ++at) {
    if (text[at] == '\\' && at + 1 < text.size()) {
      ++at;
      if (std::isxdigit(static_cast<unsigned char>(text[at]))) {
        uint32_t code = 0;
        for (int digits = 0; at < text.size() && digits < 6 && std::isxdigit(static_cast<unsigned char>(text[at])); ++at, ++digits) {
          code = code * 16 + static_cast<uint32_t>(text[at] <= '9' ? text[at] - '0' : (text[at] | 32) - 'a' + 10);
        }
        if (at >= text.size() || !isSpace(text[at])) --at;
        appendUtf8(plain, code);
        continue;
      }
    }
    plain += text[at];
  }
  return hashName(plain);
}

// ".a, .b", which is by far the most common thing in :not().
bool isListOfClasses(std::string_view text) {
  bool wantsDot = true;
  for (const char c : text) {
    if (isSpace(c)) continue;
    if (wantsDot != (c == '.')) return false;
    if (c == '.') wantsDot = false;
    else if (c == ',') wantsDot = true;
    else if (!isIdentifier(c) || c == '\\') return false;
    if (c == ',') continue;
  }
  return !wantsDot;
}

bool parseNth(std::string_view text, PseudoTest& test) {
  const std::string value = lowerCase(trimmed(text));
  if (value == "odd") return test.step = 2, test.start = 1, true;
  if (value == "even") return test.step = 2, test.start = 0, true;
  const size_t n = value.find('n');
  if (n == std::string::npos) {
    test.step = 0;
    test.start = static_cast<int16_t>(std::atoi(value.c_str()));
    return true;
  }
  const std::string before = value.substr(0, n);
  test.step = before.empty() || before == "+" ? 1 : before == "-" ? -1 : static_cast<int16_t>(std::atoi(before.c_str()));
  std::string after;
  for (const char c : value.substr(n + 1)) {
    if (!isSpace(c)) after += c;
  }
  test.start = static_cast<int16_t>(std::atoi(after.c_str()));
  return true;
}

// "600px", "40em" and "30rem" in CSS pixels.
float mediaLength(std::string_view text) {
  const std::string value(trimmed(text));
  char* end = nullptr;
  const float number = std::strtof(value.c_str(), &end);
  const std::string unit = lowerCase(end);
  return unit == "em" || unit == "rem" ? number * 16 : number;
}

bool featureApplies(std::string_view text, const StyleEnvironment& environment) {
  const std::string feature = lowerCase(trimmed(text));
  const float width = static_cast<float>(environment.width) / environment.scale, height = static_cast<float>(environment.height) / environment.scale;
  const size_t comparison = feature.find_first_of("<>");
  if (comparison != std::string::npos) {  // (width >= 600px) or (400px <= width <= 700px)
    const auto valueOf = [&](std::string_view side) {
      side = trimmed(side);
      return side == "width" ? width : side == "height" ? height : mediaLength(side);
    };
    bool result = true;
    size_t at = 0;
    std::string_view rest = feature;
    float left = 0;
    bool hasLeft = false;
    char relation = 0;
    bool orEqual = false;
    while (true) {
      at = rest.find_first_of("<>");
      const float side = valueOf(rest.substr(0, at));
      if (hasLeft) result = result && (relation == '<' ? left < side || (orEqual && left == side) : left > side || (orEqual && left == side));
      if (at == std::string_view::npos) return result;
      left = side;
      hasLeft = true;
      relation = rest[at];
      orEqual = at + 1 < rest.size() && rest[at + 1] == '=';
      rest.remove_prefix(at + (orEqual ? 2 : 1));
    }
  }
  const size_t colon = feature.find(':');
  const std::string name(trimmed(std::string_view(feature).substr(0, colon)));
  const std::string value(colon == std::string::npos ? "" : trimmed(std::string_view(feature).substr(colon + 1)));
  if (name == "min-width" || name == "min-device-width") return width >= mediaLength(value);
  if (name == "max-width" || name == "max-device-width") return width <= mediaLength(value);
  if (name == "min-height") return height >= mediaLength(value);
  if (name == "max-height") return height <= mediaLength(value);
  if (name == "orientation") return value == (environment.width > environment.height ? "landscape" : "portrait");
  if (name == "prefers-color-scheme") return value == (environment.prefersDark ? "dark" : "light");
  if (name == "prefers-reduced-motion") return value.empty() || value == "reduce";
  if (name == "hover" || name == "any-hover") return value == "none";
  if (name == "pointer" || name == "any-pointer") return value == "coarse";
  if (name == "color" || name == "grid" || name == "width") return name != "grid";
  return false;
}

}  // namespace

uint32_t hashName(std::string_view text) {
  uint32_t hash = 2166136261u;
  for (const char c : text) hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
  return hash ? hash : 1;
}

bool mediaApplies(std::string_view query, const StyleEnvironment& environment) {
  query = trimmed(query);
  if (query.empty()) return true;
  for (size_t at = 0; at <= query.size();) {
    const size_t comma = findOutside(query, ",", at);
    std::string_view part = trimmed(query.substr(at, comma - at));
    at = comma + 1;
    bool isNegated = false, applies = true, isKnown = true;
    while (!part.empty()) {
      if (part.front() == '(') {
        const size_t end = skipNested(part, 0);
        std::string_view inner = trimmed(part.substr(1, end - 2));
        applies = applies && (inner.find('(') != std::string_view::npos ? mediaApplies(inner, environment) : featureApplies(inner, environment));
        part = trimmed(part.substr(end));
        continue;
      }
      std::string_view rest = part;
      const std::string word = lowerCase(takeIdentifier(rest));
      if (word.empty()) {
        isKnown = false;
        break;
      }
      if (word == "not") isNegated = true;
      if (word == "or" && applies) return true;
      if (word == "or") applies = true;
      if (word == "print" || word == "speech" || word == "tty" || word == "tv" || word == "handheld" || word == "projection") applies = false;
      part = trimmed(rest);
    }
    if (isKnown && applies != isNegated) return true;
    if (comma >= query.size()) break;
  }
  return false;
}

StyleSheets::StyleSheets() { media.push_back({}); }

std::vector<std::string> StyleSheets::parse(std::string_view css, std::string_view mediaText) {
  std::vector<std::string> imports;
  if (css.size() > limits.largestSheet) {
    css = css.substr(0, limits.largestSheet);
    truncated = true;
  }
  uint16_t number = 0;
  if (!trimmed(mediaText).empty()) {
    number = static_cast<uint16_t>(media.size());
    media.push_back({texts.store(mediaText), 0, true});
  }
  parseBlock(withoutComments(css), number, imports, 0);
  isSorted = false;
  return imports;
}

void StyleSheets::parseBlock(std::string_view css, uint16_t mediaNumber, std::vector<std::string>& imports, int depth) {
  size_t at = 0;
  int sinceBreath = 0;
  std::vector<Declaration> found;
  while (at < css.size()) {
    if (++sinceBreath % 64 == 0) breathe();
    if (rules.size() >= limits.mostRules) {
      truncated = true;
      return;
    }
    while (at < css.size() && (isSpace(css[at]) || css[at] == ';' || css[at] == '}')) ++at;
    if (css.substr(at, 4) == "<!--") at += 4;
    if (css.substr(at, 3) == "-->") at += 3;
    if (at >= css.size()) return;
    const size_t open = findOutside(css, "{;", at);
    const std::string_view prelude = trimmed(css.substr(at, open - at));
    if (open >= css.size()) return;
    if (css[open] == ';') {
      if (startsWithIgnoringCase(prelude, "@import") && depth == 0 && imports.size() < 8) {
        std::string_view target = trimmed(prelude.substr(7));
        if (startsWithIgnoringCase(target, "url(")) target = trimmed(target.substr(4, findOutside(target, ")", 4) - 4));
        if (!target.empty() && (target.front() == '"' || target.front() == '\'')) target = target.substr(1, std::min(target.find(target.front(), 1), target.size()) - 1);
        target = target.substr(0, target.find_first_of(" )"));
        if (!target.empty()) imports.emplace_back(target);
      }
      at = open + 1;
      continue;
    }
    const size_t close = skipNested(css, open);
    const std::string_view body = css.substr(open + 1, close > open + 1 ? close - open - 2 : 0);
    at = close;
    if (!prelude.empty() && prelude.front() == '@') {
      if (depth >= deepestBlock) continue;
      if (startsWithIgnoringCase(prelude, "@media")) {
        const auto number = static_cast<uint16_t>(media.size());
        if (media.size() > 2000) continue;
        media.push_back({texts.store(prelude.substr(6)), mediaNumber, true});
        parseBlock(body, number, imports, depth + 1);
      } else if (startsWithIgnoringCase(prelude, "@supports")) {
        if (!startsWithIgnoringCase(trimmed(prelude.substr(9)), "not")) parseBlock(body, mediaNumber, imports, depth + 1);
      } else if (startsWithIgnoringCase(prelude, "@layer")) {
        parseBlock(body, mediaNumber, imports, depth + 1);
      }
      continue;
    }
    found.clear();
    parseDeclarations(body, found);
    if (found.empty()) continue;
    const uint32_t firstDeclaration = declarations.size();
    for (const Declaration& item : found) declarations.add(item);
    for (size_t start = 0; start < prelude.size();) {
      const size_t comma = findOutside(prelude, ",", start);
      Rule rule{};
      rule.media = mediaNumber;
      rule.firstDeclaration = firstDeclaration;
      rule.declarations = static_cast<uint16_t>(found.size());
      rule.order = rules.size();
      if (parseSelector(trimmed(prelude.substr(start, comma - start)), rule)) {
        const uint32_t number = rules.add(rule);
        const Compound& key = compounds[rule.firstCompound];
        if (key.id) {
          byKey.push_back({key.id ^ 0x55555555u, number});
        } else if (key.classes > 0) {
          byKey.push_back({classHashes[key.firstClass], number});
        } else if (key.element != Name::none) {
          byKey.push_back({static_cast<uint32_t>(key.element), number});
        } else {
          forAll.push_back(number);
        }
      }
      start = comma + 1;
    }
  }
}

void StyleSheets::sortKeys() {
  if (isSorted) return;
  std::stable_sort(byKey.begin(), byKey.end(), [](const Key& first, const Key& second) { return first.hash < second.hash; });
  isSorted = true;
}

bool StyleSheets::parseSelector(std::string_view text, Rule& rule) {
  std::vector<Compound> parts;
  uint32_t specificity = 0;
  Combinator relation = Combinator::None;
  while (!text.empty()) {
    Compound compound;
    compound.toNext = relation;
    if (static_cast<int>(parts.size()) >= mostCompounds || !parseCompound(text, compound, specificity)) return false;
    parts.push_back(compound);
    const bool hasSpace = !text.empty() && isSpace(text.front());
    text = trimmed(text);
    if (text.empty()) break;
    const char symbol = text.front();
    if (symbol == '>' || symbol == '+' || symbol == '~') {
      relation = symbol == '>' ? Combinator::Child : symbol == '+' ? Combinator::Next : Combinator::Later;
      text = trimmed(text.substr(1));
    } else if (hasSpace) {
      relation = Combinator::Descendant;
    } else {
      return false;
    }
  }
  if (parts.empty()) return false;
  // Matching starts at the right, so that is how they are stored; each keeps its relation to the one before it.
  rule.compounds = static_cast<uint8_t>(parts.size());
  rule.specificity = static_cast<uint16_t>(std::min<uint32_t>(specificity, 0xFFFF));
  for (size_t index = parts.size(); index-- > 0;) {
    const uint32_t number = compounds.add(parts[index]);
    if (index == parts.size() - 1) rule.firstCompound = number;
  }
  return true;
}

// Selectors in brackets. Ones that make no sense count as matching nothing, as the standard wants.
bool StyleSheets::parseChoices(std::string_view text, PseudoTest& test, uint32_t& specificity) {
  constexpr int deepestChoice = 4;
  if (choiceDepth >= deepestChoice) return false;
  std::vector<Rule> rules;
  uint32_t highest = 0;
  ++choiceDepth;
  for (std::string_view part : splitValue(text, ',')) {
    part = trimmed(part);
    if (!part.empty() && part.front() == '>') part = trimmed(part.substr(1));  // In :has(). A child is as good as any descendant here.
    Rule rule{};
    if (!parseSelector(part, rule)) continue;
    rules.push_back(rule);
    highest = std::max<uint32_t>(highest, rule.specificity);
  }
  --choiceDepth;
  specificity += highest;
  test.choices = static_cast<uint32_t>(rules.size());
  for (size_t index = 0; index < rules.size(); ++index) {
    const uint32_t number = choices.add(rules[index]);
    if (index == 0) test.firstChoice = number;
  }
  return true;
}

bool StyleSheets::parseCompound(std::string_view& text, Compound& compound, uint32_t& specificity) {
  std::vector<uint32_t> classes, excluded;
  std::vector<AttributeTest> tests;
  std::vector<PseudoTest> pseudos;
  bool hasAny = false;
  if (!text.empty() && text.front() == '*') {
    text.remove_prefix(1);
    hasAny = true;
  } else if (!text.empty() && isIdentifier(text.front())) {
    // A name that the page never uses can match nothing, but scripts may still add it.
    compound.element = const_cast<Document*>(document)->names.add(lowerCase(takeIdentifier(text)));
    if (compound.element == Name::none) return false;
    specificity += 1;
    hasAny = true;
  }
  while (!text.empty()) {
    const char symbol = text.front();
    if (symbol == '.' || symbol == '#') {
      text.remove_prefix(1);
      const std::string_view name = takeIdentifier(text);
      if (name.empty()) return false;
      if (symbol == '#') {
        compound.id = hashEscaped(name);
        specificity += 0x1000;
      } else {
        classes.push_back(hashEscaped(name));
        specificity += 0x40;
      }
    } else if (symbol == '[') {
      const size_t end = skipNested(text, 0);
      std::string_view inner = trimmed(text.substr(1, end - 2));
      text.remove_prefix(end);
      const std::string_view name = takeIdentifier(inner);
      AttributeTest test{const_cast<Document*>(document)->names.add(lowerCase(name)), AttributeTest::Kind::Present, {}};
      if (test.name == Name::none) return false;
      inner = trimmed(inner);
      if (!inner.empty()) {
        const char kind = inner.front();
        test.kind = kind == '=' ? AttributeTest::Kind::Equals : kind == '~' ? AttributeTest::Kind::Word : kind == '|' ? AttributeTest::Kind::Prefix : kind == '^' ? AttributeTest::Kind::Start
                    : kind == '$' ? AttributeTest::Kind::End : AttributeTest::Kind::Contains;
        const size_t equals = inner.find('=');
        if (equals == std::string_view::npos) return false;
        inner = trimmed(inner.substr(equals + 1));
        if (!inner.empty() && (inner.front() == '"' || inner.front() == '\'')) {
          inner = inner.substr(1, std::min(inner.find(inner.front(), 1), inner.size()) - 1);
        } else {
          inner = inner.substr(0, inner.find(' '));
        }
        test.value = texts.store(inner);
      }
      tests.push_back(test);
      specificity += 0x40;
    } else if (symbol == ':') {
      text.remove_prefix(1);
      if (!text.empty() && text.front() == ':') return false;  // Parts such as ::before are not drawn.
      const std::string name = lowerCase(takeIdentifier(text));
      std::string_view argument;
      if (!text.empty() && text.front() == '(') {
        const size_t end = skipNested(text, 0);
        argument = trimmed(text.substr(1, end > 1 ? end - 2 : 0));
        text.remove_prefix(end);
      }
      if (name == "not") {
        if (isListOfClasses(argument)) {
          for (std::string_view rest = argument; !rest.empty(); rest = trimmed(rest)) {
            if (rest.front() == ',') rest = trimmed(rest.substr(1));
            rest.remove_prefix(1);
            excluded.push_back(hashEscaped(takeIdentifier(rest)));
          }
          specificity += 0x40;
          continue;
        }
        PseudoTest test{PseudoClass::AnyOf, true};
        if (!parseChoices(argument, test, specificity)) return false;
        pseudos.push_back(test);
        continue;
      }
      if (name == "has") {
        PseudoTest test{PseudoClass::Has, false};
        if (!parseChoices(argument, test, specificity)) return false;
        pseudos.push_back(test);
        continue;
      }
      PseudoTest test{PseudoClass::Never, false};
      if (name == "first-child") test.kind = PseudoClass::FirstChild;
      if (name == "last-child") test.kind = PseudoClass::LastChild;
      if (name == "only-child") test.kind = PseudoClass::OnlyChild;
      if (name == "first-of-type") test.kind = PseudoClass::FirstOfType;
      if (name == "last-of-type") test.kind = PseudoClass::LastOfType;
      if (name == "root" || name == "host") test.kind = PseudoClass::Root;
      if (name == "link" || name == "any-link") test.kind = PseudoClass::Link;
      if (name == "checked") test.kind = PseudoClass::Checked;
      if (name == "disabled") test.kind = PseudoClass::Disabled;
      if (name == "enabled") test.kind = PseudoClass::Enabled;
      if (name == "empty") test.kind = PseudoClass::Empty;
      if (name == "nth-child" || name == "nth-of-type" || name == "nth-last-child") {
        test.kind = name == "nth-child" ? PseudoClass::NthChild : name == "nth-of-type" ? PseudoClass::NthOfType : PseudoClass::NthLastChild;
        parseNth(argument, test);
      }
      if ((name == "is" || name == "where") && !argument.empty() && argument.find_first_of(",:[ >+~") == std::string_view::npos) {
        std::string_view inner = argument;  // One simple part in brackets is the same as without them.
        Compound same;
        uint32_t ignored = 0;
        if (!parseCompound(inner, same, name == "is" ? specificity : ignored)) return false;
        for (int index = 0; index < same.classes; ++index) classes.push_back(classHashes[same.firstClass + static_cast<uint32_t>(index)]);
        if (same.id) compound.id = same.id;
        if (same.element != Name::none) compound.element = same.element;
        continue;
      }
      if (name == "scope") test.kind = PseudoClass::Scope;
      if (name == "is" || name == "where" || name == "matches" || name == "-webkit-any") {
        uint32_t ignored = 0;
        test.kind = PseudoClass::AnyOf;
        if (!parseChoices(argument, test, name == "where" ? ignored : specificity)) return false;
        pseudos.push_back(test);
        continue;
      }
      // :hover and others never happen here. Inside brackets that still says something.
      if (test.kind == PseudoClass::Never && choiceDepth == 0) return false;
      pseudos.push_back(test);
      specificity += 0x40;
    } else {
      break;
    }
    hasAny = true;
  }
  if (!hasAny) return false;
  compound.firstClass = classHashes.size();
  compound.classes = static_cast<uint8_t>(std::min<size_t>(classes.size(), 255));
  compound.excludedClasses = static_cast<uint8_t>(std::min<size_t>(excluded.size(), 255));
  for (const uint32_t hash : classes) classHashes.add(hash);
  for (const uint32_t hash : excluded) classHashes.add(hash);
  compound.firstAttribute = attributeTests.size();
  compound.attributes = static_cast<uint8_t>(std::min<size_t>(tests.size(), 255));
  for (const AttributeTest& test : tests) attributeTests.add(test);
  compound.firstPseudo = pseudoTests.size();
  compound.pseudos = static_cast<uint8_t>(std::min<size_t>(pseudos.size(), 255));
  for (const PseudoTest& test : pseudos) pseudoTests.add(test);
  return true;
}

void StyleSheets::parseDeclarations(std::string_view text, std::vector<Declaration>& found) {
  for (size_t at = 0; at < text.size() && found.size() < 1000;) {
    const size_t end = findOutside(text, ";{", at);
    if (end < text.size() && text[end] == '{') {  // A nested rule, which is not supported.
      at = skipNested(text, end);
      continue;
    }
    const std::string_view part = text.substr(at, end - at);
    at = end + 1;
    const size_t colon = part.find(':');
    if (colon == std::string_view::npos) continue;
    const std::string_view name = trimmed(part.substr(0, colon));
    std::string_view value = trimmed(part.substr(colon + 1));
    Declaration item;
    if (name.size() > 2 && name.substr(0, 2) == "--") {
      item.property = Property::Variable;
      item.variable = hashName(name);
    } else {
      const std::string lowered = lowerCase(name);
      const auto* entry = std::lower_bound(std::begin(propertyNames), std::end(propertyNames), lowered, [](const PropertyName& known, const std::string& wanted) { return known.name < wanted; });
      if (entry == std::end(propertyNames) || lowered != entry->name) continue;
      item.property = entry->property;
    }
    const size_t mark = value.rfind('!');
    if (mark != std::string_view::npos && equalsIgnoringCase(trimmed(value.substr(mark + 1)), "important")) {
      item.isImportant = true;
      value = trimmed(value.substr(0, mark));
    }
    if (value.size() > 400 || (value.empty() && item.property != Property::Variable)) continue;
    item.value = texts.store(value);
    found.push_back(item);
  }
}

}  // namespace cyborg::web
