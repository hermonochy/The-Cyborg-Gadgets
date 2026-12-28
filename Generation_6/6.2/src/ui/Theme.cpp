#include "Theme.h"

#include <algorithm>

namespace cyborg {

Theme& Theme::instance() {
  static Theme theme;
  return theme;
}

void Theme::begin(int accentIndex, AnimationLevel level) {
  lv_style_init(&fill);
  lv_style_init(&text);
  lv_style_init(&line);
  lv_style_init(&press);
  lv_style_set_bg_color(&press, color(colors::raised));
  lv_style_set_bg_opa(&press, LV_OPA_COVER);
  accentColor = color(accentColors[std::clamp(accentIndex, 0, accentColorCount - 1)].color);
  animationLevel = level;
  applyAccent();
}

void Theme::applyAccent() {
  lv_style_set_bg_color(&fill, accentColor);
  lv_style_set_bg_opa(&fill, LV_OPA_COVER);
  lv_style_set_text_color(&fill, lv_color_black());
  lv_style_set_text_color(&text, accentColor);
  lv_style_set_border_color(&line, accentColor);
  lv_style_set_arc_color(&line, accentColor);
  lv_style_set_line_color(&line, accentColor);
}

void Theme::update(int accentIndex, AnimationLevel level) {
  animationLevel = level;
  const lv_color_t chosen = color(accentColors[std::clamp(accentIndex, 0, accentColorCount - 1)].color);
  if (lv_color_eq(chosen, accentColor)) return;
  accentColor = chosen;
  applyAccent();
  lv_obj_report_style_change(nullptr);
}

uint32_t Theme::duration(uint32_t milliseconds) const {
  switch (animationLevel) {
    case AnimationLevel::Off:
      return 0;
    case AnimationLevel::Reduced:
      return milliseconds / 2;
    case AnimationLevel::Full:
      break;
  }
  return milliseconds;
}

}  // namespace cyborg
