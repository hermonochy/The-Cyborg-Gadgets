#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Style.h"

// Reads the values of CSS properties.
namespace cyborg::web {

// What relative measures refer to, in screen pixels.
struct Measures {
  float scale;      // Screen pixels per CSS pixel.
  float fontSize;
  float rootFontSize;
  float width, height;  // Of the window.
};

struct Amount {
  float pixels = 0;
  float percent = 0;
  bool isPercent() const { return percent != 0; }
};

std::vector<std::string_view> splitValue(std::string_view value, char separator = ' ');  // Outside brackets and quotes.
std::optional<Amount> parseAmount(std::string_view text, const Measures& measures);      // Lengths, percentages, calc(), min(), max(), clamp().
std::optional<Extent> parseExtent(std::string_view text, const Measures& measures);      // As above, or "auto".
std::optional<float> parseNumber(std::string_view text);

}  // namespace cyborg::web
