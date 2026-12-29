#pragma once

#include <lvgl.h>

#include <cstdint>
#include <string>
#include <vector>

#include "Vectors.h"

namespace cyborg {

constexpr uint16_t rgb(int red, int green, int blue) { return static_cast<uint16_t>((red >> 3) << 11 | (green >> 2) << 5 | blue >> 3); }
constexpr uint16_t rgb(uint32_t hex) { return rgb(static_cast<int>(hex >> 16 & 255), static_cast<int>(hex >> 8 & 255), static_cast<int>(hex & 255)); }
uint16_t mixColors(uint16_t from, uint16_t to, int share);  // share from 0 to 32
inline uint16_t shade(uint16_t color, float brightness) { return mixColors(0, color, static_cast<int>(std::clamp(brightness, 0.0f, 1.0f) * 32)); }

// A small picture. Pixels of the colour "transparent" are not drawn.
struct Sprite {
  static constexpr uint16_t transparent = 0x0821;

  int width = 0;
  int height = 0;
  std::vector<uint16_t> pixels;

  // One text per row, one character per pixel. Each character is looked up in the palette, such as {{'r', rgb(255, 0, 0)}};
  // everything that is not in it is transparent.
  struct Color {
    char letter;
    uint16_t color;
  };
  static Sprite fromText(const std::vector<const char*>& rows, const std::vector<Color>& palette);
  Sprite tinted(uint16_t color) const;  // The same shape in one colour, for flashes and shadows.
  Sprite part(int x, int y, int partWidth, int partHeight) const;
};

enum class Align : uint8_t { Left, Center, Right };

// Draws into a block of RGB565 pixels. Everything is clipped to its edges.
class Painter {
 public:
  Painter(uint16_t* target, int targetWidth, int targetHeight) : pixels(target), columns(targetWidth), rows(targetHeight) {}

  int width() const { return columns; }
  int height() const { return rows; }
  uint16_t* row(int y) const { return pixels + static_cast<long>(y) * columns; }

  void clear(uint16_t color);
  void dot(int x, int y, uint16_t color) {
    if (x >= 0 && y >= 0 && x < columns && y < rows) row(y)[x] = color;
  }
  void fillBox(int x, int y, int boxWidth, int boxHeight, uint16_t color);
  void fillBox(const Box& box, uint16_t color) { fillBox(std::lround(box.x), std::lround(box.y), std::lround(box.width), std::lround(box.height), color); }
  void drawBox(int x, int y, int boxWidth, int boxHeight, uint16_t color, int thickness = 1);
  void fillRounded(int x, int y, int boxWidth, int boxHeight, int radius, uint16_t color);
  void tintBox(int x, int y, int boxWidth, int boxHeight, uint16_t color, int share);  // Blends; share from 0 to 32.
  void gradient(int y, int gradientHeight, uint16_t top, uint16_t bottom);
  void line(float x0, float y0, float x1, float y1, uint16_t color, int thickness = 1);
  void line(Vec2 from, Vec2 to, uint16_t color, int thickness = 1) { line(from.x, from.y, to.x, to.y, color, thickness); }
  void fillCircle(float x, float y, float radius, uint16_t color);
  void drawCircle(float x, float y, float radius, uint16_t color, int thickness = 1);
  void fillTriangle(Vec2 a, Vec2 b, Vec2 c, uint16_t color);
  void fillPolygon(const Vec2* corners, int count, uint16_t color);  // Convex.

  void sprite(const Sprite& picture, int x, int y, int scale = 1, bool mirrored = false);
  void spriteTurned(const Sprite& picture, Vec2 center, float angle, float scale = 1);

  // y is the top of the line. The fonts are those of the interface, so its symbols can be used too.
  void text(int x, int y, const std::string& content, const lv_font_t* font, uint16_t color, Align align = Align::Left);
  static int textWidth(const std::string& content, const lv_font_t* font);

 private:
  void glyph(const lv_font_glyph_dsc_t& description, int x, int y, uint16_t color);

  uint16_t* pixels;
  int columns;
  int rows;
};

}  // namespace cyborg
