#include "PinPad.h"

#include <utility>

#include "../services/LockService.h"
#include "Keyboard.h"

namespace cyborg::ui {

PinPad::PinPad(lv_obj_t* parent, const std::string& title, std::function<void(const std::string&)> whenEntered) : handler(std::move(whenEntered)) {
  message = label(parent, title, fonts::body, colors::muted);
  lv_label_set_long_mode(message, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_align(message, LV_TEXT_ALIGN_CENTER, 0);
  dots = label(parent, "", fonts::title);
  lv_obj_set_style_text_letter_space(dots, 10, 0);
  KeypadOptions look;
  look.font = fonts::numberSmall;
  look.quietKeys = {icons::backspace};
  look.accentKeys = {icons::check};
  look.repeatKeys = {icons::backspace};
  look.avoidsCorners = true;
  pad = keypad(parent, {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", icons::backspace, "0", icons::check}, look, [this](const char* key) { press(key); });
  fit(pad, [this] {
    const bool isWide = layout::isLandscape();
    lv_obj_t* parent = lv_obj_get_parent(pad);
    lv_obj_update_layout(parent);
    const int height = lv_obj_get_height(parent);
    lv_obj_set_size(pad, isWide ? 270 : 340, isWide ? height - 20 : std::min(330, height - 120));
    lv_obj_align(pad, isWide ? LV_ALIGN_RIGHT_MID : LV_ALIGN_BOTTOM_MID, isWide ? -16 : 0, isWide ? 0 : -8);
    lv_obj_set_width(message, isWide ? 200 : 330);
    lv_obj_align(message, isWide ? LV_ALIGN_LEFT_MID : LV_ALIGN_TOP_MID, isWide ? 14 : 0, isWide ? -50 : 14);
    lv_obj_set_width(dots, isWide ? 200 : LV_PCT(100));
    lv_obj_set_style_text_align(dots, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(dots, isWide ? LV_ALIGN_LEFT_MID : LV_ALIGN_BOTTOM_MID, isWide ? 14 : 0, isWide ? 20 : -(lv_obj_get_style_height(pad, LV_PART_MAIN) + 14));
  });
  showDots();
}

void PinPad::press(const std::string& key) {
  if (!isEnabled) return;
  if (key == icons::check) {
    if (typed.size() >= LockService::shortestPin) return handler(std::string(typed));
    return setMessage("At least " + std::to_string(LockService::shortestPin) + " digits", true);
  }
  if (key == icons::backspace) {
    if (!typed.empty()) typed.pop_back();
  } else if (typed.size() < LockService::longestPin) {
    typed += key;
  }
  showDots();
}

void PinPad::showDots() {
  std::string text;
  for (size_t index = 0; index < typed.size(); ++index) text += "●";
  setText(dots, text);
}

void PinPad::setMessage(const std::string& text, bool isProblem) {
  setText(message, text);
  setColor(message, isProblem ? colors::danger : colors::muted);
}

void PinPad::setEnabled(bool enabled) {
  isEnabled = enabled;
  lv_obj_set_style_opa(pad, enabled ? LV_OPA_COVER : LV_OPA_40, 0);
}

void PinPad::clear() {
  typed.clear();
  showDots();
}

}  // namespace cyborg::ui
