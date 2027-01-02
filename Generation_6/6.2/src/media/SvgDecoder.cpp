#include "SvgDecoder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <vector>

#include "../core/Rtos.h"
#include "../pdf/PdfPaint.h"
#include "../web/Style.h"

namespace cyborg {

namespace {

using pdf::Clip;
using pdf::Matrix;
using pdf::Painter;
using pdf::Path;
using pdf::Point;

constexpr int deepest = 24, mostElements = 20000;
constexpr size_t largestSheet = 32 * 1024;
constexpr float degrees = 3.14159265f / 180;

// ---- Text ----

bool isBlank(char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\f'; }
std::string_view trimmed(std::string_view text) {
  while (!text.empty() && isBlank(text.front())) text.remove_prefix(1);
  while (!text.empty() && isBlank(text.back())) text.remove_suffix(1);
  return text;
}
// Names may have a prefix, as in "svg:path" and "xlink:href".
std::string_view plainName(std::string_view name) {
  const size_t colon = name.rfind(':');
  return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

struct Tag {
  std::string_view name;
  std::vector<std::pair<std::string_view, std::string_view>> attributes;
  bool isEnd = false, isClosed = false;
  std::string_view get(std::string_view wanted) const {
    for (const auto& [name, value] : attributes) {
      if (name == wanted || (wanted == "href" && plainName(name) == wanted)) return value;
    }
    return {};
  }
};

// Goes to the next tag. What stands between tags, comments and declarations is skipped.
bool nextTag(std::string_view text, size_t& at, Tag& tag) {
  for (;;) {
    at = text.find('<', at);
    if (at == std::string_view::npos || at + 1 >= text.size()) return false;
    const std::string_view rest = text.substr(at);
    if (rest.starts_with("<!--")) {
      at = std::min(text.find("-->", at), text.size());
    } else if (rest.starts_with("<![CDATA[")) {
      at = std::min(text.find("]]>", at), text.size());
    } else if (rest[1] == '!' || rest[1] == '?') {
      // A document type may hold definitions in brackets.
      const size_t bracket = text.find('[', at), end = text.find('>', at);
      at = bracket < end ? std::min(text.find("]>", at), text.size()) : end;
      if (at == std::string_view::npos) return false;
    } else {
      break;
    }
    ++at;
    if (at >= text.size()) return false;
  }
  tag = {};
  ++at;
  if (text[at] == '/') tag.isEnd = true, ++at;
  size_t start = at;
  while (at < text.size() && !isBlank(text[at]) && text[at] != '>' && text[at] != '/') ++at;
  tag.name = plainName(text.substr(start, at - start));
  while (at < text.size() && text[at] != '>') {
    if (isBlank(text[at])) {
      ++at;
      continue;
    }
    if (text[at] == '/') {
      tag.isClosed = true;
      ++at;
      continue;
    }
    start = at;
    while (at < text.size() && !isBlank(text[at]) && text[at] != '=' && text[at] != '>' && text[at] != '/') ++at;
    const std::string_view name = text.substr(start, at - start);
    while (at < text.size() && isBlank(text[at])) ++at;
    if (at >= text.size() || text[at] != '=') {
      if (name.empty()) ++at;
      continue;
    }
    ++at;
    while (at < text.size() && isBlank(text[at])) ++at;
    if (at >= text.size() || (text[at] != '"' && text[at] != '\'')) continue;
    const size_t end = text.find(text[at], at + 1);
    if (end == std::string_view::npos) return false;
    if (tag.attributes.size() < 60) tag.attributes.emplace_back(name, text.substr(at + 1, end - at - 1));
    at = end + 1;
  }
  if (at < text.size()) ++at;
  return true;
}

// Numbers in a list, with commas, spaces or nothing but signs and points between them.
class Numbers {
 public:
  explicit Numbers(std::string_view from) : text(from) {}
  bool next(float& value) {
    while (at < text.size() && (isBlank(text[at]) || text[at] == ',')) ++at;
    size_t end = at;
    if (end < text.size() && (text[end] == '-' || text[end] == '+')) ++end;
    bool hasDigits = false, hasPoint = false;
    while (end < text.size() && ((text[end] >= '0' && text[end] <= '9') || (text[end] == '.' && !hasPoint))) {
      hasPoint = hasPoint || text[end] == '.';
      hasDigits = hasDigits || text[end] != '.';
      ++end;
    }
    if (!hasDigits) return false;
    if (end < text.size() && (text[end] == 'e' || text[end] == 'E')) {
      size_t power = end + 1;
      if (power < text.size() && (text[power] == '-' || text[power] == '+')) ++power;
      if (power < text.size() && text[power] >= '0' && text[power] <= '9') {
        while (power < text.size() && text[power] >= '0' && text[power] <= '9') ++power;
        end = power;
      }
    }
    char copy[32];
    const size_t length = std::min(end - at, sizeof(copy) - 1);
    std::copy_n(text.data() + at, length, copy);
    copy[length] = 0;
    value = std::clamp(std::strtof(copy, nullptr), -1.0e7f, 1.0e7f);
    at = end;
    return true;
  }
  // The flags of an arc are single digits that may touch each other.
  bool flag(bool& value) {
    while (at < text.size() && (isBlank(text[at]) || text[at] == ',')) ++at;
    if (at >= text.size() || (text[at] != '0' && text[at] != '1')) return false;
    value = text[at++] == '1';
    return true;
  }
  char command() {  // Zero when a number comes next.
    while (at < text.size() && (isBlank(text[at]) || text[at] == ',')) ++at;
    if (at >= text.size() || !((text[at] >= 'a' && text[at] <= 'z') || (text[at] >= 'A' && text[at] <= 'Z'))) return 0;
    return text[at++];
  }
  bool isAtEnd() {
    while (at < text.size() && (isBlank(text[at]) || text[at] == ',')) ++at;
    return at >= text.size();
  }
  std::string_view rest() const { return text.substr(at); }

 private:
  std::string_view text;
  size_t at = 0;
};

// A length with its unit. whole is what a percentage refers to.
float lengthOf(std::string_view text, float whole, float fallback) {
  Numbers numbers(trimmed(text));
  float value;
  if (!numbers.next(value)) return fallback;
  const std::string_view unit = trimmed(numbers.rest());
  if (unit == "%") return value * whole / 100;
  if (unit == "pt") return value * 4 / 3;
  if (unit == "pc") return value * 16;
  if (unit == "mm") return value * 96 / 25.4f;
  if (unit == "cm") return value * 96 / 2.54f;
  if (unit == "in") return value * 96;
  if (unit == "em" || unit == "rem") return value * 16;
  if (unit == "ex") return value * 8;
  return value;
}

float numberOf(std::string_view text, float fallback) { return lengthOf(text, 1, fallback); }

Matrix transformOf(std::string_view text) {
  Matrix result;
  for (size_t at = 0; at < text.size();) {
    const size_t open = text.find('(', at), close = text.find(')', at);
    if (open == std::string_view::npos || close == std::string_view::npos || close < open) break;
    std::string_view name = trimmed(text.substr(at, open - at));
    while (!name.empty() && (name.front() == ',' || isBlank(name.front()))) name.remove_prefix(1);
    Numbers numbers(text.substr(open + 1, close - open - 1));
    float v[6] = {};
    int count = 0;
    while (count < 6 && numbers.next(v[count])) ++count;
    Matrix step;
    if (name == "matrix" && count == 6) step = {v[0], v[1], v[2], v[3], v[4], v[5]};
    else if (name == "translate") step = {1, 0, 0, 1, v[0], v[1]};
    else if (name == "scale") step = {v[0], 0, 0, count > 1 ? v[1] : v[0], 0, 0};
    else if (name == "rotate") {
      const float sine = std::sin(v[0] * degrees), cosine = std::cos(v[0] * degrees);
      step = Matrix{1, 0, 0, 1, v[1], v[2]}.after({cosine, sine, -sine, cosine, 0, 0}).after({1, 0, 0, 1, -v[1], -v[2]});
    } else if (name == "skewX") step = {1, 0, std::tan(v[0] * degrees), 1, 0, 0};
    else if (name == "skewY") step = {1, std::tan(v[0] * degrees), 0, 1, 0, 0};
    result = result.after(step);
    at = close + 1;
  }
  return result;
}

// ---- Shapes ----

// Adds a circle's arc as curves, from a point on an ellipse to another one. As described in the standard.
void addArc(Path& path, const Matrix& matrix, Point from, Point to, float rx, float ry, float turned, bool isLarge, bool isSweeping) {
  rx = std::abs(rx);
  ry = std::abs(ry);
  if (rx < 1e-6f || ry < 1e-6f || (from.x == to.x && from.y == to.y)) {
    path.lineTo(matrix.apply(to.x, to.y));
    return;
  }
  const float cosine = std::cos(turned * degrees), sine = std::sin(turned * degrees);
  const float hx = (from.x - to.x) / 2, hy = (from.y - to.y) / 2, x = cosine * hx + sine * hy, y = -sine * hx + cosine * hy;
  const float stretch = x * x / (rx * rx) + y * y / (ry * ry);
  if (stretch > 1) rx *= std::sqrt(stretch), ry *= std::sqrt(stretch);
  const float below = rx * rx * y * y + ry * ry * x * x, above = std::max(0.0f, rx * rx * ry * ry - below);
  const float share = (isLarge == isSweeping ? -1.0f : 1.0f) * std::sqrt(below > 0 ? above / below : 0);
  const float cx = share * rx * y / ry, cy = -share * ry * x / rx;
  const Matrix ellipse = matrix.after({1, 0, 0, 1, (from.x + to.x) / 2, (from.y + to.y) / 2}).after({cosine, sine, -sine, cosine, 0, 0}).after({rx, 0, 0, ry, cx, cy});
  const float start = std::atan2((y - cy) / ry, (x - cx) / rx), end = std::atan2((-y - cy) / ry, (-x - cx) / rx);
  float sweep = end - start;
  if (isSweeping && sweep < 0) sweep += 360 * degrees;
  if (!isSweeping && sweep > 0) sweep -= 360 * degrees;
  const int parts = std::clamp(static_cast<int>(std::ceil(std::abs(sweep) / (90.5f * degrees))), 1, 5);
  const float each = sweep / static_cast<float>(parts), reach = 4.0f / 3 * std::tan(each / 4);
  for (int part = 0; part < parts; ++part) {
    const float a = start + each * static_cast<float>(part), b = a + each;
    const float ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
    path.curveTo(ellipse.apply(ca - reach * sa, sa + reach * ca), ellipse.apply(cb + reach * sb, sb - reach * cb), ellipse.apply(cb, sb));
  }
}

void addPath(Path& path, const Matrix& matrix, std::string_view text) {
  Numbers numbers(text);
  char command = 0, before = 0;
  Point here, start, control;
  const auto place = [&](float x, float y) { return matrix.apply(x, y); };
  for (int step = 0; step < 200000 && !numbers.isAtEnd(); ++step) {
    if (const char fresh = numbers.command()) command = fresh;
    else if (command == 0 || command == 'z' || command == 'Z') return;
    const bool isRelative = command >= 'a';
    const char kind = isRelative ? static_cast<char>(command - 32) : command;
    const float ox = isRelative ? here.x : 0, oy = isRelative ? here.y : 0;
    float v[7];
    const auto read = [&](int count) {
      for (int index = 0; index < count; ++index) {
        if (!numbers.next(v[index])) return false;
      }
      return true;
    };
    if (before == 'Z' && kind != 'M' && kind != 'Z') path.moveTo(place(here.x, here.y));
    switch (kind) {
      case 'M':
        if (!read(2)) return;
        here = start = {ox + v[0], oy + v[1]};
        path.moveTo(place(here.x, here.y));
        command = isRelative ? 'l' : 'L';  // More pairs are lines.
        break;
      case 'L':
        if (!read(2)) return;
        here = {ox + v[0], oy + v[1]};
        path.lineTo(place(here.x, here.y));
        break;
      case 'H':
        if (!read(1)) return;
        here.x = ox + v[0];
        path.lineTo(place(here.x, here.y));
        break;
      case 'V':
        if (!read(1)) return;
        here.y = oy + v[0];
        path.lineTo(place(here.x, here.y));
        break;
      case 'C':
      case 'S': {
        const bool isSmooth = kind == 'S';
        if (!read(isSmooth ? 4 : 6)) return;
        const Point first = !isSmooth ? Point{ox + v[0], oy + v[1]} : before == 'C' || before == 'S' ? Point{2 * here.x - control.x, 2 * here.y - control.y} : here;
        const float* const rest = isSmooth ? v : v + 2;
        control = {ox + rest[0], oy + rest[1]};
        here = {ox + rest[2], oy + rest[3]};
        path.curveTo(place(first.x, first.y), place(control.x, control.y), place(here.x, here.y));
        break;
      }
      case 'Q':
      case 'T': {
        const bool isSmooth = kind == 'T';
        if (!read(isSmooth ? 2 : 4)) return;
        control = !isSmooth ? Point{ox + v[0], oy + v[1]} : before == 'Q' || before == 'T' ? Point{2 * here.x - control.x, 2 * here.y - control.y} : here;
        const Point from = here;
        here = isSmooth ? Point{ox + v[0], oy + v[1]} : Point{ox + v[2], oy + v[3]};
        path.curveTo(place((from.x + 2 * control.x) / 3, (from.y + 2 * control.y) / 3), place((here.x + 2 * control.x) / 3, (here.y + 2 * control.y) / 3), place(here.x, here.y));
        break;
      }
      case 'A': {
        bool isLarge, isSweeping;
        if (!read(3) || !numbers.flag(isLarge) || !numbers.flag(isSweeping) || !numbers.next(v[5]) || !numbers.next(v[6])) return;
        const Point to = {ox + v[5], oy + v[6]};
        addArc(path, matrix, here, to, v[0], v[1], v[2], isLarge, isSweeping);
        here = to;
        break;
      }
      case 'Z':
        path.close();
        here = start;
        break;
      default:
        return;
    }
    before = kind;
  }
}

void addEllipse(Path& path, const Matrix& matrix, float cx, float cy, float rx, float ry) {
  if (rx <= 0 || ry <= 0) return;
  path.moveTo(matrix.apply(cx + rx, cy));
  addArc(path, matrix, {cx + rx, cy}, {cx - rx, cy}, rx, ry, 0, false, true);
  addArc(path, matrix, {cx - rx, cy}, {cx + rx, cy}, rx, ry, 0, false, true);
  path.close();
}

// ---- Drawing ----

struct Ink {
  enum class Kind : uint8_t { None, Color, Current, Reference } kind = Kind::Current;
  uint32_t color = 0;
  float alpha = 1;
  std::string_view reference = {};
};

struct State {
  Matrix matrix;
  Ink fill{Ink::Kind::Current}, stroke{Ink::Kind::None};
  uint32_t current = 0;
  float fillAlpha = 1, strokeAlpha = 1, alpha = 1;
  float lineWidth = 1, miterLimit = 4, dashStart = 0;
  int cap = 0, join = 0;
  std::vector<float> dashes;
  bool isEvenOdd = false, isShown = true, isVisible = true;
  Clip clip;
};

struct Box {
  float x = 0, y = 0, width = 0, height = 0;
};

bool readBox(std::string_view text, Box& box) {
  Numbers numbers(text);
  return numbers.next(box.x) && numbers.next(box.y) && numbers.next(box.width) && numbers.next(box.height) && box.width > 0 && box.height > 0;
}

class Drawing {
 public:
  Drawing(std::string_view content, Painter& target, uint32_t foreground, const std::atomic<bool>& stop) : text(content), painter(target), black(foreground), cancelled(stop) {}

  void draw(float width, float height) {
    prepare();
    size_t at = 0;
    Tag tag;
    while (nextTag(text, at, tag)) {
      if (tag.name != "svg" || tag.isEnd) continue;
      State state;
      state.clip = painter.whole();
      state.current = black;
      viewWidth = width;
      viewHeight = height;
      enter(tag, state);
      state.matrix = state.matrix.after(viewOf(tag, width, height));
      if (!tag.isClosed) children(at, state, 0);
      return;
    }
  }

 private:
  // Finds all that is referred to by name, and the rules of the style sheets.
  void prepare() {
    size_t at = 0;
    Tag tag;
    for (int count = 0; nextTag(text, at, tag) && count < mostElements; ++count) {
      if (tag.isEnd) continue;
      if (const std::string_view id = tag.get("id"); !id.empty()) named.emplace(id, at);
      if (tag.name == "style" && !tag.isClosed) {
        const size_t end = std::min(text.find("</", at), text.size());
        readSheet(text.substr(at, std::min(end - at, largestSheet)));
        at = end;
      }
    }
  }

  void readSheet(std::string_view sheet) {
    for (size_t at = 0; at < sheet.size();) {
      const size_t open = sheet.find('{', at);
      if (open == std::string_view::npos) return;
      const size_t close = std::min(sheet.find('}', open), sheet.size());
      std::string_view names = sheet.substr(at, open - at);
      const std::string_view rules = sheet.substr(open + 1, close - open - 1);
      while (!names.empty()) {
        const size_t comma = std::min(names.find(','), names.size());
        std::string_view name = trimmed(names.substr(0, comma));
        if (const size_t comment = name.rfind("*/"); comment != std::string_view::npos) name = trimmed(name.substr(comment + 2));
        if (name.starts_with("<![CDATA[")) name = trimmed(name.substr(9));
        if (!name.empty() && name.find(' ') == std::string_view::npos && rulesFor.size() < 500) rulesFor[std::string(name)] += std::string(rules) + ";";
        names.remove_prefix(std::min(names.size(), comma + 1));
      }
      at = close + 1;
    }
  }

  static Matrix viewOf(const Tag& tag, float width, float height) {
    Box box;
    if (!readBox(tag.get("viewBox"), box) || width <= 0 || height <= 0) return {};
    const std::string_view fit = tag.get("preserveAspectRatio");
    float across = width / box.width, down = height / box.height;
    if (fit.starts_with("none")) return {across, 0, 0, down, -box.x * across, -box.y * down};
    across = down = fit.find("slice") != std::string_view::npos ? std::max(across, down) : std::min(across, down);
    const float extraX = width - box.width * across, extraY = height - box.height * down;
    const float left = fit.find("xMin") != std::string_view::npos ? 0 : fit.find("xMax") != std::string_view::npos ? extraX : extraX / 2;
    const float top = fit.find("YMin") != std::string_view::npos ? 0 : fit.find("YMax") != std::string_view::npos ? extraY : extraY / 2;
    return {across, 0, 0, down, left - box.x * across, top - box.y * down};
  }

  void setInk(Ink& ink, std::string_view value) {
    if (value == "none" || value == "transparent") ink = {Ink::Kind::None};
    else if (value == "currentColor" || value == "currentcolor") ink = {Ink::Kind::Current};
    else if (value.starts_with("url(")) {
      const size_t mark = value.find('#'), end = value.find_first_of("\"')", mark == std::string_view::npos ? 0 : mark);
      if (mark == std::string_view::npos || end == std::string_view::npos) return;
      const std::string_view name = value.substr(mark + 1, end - mark - 1);
      // Another colour may follow, in case there is no such thing.
      if (const size_t close = value.find(')'); !named.count(name) && close != std::string_view::npos && !trimmed(value.substr(close + 1)).empty()) return setInk(ink, trimmed(value.substr(close + 1)));
      ink = {Ink::Kind::Reference, 0, 1, name};
    } else {
      uint32_t color;
      float alpha = 1;
      if (web::parseColor(value, color, alpha)) ink = {Ink::Kind::Color, color, alpha};
    }
  }

  void set(State& state, std::string_view name, std::string_view value) {
    value = trimmed(value);
    if (const size_t important = value.find("!important"); important != std::string_view::npos) value = trimmed(value.substr(0, important));
    if (value.empty() || value == "inherit") return;
    if (name == "fill") setInk(state.fill, value);
    else if (name == "stroke") setInk(state.stroke, value);
    else if (name == "color") {
      float alpha = 1;
      if (value != "currentColor") web::parseColor(value, state.current, alpha);
    } else if (name == "opacity") state.alpha *= std::clamp(numberOf(value, 1), 0.0f, 1.0f);
    else if (name == "fill-opacity") state.fillAlpha = std::clamp(numberOf(value, 1), 0.0f, 1.0f);
    else if (name == "stroke-opacity") state.strokeAlpha = std::clamp(numberOf(value, 1), 0.0f, 1.0f);
    else if (name == "stroke-width") state.lineWidth = std::max(0.0f, lengthOf(value, viewWidth, 1));
    else if (name == "stroke-miterlimit") state.miterLimit = numberOf(value, 4);
    else if (name == "stroke-linecap") state.cap = value == "round" ? 1 : value == "square" ? 2 : 0;
    else if (name == "stroke-linejoin") state.join = value == "round" ? 1 : value == "bevel" ? 2 : 0;
    else if (name == "stroke-dashoffset") state.dashStart = numberOf(value, 0);
    else if (name == "stroke-dasharray") {
      state.dashes.clear();
      Numbers numbers(value);
      float dash;
      while (state.dashes.size() < 16 && numbers.next(dash)) state.dashes.push_back(std::max(0.0f, dash));
    } else if (name == "fill-rule") state.isEvenOdd = value == "evenodd";
    else if (name == "display") state.isShown = state.isShown && value != "none";
    else if (name == "visibility") state.isVisible = value == "visible";
    else if (name == "clip-path" && value.starts_with("url(")) {
      const size_t mark = value.find('#'), end = value.find_first_of("\"')", mark == std::string_view::npos ? 0 : mark);
      if (mark != std::string_view::npos && end != std::string_view::npos) wantedClip = value.substr(mark + 1, end - mark - 1);
    }
  }

  void setAll(State& state, std::string_view rules) {
    while (!rules.empty()) {
      const size_t end = std::min(rules.find(';'), rules.size()), colon = rules.find(':');
      if (colon < end) set(state, trimmed(rules.substr(0, colon)), rules.substr(colon + 1, end - colon - 1));
      rules.remove_prefix(std::min(rules.size(), end + 1));
    }
  }

  // Attributes count least, then the sheets, then the element's own style.
  void enter(const Tag& tag, State& state) {
    wantedClip = {};
    for (const auto& [name, value] : tag.attributes) {
      if (name == "transform") state.matrix = state.matrix.after(transformOf(value));
      else if (name != "style" && name != "class" && name != "id") set(state, name, value);
    }
    if (!rulesFor.empty()) {
      const auto apply = [&](const std::string& name) {
        if (const auto known = rulesFor.find(name); known != rulesFor.end()) setAll(state, known->second);
      };
      apply(std::string(tag.name));
      std::string_view classes = trimmed(tag.get("class"));
      while (!classes.empty()) {
        const size_t end = std::min(classes.find(' '), classes.size());
        apply("." + std::string(classes.substr(0, end)));
        classes = trimmed(classes.substr(end));
      }
      if (const std::string_view id = tag.get("id"); !id.empty()) apply("#" + std::string(id));
    }
    setAll(state, tag.get("style"));
    if (!wantedClip.empty()) {
      const std::string_view name = std::exchange(wantedClip, {});
      if (const auto place = named.find(name); place != named.end()) {
        Path shape;
        gather(place->second, state.matrix, shape, 0);
        painter.intersect(state.clip, shape, false);
      }
    }
  }

  // The outlines of all shapes of a clip path.
  void gather(size_t at, const Matrix& matrix, Path& path, int depth) {
    Tag tag;
    for (int level = 0; depth < deepest && nextTag(text, at, tag);) {
      if (tag.isEnd) {
        if (level-- == 0) return;
        continue;
      }
      const Matrix inner = matrix.after(transformOf(tag.get("transform")));
      if (tag.name == "use") {
        const std::string_view target = tag.get("href");
        if (const auto place = named.find(target.substr(std::min<size_t>(1, target.size()))); place != named.end()) {
          size_t start = text.rfind('<', place->second - 2);
          Tag shape;
          if (start != std::string_view::npos && nextTag(text, start, shape)) addShape(path, inner.after(transformOf(shape.get("transform"))), shape);
        }
      } else {
        addShape(path, inner, tag);
      }
      if (!tag.isClosed) ++level;
    }
  }

  bool addShape(Path& path, const Matrix& matrix, const Tag& tag) const {
    const auto across = [&](std::string_view name, float fallback = 0) { return lengthOf(tag.get(name), viewWidth, fallback); };
    const auto down = [&](std::string_view name, float fallback = 0) { return lengthOf(tag.get(name), viewHeight, fallback); };
    if (tag.name == "path") {
      addPath(path, matrix, tag.get("d"));
    } else if (tag.name == "rect") {
      const float x = across("x"), y = down("y"), width = across("width"), height = down("height");
      if (width <= 0 || height <= 0) return true;
      float rx = across("rx", -1), ry = down("ry", -1);
      if (rx < 0) rx = std::max(0.0f, ry);
      if (ry < 0) ry = rx;
      rx = std::min(rx, width / 2);
      ry = std::min(ry, height / 2);
      if (rx <= 0 || ry <= 0) {
        path.moveTo(matrix.apply(x, y));
        path.lineTo(matrix.apply(x + width, y));
        path.lineTo(matrix.apply(x + width, y + height));
        path.lineTo(matrix.apply(x, y + height));
      } else {
        path.moveTo(matrix.apply(x + rx, y));
        path.lineTo(matrix.apply(x + width - rx, y));
        addArc(path, matrix, {x + width - rx, y}, {x + width, y + ry}, rx, ry, 0, false, true);
        path.lineTo(matrix.apply(x + width, y + height - ry));
        addArc(path, matrix, {x + width, y + height - ry}, {x + width - rx, y + height}, rx, ry, 0, false, true);
        path.lineTo(matrix.apply(x + rx, y + height));
        addArc(path, matrix, {x + rx, y + height}, {x, y + height - ry}, rx, ry, 0, false, true);
        path.lineTo(matrix.apply(x, y + ry));
        addArc(path, matrix, {x, y + ry}, {x + rx, y}, rx, ry, 0, false, true);
      }
      path.close();
    } else if (tag.name == "circle") {
      const float radius = across("r");
      addEllipse(path, matrix, across("cx"), down("cy"), radius, radius);
    } else if (tag.name == "ellipse") {
      const float rx = across("rx", -1), ry = down("ry", -1);
      addEllipse(path, matrix, across("cx"), down("cy"), rx < 0 ? ry : rx, ry < 0 ? rx : ry);
    } else if (tag.name == "line") {
      path.moveTo(matrix.apply(across("x1"), down("y1")));
      path.lineTo(matrix.apply(across("x2"), down("y2")));
    } else if (tag.name == "polyline" || tag.name == "polygon") {
      Numbers numbers(tag.get("points"));
      float x, y;
      for (bool isFirst = true; numbers.next(x) && numbers.next(y); isFirst = false) isFirst ? path.moveTo(matrix.apply(x, y)) : path.lineTo(matrix.apply(x, y));
      if (tag.name == "polygon") path.close();
    } else {
      return false;
    }
    return true;
  }

  // Draws until the end of the element that at stands in.
  void children(size_t& at, const State& outer, int depth) {
    Tag tag;
    while (!cancelled && nextTag(text, at, tag)) {
      if (tag.isEnd) return;
      if (++elements > mostElements) {
        at = text.size();
        return;
      }
      if (elements % 32 == 0) breathe();
      element(tag, at, outer, depth);
    }
  }

  void skip(size_t& at) {
    Tag tag;
    for (int level = 0; nextTag(text, at, tag);) {
      if (tag.isEnd ? level-- == 0 : tag.isClosed ? false : (++level, false)) return;
    }
  }

  void element(const Tag& tag, size_t& at, const State& outer, int depth) {
    const bool isGroup = tag.name == "g" || tag.name == "a" || tag.name == "svg" || tag.name == "switch";
    const bool isDrawn = isGroup || tag.name == "use" || tag.name == "path" || tag.name == "rect" || tag.name == "circle" || tag.name == "ellipse" || tag.name == "line" || tag.name == "polyline" || tag.name == "polygon";
    if (!isDrawn || depth >= deepest) {
      if (!tag.isClosed) skip(at);
      return;
    }
    State state = outer;
    enter(tag, state);
    if (!state.isShown || state.clip.isEmpty()) {
      if (!tag.isClosed) skip(at);
      return;
    }
    if (isGroup) {
      if (tag.name == "svg") enterView(tag, state, tag);
      if (!tag.isClosed) children(at, state, depth + 1);
      return;
    }
    if (tag.name == "use") {
      const std::string_view target = tag.get("href");
      const auto place = target.size() > 1 ? named.find(target.substr(1)) : named.end();
      if (place != named.end()) {
        state.matrix = state.matrix.after({1, 0, 0, 1, lengthOf(tag.get("x"), viewWidth, 0), lengthOf(tag.get("y"), viewHeight, 0)});
        size_t start = text.rfind('<', place->second - 2);
        Tag copy;
        if (start != std::string_view::npos && nextTag(text, start, copy)) {
          if (copy.name == "symbol") {
            enter(copy, state);
            enterView(copy, state, tag);
            if (!copy.isClosed) children(start, state, depth + 1);
          } else {
            element(copy, start, state, depth + 1);
          }
        }
      }
    } else {
      Path shape;
      if (addShape(shape, state.matrix, tag) && state.isVisible && !shape.isEmpty()) paint(shape, state);
    }
    if (!tag.isClosed) skip(at);
  }

  // A picture within the picture. The sizes may be given by whoever copies it.
  void enterView(const Tag& tag, State& state, const Tag& sizes) {
    const float width = lengthOf(!sizes.get("width").empty() ? sizes.get("width") : tag.get("width"), viewWidth, viewWidth), height = lengthOf(!sizes.get("height").empty() ? sizes.get("height") : tag.get("height"), viewHeight, viewHeight);
    if (tag.name == "svg") state.matrix = state.matrix.after({1, 0, 0, 1, lengthOf(tag.get("x"), viewWidth, 0), lengthOf(tag.get("y"), viewHeight, 0)});
    state.matrix = state.matrix.after(viewOf(tag, width, height));
  }

  void paint(const Path& shape, const State& state) {
    if (state.fill.kind != Ink::Kind::None) {
      const auto alpha = static_cast<uint8_t>(state.fillAlpha * state.alpha * 255 + 0.5f);
      withInk(state.fill, state, shape, alpha, [&](const pdf::Paint& ink) { painter.fill(shape, state.isEvenOdd, ink, state.clip); });
    }
    const float scale = state.matrix.scale();
    if (state.stroke.kind != Ink::Kind::None && state.lineWidth * scale > 0.01f) {
      pdf::Stroke line;
      line.width = state.lineWidth * scale;
      line.cap = state.cap;
      line.join = state.join;
      line.miterLimit = state.miterLimit;
      line.dashStart = state.dashStart * scale;
      float total = 0;
      for (const float dash : state.dashes) line.dashes.push_back(dash * scale), total += dash * scale;
      if (total < 0.3f) line.dashes.clear();
      const auto alpha = static_cast<uint8_t>(state.strokeAlpha * state.alpha * 255 + 0.5f);
      withInk(state.stroke, state, shape, alpha, [&](const pdf::Paint& ink) { painter.stroke(shape, line, ink, state.clip); });
    }
  }

  struct Stop {
    float at;
    uint32_t color;
    float alpha;
  };

  // Colours may be in another gradient that this one refers to.
  void readStops(size_t at, const State& state, std::vector<Stop>& stops) {
    Tag tag;
    while (nextTag(text, at, tag) && !(tag.isEnd && tag.name != "stop") && stops.size() < 64) {
      if (tag.isEnd || tag.name != "stop") continue;
      Stop stop{std::clamp(lengthOf(tag.get("offset"), 1, 0), 0.0f, 1.0f), 0, 1};
      const auto read = [&](std::string_view name, std::string_view value) {
        value = trimmed(value);
        float alpha = 1;
        if (name == "stop-color" && value == "currentColor") stop.color = state.current;
        else if (name == "stop-color") web::parseColor(value, stop.color, alpha), stop.alpha *= alpha;
        if (name == "stop-opacity") stop.alpha *= numberOf(value, 1);
      };
      read("stop-color", tag.get("stop-color"));
      if (!tag.get("stop-opacity").empty()) read("stop-opacity", tag.get("stop-opacity"));
      std::string rules(tag.get("style"));
      if (const auto known = rulesFor.find("." + std::string(tag.get("class"))); known != rulesFor.end()) rules = known->second + ";" + rules;
      for (std::string_view left = rules; !left.empty();) {
        const size_t end = std::min(left.find(';'), left.size()), colon = left.find(':');
        if (colon < end) read(trimmed(left.substr(0, colon)), left.substr(colon + 1, end - colon - 1));
        left.remove_prefix(std::min(left.size(), end + 1));
      }
      stops.push_back(stop);
    }
  }

  template <typename Draw>
  void withInk(const Ink& ink, const State& state, const Path& shape, uint8_t alpha, const Draw& draw) {
    if (ink.kind != Ink::Kind::Reference) return draw(pdf::Paint{ink.kind == Ink::Kind::Current ? state.current : ink.color, static_cast<uint8_t>(alpha * ink.alpha)});
    // The attributes of a gradient may also come from others.
    std::string_view name = ink.reference;
    std::vector<Tag> chain;
    std::vector<Stop> stops;
    for (int hop = 0; hop < 5 && !name.empty(); ++hop) {
      const auto place = named.find(name);
      if (place == named.end()) break;
      size_t start = text.rfind('<', place->second - 2);
      Tag tag;
      if (start == std::string_view::npos || !nextTag(text, start, tag)) break;
      if (stops.empty() && !tag.isClosed) readStops(start, state, stops);
      const std::string_view next = tag.get("href");
      name = next.size() > 1 ? next.substr(1) : std::string_view();
      chain.push_back(std::move(tag));
    }
    if (chain.empty() || stops.empty()) return;
    if (stops.size() == 1) return draw(pdf::Paint{stops[0].color, static_cast<uint8_t>(alpha * stops[0].alpha)});
    const auto get = [&](std::string_view attribute) {
      for (const Tag& tag : chain) {
        if (const std::string_view value = tag.get(attribute); !value.empty()) return value;
      }
      return std::string_view();
    };
    const bool isBoxed = get("gradientUnits") != "userSpaceOnUse", isRadial = chain.front().name == "radialGradient";
    Matrix matrix = state.matrix;
    if (isBoxed) {
      Matrix back;
      if (!state.matrix.invert(back)) return;
      Path plain;
      plain.append(shape, back);
      Point least, most;
      plain.bounds(least, most);
      matrix = matrix.after({most.x - least.x, 0, 0, most.y - least.y, least.x, least.y});
    }
    matrix = matrix.after(transformOf(get("gradientTransform")));
    Matrix back;
    if (!matrix.invert(back)) return draw(pdf::Paint{stops.back().color, alpha});
    const float wide = isBoxed ? 1 : viewWidth, high = isBoxed ? 1 : viewHeight;
    const float x1 = isRadial ? lengthOf(get("cx"), wide, wide / 2) : lengthOf(get("x1"), wide, 0), y1 = isRadial ? lengthOf(get("cy"), high, high / 2) : lengthOf(get("y1"), high, 0);
    const float x2 = lengthOf(get("x2"), wide, wide), y2 = lengthOf(get("y2"), high, 0), radius = lengthOf(get("r"), wide, wide / 2);
    const float dx = x2 - x1, dy = y2 - y1, square = dx * dx + dy * dy;
    const float fx = lengthOf(get("fx"), wide, x1) - x1, fy = lengthOf(get("fy"), high, y1) - y1;
    const bool hasFocus = isRadial && (fx != 0 || fy != 0) && fx * fx + fy * fy < radius * radius * 0.98f;
    const std::string_view spread = get("spreadMethod");
    const int repeats = spread == "repeat" ? 1 : spread == "reflect" ? 2 : 0;
    float average = 0;
    for (const Stop& stop : stops) average += stop.alpha / static_cast<float>(stops.size());
    const std::function<bool(int, int, uint32_t&)> shade = [&](int px, int py, uint32_t& color) {
      const Point at = back.apply(static_cast<float>(px) + 0.5f, static_cast<float>(py) + 0.5f);
      float share = isRadial ? (radius > 0 ? std::hypot(at.x - x1, at.y - y1) / radius : 1) : square > 0 ? ((at.x - x1) * dx + (at.y - y1) * dy) / square : 1;
      if (hasFocus) {
        // How far along the way from the focus to the edge this place is.
        const float ax = at.x - x1 - fx, ay = at.y - y1 - fy, a = ax * ax + ay * ay, b = ax * fx + ay * fy, c = fx * fx + fy * fy - radius * radius;
        share = a < 1e-9f ? 0 : a / (std::sqrt(std::max(0.0f, b * b - a * c)) - b);
      }
      if (repeats == 1) share -= std::floor(share);
      if (repeats == 2) share = 1 - std::abs(share - 2 * std::floor(share / 2) - 1);
      size_t index = 1;
      while (index + 1 < stops.size() && share > stops[index].at) ++index;
      const Stop &a = stops[index - 1], &b = stops[index];
      const float part = std::clamp(b.at > a.at ? (share - a.at) / (b.at - a.at) : 1.0f, 0.0f, 1.0f);
      color = 0;
      for (int shift = 0; shift <= 16; shift += 8) color |= static_cast<uint32_t>(static_cast<float>(a.color >> shift & 255) * (1 - part) + static_cast<float>(b.color >> shift & 255) * part) << shift;
      return true;
    };
    pdf::Paint paint{stops[0].color, static_cast<uint8_t>(alpha * std::clamp(average, 0.0f, 1.0f))};
    paint.shade = &shade;
    draw(paint);
  }

  std::string_view text;
  Painter& painter;
  uint32_t black;
  const std::atomic<bool>& cancelled;
  std::map<std::string_view, size_t> named;  // Where each one's content begins.
  std::map<std::string, std::string> rulesFor;
  std::string_view wantedClip;
  float viewWidth = 100, viewHeight = 100;
  int elements = 0;
};

bool findRoot(std::string_view text, Tag& tag) {
  size_t at = 0;
  for (int tries = 0; tries < 8 && nextTag(text, at, tag); ++tries) {
    if (tag.name == "svg" && !tag.isEnd) return true;
  }
  return false;
}

}  // namespace

bool looksLikeSvg(std::string_view text) {
  while (!text.empty() && (isBlank(text.front()) || static_cast<uint8_t>(text.front()) >= 0x80)) text.remove_prefix(1);
  if (text.empty() || text.front() != '<') return false;
  return text.substr(0, 4000).find("<svg") != std::string_view::npos || text.substr(0, 4000).find(":svg ") != std::string_view::npos;
}

bool readSvgSize(std::string_view text, int& width, int& height) {
  Tag tag;
  if (!looksLikeSvg(text) || !findRoot(text, tag)) return false;
  Box box;
  const bool hasBox = readBox(tag.get("viewBox"), box);
  // A percentage says nothing about the picture itself.
  const auto stated = [&](std::string_view name) { return tag.get(name).find('%') == std::string_view::npos ? lengthOf(tag.get(name), 0, 0) : 0; };
  float across = stated("width"), down = stated("height");
  if (across <= 0 && down <= 0) across = hasBox ? box.width : 300, down = hasBox ? box.height : 150;
  if (across <= 0) across = hasBox ? down * box.width / box.height : down;
  if (down <= 0) down = hasBox ? across * box.height / box.width : across;
  width = static_cast<int>(std::clamp(std::ceil(across), 1.0f, 8000.0f));
  height = static_cast<int>(std::clamp(std::ceil(down), 1.0f, 8000.0f));
  return true;
}

ImageError decodeSvg(std::string_view text, int width, int height, const ImageOptions& options, DecodedImage& image, const std::atomic<bool>& cancelled) {
  if (width < 1 || height < 1 || static_cast<size_t>(width) * height > options.maximumPixels) return ImageError::TooLarge;
  image.pixels = allocateLarge<uint16_t>(static_cast<size_t>(width) * height);
  if (!image.pixels) return ImageError::NoMemory;
  image.width = width;
  image.height = height;
  std::fill_n(image.pixels.get(), static_cast<size_t>(width) * height, options.background);
  Painter painter({image.pixels.get(), 0, 0, width, height});
  Drawing(text, painter, options.foreground, cancelled).draw(static_cast<float>(width), static_cast<float>(height));
  return cancelled ? ImageError::Cancelled : ImageError::None;
}

}  // namespace cyborg
