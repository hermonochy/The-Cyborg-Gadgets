#pragma once

#include <atomic>
#include <functional>
#include <memory>

#include "Document.h"
#include "Style.h"

namespace cyborg::web {

// The letters that are available, so that the layout can tell how much room a text needs without knowing how it is drawn.
class FontMetrics {
 public:
  virtual ~FontMetrics() = default;
  virtual uint8_t faceFor(const ComputedStyle& style) const = 0;
  virtual int widthOf(uint8_t face, uint32_t codePoint) const = 0;
  virtual int ascentOf(uint8_t face) const = 0;
  virtual int descentOf(uint8_t face) const = 0;
};

// One thing to draw. They are stored in the order they are painted.
struct Fragment {
  enum class Kind : uint8_t { Text, Box, Image, Marker, Control, Media };
  Kind kind = Kind::Text;
  uint8_t face = 0;
  uint16_t style = 0;
  uint16_t backdrop = 0;    // The style of an inline element that colours the space behind a text; zero for none.
  uint16_t baseline = 0;    // From the top.
  int16_t x = 0, width = 0;
  int32_t y = 0, height = 0;
  NodeId node = noNode;
  std::string_view text;    // Text and Marker. White space in it still has to be collapsed unless it is preformatted.
};

struct PageLayout {
  LargeVector<Fragment> fragments;
  LargeVector<ComputedStyle> styles;
  LargeVector<int32_t> reach;    // The lowest edge of any fragment up to each one, and
  LargeVector<int32_t> rest;     // the highest edge from each one on, which make finding visible ones quick.
  TextArena texts;
  int width = 0;                 // May be more than the window for tables and code.
  int height = 0;
  uint32_t background = 0xFFFFFF;
  uint32_t textColor = 0x000000;
  bool isTruncated = false;

  size_t firstVisible(int top) const;  // Where to start drawing; fragments before it end above top.
  size_t endVisible(int bottom) const; // Where to stop.
  int topOf(const Document& document, NodeId node) const;  // -1 when it is nowhere to be seen.
  size_t bytes() const;
};

struct ImageSize {
  int width = 0;   // CSS pixels.
  int height = 0;
};

struct LayoutOptions {
  int edge = 0;                        // Room at the sides that a page gets even if it wants none.
  int width = 410;
  float scale = 1.44f;
  bool showsImages = true;
  uint32_t mostFragments = 60000;
  const std::atomic<bool>* cancelled = nullptr;  // Ends early, with whatever is there.
  std::vector<NodeId> roots;  // What to show, instead of the whole body.
  const LargeVector<uint8_t>* leftOut = nullptr;             // For each node, whether to pass over it.
  std::function<bool(NodeId, ImageSize&)> sizeOfImage;       // Known once a picture has arrived.
  std::function<bool(NodeId)> isExpanded;                    // For details elements the reader has opened or closed.
  std::function<std::string(NodeId)> controlText;            // The current value of a form control.
};

std::unique_ptr<PageLayout> layoutPage(const Document& document, const StyleEngine& styles, const FontMetrics& fonts, const LayoutOptions& options);

// Text as it appears: white space collapsed as its style asks, and capitals where they are wanted.
std::string visibleText(const Fragment& fragment, const ComputedStyle& style);

enum class ControlKind : uint8_t { None, Text, Password, TextArea, Checkbox, Radio, Select, Button, Submit, Reset, File, Range };
ControlKind controlKindOf(const Document& document, NodeId node);
std::string buttonText(const Document& document, NodeId node);

}  // namespace cyborg::web
