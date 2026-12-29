#include "Painter.h"


namespace cyborg {

namespace {

uint32_t nextLetter(const std::string& text, size_t& position) {
  const auto first = static_cast<uint8_t>(text[position++]);
  if (first < 0x80) return first;
  int following = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : 1;
  uint32_t letter = first & (0x3F >> following);
  while (following-- > 0 && position < text.size()) letter = letter << 6 | (static_cast<uint8_t>(text[position++]) & 0x3F);
  return letter;
}

}  // namespace

uint16_t mixColors(uint16_t from, uint16_t to, int share) {
  constexpr uint32_t spread = 0x07E0F81F;
  const uint32_t a = (from | static_cast<uint32_t>(from) << 16) & spread, b = (to | static_cast<uint32_t>(to) << 16) & spread;
  const uint32_t mixed = (a + (((b - a) * static_cast<uint32_t>(share)) >> 5)) & spread;
  return static_cast<uint16_t>(mixed | mixed >> 16);
}

Sprite Sprite::fromText(const std::vector<const char*>& lines, const std::vector<Color>& palette) {
  Sprite result;
  result.height = static_cast<int>(lines.size());
  for (const char* line : lines) result.width = std::max(result.width, static_cast<int>(std::char_traits<char>::length(line)));
  result.pixels.assign(static_cast<size_t>(result.width) * result.height, transparent);
  for (int y = 0; y < result.height; ++y) {
    for (int x = 0; lines[y][x] != '\0'; ++x) {
      for (const Color& entry : palette) {
        if (entry.letter == lines[y][x]) result.pixels[static_cast<size_t>(y) * result.width + x] = entry.color;
      }
    }
  }
  return result;
}

Sprite Sprite::tinted(uint16_t color) const {
  Sprite result = *this;
  for (uint16_t& pixel : result.pixels) {
    if (pixel != transparent) pixel = color;
  }
  return result;
}

Sprite Sprite::part(int x, int y, int partWidth, int partHeight) const {
  Sprite result;
  result.width = partWidth;
  result.height = partHeight;
  result.pixels.assign(static_cast<size_t>(partWidth) * partHeight, transparent);
  for (int row = 0; row < partHeight && y + row < height; ++row) {
    for (int column = 0; column < partWidth && x + column < width; ++column) {
      result.pixels[static_cast<size_t>(row) * partWidth + column] = pixels[static_cast<size_t>(y + row) * width + x + column];
    }
  }
  return result;
}

void Painter::clear(uint16_t color) { std::fill_n(pixels, static_cast<size_t>(columns) * rows, color); }

void Painter::fillBox(int x, int y, int boxWidth, int boxHeight, uint16_t color) {
  const int left = std::max(0, x), right = std::min(columns, x + boxWidth), bottom = std::min(rows, y + boxHeight);
  if (left >= right) return;
  for (int line = std::max(0, y); line < bottom; ++line) std::fill_n(row(line) + left, right - left, color);
}

void Painter::drawBox(int x, int y, int boxWidth, int boxHeight, uint16_t color, int thickness) {
  fillBox(x, y, boxWidth, thickness, color);
  fillBox(x, y + boxHeight - thickness, boxWidth, thickness, color);
  fillBox(x, y + thickness, thickness, boxHeight - 2 * thickness, color);
  fillBox(x + boxWidth - thickness, y + thickness, thickness, boxHeight - 2 * thickness, color);
}

void Painter::fillRounded(int x, int y, int boxWidth, int boxHeight, int radius, uint16_t color) {
  radius = std::min({radius, boxWidth / 2, boxHeight / 2});
  for (int line = 0; line < boxHeight; ++line) {
    const int fromEdge = std::min(line, boxHeight - 1 - line);
    const float rise = radius - fromEdge - 0.5f;
    const int inset = fromEdge >= radius ? 0 : radius - static_cast<int>(std::sqrt(std::max(0.0f, radius * radius - rise * rise)) + 0.5f);
    fillBox(x + inset, y + line, boxWidth - 2 * inset, 1, color);
  }
}

void Painter::tintBox(int x, int y, int boxWidth, int boxHeight, uint16_t color, int share) {
  const int left = std::max(0, x), right = std::min(columns, x + boxWidth), bottom = std::min(rows, y + boxHeight);
  for (int line = std::max(0, y); line < bottom; ++line) {
    uint16_t* target = row(line);
    for (int column = left; column < right; ++column) target[column] = mixColors(target[column], color, share);
  }
}

void Painter::gradient(int y, int gradientHeight, uint16_t top, uint16_t bottom) {
  // Alternating between the two nearest colours hides the steps that 16-bit colours would show.
  static constexpr float thresholds[4][4] = {{0.03f, 0.53f, 0.16f, 0.66f}, {0.78f, 0.28f, 0.91f, 0.41f}, {0.22f, 0.72f, 0.09f, 0.59f}, {0.97f, 0.47f, 0.84f, 0.34f}};
  const int from[] = {top >> 11, top >> 5 & 63, top & 31}, to[] = {bottom >> 11, bottom >> 5 & 63, bottom & 31};
  for (int line = std::max(0, y); line < std::min(rows, y + gradientHeight); ++line) {
    const float share = static_cast<float>(line - y) / static_cast<float>(std::max(1, gradientHeight - 1));
    uint16_t pattern[4];
    for (int column = 0; column < 4; ++column) {
      int channel[3];
      for (int index = 0; index < 3; ++index) channel[index] = static_cast<int>(mix(static_cast<float>(from[index]), static_cast<float>(to[index]), share) + thresholds[line & 3][column]);
      pattern[column] = static_cast<uint16_t>(std::min(channel[0], 31) << 11 | std::min(channel[1], 63) << 5 | std::min(channel[2], 31));
    }
    uint16_t* target = row(line);
    for (int column = 0; column < columns; ++column) target[column] = pattern[column & 3];
  }
}

void Painter::line(float x0, float y0, float x1, float y1, uint16_t color, int thickness) {
  // Cut to a little more than the picture first, so that far-away ends cost nothing.
  const float margin = static_cast<float>(thickness) + 1, right = columns + margin, bottom = rows + margin;
  float start = 0, end = 1;
  const float dx = x1 - x0, dy = y1 - y0;
  const auto cut = [&](float direction, float room) {
    if (direction == 0) return room >= 0;
    const float at = room / direction;
    if (direction < 0) start = std::max(start, at);
    if (direction > 0) end = std::min(end, at);
    return start <= end;
  };
  if (!cut(-dx, x0 + margin) || !cut(dx, right - x0) || !cut(-dy, y0 + margin) || !cut(dy, bottom - y0)) return;
  const Vec2 a = {x0 + dx * start, y0 + dy * start}, b = {x0 + dx * end, y0 + dy * end};
  if (thickness > 2) {
    const Vec2 side = (b - a).normalized().perpendicular() * (thickness / 2.0f);
    const Vec2 corners[] = {a + side, b + side, b - side, a - side};
    fillPolygon(corners, 4, color);
    return;
  }
  const int steps = std::max(1, static_cast<int>(std::ceil(std::max(std::fabs(b.x - a.x), std::fabs(b.y - a.y)))));
  const float stepX = (b.x - a.x) / steps, stepY = (b.y - a.y) / steps;
  float x = a.x + 0.5f, y = a.y + 0.5f;
  const bool isSteep = std::fabs(stepY) > std::fabs(stepX);
  for (int step = 0; step <= steps; ++step, x += stepX, y += stepY) {
    const int column = static_cast<int>(std::floor(x)), line = static_cast<int>(std::floor(y));
    dot(column, line, color);
    if (thickness == 2) isSteep ? dot(column + 1, line, color) : dot(column, line + 1, color);
  }
}

void Painter::fillCircle(float x, float y, float radius, uint16_t color) {
  const int top = std::max(0, static_cast<int>(std::ceil(y - radius))), bottom = std::min(rows - 1, static_cast<int>(std::floor(y + radius)));
  for (int line = top; line <= bottom; ++line) {
    const float across = std::sqrt(std::max(0.0f, radius * radius - (line - y) * (line - y)));
    const int left = static_cast<int>(std::ceil(x - across)), right = static_cast<int>(std::floor(x + across));
    fillBox(left, line, right - left + 1, 1, color);
  }
}

void Painter::drawCircle(float x, float y, float radius, uint16_t color, int thickness) {
  const float inner = std::max(0.0f, radius - thickness);
  const int top = std::max(0, static_cast<int>(std::ceil(y - radius))), bottom = std::min(rows - 1, static_cast<int>(std::floor(y + radius)));
  for (int line = top; line <= bottom; ++line) {
    const float offset = (line - y) * (line - y), outside = std::sqrt(std::max(0.0f, radius * radius - offset));
    const int left = static_cast<int>(std::ceil(x - outside)), right = static_cast<int>(std::floor(x + outside));
    if (offset >= inner * inner) {
      fillBox(left, line, right - left + 1, 1, color);
      continue;
    }
    const float inside = std::sqrt(inner * inner - offset);
    const int innerLeft = static_cast<int>(std::floor(x - inside)), innerRight = static_cast<int>(std::ceil(x + inside));
    fillBox(left, line, innerLeft - left + 1, 1, color);
    fillBox(innerRight, line, right - innerRight + 1, 1, color);
  }
}

void Painter::fillTriangle(Vec2 a, Vec2 b, Vec2 c, uint16_t color) {
  const Vec2 corners[] = {a, b, c};
  fillPolygon(corners, 3, color);
}

void Painter::fillPolygon(const Vec2* corners, int count, uint16_t color) {
  float lowest = corners[0].y, highest = corners[0].y;
  for (int index = 1; index < count; ++index) {
    lowest = std::min(lowest, corners[index].y);
    highest = std::max(highest, corners[index].y);
  }
  const int top = static_cast<int>(std::max(0.0f, std::ceil(lowest - 0.5f))), bottom = static_cast<int>(std::min(rows - 1.0f, std::ceil(highest - 0.5f) - 1));
  for (int line = top; line <= bottom; ++line) {
    const float middle = line + 0.5f;
    float left = 1e9f, right = -1e9f;
    for (int index = 0; index < count; ++index) {
      const Vec2 from = corners[index], to = corners[index + 1 == count ? 0 : index + 1];
      if ((from.y <= middle) == (to.y <= middle)) continue;
      const float x = from.x + (middle - from.y) * (to.x - from.x) / (to.y - from.y);
      left = std::min(left, x);
      right = std::max(right, x);
    }
    if (left > right) continue;
    const int first = static_cast<int>(std::ceil(std::max(left, 0.0f) - 0.5f)), last = static_cast<int>(std::ceil(std::min(right, static_cast<float>(columns)) - 0.5f));
    if (last > first) std::fill_n(row(line) + std::max(0, first), std::min(columns, last) - std::max(0, first), color);
  }
}

void Painter::sprite(const Sprite& picture, int x, int y, int scale, bool mirrored) {
  if (x >= columns || y >= rows || x + picture.width * scale <= 0 || y + picture.height * scale <= 0) return;
  const int left = std::max(0, x), right = std::min(columns, x + picture.width * scale);
  for (int line = std::max(0, y); line < std::min(rows, y + picture.height * scale); ++line) {
    const uint16_t* source = picture.pixels.data() + static_cast<size_t>((line - y) / scale) * picture.width;
    uint16_t* target = row(line);
    for (int column = left; column < right; ++column) {
      const int at = (column - x) / scale;
      const uint16_t pixel = source[mirrored ? picture.width - 1 - at : at];
      if (pixel != Sprite::transparent) target[column] = pixel;
    }
  }
}

void Painter::spriteTurned(const Sprite& picture, Vec2 center, float angle, float scale) {
  const float reach = std::hypot(static_cast<float>(picture.width), static_cast<float>(picture.height)) * scale / 2 + 1;
  const int left = std::max(0, static_cast<int>(center.x - reach)), right = std::min(columns - 1, static_cast<int>(center.x + reach));
  const int top = std::max(0, static_cast<int>(center.y - reach)), bottom = std::min(rows - 1, static_cast<int>(center.y + reach));
  const float c = std::cos(angle) / scale, s = std::sin(angle) / scale;
  for (int line = top; line <= bottom; ++line) {
    const float dy = line + 0.5f - center.y;
    float u = (left + 0.5f - center.x) * c + dy * s + picture.width / 2.0f, v = -(left + 0.5f - center.x) * s + dy * c + picture.height / 2.0f;
    uint16_t* target = row(line);
    for (int column = left; column <= right; ++column, u += c, v -= s) {
      if (u < 0 || v < 0 || u >= picture.width || v >= picture.height) continue;
      const uint16_t pixel = picture.pixels[static_cast<size_t>(v) * picture.width + static_cast<size_t>(u)];
      if (pixel != Sprite::transparent) target[column] = pixel;
    }
  }
}

int Painter::textWidth(const std::string& content, const lv_font_t* font) {
  int total = 0;
  for (size_t position = 0; position < content.size();) {
    lv_font_glyph_dsc_t description;
    if (lv_font_get_glyph_dsc(font, &description, nextLetter(content, position), 0)) total += description.adv_w;
  }
  return total;
}

void Painter::text(int x, int y, const std::string& content, const lv_font_t* font, uint16_t color, Align align) {
  if (align != Align::Left) x -= align == Align::Center ? textWidth(content, font) / 2 : textWidth(content, font);
  for (size_t position = 0; position < content.size() && x < columns;) {
    lv_font_glyph_dsc_t description;
    if (!lv_font_get_glyph_dsc(font, &description, nextLetter(content, position), 0)) continue;
    if (description.box_w > 0) {
      const int top = y + font->line_height - font->base_line - description.box_h - description.ofs_y;
      glyph(description, x + description.ofs_x, top, color);
    }
    x += description.adv_w;
  }
}

// Reads LVGL's uncompressed font format directly: four bits per pixel, rows without gaps between them.
void Painter::glyph(const lv_font_glyph_dsc_t& description, int x, int y, uint16_t color) {
  const auto* data = static_cast<const lv_font_fmt_txt_dsc_t*>(description.resolved_font->dsc);
  const uint8_t* bits = data->glyph_bitmap + data->glyph_dsc[description.gid.index].bitmap_index;
  if (y >= rows || y + description.box_h <= 0 || x + description.box_w <= 0) return;
  uint32_t index = 0;
  for (int line = 0; line < description.box_h; ++line) {
    uint16_t* target = y + line >= 0 && y + line < rows ? row(y + line) : nullptr;
    for (int column = 0; column < description.box_w; ++column, ++index) {
      const int at = x + column, coverage = index & 1 ? bits[index >> 1] & 15 : bits[index >> 1] >> 4;
      if (!target || at < 0 || at >= columns || coverage == 0) continue;
      target[at] = coverage == 15 ? color : mixColors(target[at], color, coverage * 2 + 1);
    }
  }
}

}  // namespace cyborg
