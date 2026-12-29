#pragma once

#include <lvgl.h>

#include <functional>
#include <string>
#include <vector>

#include "Theme.h"

namespace cyborg::ui {

struct Key {
  enum class Type : uint8_t { Text, Backspace, Enter, Left, Right };
  Type type;
  const char* text = "";
};

inline int keyboardHeight() { return layout::isLandscape() ? 214 : 250; }

// A QWERTY keyboard with two pages of symbols, placed at the bottom of its parent.
lv_obj_t* keyboard(lv_obj_t* parent, std::function<void(const Key&)> whenPressed);

// A grid of keys for calculators and number entry. Rows are separated by "\n" entries.
// Labels may be anything the fonts can draw; the handler receives the label that was pressed.
struct KeypadOptions {
  const lv_font_t* font = nullptr;
  std::vector<const char*> accentKeys = {};  // Drawn in the accent colour.
  std::vector<const char*> quietKeys = {};   // Drawn darker, for functions and editing.
  std::vector<const char*> repeatKeys = {};  // Repeat while held.
  bool avoidsCorners = false;                // For a pad at the bottom of the screen: narrows its last row.
};
lv_obj_t* keypad(lv_obj_t* parent, const std::vector<const char*>& keys, const KeypadOptions& options, std::function<void(const char*)> whenPressed);

// Applies a key to a text area.
void applyKey(lv_obj_t* textArea, const Key& key);

}  // namespace cyborg::ui
