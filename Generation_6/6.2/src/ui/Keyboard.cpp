#include "Keyboard.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include "../config/Icons.h"
#include "Widgets.h"

namespace cyborg::ui {

namespace {

constexpr const char* toLetters = "ABC";
constexpr const char* toSymbols = "123";
constexpr const char* toMoreSymbols = "#+=";
constexpr const char* edge = "~edge";  // Hidden spacers that keep the bottom row out of the rounded corners.

#define CYBORG_BOTTOM_ROW(page) edge, page, icons::arrowLeft, " ", icons::arrowRight, ".", icons::enter, edge, ""

const char* const lowerKeys[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
                                 "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
                                 icons::shift, "z", "x", "c", "v", "b", "n", "m", icons::backspace, "\n", CYBORG_BOTTOM_ROW(toSymbols)};
const char* const upperKeys[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
                                 "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
                                 icons::shiftFilled, "Z", "X", "C", "V", "B", "N", "M", icons::backspace, "\n", CYBORG_BOTTOM_ROW(toSymbols)};
const char* const symbolKeys[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "\n",
                                  "-", "/", ":", ";", "(", ")", "£", "&", "@", "\n",
                                  toMoreSymbols, "\"", ",", "?", "!", "'", "_", "%", icons::backspace, "\n", CYBORG_BOTTOM_ROW(toLetters)};
const char* const moreSymbolKeys[] = {"[", "]", "{", "}", "#", "^", "*", "+", "=", "~", "\n",
                                      "\\", "|", "<", ">", "$", "€", "°", "`", "•", "\n",
                                      toSymbols, "\"", ",", "?", "!", "'", "_", "%", icons::backspace, "\n", CYBORG_BOTTOM_ROW(toLetters)};

#undef CYBORG_BOTTOM_ROW

bool isOneOf(const std::vector<const char*>& keys, const char* key) {
  return std::any_of(keys.begin(), keys.end(), [key](const char* item) { return std::strcmp(item, key) == 0; });
}

void styleKeys(lv_obj_t* matrix, const lv_font_t* font, int gap) {
  lv_obj_remove_style_all(matrix);
  lv_obj_set_style_pad_all(matrix, gap, 0);
  lv_obj_set_style_pad_gap(matrix, gap, 0);
  lv_obj_set_style_bg_color(matrix, color(colors::raised), LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(matrix, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_radius(matrix, 9, LV_PART_ITEMS);
  lv_obj_set_style_text_font(matrix, font, LV_PART_ITEMS);
  lv_obj_set_style_text_color(matrix, color(colors::text), LV_PART_ITEMS);
  const auto pressed = static_cast<uint32_t>(LV_PART_ITEMS) | static_cast<uint32_t>(LV_STATE_PRESSED);
  lv_obj_add_style(matrix, Theme::instance().accentFill(), pressed);
  lv_obj_set_style_bg_color(matrix, Theme::instance().accent(), pressed);
  lv_obj_set_style_text_color(matrix, lv_color_black(), pressed);
}

// Looks up a key's label while it is being drawn.
const char* labelBeingDrawn(lv_event_t* event, lv_draw_dsc_base_t*& base) {
  lv_draw_task_t* task = lv_event_get_draw_task(event);
  base = static_cast<lv_draw_dsc_base_t*>(lv_draw_task_get_draw_dsc(task));
  if (base->part != LV_PART_ITEMS) return nullptr;
  return lv_buttonmatrix_get_button_text(lv_event_get_target_obj(event), base->id1);
}

void showLayout(lv_obj_t* matrix, const char* const* keys) {
  lv_buttonmatrix_set_map(matrix, const_cast<const char**>(keys));
  uint32_t index = 0;
  for (size_t position = 0; keys[position][0] != '\0'; ++position) {
    const char* key = keys[position];
    if (std::strcmp(key, "\n") == 0) continue;
    const bool isBackspace = key == icons::backspace;
    const bool isArrow = key == icons::arrowLeft || key == icons::arrowRight;
    if (key == edge) lv_buttonmatrix_set_button_ctrl(matrix, index, LV_BUTTONMATRIX_CTRL_HIDDEN);
    if (!isBackspace && !isArrow) {
      // Acting on release lets a finger that landed badly slide to the right key.
      lv_buttonmatrix_set_button_ctrl(matrix, index, static_cast<lv_buttonmatrix_ctrl_t>(LV_BUTTONMATRIX_CTRL_CLICK_TRIG | LV_BUTTONMATRIX_CTRL_NO_REPEAT));
    }
    int width = 4;
    if (key == icons::shift || key == icons::shiftFilled || isBackspace || key == toMoreSymbols || (key == toSymbols && index < 25)) width = 6;
    if (key == toSymbols || key == toLetters) width = 6;
    if (key == icons::enter) width = 6;
    if (std::strcmp(key, " ") == 0) width = 12;
    if (key == edge) width = 1;
    lv_buttonmatrix_set_button_width(matrix, index, static_cast<uint32_t>(width));
    ++index;
  }
}

}  // namespace

lv_obj_t* keyboard(lv_obj_t* parent, std::function<void(const Key&)> whenPressed) {
  lv_obj_t* matrix = lv_buttonmatrix_create(parent);
  styleKeys(matrix, fonts::body, 5);
  lv_obj_set_style_pad_bottom(matrix, 16, 0);
  lv_obj_align(matrix, LV_ALIGN_BOTTOM_MID, 0, 0);
  fit(matrix, [matrix] { lv_obj_set_size(matrix, LV_PCT(100), keyboardHeight()); });
  showLayout(matrix, lowerKeys);
  on(matrix, LV_EVENT_VALUE_CHANGED, [matrix, whenPressed = std::move(whenPressed)](lv_event_t*) {
    const uint32_t selected = lv_buttonmatrix_get_selected_button(matrix);
    const char* key = lv_buttonmatrix_get_button_text(matrix, selected);
    if (!key) return;
    if (key == icons::shift) return showLayout(matrix, upperKeys);
    if (key == icons::shiftFilled || key == toLetters) return showLayout(matrix, lowerKeys);
    if (key == toSymbols) return showLayout(matrix, symbolKeys);
    if (key == toMoreSymbols) return showLayout(matrix, moreSymbolKeys);
    if (key == icons::backspace) return whenPressed({Key::Type::Backspace});
    if (key == icons::enter) return whenPressed({Key::Type::Enter});
    if (key == icons::arrowLeft) return whenPressed({Key::Type::Left});
    if (key == icons::arrowRight) return whenPressed({Key::Type::Right});
    whenPressed({Key::Type::Text, key});
    // Shift applies to one letter.
    if (key[0] >= 'A' && key[0] <= 'Z') showLayout(matrix, lowerKeys);
  });
  return matrix;
}

lv_obj_t* keypad(lv_obj_t* parent, const std::vector<const char*>& keys, const KeypadOptions& options, std::function<void(const char*)> whenPressed) {
  struct Layout {
    std::vector<const char*> keys;
    KeypadOptions options;
  };
  // LVGL keeps pointers into the map, so it has to live as long as the object.
  auto shared = std::make_shared<Layout>(Layout{keys, options});
  if (shared->keys.empty() || shared->keys.back()[0] != '\0') shared->keys.push_back("");
  if (options.avoidsCorners) {
    shared->keys.insert(shared->keys.end() - 1, edge);
    const auto lastBreak = std::find_if(shared->keys.rbegin(), shared->keys.rend(), [](const char* key) { return std::strcmp(key, "\n") == 0; });
    shared->keys.insert(lastBreak.base(), edge);
  }
  lv_obj_t* matrix = lv_buttonmatrix_create(parent);
  styleKeys(matrix, options.font ? options.font : fonts::body, 5);
  if (options.avoidsCorners) lv_obj_set_style_pad_bottom(matrix, 16, 0);
  lv_buttonmatrix_set_map(matrix, shared->keys.data());
  uint32_t index = 0;
  for (const char* key : shared->keys) {
    if (std::strcmp(key, "\n") == 0 || key[0] == '\0') continue;
    if (!isOneOf(shared->options.repeatKeys, key)) lv_buttonmatrix_set_button_ctrl(matrix, index, LV_BUTTONMATRIX_CTRL_NO_REPEAT);
    lv_buttonmatrix_set_button_width(matrix, index, key == edge ? 1 : 4);
    if (key == edge) lv_buttonmatrix_set_button_ctrl(matrix, index, LV_BUTTONMATRIX_CTRL_HIDDEN);
    ++index;
  }
  lv_obj_add_flag(matrix, LV_OBJ_FLAG_SEND_DRAW_TASK_EVENTS);
  on(matrix, LV_EVENT_DRAW_TASK_ADDED, [matrix, shared](lv_event_t* event) {
    lv_draw_dsc_base_t* base = nullptr;
    const char* key = labelBeingDrawn(event, base);
    if (!key || lv_buttonmatrix_get_selected_button(matrix) == base->id1) return;
    const bool isAccent = isOneOf(shared->options.accentKeys, key), isQuiet = isOneOf(shared->options.quietKeys, key);
    if (!isAccent && !isQuiet) return;
    lv_draw_task_t* task = lv_event_get_draw_task(event);
    if (lv_draw_fill_dsc_t* fill = lv_draw_task_get_fill_dsc(task)) fill->color = isAccent ? Theme::instance().accent() : color(colors::surface);
    if (lv_draw_label_dsc_t* text = lv_draw_task_get_label_dsc(task)) text->color = isAccent ? lv_color_black() : color(colors::muted);
  });
  // LVGL still looks at the map while it deletes a pad that is being touched, when the one above is gone already.
  on(matrix, LV_EVENT_DELETE, [matrix, shared](lv_event_t*) {
    static const char* const none[] = {" ", ""};
    lv_buttonmatrix_set_map(matrix, none);
  });
  on(matrix, LV_EVENT_VALUE_CHANGED, [matrix, shared, whenPressed = std::move(whenPressed)](lv_event_t*) {
    if (const char* key = lv_buttonmatrix_get_button_text(matrix, lv_buttonmatrix_get_selected_button(matrix))) whenPressed(key);
  });
  return matrix;
}

void applyKey(lv_obj_t* textArea, const Key& key) {
  switch (key.type) {
    case Key::Type::Text:
      lv_textarea_add_text(textArea, key.text);
      break;
    case Key::Type::Backspace:
      lv_textarea_delete_char(textArea);
      break;
    case Key::Type::Left:
      lv_textarea_cursor_left(textArea);
      break;
    case Key::Type::Right:
      lv_textarea_cursor_right(textArea);
      break;
    case Key::Type::Enter:
      break;
  }
}

}  // namespace cyborg::ui
