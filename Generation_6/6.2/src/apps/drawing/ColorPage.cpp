#include "ColorPage.h"

#include "../../AppKit.h"

namespace cyborg {

namespace {

constexpr uint32_t palette[] = {0xFFFFFF, 0xC4CDD5, 0x8A97A1, 0x4A555E, 0x22292F, 0x000000, 0xFF5D62, 0xC62828, 0xFF8A3D, 0xFFB52E, 0xFFE14A, 0xB8C96A,
                                0x4ADE80, 0x2E8B57, 0x2DD4BF, 0x22D3EE, 0x3B82F6, 0x1E3A8A, 0xA78BFA, 0x6D28D9, 0xF471B5, 0xD6307F, 0xC08457, 0x7A4A21};
constexpr int swatchSize = 50;

}  // namespace

ColorPage::ColorPage(const char* pageTitle, uint16_t current, std::function<void(uint16_t)> chosen) : name(pageTitle), whenChosen(std::move(chosen)) {
  const lv_color_hsv_t hsv = lv_color_rgb_to_hsv(static_cast<uint8_t>((current >> 11) * 255 / 31), static_cast<uint8_t>((current >> 5 & 63) * 255 / 63),
                                                 static_cast<uint8_t>((current & 31) * 255 / 31));
  hue = hsv.h;
  saturation = hsv.s;
  brightness = hsv.v;
}

void ColorPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  lv_obj_t* grid = ui::row(list, 11);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(grid, 11, 0);
  for (const uint32_t rgb : palette) {
    lv_obj_t* swatch = ui::box(grid);
    lv_obj_set_size(swatch, swatchSize, swatchSize);
    lv_obj_set_style_radius(swatch, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(swatch, color(rgb), 0);
    lv_obj_set_style_bg_opa(swatch, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(swatch, 1, 0);
    lv_obj_set_style_border_color(swatch, color(colors::faint), 0);
    lv_obj_set_ext_click_area(swatch, 5);
    ui::onClick(swatch, [this, rgb] { choose(rgb); });
  }
  ui::sectionLabel(list, "Mix your own");
  preview = ui::button(list, "Use this colour", ui::ButtonLook::Secondary, [this] { choose(customColor()); });
  lv_obj_set_width(preview, LV_PCT(100));
  const auto addSlider = [&](const char* icon, const char* caption, int highest, const char* suffix, int& value) {
    ui::SliderOptions options;
    options.highest = highest;
    options.value = value;
    options.suffix = suffix;
    ui::sliderRow(list, icon, caption, options, [this, &value](int changed) {
      value = changed;
      showCustom();
    });
  };
  addSlider(icons::colorPicker, "Hue", 359, "°", hue);
  addSlider(icons::droplet, "Saturation", 100, "%", saturation);
  addSlider(icons::sun, "Brightness", 100, "%", brightness);
  showCustom();
}

uint32_t ColorPage::customColor() const {
  return lv_color_to_u32(lv_color_hsv_to_rgb(static_cast<uint16_t>(hue), static_cast<uint8_t>(saturation), static_cast<uint8_t>(brightness))) & 0xFFFFFF;
}

void ColorPage::showCustom() {
  lv_obj_set_style_bg_color(preview, color(customColor()), 0);
  lv_obj_set_style_text_color(preview, brightness > 60 && saturation < 80 ? lv_color_black() : lv_color_white(), 0);
}

void ColorPage::choose(uint32_t rgb) {
  whenChosen(lv_color_to_u16(color(rgb)));
  back();
}

}  // namespace cyborg
