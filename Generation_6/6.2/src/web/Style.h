#pragma once

#include <cstdint>
#include <memory>

#include "Document.h"

namespace cyborg::web {

enum class Display : uint8_t { None, Inline, Block, InlineBlock, ListItem, Flex, Table, TableRowGroup, TableRow, TableCell, TableCaption };
enum class TextAlign : uint8_t { Start, Center, End, Justify };
enum class WhiteSpace : uint8_t { Normal, NoWrap, Pre, PreWrap, PreLine };
enum class TextTransform : uint8_t { None, Upper, Lower, Capitalize };
enum class ListStyle : uint8_t { None, Disc, Circle, Square, Decimal, LowerAlpha, UpperAlpha, LowerRoman, UpperRoman };
enum class Position : uint8_t { Static, Relative, Absolute, Fixed };
enum class Float : uint8_t { None, Left, Right };
enum class Justify : uint8_t { Start, Center, End, Between, Around };
enum class AlignItems : uint8_t { Stretch, Start, Center, End };
enum class VerticalAlign : uint8_t { Baseline, Sub, Super, Top, Middle, Bottom };

// A measure in screen pixels or hundredths of the space around the element.
struct Extent {
  enum class Unit : uint8_t { Auto, Pixels, Percent };
  int16_t value = 0;
  Unit unit = Unit::Auto;
  uint8_t unused = 0;

  static Extent pixels(float amount);
  static Extent percent(float amount);
  bool isAuto() const { return unit == Unit::Auto; }
  int resolve(int available, int whenAuto = 0) const {
    return unit == Unit::Pixels ? value : unit == Unit::Percent ? static_cast<int>(static_cast<int64_t>(available) * value / 10000) : whenAuto;
  }
};

enum Side : uint8_t { Top, Right, Bottom, Left };

inline constexpr uint8_t decorationUnderline = 1, decorationLineThrough = 2, decorationOverline = 4;

// Everything known about how an element looks. Elements that look the same share one, so it must stay a plain
// collection of values without gaps that could differ.
struct ComputedStyle {
  uint32_t color = 0x000000;
  uint32_t background = 0;       // 0xRRGGBB, meaningful with hasBackground.
  uint32_t borderColor = 0;
  uint32_t variables = 0;        // The custom properties in force, as a number of the style engine.
  Extent margin[4] = {Extent::pixels(0), Extent::pixels(0), Extent::pixels(0), Extent::pixels(0)};
  Extent padding[4] = {Extent::pixels(0), Extent::pixels(0), Extent::pixels(0), Extent::pixels(0)};
  Extent width, height, minWidth, maxWidth, minHeight, maxHeight;
  Extent offset[4];              // Of relative and absolute positions.
  Extent flexBasis;
  int16_t gap = 0;
  int16_t textIndent = 0;
  uint16_t fontSize = 0;         // Sixteenths of a screen pixel.
  uint16_t lineHeight = 0;       // Hundredths of the font size; zero for the usual.
  uint8_t border[4] = {0, 0, 0, 0};
  uint8_t radius = 0;
  uint8_t flexGrow = 0;
  uint8_t flexShrink = 1;
  uint8_t decoration = 0;
  uint8_t opacity = 100;
  Display display = Display::Inline;
  TextAlign textAlign = TextAlign::Start;
  WhiteSpace whiteSpace = WhiteSpace::Normal;
  TextTransform transform = TextTransform::None;
  ListStyle listStyle = ListStyle::Disc;
  Position position = Position::Static;
  Float floating = Float::None;
  Justify justify = Justify::Start;
  AlignItems alignItems = AlignItems::Stretch;
  VerticalAlign verticalAlign = VerticalAlign::Baseline;
  bool hasBackground = false;
  bool isBold = false;
  bool isItalic = false;
  bool isMono = false;
  bool isHidden = false;         // Takes room but shows nothing.
  bool isColumn = false;         // Direction of a flex box.
  bool wraps = false;
  bool clipsOverflow = false;
  bool clearsFloats = false;
  bool hasBorderColor = false;
  uint8_t unused[3] = {0, 0, 0};

  bool operator==(const ComputedStyle& other) const;
};

struct StyleEnvironment {
  int width = 410;            // Of the window, in screen pixels.
  int height = 502;
  float scale = 1.44f;        // Screen pixels per CSS pixel.
  bool prefersDark = true;
  bool usesPageStyles = true; // False for the browser's own look, as in reader mode.
  int smallestFont = 18;      // In screen pixels.
  int largestFont = 40;
};

struct StyleLimits {
  size_t largestSheet = 400 * 1024;  // Bytes of one style sheet; the rest of it is ignored.
  uint32_t mostRules = 12000;
};

// Finds out how each element looks, from the browser's defaults, the page's style sheets and its style attributes.
class StyleEngine {
 public:
  explicit StyleEngine(const Document& page, const StyleLimits& styleLimits = {});
  ~StyleEngine();

  // Sheets count in the order they are added. Returns the addresses of further sheets that this one asks for.
  std::vector<std::string> addSheet(std::string_view css, std::string_view media = {});
  bool isTruncated() const;

  void compute(const StyleEnvironment& environment);
  const ComputedStyle& styleOf(NodeId node) const { return styles[styleNumbers[node]]; }  // Text has the style of its element.
  uint16_t styleNumber(NodeId node) const { return styleNumbers[node]; }
  const ComputedStyle& style(uint16_t number) const { return styles[number]; }

  size_t bytes() const;

 private:
  struct Sheets;
  const Document& document;
  std::unique_ptr<Sheets> sheets;
  LargeVector<uint16_t> styleNumbers;
  LargeVector<ComputedStyle> styles;
};

// A selector on its own, for scripts that look for elements.
class Selector {
 public:
  Selector(const Document& page, std::string_view text);
  ~Selector();
  bool isValid() const;
  bool matches(NodeId element, NodeId scope = noNode) const;  // scope is what ":scope" stands for.

 private:
  struct Parts;
  std::unique_ptr<Parts> parts;
};

bool parseColor(std::string_view text, uint32_t& color, float& alpha);

}  // namespace cyborg::web
