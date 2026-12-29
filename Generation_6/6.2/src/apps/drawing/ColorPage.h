#pragma once

#include <functional>

#include "../../core/App.h"

namespace cyborg {

// Chooses a colour from a palette or by hue, saturation and brightness.
class ColorPage : public Page {
 public:
  ColorPage(const char* pageTitle, uint16_t current, std::function<void(uint16_t rgb565)> chosen);
  std::string title() const override { return name; }
  void build() override;

 private:
  void showCustom();
  void choose(uint32_t rgb);
  uint32_t customColor() const;

  const char* name;
  std::function<void(uint16_t)> whenChosen;
  int hue = 0;         // Degrees
  int saturation = 0;  // Percent
  int brightness = 0;  // Percent
  lv_obj_t* preview = nullptr;
};

}  // namespace cyborg
