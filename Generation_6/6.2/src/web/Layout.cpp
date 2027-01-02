#include "Layout.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

#include "../core/Rtos.h"
#include "PageTools.h"

namespace cyborg::web {

namespace {

constexpr int deepestLayout = 110;
constexpr size_t stackReserve = 12 * 1024;

// A page decides how deeply its parts are nested, and a level of inline blocks takes 800 bytes of stack. What is
// nested too deeply is left out.
bool isTooDeep(int depth) { return depth > deepestLayout || isStackBelow(stackReserve); }

constexpr int mostColumns = 60;
constexpr int controlPadding = 7;
constexpr int checkboxSize = 28;
constexpr int widestField = 330;
constexpr int smallestPicture = 4;  // CSS pixels. Smaller ones count visitors.
constexpr uint16_t noStyle = 0;

struct Range {
  int least = 0;  // Without breaking a word.
  int most = 0;   // Without breaking a line.
};

struct InlineItem {
  enum class Kind : uint8_t { Text, Atom, Break };
  Kind kind = Kind::Text;
  uint8_t face = 0;
  uint16_t style = 0;
  uint16_t backdrop = noStyle;
  NodeId node = noNode;
  std::string_view text;
  int spaceBefore = 0, spaceAfter = 0;  // Margins and padding of the inline elements that start or end here.
  int width = 0, height = 0, baseline = 0;  // Atoms.
  uint32_t firstFragment = 0, endFragment = 0;  // What an atom consists of, drawn at the origin and moved into place later.
};

struct Piece {
  uint32_t item = 0;
  uint32_t start = 0, end = 0;  // In the item's text.
  int width = 0;
  int gap = 0;                  // The space before it, which is dropped at the start of a line.
  int pad = 0;                  // Padding and margin of inline elements before it, which stays.
  bool mayBreakBefore = false;
};

int16_t narrow(int value) { return static_cast<int16_t>(std::clamp(value, -32000, 32000)); }

bool isWide(uint32_t code) {  // Chinese and Japanese characters, between which lines may break.
  return (code >= 0x2E80 && code <= 0x9FFF) || (code >= 0xAC00 && code <= 0xD7AF) || (code >= 0xF900 && code <= 0xFAFF) || (code >= 0xFF00 && code <= 0xFFEF) || (code >= 0x20000 && code <= 0x3FFFF);
}

std::string roman(int number) {
  static constexpr struct {
    int value;
    const char* text;
  } parts[] = {{1000, "m"}, {900, "cm"}, {500, "d"}, {400, "cd"}, {100, "c"}, {90, "xc"}, {50, "l"}, {40, "xl"}, {10, "x"}, {9, "ix"}, {5, "v"}, {4, "iv"}, {1, "i"}};
  std::string result;
  for (const auto& part : parts) {
    while (number >= part.value) {
      result += part.text;
      number -= part.value;
    }
  }
  return result;
}

std::string upper(std::string text) {
  for (char& c : text) c = c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c;
  return text;
}

std::string listMarker(ListStyle style, int number) {
  switch (style) {
    case ListStyle::None:
      return "";
    case ListStyle::Disc:
      return "•";
    case ListStyle::Circle:
      return "◦";
    case ListStyle::Square:
      return "▪";
    case ListStyle::LowerAlpha:
    case ListStyle::UpperAlpha: {
      std::string letters;
      for (int rest = std::max(1, number); rest > 0; rest = (rest - 1) / 26) letters.insert(letters.begin(), static_cast<char>('a' + (rest - 1) % 26));
      return (style == ListStyle::UpperAlpha ? upper(letters) : letters) + ".";
    }
    case ListStyle::LowerRoman:
    case ListStyle::UpperRoman:
      if (number < 1 || number > 3999) break;
      return (style == ListStyle::UpperRoman ? upper(roman(number)) : roman(number)) + ".";
    case ListStyle::Decimal:
      break;
  }
  return std::to_string(number) + ".";
}

int numberIn(std::string_view text, int fallback) {
  const std::string copy(trimmed(text));
  char* end = nullptr;
  const long value = std::strtol(copy.c_str(), &end, 10);
  return end == copy.c_str() ? fallback : static_cast<int>(std::clamp(value, -100000L, 100000L));
}

class Builder {
 public:
  Builder(const Document& page, const StyleEngine& styleEngine, const FontMetrics& metrics, const LayoutOptions& wanted)
      : document(page), styles(styleEngine), fonts(metrics), options(wanted), result(std::make_unique<PageLayout>()) {}

  std::unique_ptr<PageLayout> run();

 private:
  // Where the next block goes. Margins of neighbouring blocks overlap, so they wait until something is placed.
  struct Flow {
    int y = 0;
    int margin = 0;
    void add(int amount) { margin = amount < 0 || margin < 0 ? margin + amount : std::max(margin, amount); }
    int settle() {
      y += margin;
      margin = 0;
      return y;
    }
  };

  // The inline content that gathers between two blocks.
  struct Run {
    std::vector<InlineItem> items;
    int padding = 0;  // For whatever comes next.
    uint16_t container = 0;
    int x = 0, width = 0;
  };

  struct InlineState {
    uint16_t backdrop = noStyle;
    int spaceAfter = 0;
  };

  const ComputedStyle& styleOf(NodeId id) const { return styles.styleOf(id); }
  bool isShown(NodeId id) const {
    if (options.leftOut && (*options.leftOut)[id]) return false;
    return document[id].kind == NodeKind::Text || styleOf(id).display != Display::None;
  }
  bool isBlockLevel(NodeId id) const {
    if (document[id].kind == NodeKind::Text) return false;
    const Display display = styleOf(id).display;
    return display != Display::Inline && display != Display::InlineBlock && display != Display::None;
  }
  bool isAtom(NodeId id) const;

  uint32_t add(const Fragment& fragment);
  void shift(uint32_t from, uint32_t to, int dx, int dy);
  void visitChildren(NodeId parent, Run& run, Flow& flow, const InlineState& state, int depth);
  void visit(NodeId id, Run& run, Flow& flow, const InlineState& state, int depth);
  void flush(Run& run, Flow& flow);
  void placeLine(Run& run, std::vector<Piece>& line, size_t count, int available, int indent, Flow& flow);
  void addPiece(Run& run, std::vector<Piece>& line, Piece piece, int available, int& indent, Flow& flow);
  int widthOfLine(const std::vector<Piece>& line, size_t count) const;
  void addText(NodeId id, Run& run, const InlineState& state);
  void addAtom(NodeId id, Run& run, const InlineState& state, int available, int depth);
  void breakText(Run& run, uint32_t item, std::vector<Piece>& line, int available, int& indent, Flow& flow, int& gap, int& pad);
  int lineHeightOf(const ComputedStyle& style, uint8_t face) const;

  void layoutBlock(NodeId id, Flow& flow, int x, int available, int depth, int fixedWidth = -1);
  void layoutContents(NodeId id, Flow& flow, int x, int width, int depth);
  void layoutTable(NodeId id, Flow& flow, int x, int width, int depth);
  void layoutFlex(NodeId id, Flow& flow, int x, int width, int depth);
  void addMarker(NodeId id, int x, int y);
  int innerSpace(const ComputedStyle& style, int available) const;

  Range measure(NodeId id, int depth);
  Range measureContents(NodeId id, int depth);
  Range measureTable(NodeId id, int depth);
  Range measureText(std::string_view text, const ComputedStyle& style) const;
  bool replacedSize(NodeId id, int available, int& width, int& height) const;

  struct Cell {
    NodeId node;
    int row, column, rowSpan, columnSpan;
  };
  struct Table {
    std::vector<Cell> cells;
    std::vector<NodeId> rows;
    std::vector<NodeId> captions;
    int columns = 0;
    std::vector<Range> widths;
    std::vector<int> wanted;  // Of columns with a width of their own: pixels, or percent as a negative number.
    bool isArrangement = false;  // Used to place the parts of a page beside each other, not for data.
  };
  bool isBlank(NodeId id) const;
  void collectTable(NodeId id, Table& table, int depth);

