#include "WebFonts.h"

#include "../../ui/Fonts.h"

namespace cyborg {

namespace {
enum Look { Regular, Bold, Italic, Mono, lookCount };
}

const WebFonts& WebFonts::instance() {
  static const WebFonts fonts;
  return fonts;
}

WebFonts::WebFonts() : faces(fonts::webSizeCount * lookCount) {
  for (int size = 0; size < fonts::webSizeCount; ++size) {
    const fonts::WebSize& row = fonts::webSizes[size];
    const lv_font_t* looks[lookCount] = {row.regular, row.bold, row.italic ? row.italic : row.regular, row.mono};
    for (int look = 0; look < lookCount; ++look) {
      Face& face = faces[static_cast<size_t>(size * lookCount + look)];
      face.font = *looks[look];
      face.font.kerning = LV_FONT_KERNING_NONE;
      // Programs are shown in a font without Greek and the like; the regular one helps out.
      if (look == Mono) face.font.fallback = row.regular;
      face.ascent = face.font.line_height - face.font.base_line;
      face.descent = face.font.base_line;
      face.isBold = look == Bold;
      for (uint32_t code = 0; code < quickWidths; ++code) {
        lv_font_glyph_dsc_t glyph;
        lv_font_get_glyph_dsc(&face.font, &glyph, code, 0);
        face.widths[code] = static_cast<uint8_t>(glyph.adv_w);
      }
    }
  }
}

uint8_t WebFonts::faceFor(const web::ComputedStyle& style) const {
  const int pixels = style.fontSize / 16;
  int size = 0;
  while (size + 1 < fonts::webSizeCount && pixels * 2 >= fonts::webSizes[size].pixels + fonts::webSizes[size + 1].pixels) ++size;
  const Look look = style.isMono ? Mono : style.isBold ? Bold : style.isItalic ? Italic : Regular;
  return static_cast<uint8_t>(size * lookCount + look);
}

int WebFonts::widthOf(uint8_t face, uint32_t codePoint) const {
  if (codePoint < quickWidths) return faces[face].widths[codePoint];
  lv_font_glyph_dsc_t glyph;
  lv_font_get_glyph_dsc(&faces[face].font, &glyph, codePoint, 0);
  return glyph.adv_w;
}

}  // namespace cyborg
