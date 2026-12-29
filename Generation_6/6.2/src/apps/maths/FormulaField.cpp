#include "FormulaField.h"

#include <algorithm>
#include <cstring>

#include "../../AppKit.h"

namespace cyborg {

namespace {

constexpr const char* toFunctions = "f(x)";
constexpr const char* toNumbers = "123";

// Keys whose label is not simply what they type.
struct Meaning {
  const char* key;
  const char* text;
};
constexpr Meaning meanings[] = {
    {"sin", "sin("},     {"cos", "cos("},     {"tan", "tan("},   {"asin", "asin("}, {"acos", "acos("}, {"atan", "atan("}, {"sinh", "sinh("},
    {"cosh", "cosh("},   {"tanh", "tanh("},   {"ln", "ln("},     {"log", "log("},   {"exp", "exp("},   {"√", "√("},       {"∛", "∛("},
    {"ⁿ√", "root("},     {"|x|", "abs("},     {"nCr", "nCr("},   {"nPr", "nPr("},   {"x²", "²"},       {"xⁿ", "^"},       {"1/x", "^(-1)"},
    {"10ⁿ", "×10^"},     {"mod", "mod("},     {"floor", "floor("}, {"and", " and "}, {"or", " or "},
};

const std::vector<const char*> functionKeys = {
    toNumbers, "(", ")", icons::arrowLeft, icons::arrowRight, icons::backspace, "\n",
    "sin", "cos", "tan", "ln", "log", "exp", "\n",
    "asin", "acos", "atan", "x²", "√", "∛", "\n",
    "sinh", "cosh", "tanh", "1/x", "ⁿ√", "10ⁿ", "\n",
    "|x|", "!", "%", "mod", "nCr", "nPr", ""};

std::vector<const char*> numberKeys(KeypadKind kind) {
  std::vector<const char*> keys = {toFunctions, "(", ")"};
  const auto add = [&keys](std::initializer_list<const char*> more) { keys.insert(keys.end(), more); };
  switch (kind) {
    case KeypadKind::Calculator:
      add({"AC", icons::backspace, "\n", "7", "8", "9", "÷", "xⁿ", "\n", "4", "5", "6", "×", "√", "\n", "1", "2", "3", "−", "π", "\n",
           "0", ".", "Ans", "+", "=", ""});
      break;
    case KeypadKind::Function:
      add({"AC", icons::backspace, "\n", "7", "8", "9", "÷", "xⁿ", "\n", "4", "5", "6", "×", "√", "\n", "1", "2", "3", "−", "π", "\n",
           "0", ".", "x", "+", "e", ""});
      break;
    case KeypadKind::Equation:
      add({"y", icons::backspace, "\n", "7", "8", "9", "÷", "xⁿ", "\n", "4", "5", "6", "×", "√", "\n", "1", "2", "3", "−", "π", "\n",
           "0", ".", "x", "+", "=", ""});
      break;
    case KeypadKind::Inequality:
      add({"or", "and", icons::backspace, "\n", "7", "8", "9", "÷", "<", "≤", "\n", "4", "5", "6", "×", ">", "≥", "\n",
           "1", "2", "3", "−", "xⁿ", "=", "\n", "0", ".", "x", "+", "√", "≠", ""});
      break;
  }
  return keys;
}

bool isOperator(const std::string& key) {
  static constexpr const char* operators[] = {"+", "−", "×", "÷", "xⁿ", "x²", "1/x", "!", "%"};
  return std::any_of(std::begin(operators), std::end(operators), [&key](const char* item) { return key == item; });
}

const char* meaningOf(const std::string& key) {
  for (const Meaning& meaning : meanings) {
    if (key == meaning.key) return meaning.text;
  }
  return nullptr;
}

}  // namespace

FormulaField::FormulaField(lv_obj_t* parent) : area(lv_textarea_create(parent)) {
  lv_obj_remove_style_all(area);
  lv_textarea_set_one_line(area, true);
  lv_obj_set_width(area, LV_PCT(100));
  lv_obj_set_style_text_font(area, fonts::monoLarge, 0);
  lv_obj_set_style_text_color(area, color(colors::text), 0);
  lv_obj_set_style_pad_ver(area, 6, 0);
  lv_obj_set_style_border_side(area, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(area, 3, LV_PART_CURSOR);
  lv_obj_add_style(area, Theme::instance().accentLine(), LV_PART_CURSOR);
  lv_obj_set_scrollbar_mode(area, LV_SCROLLBAR_MODE_OFF);
  lv_textarea_set_max_length(area, 160);
  lv_obj_add_state(area, LV_STATE_FOCUSED);
}

void FormulaField::setText(const std::string& text) { lv_textarea_set_text(area, text.c_str()); }

void FormulaField::moveCursor(int step) { step < 0 ? lv_textarea_cursor_left(area) : lv_textarea_cursor_right(area); }

void FormulaField::placeCursorAtByte(size_t offset) {
  const std::string content = text();
  int characters = 0;
  for (size_t index = 0; index < offset && index < content.size(); ++index) characters += (content[index] & 0xC0) != 0x80;
  lv_textarea_set_cursor_pos(area, characters);
}

void FormulaField::backspace() {
  const std::string content = text();
  const uint32_t cursor = lv_textarea_get_cursor_pos(area);
  size_t end = 0;
  for (uint32_t characters = 0; end < content.size(); ++end) {
    if ((content[end] & 0xC0) != 0x80 && characters++ == cursor) break;
  }
  int count = 1;
  for (const Meaning& meaning : meanings) {
    const size_t length = std::strlen(meaning.text);
    if (length < 3 || end < length || content.compare(end - length, length, meaning.text) != 0) continue;
    int characters = 0;
    for (const char* byte = meaning.text; *byte; ++byte) characters += (*byte & 0xC0) != 0x80;
    count = std::max(count, characters);
  }
  while (count-- > 0) lv_textarea_delete_char(area);
}

void FormulaField::press(const std::string& key) {
  const bool isEditing = key == icons::backspace || key == icons::arrowLeft || key == icons::arrowRight;
  if (isFinished && !isEditing) setText(isOperator(key) ? "Ans" : "");
  isFinished = false;
  if (key == icons::backspace) {
    backspace();
  } else if (key == icons::arrowLeft || key == icons::arrowRight) {
    moveCursor(key == icons::arrowLeft ? -1 : 1);
  } else if (key == "AC") {
    setText("");
  } else if (const char* text = meaningOf(key)) {
    insert(text);
  } else {
    insert(key.c_str());
  }
}

lv_obj_t* formulaKeypad(lv_obj_t* parent, KeypadKind kind, FormulaField& field, std::function<void()> whenEquals) {
  lv_obj_t* holder = ui::box(parent);
  // The first child holds the numbers, the second the functions.
  const auto showFunctions = [holder](bool shown) {
    lv_obj_set_flag(lv_obj_get_child(holder, 0), LV_OBJ_FLAG_HIDDEN, shown);
    lv_obj_set_flag(lv_obj_get_child(holder, 1), LV_OBJ_FLAG_HIDDEN, !shown);
  };
  const auto handle = [showFunctions, &field, whenEquals = std::move(whenEquals)](const char* label) {
    const std::string key = label;
    if (key == toFunctions || key == toNumbers) return showFunctions(key == toFunctions);
    if (key == "=" && whenEquals) return whenEquals();
    field.press(key);
    // One function is usually followed by a number.
    if (meaningOf(key)) showFunctions(false);
  };
  ui::KeypadOptions look;
  look.accentKeys = kind == KeypadKind::Calculator ? std::vector<const char*>{"="} : std::vector<const char*>{};
  look.quietKeys = {toFunctions, "(", ")", "AC", icons::backspace};
  look.repeatKeys = {icons::backspace};
  look.avoidsCorners = true;
  lv_obj_t* numbers = ui::keypad(holder, numberKeys(kind), look, handle);
  look.quietKeys = {toNumbers, "(", ")", icons::arrowLeft, icons::arrowRight, icons::backspace};
  look.repeatKeys = {icons::backspace, icons::arrowLeft, icons::arrowRight};
  look.accentKeys = {};
  look.font = fonts::caption;
  lv_obj_t* functions = ui::keypad(holder, functionKeys, look, handle);
  for (lv_obj_t* pad : {numbers, functions}) lv_obj_set_size(pad, LV_PCT(100), LV_PCT(100));
  showFunctions(false);
  return holder;
}

void FormulaPage::build() {
  lv_obj_t* display = ui::card(content());
  lv_obj_set_size(display, LV_PCT(93), 96);
  lv_obj_align(display, LV_ALIGN_TOP_MID, 0, 0);
  lv_obj_set_style_pad_ver(display, 8, 0);
  field = std::make_unique<FormulaField>(display);
  field->setText(initial);
  problem = ui::label(display, "", fonts::caption, colors::danger);
  addAction(icons::check, [this] { submit(); });
  lv_obj_t* pad = formulaKeypad(content(), kind, *field);
  ui::fit(pad, [pad] { lv_obj_set_size(pad, layout::width, layout::height - layout::contentTop - 104); });
  lv_obj_align(pad, LV_ALIGN_BOTTOM_MID, 0, 0);
}

void FormulaPage::submit() {
  size_t errorPosition = std::string::npos;
  const std::string text = field->text(), error = check(text, errorPosition);
  ui::setText(problem, error);
  if (error.empty()) {
    whenEntered(text);
    back();
  } else if (errorPosition != std::string::npos) {
    field->placeCursorAtByte(errorPosition);
  }
}

}  // namespace cyborg
