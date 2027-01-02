#pragma once

#include <lvgl.h>

#include <vector>

#include "../../web/Layout.h"

namespace cyborg {

// The fonts of web pages: four looks in five sizes each. Safe to use from several tasks once it exists.
class WebFonts : public web::FontMetrics {
 public:
  static const WebFonts& instance();

  uint8_t faceFor(const web::ComputedStyle& style) const override;
  int widthOf(uint8_t face, uint32_t codePoint) const override;
  int ascentOf(uint8_t face) const override { return faces[face].ascent; }
  int descentOf(uint8_t face) const override { return faces[face].descent; }

  const lv_font_t* fontOf(uint8_t face) const { return &faces[face].font; }
  bool looksBold(uint8_t face, const web::ComputedStyle& style) const { return style.isBold && !faces[face].isBold; }  // It has to be thickened.

 private:
  static constexpr uint32_t quickWidths = 0x180;

  struct Face {
    lv_font_t font;  // A copy without kerning, so that a text is as wide as its letters.
    int ascent = 0, descent = 0;
    bool isBold = false;
    uint8_t widths[quickWidths];
  };

  WebFonts();
  std::vector<Face> faces;
};

}  // namespace cyborg
