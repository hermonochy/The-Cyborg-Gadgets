#pragma once

#include <lvgl.h>

#include <cstdint>

#include "../config/Board.h"
#include "../services/SettingsService.h"
#include "Fonts.h"

namespace cyborg {

namespace colors {
inline constexpr uint32_t background = 0x000000;
inline constexpr uint32_t surface = 0x10161A;
inline constexpr uint32_t raised = 0x1C262C;
inline constexpr uint32_t outline = 0x2B3840;
inline constexpr uint32_t text = 0xEAF2F5;
inline constexpr uint32_t muted = 0x8C9BA5;
inline constexpr uint32_t faint = 0x55636C;
inline constexpr uint32_t danger = 0xFF5D62;
inline constexpr uint32_t warning = 0xFFB52E;
inline constexpr uint32_t success = 0x3FDD9A;
}  // namespace colors

struct AccentColor {
  const char* name;
  uint32_t color;
};
inline constexpr AccentColor accentColors[] = {{"Cyan", 0x22D3EE},  {"Amber", 0xFFB52E}, {"Green", 0x4ADE80}, {"Magenta", 0xF471B5},
                                               {"Violet", 0xA78BFA}, {"Red", 0xFF6B6B},   {"Ice", 0xDCEBF2}};
inline constexpr int accentColorCount = sizeof(accentColors) / sizeof(accentColors[0]);

namespace layout {
inline int width = board::screenWidth;  // Of the picture as it is seen now; they swap when the watch turns.
inline int height = board::screenHeight;
inline bool isLandscape() { return width > height; }
inline void setSize(bool landscape) {
  width = landscape ? board::screenHeight : board::screenWidth;
  height = landscape ? board::screenWidth : board::screenHeight;
}
inline constexpr int margin = 14;
inline constexpr int gap = 10;
inline constexpr int statusBarHeight = 40;
inline constexpr int headerHeight = 58;
inline constexpr int contentTop = statusBarHeight + headerHeight;
inline constexpr int bottomSpace = 64;  // Lets the last item of a list scroll clear of the rounded corners.
inline constexpr int rowHeight = 74;
inline constexpr int touchSize = 58;    // The smallest comfortable target, about 4.7 mm.
inline constexpr int backWidth = 72;
inline constexpr int radius = 18;
}  // namespace layout

// Colours and shared styles. Widgets take the accent from these styles, so a change shows everywhere at once.
class Theme {
 public:
  static Theme& instance();

  void begin(int accentIndex, AnimationLevel level);
  void update(int accentIndex, AnimationLevel level);

  lv_color_t accent() const { return accentColor; }
  AnimationLevel animations() const { return animationLevel; }
  uint32_t duration(uint32_t milliseconds) const;  // Zero when animations are off.

  lv_style_t* accentFill() { return &fill; }
  lv_style_t* accentText() { return &text; }
  lv_style_t* accentLine() { return &line; }
  lv_style_t* pressed() { return &press; }

 private:
  void applyAccent();

  lv_color_t accentColor = {};
  AnimationLevel animationLevel = AnimationLevel::Full;
  lv_style_t fill;
  lv_style_t text;
  lv_style_t line;
  lv_style_t press;
};

inline lv_color_t color(uint32_t hex) { return lv_color_hex(hex); }

}  // namespace cyborg