  const Document& document;
  const StyleEngine& styles;
  const FontMetrics& fonts;
  const LayoutOptions& options;
  std::unique_ptr<PageLayout> result;
  LargeVector<uint16_t> least, most;  // Measured widths, plus one; zero is unknown.
  int sinceBreath = 0;
};

// ---- Basics ----

uint32_t Builder::add(const Fragment& fragment) {
  if (result->fragments.size() >= options.mostFragments || (options.cancelled && *options.cancelled)) {
    result->isTruncated = true;
    return static_cast<uint32_t>(result->fragments.size() - 1);
  }
  result->fragments.push_back(fragment);
  if (++sinceBreath % 64 == 0) breathe();
  return static_cast<uint32_t>(result->fragments.size() - 1);
}

void Builder::shift(uint32_t from, uint32_t to, int dx, int dy) {
  if (dx == 0 && dy == 0) return;
  for (uint32_t index = from; index < to && index < result->fragments.size(); ++index) {
    result->fragments[index].x = narrow(result->fragments[index].x + dx);
    result->fragments[index].y += dy;
  }
}

int Builder::lineHeightOf(const ComputedStyle& style, uint8_t face) const {
  const int natural = fonts.ascentOf(face) + fonts.descentOf(face);
  const float factor = style.lineHeight ? std::min(1.5f, static_cast<float>(style.lineHeight) / 100) : 1.25f;
  return std::max(natural, static_cast<int>(static_cast<float>(natural) * factor * 0.85f));
}

bool Builder::isAtom(NodeId id) const {
  switch (document[id].name) {
    case Name::img: case Name::video: case Name::audio: case Name::iframe: case Name::input: case Name::button: case Name::select: case Name::textarea: case Name::object:
    case Name::embed: case Name::progress: case Name::meter: case Name::svg: case Name::math:
      return true;
    default:
      return styleOf(id).display == Display::InlineBlock;
  }
}

int Builder::innerSpace(const ComputedStyle& style, int available) const {
  return style.border[Left] + style.border[Right] + std::max(0, style.padding[Left].resolve(available)) + std::max(0, style.padding[Right].resolve(available));
}

// ---- Text ----

Range Builder::measureText(std::string_view text, const ComputedStyle& style) const {
  const uint8_t face = fonts.faceFor(style);
  const bool keepsLines = style.whiteSpace == WhiteSpace::Pre || style.whiteSpace == WhiteSpace::PreWrap;
  Range range;
  int word = 0, line = 0;
  const int space = fonts.widthOf(face, ' ');
  bool hasGap = false;
  for (size_t at = 0; at < text.size();) {
    const uint32_t code = nextCodePoint(text, at);
    if (code == '\n' && keepsLines) {
      range.least = std::max(range.least, style.whiteSpace == WhiteSpace::Pre ? line : word);
      range.most = std::max(range.most, line);
      word = line = 0;
      continue;
    }
    if (code < 0x80 && isSpace(static_cast<char>(code))) {
      range.least = std::max(range.least, word);
      word = 0;
      if (keepsLines || !hasGap) line += space;
      hasGap = true;
      continue;
    }
    hasGap = false;
    const int width = fonts.widthOf(face, code);
    if (isWide(code)) {
      range.least = std::max(range.least, word);
      word = 0;
    }
    word += width;
    line += width;
  }
  const bool isWhole = style.whiteSpace == WhiteSpace::Pre || style.whiteSpace == WhiteSpace::NoWrap;
  range.most = std::max(range.most, line);
  // Very long words, mostly addresses, are cut rather than allowed to widen a table beyond the screen.
  range.least = isWhole ? range.most : std::min(std::max(range.least, word), options.width * 2 / 5);
  return range;
}

void Builder::addText(NodeId id, Run& run, const InlineState& state) {
  InlineItem item;
  item.text = document[id].text;
  if (item.text.empty()) return;
  item.node = id;
  item.style = styles.styleNumber(id);
  item.face = fonts.faceFor(styleOf(id));
  item.backdrop = state.backdrop;
  item.spaceBefore = std::exchange(run.padding, 0);
  run.items.push_back(item);
}

int Builder::widthOfLine(const std::vector<Piece>& line, size_t count) const {
  int width = 0;
  for (size_t index = 0; index < count; ++index) width += line[index].width + line[index].pad + (index > 0 ? line[index].gap : 0);
  return width;
}

void Builder::addPiece(Run& run, std::vector<Piece>& line, Piece piece, int available, int& indent, Flow& flow) {
  line.push_back(piece);
  while (widthOfLine(line, line.size()) + indent > available) {
    size_t place = line.size();
    while (place-- > 1 && !line[place].mayBreakBefore) {
    }
    if (place == 0 || place >= line.size()) return;  // Nowhere to break, so it sticks out.
    placeLine(run, line, place, available, indent, flow);
    indent = 0;
  }
}

void Builder::breakText(Run& run, uint32_t number, std::vector<Piece>& line, int available, int& indent, Flow& flow, int& gap, int& pad) {
  const InlineItem item = run.items[number];
  const ComputedStyle& style = styles.style(item.style);
  const std::string_view text = item.text;
  const bool keepsSpaces = style.whiteSpace == WhiteSpace::Pre || style.whiteSpace == WhiteSpace::PreWrap;
  const bool keepsLines = keepsSpaces || style.whiteSpace == WhiteSpace::PreLine;
  const bool wraps = style.whiteSpace != WhiteSpace::Pre && style.whiteSpace != WhiteSpace::NoWrap;
  const int space = fonts.widthOf(item.face, ' ');
  size_t at = 0;
  bool splitBefore = false;
  while (at < text.size()) {
    // White space
    bool endsLine = false;
    const size_t spaceStart = at;
    int spaces = 0;
    while (at < text.size() && isSpace(text[at])) {
      if (keepsLines && text[at] == '\n') {
        endsLine = true;
        ++at;
        break;
      }
      spaces += text[at] == '\t' && keepsSpaces ? 4 : 1;
      ++at;
    }
    if (endsLine) {
      if (line.empty()) line.push_back({number, static_cast<uint32_t>(spaceStart), static_cast<uint32_t>(spaceStart)});
      placeLine(run, line, line.size(), available, indent, flow);
      indent = 0;
      gap = pad = 0;
      splitBefore = false;
      continue;
    }
    if (spaces > 0 && keepsSpaces && line.empty()) {
      line.push_back({number, static_cast<uint32_t>(spaceStart), static_cast<uint32_t>(at), spaces * space});  // Indentation.
    } else if (spaces > 0) {
      gap = keepsSpaces ? spaces * space : space;
    }
    if (at >= text.size()) break;

    // A word
    const size_t start = at;
    int width = 0;
    bool splits = false;
    while (at < text.size() && !isSpace(text[at])) {
      const size_t before = at;
      const uint32_t code = nextCodePoint(text, at);
      const int letter = code == 0xAD || code == 0x200B ? 0 : fonts.widthOf(item.face, code);
      if (wraps && before > start && (isWide(code) || width + letter > available)) {  // Too long for any line.
        at = before;
        splits = true;
        break;
      }
      width += letter;
      if (wraps && at < text.size() && !isSpace(text[at]) && at - start > 2 && (code == '-' || code == '/' || code == 0x200B || code == 0xAD || code == 0x2013 || code == 0x2014 || isWide(code))) {
        splits = true;
        break;
      }
    }
    Piece piece{number, static_cast<uint32_t>(start), static_cast<uint32_t>(at), width, std::exchange(gap, 0), std::exchange(pad, 0), false};
    piece.mayBreakBefore = wraps && (piece.gap > 0 || splitBefore);
    addPiece(run, line, piece, available, indent, flow);
    splitBefore = splits;
  }
}

void Builder::placeLine(Run& run, std::vector<Piece>& line, size_t count, int available, int indent, Flow& flow) {
  const ComputedStyle& container = styles.style(run.container);
  int ascent = 0, descent = 0;
  for (size_t index = 0; index < count; ++index) {
    const InlineItem& item = run.items[line[index].item];
    if (item.kind == InlineItem::Kind::Atom) {
      const VerticalAlign place = styles.style(item.style).verticalAlign;
      const int above = place == VerticalAlign::Middle ? item.height / 2 + 6 : place == VerticalAlign::Top || place == VerticalAlign::Bottom ? 0 : item.baseline;
      ascent = std::max(ascent, above);
      descent = std::max(descent, item.height - above);
      continue;
    }
    const ComputedStyle& style = styles.style(item.style);
    const int height = lineHeightOf(style, item.face), letters = fonts.ascentOf(item.face) + fonts.descentOf(item.face);
    const int above = fonts.ascentOf(item.face) + (height - letters) / 2;
    const int raised = style.verticalAlign == VerticalAlign::Super ? height / 3 : style.verticalAlign == VerticalAlign::Sub ? -height / 6 : 0;
    ascent = std::max(ascent, above + raised);
    descent = std::max(descent, height - above - raised);
  }
  const int top = flow.settle();
  const int used = widthOfLine(line, count) + indent;
  int x = run.x + indent;
  if (used < available && container.textAlign == TextAlign::Center) x += (available - used) / 2;
  if (used < available && container.textAlign == TextAlign::End) x += available - used;

  for (size_t index = 0; index < count;) {
    const Piece& first = line[index];
    const InlineItem& item = run.items[first.item];
    x += first.pad + (index > 0 ? first.gap : 0);
    if (item.kind == InlineItem::Kind::Atom) {
      const VerticalAlign place = styles.style(item.style).verticalAlign;
      const int offset = place == VerticalAlign::Top ? 0 : place == VerticalAlign::Bottom ? ascent + descent - item.height : place == VerticalAlign::Middle ? ascent - item.height / 2 - 6 : ascent - item.baseline;
      shift(item.firstFragment, item.endFragment, x, top + std::max(0, offset));
      x += first.width;
      ++index;
      continue;
    }
    // Words that follow each other in the same text are drawn together.
    size_t last = index;
    int width = first.width;
    while (last + 1 < count && line[last + 1].item == first.item) {
      ++last;
      width += line[last].gap + line[last].pad + line[last].width;
    }
    const ComputedStyle& style = styles.style(item.style);
    if (!style.isHidden && line[last].end > first.start) {
      Fragment fragment;
      fragment.kind = Fragment::Kind::Text;
      fragment.face = item.face;
      fragment.style = item.style;
      fragment.backdrop = item.backdrop;
      fragment.node = item.node;
      fragment.text = item.text.substr(first.start, line[last].end - first.start);
      fragment.x = narrow(x);
      fragment.width = narrow(width);
      const int raised = style.verticalAlign == VerticalAlign::Super ? lineHeightOf(style, item.face) / 3 : style.verticalAlign == VerticalAlign::Sub ? -lineHeightOf(style, item.face) / 6 : 0;
      fragment.baseline = static_cast<uint16_t>(fonts.ascentOf(item.face));
      fragment.height = fonts.ascentOf(item.face) + fonts.descentOf(item.face);
      fragment.y = top + ascent - raised - fragment.baseline;
      add(fragment);
      result->width = std::max<int>(result->width, fragment.x + fragment.width);
    }
    x += width;
    index = last + 1;
  }
  flow.y = top + ascent + descent;
  line.erase(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(count));
}

void Builder::flush(Run& run, Flow& flow) {
  // White space between blocks is not a line.
  const bool isEmpty = std::all_of(run.items.begin(), run.items.end(), [&](const InlineItem& item) {
    if (item.kind != InlineItem::Kind::Text) return false;
    const WhiteSpace space = styles.style(item.style).whiteSpace;
    return space != WhiteSpace::Pre && space != WhiteSpace::PreWrap && trimmed(item.text).empty();
  });
  if (isEmpty) {
    run.items.clear();
    run.padding = 0;
    return;
  }
  std::vector<Piece> line;
  int indent = std::clamp<int>(styles.style(run.container).textIndent, -run.x, run.width / 2);
  int gap = 0, pad = 0;
  for (uint32_t number = 0; number < run.items.size(); ++number) {
    const InlineItem& item = run.items[number];
    pad += item.spaceBefore;
    const int after = item.spaceAfter;
    if (item.kind == InlineItem::Kind::Break) {
      if (line.empty()) {
        flow.settle();
        flow.y += lineHeightOf(styles.style(item.style), item.face);
      } else {
        placeLine(run, line, line.size(), run.width, indent, flow);
      }
      indent = 0;
      gap = pad = 0;
    } else if (item.kind == InlineItem::Kind::Atom) {
      addPiece(run, line, {number, 0, 0, item.width, std::exchange(gap, 0), std::exchange(pad, 0), true}, run.width, indent, flow);
    } else {
      breakText(run, number, line, run.width, indent, flow, gap, pad);
    }
    pad += after;
  }
  if (!line.empty()) placeLine(run, line, line.size(), run.width, indent, flow);
  run.items.clear();
  run.padding = 0;
}

// ---- Pictures, controls and other things that are placed as a whole ----

bool Builder::replacedSize(NodeId id, int available, int& width, int& height) const {
  const ComputedStyle& style = styleOf(id);
  ImageSize natural;
  const bool isKnown = options.sizeOfImage && options.sizeOfImage(id, natural);
  const auto attribute = [&](Name name) {
    const std::string_view* value = document.attribute(id, name);
    return value && value->find('%') == std::string_view::npos ? numberIn(*value, 0) : 0;
  };
  const auto toScreen = [&](int css) { return static_cast<int>(static_cast<float>(css) * options.scale + 0.5f); };
  const int statedWidth = toScreen(attribute(Name::width)), statedHeight = toScreen(attribute(Name::height));
  double aspect = 0;
  if (statedWidth > 0 && statedHeight > 0) aspect = static_cast<double>(statedWidth) / statedHeight;
  if (isKnown && natural.width > 0 && natural.height > 0) aspect = static_cast<double>(natural.width) / natural.height;
  width = style.width.isAuto() ? 0 : style.width.resolve(available);
  height = style.height.unit == Extent::Unit::Pixels ? style.height.value : 0;
  if (width <= 0 && height <= 0) {
    width = statedWidth;
    height = width > 0 && aspect > 0 ? 0 : statedHeight;
  }
  if (width <= 0 && height > 0 && aspect > 0) width = static_cast<int>(height * aspect);
  if (width <= 0 && isKnown) width = toScreen(natural.width);
  const bool isSized = width > 0;
  if (width <= 0) width = 0;
  const int limit = std::max(1, std::min(available, style.maxWidth.isAuto() ? available : std::max(1, style.maxWidth.resolve(available))));
  if (width > limit) {
    if (height > 0) height = static_cast<int>(static_cast<int64_t>(height) * limit / width);
    width = limit;
  }
  if (aspect > 0 && width > 0) height = std::max(1, static_cast<int>(width / aspect));
  if (style.maxHeight.unit == Extent::Unit::Pixels && style.maxHeight.value > 0 && height > style.maxHeight.value) {
    if (aspect > 0) width = std::max(1, static_cast<int>(style.maxHeight.value * aspect));
    height = style.maxHeight.value;
  }
  return isSized && height > 0;
}

void Builder::addAtom(NodeId id, Run& run, const InlineState& state, int available, int depth) {
  const ComputedStyle& style = styleOf(id);
  const Name name = document[id].name;
  InlineItem item;
  item.kind = InlineItem::Kind::Atom;
  item.node = id;
  item.style = styles.styleNumber(id);
  item.face = fonts.faceFor(style);
  item.backdrop = state.backdrop;
  item.spaceBefore = std::exchange(run.padding, 0);
  item.firstFragment = static_cast<uint32_t>(result->fragments.size());

  const int marginLeft = std::max(0, style.margin[Left].resolve(available)), marginRight = std::max(0, style.margin[Right].resolve(available));
  const int marginTop = std::max(0, style.margin[Top].resolve(available)), marginBottom = std::max(0, style.margin[Bottom].resolve(available));
  const int room = std::max(16, available - marginLeft - marginRight);
  Fragment fragment;
  fragment.node = id;
  fragment.style = item.style;
  fragment.face = item.face;
  fragment.x = narrow(marginLeft);
  fragment.y = marginTop;
  const int line = fonts.ascentOf(item.face) + fonts.descentOf(item.face);
  const ControlKind control = controlKindOf(document, id);
  bool isInner = false;
  int width = 0, height = 0;

  if (control != ControlKind::None) {
    fragment.kind = Fragment::Kind::Control;
    const std::string shown = options.controlText ? options.controlText(id) : "";
    const auto widthOfText = [&](const std::string& text) { return measureText(text, style).most; };
    height = line + 2 * controlPadding;
    switch (control) {
      case ControlKind::Checkbox:
      case ControlKind::Radio:
        width = height = checkboxSize;
        break;
      case ControlKind::Button:
      case ControlKind::Submit:
      case ControlKind::Reset:
      case ControlKind::File:
        width = widthOfText(control == ControlKind::File ? "Choose file" : buttonText(document, id)) + 28;
        break;
      case ControlKind::Select: {
        int widest = 40;
        for (NodeId option = document.following(id, id); option != noNode; option = document.following(option, id)) {
          if (document.is(option, Name::option)) widest = std::max(widest, widthOfText(document.textOf(option, 60)));
        }
        width = widest + 48;
        break;
      }
      case ControlKind::TextArea:
        width = room;
        height = line * std::clamp(numberIn(document.attributeOr(id, Name::rows), 3), 2, 6) + 2 * controlPadding;
        break;
      default: {
        const int letters = std::clamp(numberIn(document.attributeOr(id, Name::size), 20), 3, 40);
        width = std::max(90, std::min(widestField, letters * fonts.widthOf(item.face, 'n') + 20));
        if (!style.width.isAuto()) width = std::max(90, style.width.resolve(room));
        if (style.flexGrow > 0) width = room;
        break;
      }
    }
    width = std::clamp(width, checkboxSize, std::max(checkboxSize, room));
    const bool isBox = control == ControlKind::Checkbox || control == ControlKind::Radio;
    fragment.baseline = static_cast<uint16_t>(isBox ? checkboxSize / 2 + fonts.ascentOf(item.face) * 3 / 8 : controlPadding + fonts.ascentOf(item.face));
  } else if (name == Name::svg || name == Name::math) {
    return;
  } else if (name == Name::img) {
    if (!options.showsImages || !replacedSize(id, room, width, height)) {
      // Without the picture, or before its size is known, its description stands for it.
      const std::string_view description = trimmed(document.attributeOr(id, Name::alt));
      if (description.empty() && options.showsImages && !imageAddress(document, id, room, options.scale).empty()) {
        width = 40;
        height = 30;
      } else if (description.empty()) {
        return;
      } else {
        width = std::clamp(measureText(description, style).most + 48, 60, room);
        const int lines = std::clamp((measureText(description, style).most + 40) / std::max(1, width - 30) + 1, 1, 4);
        height = width < room ? line + 12 : lines * line + 12;
      }
    }
    const bool isCounter = width <= smallestPicture * options.scale || height <= smallestPicture * options.scale;
    if (isCounter) return;
    fragment.kind = Fragment::Kind::Image;
    fragment.baseline = static_cast<uint16_t>(std::min(height, 65000));
  } else if (name == Name::video || name == Name::audio || name == Name::iframe || name == Name::object || name == Name::embed) {
    if (name == Name::object) {  // Its contents are meant for browsers that cannot show it.
      if (document[id].firstChild != noNode) return;
    }
    fragment.kind = Fragment::Kind::Media;
    width = room;
    height = line + 2 * controlPadding + 8;
    fragment.baseline = static_cast<uint16_t>(height / 2 + fonts.ascentOf(item.face) / 2);
  } else if (name == Name::progress || name == Name::meter) {
    fragment.kind = Fragment::Kind::Control;
    width = std::min(room, 180);
    height = line;
    fragment.baseline = static_cast<uint16_t>(fonts.ascentOf(item.face));
  } else {
    // An inline block: laid out on its own, as wide as it needs to be.
    isInner = true;
    const Range range = measure(id, depth + 1);
    int wanted = style.width.isAuto() ? std::min(range.most, room) : std::min(room, style.width.resolve(room) + innerSpace(style, room));
    if (!style.minWidth.isAuto()) wanted = std::max(wanted, std::min(room, style.minWidth.resolve(room)));
    wanted = std::max(wanted, std::min(range.least, room));
    Flow flow;
    layoutBlock(id, flow, marginLeft, room, depth + 1, wanted);
    width = wanted;
    height = flow.y + flow.margin;
    item.baseline = height;
    for (uint32_t index = item.firstFragment; index < result->fragments.size(); ++index) {
      const Fragment& inner = result->fragments[index];
      if (inner.kind == Fragment::Kind::Text) item.baseline = inner.y + inner.baseline;
    }
    height = std::max(0, height);
  }
  if (!isInner) {
    if (width <= 0 || height <= 0) return;
    fragment.width = narrow(width);
    fragment.height = height;
    if (!style.isHidden) add(fragment);
    item.baseline = marginTop + fragment.baseline;
    height += marginTop + marginBottom;
  }
  item.endFragment = static_cast<uint32_t>(result->fragments.size());
  item.width = width + marginLeft + marginRight;
  item.height = height;
  run.items.push_back(item);
}

// ---- The walk through the document ----

void Builder::visitChildren(NodeId parent, Run& run, Flow& flow, const InlineState& state, int depth) {
  for (NodeId child = document[parent].firstChild; child != noNode; child = document[child].next) visit(child, run, flow, state, depth);
}

void Builder::visit(NodeId id, Run& run, Flow& flow, const InlineState& state, int depth) {
  if (isTooDeep(depth) || result->isTruncated) return;
  if (!isShown(id)) return;
  if (document[id].kind == NodeKind::Text) return addText(id, run, state);
  const ComputedStyle& style = styleOf(id);
  if (document[id].name == Name::br) {
    InlineItem item;
    item.kind = InlineItem::Kind::Break;
    item.style = styles.styleNumber(id);
    item.face = fonts.faceFor(style);
    run.items.push_back(item);
    return;
  }
  if (isAtom(id)) return addAtom(id, run, state, run.width, depth);
  if (isBlockLevel(id)) {
    flush(run, flow);
    layoutBlock(id, flow, run.x, run.width, depth + 1);
    return;
  }
  // An inline element: its contents join the current line.
  InlineState inner = state;
  const bool hasLines = style.border[Bottom] + style.border[Left] > 0;
  if (style.hasBackground || hasLines) inner.backdrop = styles.styleNumber(id);
  const int before = std::clamp(style.margin[Left].resolve(run.width), 0, 40) + std::clamp(style.padding[Left].resolve(run.width), 0, 40);
  const int after = std::clamp(style.margin[Right].resolve(run.width), 0, 40) + std::clamp(style.padding[Right].resolve(run.width), 0, 40);
  run.padding += before;
  const size_t count = run.items.size();
  visitChildren(id, run, flow, inner, depth + 1);
  if (run.items.size() > count && run.items.back().kind == InlineItem::Kind::Text) {
    run.items.back().spaceAfter += after;
  } else {
    run.padding += after;
  }
}

void Builder::layoutContents(NodeId id, Flow& flow, int x, int width, int depth) {
  Run run;
  run.container = styles.styleNumber(id);
  run.x = x;
  run.width = std::max(8, width);
  if (document.is(id, Name::details)) {
    const bool isOpen = options.isExpanded ? options.isExpanded(id) : document.has(id, Name::open);
    for (NodeId child = document[id].firstChild; child != noNode; child = document[child].next) {
      if (isOpen || document.is(child, Name::summary)) visit(child, run, flow, {}, depth);
    }
  } else {
    visitChildren(id, run, flow, {}, depth);
  }
  flush(run, flow);
}

void Builder::addMarker(NodeId id, int x, int y) {
  const ComputedStyle& style = styleOf(id);
  const NodeId list = document[id].parent;
  int number = 1;
  if (style.listStyle >= ListStyle::Decimal) {
    const bool isReversed = document.has(list, Name::reversed);
    number = numberIn(document.attributeOr(list, Name::start), 1);
    int items = 0, before = 0;
    bool isPast = false;
    for (NodeId child = document[list].firstChild; child != noNode; child = document[child].next) {
      if (!document.is(child, Name::li)) continue;
      ++items;
      if (const std::string_view* value = document.attribute(child, Name::value); value && !isPast) {
        number = numberIn(*value, number);
        before = 0;
      }
      isPast = isPast || child == id;
      if (!isPast) ++before;
    }
    if (isReversed && !document.has(list, Name::start)) number = items;
    number += isReversed ? -before : before;
  }
  const std::string text = listMarker(style.listStyle, number);
  if (text.empty()) return;
  Fragment fragment;
  fragment.kind = Fragment::Kind::Marker;
  fragment.node = id;
  fragment.style = styles.styleNumber(id);
  fragment.face = fonts.faceFor(style);
  fragment.text = result->texts.store(text);
  fragment.width = narrow(measureText(text, style).most);
  fragment.x = narrow(std::max(0, x - fragment.width - 7));
  fragment.baseline = static_cast<uint16_t>(fonts.ascentOf(fragment.face));
  fragment.height = fonts.ascentOf(fragment.face) + fonts.descentOf(fragment.face);
  fragment.y = y + (lineHeightOf(style, fragment.face) - fragment.height) / 2;
  add(fragment);
}

void Builder::layoutBlock(NodeId id, Flow& flow, int x, int available, int depth, int fixedWidth) {
  const ComputedStyle& style = styleOf(id);
  if (isTooDeep(depth) || style.display == Display::None) return;
  const bool isFixed = fixedWidth >= 0;
  int marginLeft = isFixed ? 0 : std::clamp(style.margin[Left].resolve(available), -available / 4, available / 3);
  int marginRight = isFixed ? 0 : std::clamp(style.margin[Right].resolve(available), -available / 4, available / 3);
  // Generous spacing for large screens would leave no room for words here.
  int paddingLeft = std::clamp(style.padding[Left].resolve(available), 0, std::max(8, available / 8)), paddingRight = std::clamp(style.padding[Right].resolve(available), 0, std::max(8, available / 8));
  const bool isList = document.is(id, Name::ul) || document.is(id, Name::ol) || document.is(id, Name::menu);
  if (isList && style.listStyle == ListStyle::None && !styles.styleOf(id).padding[Left].isAuto()) paddingLeft = std::min(paddingLeft, available / 12);
  const int paddingTop = std::clamp(style.padding[Top].resolve(available), 0, 40), paddingBottom = std::clamp(style.padding[Bottom].resolve(available), 0, 40);
  int width = isFixed ? fixedWidth : available - marginLeft - marginRight;
  if (!isFixed && style.display != Display::Table) {
    const int inner = paddingLeft + paddingRight + style.border[Left] + style.border[Right];
    int wanted = width;
    if (!style.width.isAuto()) {
      wanted = style.width.resolve(available) + (style.width.unit == Extent::Unit::Pixels ? inner : 0);
      // Columns side by side, each a part of the page, come one below the other here.
      if (style.width.unit == Extent::Unit::Percent && (style.floating != Float::None || wanted < measure(id, depth + 1).least)) wanted = width;
    }
    if (!style.maxWidth.isAuto()) wanted = std::min(wanted, std::max(1, style.maxWidth.resolve(available)));
    if (!style.minWidth.isAuto()) wanted = std::max(wanted, style.minWidth.resolve(available));
    if (wanted < width) {
      wanted = std::max(wanted, std::min(width, 24));
      const bool isCentered = style.margin[Left].isAuto() && style.margin[Right].isAuto();
      const bool isRight = (style.margin[Left].isAuto() && !style.margin[Right].isAuto()) || style.floating == Float::Right;
      if (isCentered) marginLeft += (width - wanted) / 2;
      if (isRight) marginLeft += width - wanted;
      width = wanted;
    }
  }
  if (!isFixed) flow.add(std::clamp(style.margin[Top].resolve(available), -60, 60));
  const bool isOpenAtTop = paddingTop == 0 && style.border[Top] == 0 && !isFixed;
  const bool isDrawn = (style.hasBackground || style.border[Top] + style.border[Right] + style.border[Bottom] + style.border[Left] > 0) && !style.isHidden && !document.is(id, Name::body) && !document.is(id, Name::html);
  if (!isOpenAtTop || isDrawn || style.display == Display::ListItem) flow.settle();
  const int left = x + marginLeft, top = flow.y;
  uint32_t box = 0;
  const auto firstFragment = static_cast<uint32_t>(result->fragments.size());
  if (isDrawn) {
    Fragment fragment;
    fragment.kind = Fragment::Kind::Box;
    fragment.node = id;
    fragment.style = styles.styleNumber(id);
    fragment.x = narrow(left);
    fragment.y = top;
    fragment.width = narrow(width);
    box = add(fragment);
  }
  if (!isOpenAtTop) flow.y += style.border[Top] + paddingTop;
  const int contentX = left + style.border[Left] + paddingLeft, contentWidth = std::max(8, width - paddingLeft - paddingRight - style.border[Left] - style.border[Right]);
  const int contentTop = flow.y;
  if (style.display == Display::ListItem) addMarker(id, contentX, flow.y);

  if (style.display == Display::Table) {
    layoutTable(id, flow, contentX, contentWidth, depth);
  } else if (style.display == Display::Flex && !style.isColumn) {
    layoutFlex(id, flow, contentX, contentWidth, depth);
  } else {
    layoutContents(id, flow, contentX, contentWidth, depth);
  }

  if (style.display == Display::ListItem && flow.y == contentTop && flow.margin == 0) flow.y += lineHeightOf(style, fonts.faceFor(style));
  const bool isOpenAtBottom = paddingBottom == 0 && style.border[Bottom] == 0 && !isFixed;
  if (!isOpenAtBottom || isDrawn) flow.settle();
  // Heights mostly leave room for things that are not here. They count only for coloured boxes that would vanish.
  const int statedHeight = style.height.unit == Extent::Unit::Pixels ? style.height.value : style.minHeight.unit == Extent::Unit::Pixels ? style.minHeight.value : 0;
  if (style.hasBackground && isDrawn && flow.y == contentTop && statedHeight > 0) flow.y = contentTop + std::min(statedHeight, 60);
  flow.y += paddingBottom + style.border[Bottom];
  if (isDrawn && box < result->fragments.size()) {
    // A table can turn out wider than the space it was given.
    Fragment& fragment = result->fragments[box];
    fragment.height = std::max(0, flow.y - top);
  }
  if (!isFixed) flow.add(std::clamp(style.margin[Bottom].resolve(available), -60, 60));
  if (style.position == Position::Relative && !isFixed) {
    const int dx = style.offset[Left].unit == Extent::Unit::Pixels ? style.offset[Left].value : style.offset[Right].unit == Extent::Unit::Pixels ? -style.offset[Right].value : 0;
    const int dy = style.offset[Top].unit == Extent::Unit::Pixels ? style.offset[Top].value : style.offset[Bottom].unit == Extent::Unit::Pixels ? -style.offset[Bottom].value : 0;
    if (std::abs(dx) <= 30 && std::abs(dy) <= 30) shift(firstFragment, static_cast<uint32_t>(result->fragments.size()), dx, dy);
  }
}

// ---- Widths ----

Range Builder::measure(NodeId id, int depth) {
  if (document[id].kind == NodeKind::Text) return measureText(document[id].text, styleOf(id));
  if (isTooDeep(depth) || !isShown(id)) return {};
  if (least.empty()) {
    least.assign(document.nodeCount(), 0);
    most.assign(document.nodeCount(), 0);
  }
  if (most[id] > 0) return {least[id] - 1, most[id] - 1};
  if (++sinceBreath % 64 == 0) breathe();
  const ComputedStyle& style = styleOf(id);
  const int available = options.width;
  Range range;
  const Name name = document[id].name;
  if (name == Name::img || controlKindOf(document, id) != ControlKind::None || name == Name::video || name == Name::audio || name == Name::iframe) {
    // Placed for real, at the cost of throwing the result away.
    const size_t before = result->fragments.size();
    Run run;
    run.width = available;
    addAtom(id, run, {}, available, depth);
    result->fragments.resize(before);
    if (!run.items.empty()) range.least = range.most = run.items.back().width;
    if (name == Name::img || name == Name::video || name == Name::iframe) range.least = std::min(range.least, 60);
  } else if (style.display == Display::Table) {
    range = measureTable(id, depth);
  } else {
    range = measureContents(id, depth);
  }
  const int inner = std::clamp(innerSpace(style, available), 0, available / 3);
  range.least += inner;
  range.most += inner;
  if (style.width.unit == Extent::Unit::Pixels && style.width.value > 0 && style.display != Display::Inline) {
    range.most = std::min(available, std::max(range.least, style.width.value + inner));
    range.least = std::min(range.least, range.most);
  }
  if (style.maxWidth.unit == Extent::Unit::Pixels && style.maxWidth.value > 0) range.most = std::max(range.least, std::min<int>(range.most, style.maxWidth.value + inner));
  if (style.minWidth.unit == Extent::Unit::Pixels) range.most = std::max(range.most, std::min<int>(available, style.minWidth.value));
  const int margins = std::max(0, style.margin[Left].resolve(available)) + std::max(0, style.margin[Right].resolve(available));
  if (style.display != Display::Inline && style.display != Display::TableCell) range.least += std::min(margins, 40), range.most += std::min(margins, 80);
  least[id] = static_cast<uint16_t>(std::clamp(range.least, 0, 60000) + 1);
  most[id] = static_cast<uint16_t>(std::clamp(std::max(range.most, range.least), 0, 60000) + 1);
  return {least[id] - 1, most[id] - 1};
}

Range Builder::measureContents(NodeId id, int depth) {
  const ComputedStyle& style = styleOf(id);
  const bool isRow = style.display == Display::Flex && !style.isColumn;
  Range range;
  int line = 0, sum = 0, count = 0;
  for (NodeId child = document[id].firstChild; child != noNode; child = document[child].next) {
    if (!isShown(child)) continue;
    if (document[child].kind == NodeKind::Text && trimmed(document[child].text).empty()) {
      if (line > 0) line += 5;
      continue;
    }
    const Range inner = measure(child, depth + 1);
    range.least = std::max(range.least, inner.least);
    if (isRow) {
      sum += inner.most;
      ++count;
    } else if (isBlockLevel(child) || document.is(child, Name::br)) {
      range.most = std::max({range.most, inner.most, line});
      line = 0;
    } else {
      line += inner.most;
    }
  }
  range.most = std::max({range.most, line, sum + std::max(0, count - 1) * style.gap});
  return range;
}

// ---- Flexible boxes ----

void Builder::layoutFlex(NodeId id, Flow& flow, int x, int width, int depth) {
  const ComputedStyle& style = styleOf(id);
  struct Item {
    NodeId node;
    Range range;
    int size;
    int before, after;       // Margins.
    bool pushesLeft, pushesRight;  // Automatic margins take up the free space.
  };
  std::vector<Item> items;
  for (NodeId child = document[id].firstChild; child != noNode; child = document[child].next) {
    if (!isShown(child) || (document[child].kind == NodeKind::Text && trimmed(document[child].text).empty())) continue;
    Item item{child, measure(child, depth + 1), 0, 0, 0, false, false};
    if (item.range.most == 0) continue;
    item.size = item.range.most;
    if (document[child].kind == NodeKind::Element) {
      const ComputedStyle& own = styleOf(child);
      const Extent basis = own.flexBasis.isAuto() ? own.width : own.flexBasis;
      if (!basis.isAuto() && (basis.value > 0 || own.flexGrow == 0)) item.size = basis.resolve(width) + (basis.unit == Extent::Unit::Pixels ? innerSpace(own, width) : 0);
      if (basis.unit == Extent::Unit::Pixels && basis.value == 0 && own.flexGrow > 0) item.size = item.range.least;
      item.before = std::clamp(own.margin[Left].resolve(width), 0, width / 4);
      item.after = std::clamp(own.margin[Right].resolve(width), 0, width / 4);
      item.pushesLeft = own.margin[Left].isAuto();
      item.pushesRight = own.margin[Right].isAuto();
      item.range.least = std::max(0, item.range.least - item.before - item.after);
      item.size -= own.flexBasis.isAuto() && own.width.isAuto() ? item.before + item.after : 0;
      if (!own.maxWidth.isAuto()) item.size = std::min(item.size, std::max(1, own.maxWidth.resolve(width)));
    }
    item.size = std::clamp(item.size, std::min(item.range.least, width), width);
    items.push_back(item);
  }

  for (size_t first = 0; first < items.size();) {
    // As many as fit side by side. Without wrapping, items may shrink to their longest word before a new line starts.
    size_t end = first;
    int used = 0, smallest = 0;
    while (end < items.size()) {
      const int gap = end > first ? style.gap : 0;
      const int size = items[end].size + items[end].before + items[end].after + gap;
      const int least = items[end].range.least + items[end].before + items[end].after + gap;
      if (end > first && (style.wraps ? used + size > width : smallest + least > width)) break;
      used += size;
      smallest += least;
      ++end;
    }
    int excess = used - width;
    for (int round = 0; round < 3 && excess > 0; ++round) {
      int shrinkable = 0;
      for (size_t index = first; index < end; ++index) shrinkable += std::max(0, items[index].size - items[index].range.least);
      if (shrinkable <= 0) break;
      const int wanted = std::min(excess, shrinkable);
      for (size_t index = first; index < end; ++index) {
        const int cut = static_cast<int>(static_cast<int64_t>(std::max(0, items[index].size - items[index].range.least)) * wanted / shrinkable);
        items[index].size -= cut;
        excess -= cut;
      }
      if (excess < 4) break;
    }
    int free = std::max(0, width - used + std::max(0, used - width - std::max(0, excess)));
    if (used > width) free = 0;
    int grow = 0, automatic = 0;
    for (size_t index = first; index < end; ++index) {
      if (document[items[index].node].kind == NodeKind::Element) grow += styleOf(items[index].node).flexGrow;
      automatic += items[index].pushesLeft + items[index].pushesRight;
    }
    if (grow > 0 && free > 0) {
      const int total = free;
      for (size_t index = first; index < end; ++index) {
        if (document[items[index].node].kind != NodeKind::Element) continue;
        const int share = total * styleOf(items[index].node).flexGrow / grow;
        items[index].size += share;
        free -= share;
      }
    }
    const auto count = static_cast<int>(end - first);
    int cursor = x;
    int between = 0;
    if (automatic == 0 && free > 0) {
      if (style.justify == Justify::Center) cursor += free / 2;
      if (style.justify == Justify::End) cursor += free;
      if (style.justify == Justify::Between && count > 1) between = free / (count - 1);
      if (style.justify == Justify::Around) between = free / (count + 1), cursor += between;
    }
    const int push = automatic > 0 ? free / automatic : 0;
    const int top = flow.settle();
    int bottom = top;
    struct Placed {
      uint32_t from, to;
      int height;
      NodeId node;
    };
    std::vector<Placed> placed;
    for (size_t index = first; index < end; ++index) {
      const Item& item = items[index];
      cursor += item.before + (item.pushesLeft ? push : 0);
      const auto from = static_cast<uint32_t>(result->fragments.size());
      Flow inner{top, 0};
      if (document[item.node].kind == NodeKind::Text || isAtom(item.node)) {
        Run run;
        run.container = styles.styleNumber(id);
        run.x = cursor;
        run.width = std::max(8, item.size);
        visit(item.node, run, inner, {}, depth + 1);
        flush(run, inner);
      } else {
        const ComputedStyle& own = styleOf(item.node);
        inner.y += std::clamp(own.margin[Top].resolve(width), 0, 40);
        layoutBlock(item.node, inner, cursor, item.size, depth + 1, item.size);
        inner.settle();
        inner.y += std::clamp(own.margin[Bottom].resolve(width), 0, 40);
      }
      placed.push_back({from, static_cast<uint32_t>(result->fragments.size()), inner.y - top, item.node});
      bottom = std::max(bottom, inner.y);
      cursor += item.size + item.after + style.gap + between + (item.pushesRight ? push : 0);
    }
    for (const Placed& part : placed) {
      const int spare = bottom - top - part.height;
      if (style.alignItems == AlignItems::Center) shift(part.from, part.to, 0, spare / 2);
      if (style.alignItems == AlignItems::End) shift(part.from, part.to, 0, spare);
      if (style.alignItems == AlignItems::Stretch && part.from < part.to) {
        Fragment& box = result->fragments[part.from];
        if (box.kind == Fragment::Kind::Box && box.node == part.node) box.height = box.height + spare;
      }
    }
    flow.y = bottom;
    first = end;
    if (first < items.size()) flow.y += style.gap;
  }
}

// ---- Tables ----

bool Builder::isBlank(NodeId id) const {
  for (NodeId inner = document.following(id, id); inner != noNode; inner = document.following(inner, id)) {
    if (document[inner].kind == NodeKind::Text ? !trimmed(document[inner].text).empty() : isAtom(inner)) return false;
  }
  return true;
}

void Builder::collectTable(NodeId id, Table& table, int depth) {
  std::vector<int> busyUntil;  // For each column, the first row that is not covered by a cell from above.
  int row = 0;
  const auto addRow = [&](NodeId rowNode) {
    int column = 0;
    for (NodeId cell = document[rowNode].firstChild; cell != noNode; cell = document[cell].next) {
      if (document[cell].kind == NodeKind::Text || !isShown(cell)) continue;
      while (column < static_cast<int>(busyUntil.size()) && busyUntil[static_cast<size_t>(column)] > row) ++column;
      const int columnSpan = std::clamp(numberIn(document.attributeOr(cell, Name::colspan), 1), 1, mostColumns), rowSpan = std::clamp(numberIn(document.attributeOr(cell, Name::rowspan), 1), 1, 1000);
      if (column + columnSpan > mostColumns) break;
      if (static_cast<int>(busyUntil.size()) < column + columnSpan) busyUntil.resize(static_cast<size_t>(column + columnSpan), 0);
      for (int covered = column; covered < column + columnSpan; ++covered) busyUntil[static_cast<size_t>(covered)] = row + rowSpan;
      table.cells.push_back({cell, row, column, rowSpan, columnSpan});
      column += columnSpan;
    }
    table.rows.push_back(rowNode);
    ++row;
  };
  for (NodeId child = document[id].firstChild; child != noNode; child = document[child].next) {
    if (document[child].kind == NodeKind::Text || !isShown(child)) continue;
    const Display display = styleOf(child).display;
    if (display == Display::TableCaption) {
      table.captions.push_back(child);
    } else if (display == Display::TableRowGroup) {
      for (NodeId inner = document[child].firstChild; inner != noNode; inner = document[inner].next) {
        if (document[inner].kind == NodeKind::Element && isShown(inner)) addRow(inner);
      }
    } else {
      addRow(child);
    }
  }
  table.columns = static_cast<int>(busyUntil.size());
  table.widths.assign(static_cast<size_t>(table.columns), {});
  table.wanted.assign(static_cast<size_t>(table.columns), 0);
  for (const int span : {1, 2}) {  // Cells across several columns only add what the others have not asked for.
    for (const Cell& cell : table.cells) {
      if ((span == 1) != (cell.columnSpan == 1)) continue;
      const Range range = measure(cell.node, depth + 1);
      const Extent width = styleOf(cell.node).width;
      if (span == 1) {
        Range& column = table.widths[static_cast<size_t>(cell.column)];
        column.least = std::max(column.least, range.least);
        column.most = std::max(column.most, range.most);
        int& wanted = table.wanted[static_cast<size_t>(cell.column)];
        if (width.unit == Extent::Unit::Percent && width.value > 0) wanted = std::min(wanted, -width.value / 100);
        if (width.unit == Extent::Unit::Pixels && width.value > 0 && wanted >= 0) wanted = std::max<int>(wanted, width.value);
        continue;
      }
      int least = 0, most = 0;
      for (int column = cell.column; column < cell.column + cell.columnSpan; ++column) {
        least += table.widths[static_cast<size_t>(column)].least;
        most += table.widths[static_cast<size_t>(column)].most;
      }
      for (int column = cell.column; column < cell.column + cell.columnSpan; ++column) {
        if (range.least > least) table.widths[static_cast<size_t>(column)].least += (range.least - least) / cell.columnSpan + 1;
        if (range.most > most) table.widths[static_cast<size_t>(column)].most += (range.most - most) / cell.columnSpan + 1;
      }
    }
  }
  for (Range& column : table.widths) column.most = std::max(column.most, column.least);

  if (table.columns < 2 || !table.captions.empty()) return;
  table.isArrangement = document.attributeOr(id, Name::role) == "presentation";
  for (const Cell& cell : table.cells) {
    if (document.is(cell.node, Name::th)) {
      table.isArrangement = false;
      return;
    }
    if (table.isArrangement || most[cell.node] < options.width) continue;
    size_t letters = 0, blocks = 0;
    for (NodeId inner = document.following(cell.node, cell.node); inner != noNode && letters < 600; inner = document.following(inner, cell.node)) {
      if (document[inner].kind == NodeKind::Text) letters += trimmed(document[inner].text).size();
      if (document.is(inner, Name::table) || document.is(inner, Name::p) || document.is(inner, Name::h1) || document.is(inner, Name::h2) || document.is(inner, Name::div)) ++blocks;
    }
    table.isArrangement = letters >= 600 && blocks > 0;
  }
}

Range Builder::measureTable(NodeId id, int depth) {
  Table table;
  collectTable(id, table, depth);
  Range range;
  for (const Range& column : table.widths) {
    range.least = table.isArrangement ? std::max(range.least, column.least) : range.least + column.least + 2;
    range.most += column.most + 2;
  }
  return range;
}

void Builder::layoutTable(NodeId id, Flow& flow, int x, int width, int depth) {
  Table table;
  collectTable(id, table, depth);
  for (const NodeId caption : table.captions) layoutBlock(caption, flow, x, width, depth + 1);
  if (table.columns == 0) return;
  const ComputedStyle& style = styleOf(id);
  int least = 0, most = 0;
  for (const Range& column : table.widths) {
    least += column.least;
    most += column.most;
  }
  if (table.isArrangement && most > width) {  // There is only room for one part at a time.
    for (const Cell& cell : table.cells) {
      if (isBlank(cell.node)) continue;
      flow.settle();
      layoutBlock(cell.node, flow, x, width, depth + 1, width);
    }
    return;
  }
  int target = width;
  if (style.width.isAuto()) target = std::min(width, most);
  if (style.width.unit == Extent::Unit::Pixels) target = std::min<int>(width, std::max<int>(style.width.value, least));
  if (style.width.unit == Extent::Unit::Percent) target = std::max(std::min(width, most), std::min(width, style.width.resolve(width)));

  std::vector<int> sizes(static_cast<size_t>(table.columns));
  if (least >= target) {
    // Too wide even with every word on a line of its own; the page can be moved sideways.
    for (size_t column = 0; column < sizes.size(); ++column) sizes[column] = table.widths[column].least;
  } else {
    // Everyone gets the least, and what is left goes to those who would like more, up to what they ask for.
    std::vector<int> wishes(sizes.size());
    int64_t wish = 0;
    for (size_t column = 0; column < sizes.size(); ++column) {
      sizes[column] = table.widths[column].least;
      int liked = table.widths[column].most;
      if (table.wanted[column] > 0) liked = std::max(sizes[column], table.wanted[column]);
      if (table.wanted[column] < 0) liked = std::max(sizes[column], target * -table.wanted[column] / 100);
      wishes[column] = std::max(0, liked - sizes[column]);
      wish += wishes[column];
    }
    int left = target - least;
    if (wish > 0) {
      const int shared = static_cast<int>(std::min<int64_t>(left, wish));
      for (size_t column = 0; column < sizes.size(); ++column) {
        const int share = static_cast<int>(static_cast<int64_t>(wishes[column]) * shared / wish);
        sizes[column] += share;
        left -= share;
      }
    }
    for (size_t column = 0; column < sizes.size() && left > 0; ++column) {
      const int share = left / static_cast<int>(sizes.size() - column);
      sizes[column] += share;
      left -= share;
    }
  }
  std::vector<int> offsets(sizes.size() + 1, 0);
  for (size_t column = 0; column < sizes.size(); ++column) offsets[column + 1] = offsets[column] + sizes[column];
  if (offsets.back() < width) {
    const bool isCentered = style.margin[Left].isAuto() && style.margin[Right].isAuto();
    if (isCentered) x += (width - offsets.back()) / 2;
  }

  flow.settle();
  struct Placed {
    const Cell* cell;
    uint32_t from, to;
    int top, height;
  };
  std::vector<Placed> open;  // Cells whose last row is still to come.
  size_t next = 0;
  int y = flow.y;
  for (int row = 0; row < static_cast<int>(table.rows.size()); ++row) {
    uint32_t rowBox = UINT32_MAX;
    const ComputedStyle& rowStyle = styleOf(table.rows[static_cast<size_t>(row)]);
    if (rowStyle.hasBackground) {
      Fragment fragment;
      fragment.kind = Fragment::Kind::Box;
      fragment.node = table.rows[static_cast<size_t>(row)];
      fragment.style = styles.styleNumber(fragment.node);
      fragment.x = narrow(x);
      fragment.y = y;
      fragment.width = narrow(offsets.back());
      rowBox = add(fragment);
    }
    for (; next < table.cells.size() && table.cells[next].row == row; ++next) {
      const Cell& cell = table.cells[next];
      const auto from = static_cast<uint32_t>(result->fragments.size());
      Flow inner{y, 0};
      const int left = offsets[static_cast<size_t>(cell.column)], size = offsets[static_cast<size_t>(cell.column + cell.columnSpan)] - left;
      layoutBlock(cell.node, inner, x + left, size, depth + 1, size);
      inner.settle();
      open.push_back({&cell, from, static_cast<uint32_t>(result->fragments.size()), y, inner.y - y});
    }
    const bool isLast = row + 1 == static_cast<int>(table.rows.size());
    int bottom = y;
    for (const Placed& part : open) {
      if (part.cell->row + part.cell->rowSpan - 1 <= row || isLast) bottom = std::max(bottom, part.top + part.height);
    }
    for (size_t index = 0; index < open.size();) {
      const Placed part = open[index];
      if (part.cell->row + part.cell->rowSpan - 1 > row && !isLast) {
        ++index;
        continue;
      }
      open.erase(open.begin() + static_cast<std::ptrdiff_t>(index));
      const int spare = bottom - part.top - part.height;
      const VerticalAlign place = styleOf(part.cell->node).verticalAlign;
      uint32_t from = part.from;
      if (from < part.to && result->fragments[from].kind == Fragment::Kind::Box && result->fragments[from].node == part.cell->node) {
        result->fragments[from].height = bottom - part.top;
        ++from;
      }
      if (spare > 0 && place == VerticalAlign::Middle) shift(from, part.to, 0, spare / 2);
      if (spare > 0 && place == VerticalAlign::Bottom) shift(from, part.to, 0, spare);
    }
    if (rowBox < result->fragments.size()) result->fragments[rowBox].height = std::max(0, bottom - y);
    y = bottom;
  }
  flow.y = y;
  result->width = std::max(result->width, x + offsets.back());
}

std::unique_ptr<PageLayout> Builder::run() {
  Flow flow;
  const NodeId body = document.body();
  if (options.roots.empty()) {
    const ComputedStyle &page = styleOf(document.root()), &style = styleOf(body);
    result->background = style.hasBackground ? style.background : page.hasBackground ? page.background : 0xFFFFFF;
    result->textColor = style.color;
    const int own = std::min(std::max(0, style.margin[Left].resolve(options.width)) + style.padding[Left].resolve(options.width), std::max(0, style.margin[Right].resolve(options.width)) + style.padding[Right].resolve(options.width));
    const int side = std::max(0, options.edge - own);
    layoutBlock(body, flow, side, options.width - 2 * side, 0);
  } else {
    constexpr int margin = 14;
    for (const NodeId root : options.roots) {
      Run run;
      run.x = margin;
      run.width = options.width - 2 * margin;
      run.container = styles.styleNumber(document[root].kind == NodeKind::Text ? document[root].parent : root);
      visit(root, run, flow, {}, 0);
      flush(run, flow);
    }
  }
  flow.settle();
  result->height = flow.y + 8;
  result->width = std::max(options.width, result->width + (result->width > options.width ? 12 : 0));
  result->reach.reserve(result->fragments.size());
  int32_t lowest = 0;
  for (const Fragment& fragment : result->fragments) result->reach.push_back(lowest = std::max(lowest, fragment.y + fragment.height));
  result->rest.resize(result->fragments.size());
  int32_t highest = result->height;
  for (size_t index = result->fragments.size(); index-- > 0;) result->rest[index] = highest = std::min(highest, result->fragments[index].y);
  size_t used = 0;
  for (const Fragment& fragment : result->fragments) used = std::max<size_t>({used, fragment.style, fragment.backdrop});
  for (size_t number = 0; number <= used; ++number) result->styles.push_back(styles.style(static_cast<uint16_t>(number)));
  return std::move(result);
}

}  // namespace

std::unique_ptr<PageLayout> layoutPage(const Document& document, const StyleEngine& styles, const FontMetrics& fonts, const LayoutOptions& options) {
  return Builder(document, styles, fonts, options).run();
}

size_t PageLayout::firstVisible(int top) const {
  return static_cast<size_t>(std::upper_bound(reach.begin(), reach.end(), top) - reach.begin());
}

size_t PageLayout::endVisible(int bottom) const { return static_cast<size_t>(std::upper_bound(rest.begin(), rest.end(), bottom) - rest.begin()); }

int PageLayout::topOf(const Document& document, NodeId node) const {
  for (const Fragment& fragment : fragments) {
    for (NodeId outer = fragment.node; outer != noNode; outer = document[outer].parent) {
      if (outer == node) return fragment.y;
    }
  }
  // An empty anchor marks the place of whatever comes after it.
  const Fragment* best = nullptr;
  for (const Fragment& fragment : fragments) {
    if (fragment.node > node && (!best || fragment.node < best->node)) best = &fragment;
  }
  return best ? best->y : -1;
}

size_t PageLayout::bytes() const { return fragments.capacity() * sizeof(Fragment) + styles.capacity() * sizeof(ComputedStyle) + (reach.capacity() + rest.capacity()) * sizeof(int32_t) + texts.bytes(); }

std::string visibleText(const Fragment& fragment, const ComputedStyle& style) {
  std::string text;
  text.reserve(fragment.text.size() + 1);
  const bool keepsSpaces = style.whiteSpace == WhiteSpace::Pre || style.whiteSpace == WhiteSpace::PreWrap;
  bool startsWord = true;
  for (size_t at = 0; at < fragment.text.size();) {
    const char character = fragment.text[at];
    if (isSpace(character)) {
      if (keepsSpaces) {
        text.append(character == '\t' ? 4 : 1, ' ');
      } else if (text.empty() || text.back() != ' ') {
        text += ' ';
      }
      startsWord = true;
      ++at;
      continue;
    }
    const size_t start = at;
    const uint32_t code = nextCodePoint(fragment.text, at);
    if (code == 0xAD || code == 0x200B || code == 0xFEFF || code == 0x200C || code == 0x200D || code == 0x200E || code == 0x200F) continue;
    const bool toUpper = style.transform == TextTransform::Upper || (style.transform == TextTransform::Capitalize && startsWord);
    const bool toLower = style.transform == TextTransform::Lower;
    startsWord = false;
    const bool isLowerLetter = (code >= 'a' && code <= 'z') || (code >= 0xE0 && code <= 0xFE && code != 0xF7) || (code >= 0x3B1 && code <= 0x3C9 && code != 0x3C2) || (code >= 0x430 && code <= 0x44F);
    const bool isUpperLetter = (code >= 'A' && code <= 'Z') || (code >= 0xC0 && code <= 0xDE && code != 0xD7) || (code >= 0x391 && code <= 0x3A9) || (code >= 0x410 && code <= 0x42F);
    if (toUpper && isLowerLetter) {
      appendUtf8(text, code - 32);
    } else if (toLower && isUpperLetter) {
      appendUtf8(text, code + 32);
    } else {
      text.append(fragment.text.substr(start, at - start));
    }
  }
  return text;
}

ControlKind controlKindOf(const Document& document, NodeId node) {
  switch (document[node].name) {
    case Name::textarea:
      return ControlKind::TextArea;
    case Name::select:
      return ControlKind::Select;
    case Name::button: {
      const std::string type = lowerCase(document.attributeOr(node, Name::type));
      return type == "button" ? ControlKind::Button : type == "reset" ? ControlKind::Reset : ControlKind::Submit;
    }
    case Name::input:
      break;
    default:
      return ControlKind::None;
  }
  const std::string type = lowerCase(document.attributeOr(node, Name::type));
  if (type == "hidden") return ControlKind::None;
  if (type == "password") return ControlKind::Password;
  if (type == "checkbox") return ControlKind::Checkbox;
  if (type == "radio") return ControlKind::Radio;
  if (type == "submit" || type == "image") return ControlKind::Submit;
  if (type == "button") return ControlKind::Button;
  if (type == "reset") return ControlKind::Reset;
  if (type == "file") return ControlKind::File;
  if (type == "range") return ControlKind::Range;
  return ControlKind::Text;
}

std::string buttonText(const Document& document, NodeId node) {
  std::string text = document.is(node, Name::button) ? document.textOf(node, 80) : std::string(trimmed(document.attributeOr(node, Name::value)));
  for (const Name name : {Name::ariaLabel, Name::title, Name::alt}) {
    if (text.empty()) text = std::string(trimmed(document.attributeOr(node, name)));
  }
  if (text.empty() && document.is(node, Name::button)) {
    for (NodeId inner = document.following(node, node); inner != noNode && text.empty(); inner = document.following(inner, node)) {
      if (document.is(inner, Name::img)) text = std::string(trimmed(document.attributeOr(inner, Name::alt)));
    }
  }
  if (!text.empty()) return text;
  return controlKindOf(document, node) == ControlKind::Reset ? "Reset" : controlKindOf(document, node) == ControlKind::Submit ? "Submit" : "Button";
}

}  // namespace cyborg::web
