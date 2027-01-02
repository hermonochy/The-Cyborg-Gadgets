#include "CssValues.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>

namespace cyborg::web {

namespace {

struct NamedColor {
  const char* name;
  uint32_t color;
};
constexpr NamedColor namedColors[] = {
    {"aliceblue", 0xF0F8FF}, {"antiquewhite", 0xFAEBD7}, {"aqua", 0x00FFFF}, {"aquamarine", 0x7FFFD4}, {"azure", 0xF0FFFF}, {"beige", 0xF5F5DC},
    {"bisque", 0xFFE4C4}, {"black", 0x000000}, {"blanchedalmond", 0xFFEBCD}, {"blue", 0x0000FF}, {"blueviolet", 0x8A2BE2}, {"brown", 0xA52A2A},
    {"burlywood", 0xDEB887}, {"cadetblue", 0x5F9EA0}, {"chartreuse", 0x7FFF00}, {"chocolate", 0xD2691E}, {"coral", 0xFF7F50}, {"cornflowerblue", 0x6495ED},
    {"cornsilk", 0xFFF8DC}, {"crimson", 0xDC143C}, {"cyan", 0x00FFFF}, {"darkblue", 0x00008B}, {"darkcyan", 0x008B8B}, {"darkgoldenrod", 0xB8860B},
    {"darkgray", 0xA9A9A9}, {"darkgreen", 0x006400}, {"darkgrey", 0xA9A9A9}, {"darkkhaki", 0xBDB76B}, {"darkmagenta", 0x8B008B}, {"darkolivegreen", 0x556B2F},
    {"darkorange", 0xFF8C00}, {"darkorchid", 0x9932CC}, {"darkred", 0x8B0000}, {"darksalmon", 0xE9967A}, {"darkseagreen", 0x8FBC8F},
    {"darkslateblue", 0x483D8B}, {"darkslategray", 0x2F4F4F}, {"darkslategrey", 0x2F4F4F}, {"darkturquoise", 0x00CED1}, {"darkviolet", 0x9400D3},
    {"deeppink", 0xFF1493}, {"deepskyblue", 0x00BFFF}, {"dimgray", 0x696969}, {"dimgrey", 0x696969}, {"dodgerblue", 0x1E90FF}, {"firebrick", 0xB22222},
    {"floralwhite", 0xFFFAF0}, {"forestgreen", 0x228B22}, {"fuchsia", 0xFF00FF}, {"gainsboro", 0xDCDCDC}, {"ghostwhite", 0xF8F8FF}, {"gold", 0xFFD700},
    {"goldenrod", 0xDAA520}, {"gray", 0x808080}, {"green", 0x008000}, {"greenyellow", 0xADFF2F}, {"grey", 0x808080}, {"honeydew", 0xF0FFF0},
    {"hotpink", 0xFF69B4}, {"indianred", 0xCD5C5C}, {"indigo", 0x4B0082}, {"ivory", 0xFFFFF0}, {"khaki", 0xF0E68C}, {"lavender", 0xE6E6FA},
    {"lavenderblush", 0xFFF0F5}, {"lawngreen", 0x7CFC00}, {"lemonchiffon", 0xFFFACD}, {"lightblue", 0xADD8E6}, {"lightcoral", 0xF08080},
    {"lightcyan", 0xE0FFFF}, {"lightgoldenrodyellow", 0xFAFAD2}, {"lightgray", 0xD3D3D3}, {"lightgreen", 0x90EE90}, {"lightgrey", 0xD3D3D3},
    {"lightpink", 0xFFB6C1}, {"lightsalmon", 0xFFA07A}, {"lightseagreen", 0x20B2AA}, {"lightskyblue", 0x87CEFA}, {"lightslategray", 0x778899},
    {"lightslategrey", 0x778899}, {"lightsteelblue", 0xB0C4DE}, {"lightyellow", 0xFFFFE0}, {"lime", 0x00FF00}, {"limegreen", 0x32CD32}, {"linen", 0xFAF0E6},
    {"magenta", 0xFF00FF}, {"maroon", 0x800000}, {"mediumaquamarine", 0x66CDAA}, {"mediumblue", 0x0000CD}, {"mediumorchid", 0xBA55D3},
    {"mediumpurple", 0x9370DB}, {"mediumseagreen", 0x3CB371}, {"mediumslateblue", 0x7B68EE}, {"mediumspringgreen", 0x00FA9A}, {"mediumturquoise", 0x48D1CC},
    {"mediumvioletred", 0xC71585}, {"midnightblue", 0x191970}, {"mintcream", 0xF5FFFA}, {"mistyrose", 0xFFE4E1}, {"moccasin", 0xFFE4B5},
    {"navajowhite", 0xFFDEAD}, {"navy", 0x000080}, {"oldlace", 0xFDF5E6}, {"olive", 0x808000}, {"olivedrab", 0x6B8E23}, {"orange", 0xFFA500},
    {"orangered", 0xFF4500}, {"orchid", 0xDA70D6}, {"palegoldenrod", 0xEEE8AA}, {"palegreen", 0x98FB98}, {"paleturquoise", 0xAFEEEE},
    {"palevioletred", 0xDB7093}, {"papayawhip", 0xFFEFD5}, {"peachpuff", 0xFFDAB9}, {"peru", 0xCD853F}, {"pink", 0xFFC0CB}, {"plum", 0xDDA0DD},
    {"powderblue", 0xB0E0E6}, {"purple", 0x800080}, {"rebeccapurple", 0x663399}, {"red", 0xFF0000}, {"rosybrown", 0xBC8F8F}, {"royalblue", 0x4169E1},
    {"saddlebrown", 0x8B4513}, {"salmon", 0xFA8072}, {"sandybrown", 0xF4A460}, {"seagreen", 0x2E8B57}, {"seashell", 0xFFF5EE}, {"sienna", 0xA0522D},
    {"silver", 0xC0C0C0}, {"skyblue", 0x87CEEB}, {"slateblue", 0x6A5ACD}, {"slategray", 0x708090}, {"slategrey", 0x708090}, {"snow", 0xFFFAFA},
    {"springgreen", 0x00FF7F}, {"steelblue", 0x4682B4}, {"tan", 0xD2B48C}, {"teal", 0x008080}, {"thistle", 0xD8BFD8}, {"tomato", 0xFF6347},
    {"turquoise", 0x40E0D0}, {"violet", 0xEE82EE}, {"wheat", 0xF5DEB3}, {"white", 0xFFFFFF}, {"whitesmoke", 0xF5F5F5}, {"yellow", 0xFFFF00},
    {"yellowgreen", 0x9ACD32},
};

std::string_view argumentsOf(std::string_view text) {
  const size_t open = text.find('('), close = text.rfind(')');
  return open == std::string_view::npos || close == std::string_view::npos || close < open ? std::string_view{} : text.substr(open + 1, close - open - 1);
}

int hexDigit(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

uint32_t fromHsl(float hue, float saturation, float lightness) {
  const auto channel = [&](float shift) {
    const float k = std::fmod(shift + hue / 30, 12.0f), a = saturation * std::min(lightness, 1 - lightness);
    return static_cast<uint32_t>(std::lround(255 * std::clamp(lightness - a * std::max(-1.0f, std::min({k - 3, 9 - k, 1.0f})), 0.0f, 1.0f)));
  };
  return channel(0) << 16 | channel(8) << 8 | channel(4);
}

// A sum of products inside calc(), read from left to right with the usual precedence.
class Calculation {
 public:
  Calculation(std::string_view expression, const Measures& relative) : text(expression), measures(relative) {}

  std::optional<Amount> run() {
    const std::optional<Amount> result = sum(0);
    skipSpace();
    return at == text.size() ? result : std::nullopt;
  }

 private:
  struct Term {
    Amount amount;
    bool isNumber = false;
  };

  void skipSpace() {
    while (at < text.size() && isSpace(text[at])) ++at;
  }

  std::optional<Amount> sum(int depth) {
    const std::optional<Term> result = sumOf(depth);
    if (!result) return std::nullopt;
    return result->amount;
  }

  std::optional<Term> sumOf(int depth) {
    std::optional<Term> left = product(depth);
    while (left) {
      skipSpace();
      if (at >= text.size() || (text[at] != '+' && text[at] != '-')) return left;
      const float sign = text[at++] == '+' ? 1.0f : -1.0f;
      const std::optional<Term> right = product(depth);
      if (!right) return std::nullopt;
      left->amount.pixels += sign * right->amount.pixels;
      left->amount.percent += sign * right->amount.percent;
      left->isNumber = left->isNumber && right->isNumber;
    }
    return left;
  }

  std::optional<Term> product(int depth) {
    std::optional<Term> left = value(depth);
    while (left) {
      skipSpace();
      if (at >= text.size() || (text[at] != '*' && text[at] != '/')) return left;
      const bool divides = text[at++] == '/';
      const std::optional<Term> right = value(depth);
      if (!right || (divides && right->amount.pixels == 0)) return std::nullopt;
      const Term& factor = right->isNumber ? *right : *left;
      Term base = right->isNumber ? *left : *right;
      const float amount = divides ? 1 / right->amount.pixels : factor.amount.pixels;
      base.amount.pixels *= amount;
      base.amount.percent *= amount;
      left = base;
    }
    return left;
  }

  std::optional<Term> value(int depth) {
    if (depth > 8) return std::nullopt;
    skipSpace();
    if (at < text.size() && text[at] == '(') {
      ++at;
      const std::optional<Term> inner = sumOf(depth + 1);
      skipSpace();
      if (at < text.size() && text[at] == ')') ++at;
      return inner;
    }
    const size_t start = at;
    if (at < text.size() && (text[at] == '-' || text[at] == '+')) ++at;
    int brackets = 0;
    while (at < text.size() && (brackets > 0 || (!isSpace(text[at]) && text[at] != '*' && text[at] != '/' && text[at] != ')' && text[at] != '+' && text[at] != '-'))) {
      if (text[at] == '(') ++brackets;
      if (text[at] == ')') --brackets;
      ++at;
    }
    const std::string_view piece = text.substr(start, at - start);
    if (const std::optional<float> number = parseNumber(piece)) return Term{{*number, 0}, true};
    const std::optional<Amount> amount = parseAmount(piece, measures);
    if (!amount) return std::nullopt;
    return Term{*amount, false};
  }

  std::string_view text;
  const Measures& measures;
  size_t at = 0;
};

}  // namespace

std::vector<std::string_view> splitValue(std::string_view value, char separator) {
  std::vector<std::string_view> parts;
  int depth = 0;
  char quote = 0;
  size_t start = 0;
  const auto finish = [&](size_t end) {
    const std::string_view part = trimmed(value.substr(start, end - start));
    if (!part.empty()) parts.push_back(part);
    start = end + 1;
  };
  for (size_t at = 0; at < value.size(); ++at) {
    const char c = value[at];
    if (quote) {
      if (c == quote) quote = 0;
    } else if (c == '"' || c == '\'') {
      quote = c;
    } else if (c == '(') {
      ++depth;
    } else if (c == ')') {
      --depth;
    } else if (depth == 0 && (separator == ' ' ? isSpace(c) : c == separator)) {
      finish(at);
    }
  }
  finish(value.size());
  return parts;
}

std::optional<float> parseNumber(std::string_view text) {
  const std::string copy(trimmed(text));
  if (copy.empty() || (!std::isdigit(static_cast<unsigned char>(copy[0])) && copy[0] != '-' && copy[0] != '+' && copy[0] != '.')) return std::nullopt;
  char* end = nullptr;
  const float value = std::strtof(copy.c_str(), &end);
  return *end == '\0' && std::isfinite(value) ? std::optional<float>(value) : std::nullopt;
}

std::optional<Amount> parseAmount(std::string_view input, const Measures& measures) {
  const std::string text = lowerCase(trimmed(input));
  if (text.empty() || text.size() > 200) return std::nullopt;
  if (text.rfind("calc(", 0) == 0) return Calculation(argumentsOf(text), measures).run();
  const bool isMin = text.rfind("min(", 0) == 0, isMax = text.rfind("max(", 0) == 0, isClamp = text.rfind("clamp(", 0) == 0;
  if (isMin || isMax || isClamp) {
    std::vector<Amount> values;
    for (const std::string_view part : splitValue(argumentsOf(text), ',')) {
      const std::optional<Amount> value = Calculation(part, measures).run();
      if (!value) return std::nullopt;
      values.push_back(*value);
    }
    if (values.empty() || (isClamp && values.size() != 3)) return std::nullopt;
    const auto comparable = [&](const Amount& amount) { return amount.pixels + amount.percent * measures.width / 100; };
    if (isClamp) return comparable(values[1]) < comparable(values[0]) ? values[0] : comparable(values[1]) > comparable(values[2]) ? values[2] : values[1];
    const auto smaller = [&](const Amount& first, const Amount& second) { return comparable(first) < comparable(second); };
    return isMin ? *std::min_element(values.begin(), values.end(), smaller) : *std::max_element(values.begin(), values.end(), smaller);
  }
  if (!std::isdigit(static_cast<unsigned char>(text[0])) && text[0] != '-' && text[0] != '+' && text[0] != '.') return std::nullopt;
  char* end = nullptr;
  const float number = std::strtof(text.c_str(), &end);
  if (!std::isfinite(number)) return std::nullopt;
  const std::string_view unit = end;
  if (unit.empty()) return number == 0 ? std::optional<Amount>(Amount{}) : std::nullopt;
  if (unit == "%") return Amount{0, number};
  static constexpr struct {
    const char* name;
    float cssPixels;
  } absolutes[] = {{"px", 1}, {"pt", 1.3333f}, {"pc", 16}, {"in", 96}, {"cm", 37.795f}, {"mm", 3.7795f}, {"q", 0.94488f}};
  for (const auto& item : absolutes) {
    if (unit == item.name) return Amount{number * item.cssPixels * measures.scale, 0};
  }
  if (unit == "em") return Amount{number * measures.fontSize, 0};
  if (unit == "rem") return Amount{number * measures.rootFontSize, 0};
  if (unit == "ex" || unit == "ch") return Amount{number * measures.fontSize / 2, 0};
  if (unit == "lh" || unit == "rlh") return Amount{number * measures.fontSize * 1.3f, 0};
  if (unit.size() >= 2 && unit.size() <= 3 && (unit.size() == 2 || unit[0] == 's' || unit[0] == 'l' || unit[0] == 'd')) {
    const std::string_view axis = unit.substr(unit.size() - 2);
    if (axis == "vw" || axis == "vi") return Amount{number * measures.width / 100, 0};
    if (axis == "vh" || axis == "vb") return Amount{number * measures.height / 100, 0};
  }
  if (unit == "vmin") return Amount{number * std::min(measures.width, measures.height) / 100, 0};
  if (unit == "vmax") return Amount{number * std::max(measures.width, measures.height) / 100, 0};
  return std::nullopt;
}

std::optional<Extent> parseExtent(std::string_view text, const Measures& measures) {
  if (equalsIgnoringCase(text, "auto") || equalsIgnoringCase(text, "none")) return Extent{};
  const std::optional<Amount> amount = parseAmount(text, measures);
  if (!amount) return std::nullopt;
  // Of a mixture such as "100% - 20px", the part that grows with the space matters more on a small screen.
  return amount->isPercent() ? Extent::percent(amount->percent) : Extent::pixels(amount->pixels);
}

Extent Extent::pixels(float amount) {
  Extent result;
  result.unit = Unit::Pixels;
  result.value = static_cast<int16_t>(std::lround(std::clamp(amount, -30000.0f, 30000.0f)));
  if (result.value == 0 && amount > 0.4f) result.value = 1;
  return result;
}

Extent Extent::percent(float amount) {
  Extent result;
  result.unit = Unit::Percent;
  result.value = static_cast<int16_t>(std::lround(std::clamp(amount, -300.0f, 300.0f) * 100));
  return result;
}

bool parseColor(std::string_view input, uint32_t& color, float& alpha) {
  const std::string text = lowerCase(trimmed(input));
  alpha = 1;
  if (text.empty()) return false;
  if (text[0] == '#') {
    const size_t digits = text.size() - 1;
    if (digits != 3 && digits != 4 && digits != 6 && digits != 8) return false;
    int values[8];
    for (size_t index = 0; index < digits; ++index) {
      values[index] = hexDigit(text[index + 1]);
      if (values[index] < 0) return false;
    }
    const bool isShort = digits < 6;
    const auto channel = [&](size_t index) { return static_cast<uint32_t>(isShort ? values[index] * 17 : values[index * 2] * 16 + values[index * 2 + 1]); };
    color = channel(0) << 16 | channel(1) << 8 | channel(2);
    if (digits == 4 || digits == 8) alpha = static_cast<float>(channel(3)) / 255;
    return true;
  }
  if (text == "transparent") return color = 0, alpha = 0, true;
  const bool isRgb = text.rfind("rgb", 0) == 0, isHsl = text.rfind("hsl", 0) == 0;
  if ((isRgb || isHsl) && text.find('(') != std::string::npos) {
    std::string arguments(argumentsOf(text));
    std::replace(arguments.begin(), arguments.end(), ',', ' ');
    std::replace(arguments.begin(), arguments.end(), '/', ' ');
    const std::vector<std::string_view> parts = splitValue(arguments);
    if (parts.size() < 3) return false;
    float values[4] = {0, 0, 0, 1};
    for (size_t index = 0; index < std::min<size_t>(4, parts.size()); ++index) {
      const std::string part(parts[index]);
      char* end = nullptr;
      values[index] = part == "none" ? 0 : std::strtof(part.c_str(), &end);
      const bool isPercent = end && *end == '%';
      if (isPercent) values[index] *= index == 3 ? 0.01f : isRgb ? 2.55f : 0.01f;
      if (!isPercent && isHsl && index > 0 && index < 3) values[index] *= 0.01f;
      if (end && std::string_view(end) == "turn") values[index] *= 360;
      if (end && std::string_view(end) == "rad") values[index] *= 57.29578f;
      if (!std::isfinite(values[index])) return false;
    }
    alpha = std::clamp(values[3], 0.0f, 1.0f);
    if (isHsl) {
      color = fromHsl(std::fmod(std::fmod(values[0], 360.0f) + 360, 360.0f), std::clamp(values[1], 0.0f, 1.0f), std::clamp(values[2], 0.0f, 1.0f));
    } else {
      const auto channel = [&](int index) { return static_cast<uint32_t>(std::lround(std::clamp(values[index], 0.0f, 255.0f))); };
      color = channel(0) << 16 | channel(1) << 8 | channel(2);
    }
    return true;
  }
  const auto* named = std::lower_bound(std::begin(namedColors), std::end(namedColors), text, [](const NamedColor& item, const std::string& wanted) { return item.name < wanted; });
  if (named == std::end(namedColors) || text != named->name) return false;
  color = named->color;
  return true;
}

}  // namespace cyborg::web
