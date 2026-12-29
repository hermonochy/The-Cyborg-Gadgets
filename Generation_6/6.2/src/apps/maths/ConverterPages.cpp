#include <algorithm>
#include <cstdlib>

#include "../../AppKit.h"
#include "../../maths/UnitConverter.h"
#include "MathsPages.h"

namespace cyborg {

namespace {

constexpr size_t longestNumber = 64;
constexpr const char* digits[] = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "A", "B", "C", "D", "E", "F", "G", "H",
                                  "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z"};

// A value beside the button that chooses its base or unit.
lv_obj_t* valueRow(lv_obj_t* parent, lv_obj_t*& button, int buttonWidth, ui::Action whenTapped, uint32_t textColor) {
  lv_obj_t* row = ui::row(parent, 10);
  button = ui::button(row, "", ui::ButtonLook::Secondary, std::move(whenTapped));
  lv_obj_set_size(button, buttonWidth, 52);
  lv_obj_set_style_pad_hor(button, 6, 0);
  lv_obj_t* value = ui::label(row, "", fonts::mono, textColor);
  ui::grow(value);
  lv_obj_set_style_text_align(value, LV_TEXT_ALIGN_RIGHT, 0);
  lv_label_set_long_mode(value, LV_LABEL_LONG_MODE_WRAP);
  return value;
}

void editNumber(std::string& number, const std::string& key) {
  if (key == icons::backspace) {
    if (!number.empty()) number.pop_back();
  } else if (key == "−") {
    number = !number.empty() && number.front() == '-' ? number.substr(1) : "-" + number;
  } else if (number.size() < longestNumber && !(key == "." && number.find('.') != std::string::npos)) {
    number += key;
  }
}

}  // namespace

void BaseConverterPage::build() {
  lv_obj_t* top = ui::column(content(), 6);
  lv_obj_set_width(top, LV_PCT(93));
  lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 0);
  source = valueRow(top, fromButton, 104, [this] { chooseBase(state.fromBase); }, colors::text);
  target = valueRow(top, toButton, 104, [this] { chooseBase(state.toBase); }, colors::text);
  addAction(icons::swap, [this] {
    const BaseConversion converted = convertBase(state.baseNumber, state.fromBase, state.toBase);
    if (converted.isValid && converted.text.size() <= longestNumber) state.baseNumber = converted.text;
    std::swap(state.fromBase, state.toBase);
    rebuildKeys();
  });
  addAction(icons::expand, [this] {
    const BaseConversion converted = convertBase(state.baseNumber, state.fromBase, state.toBase);
    ui::dialogs::message("Base " + std::to_string(state.toBase), converted.text);
  });
  rebuildKeys();
}

void BaseConverterPage::chooseBase(int& base) {
  std::vector<std::string> names;
  for (int option = smallestBase; option <= largestBase; ++option) {
    std::string name = "Base " + std::to_string(option);
    if (option == 2) name += "  binary";
    if (option == 8) name += "  octal";
    if (option == 10) name += "  decimal";
    if (option == 16) name += "  hexadecimal";
    names.push_back(name);
  }
  ui::dialogs::pick("Number base", names, base - smallestBase, [this, &base](int index) {
    base = index + smallestBase;
    // Digits the new base does not have would only get in the way.
    if (&base == &state.fromBase && !convertBase(state.baseNumber, state.fromBase, 10).isValid) state.baseNumber.clear();
    rebuildKeys();
  });
}

void BaseConverterPage::rebuildKeys() {
  if (keys) lv_obj_delete(keys);
  const int base = state.fromBase;
  std::vector<const char*> labels(digits, digits + base);
  if (base <= 10) std::rotate(labels.begin(), labels.begin() + 1, labels.end());  // Zero last, as on a telephone.
  labels.insert(labels.end(), {".", "−", icons::backspace});
  const size_t columns = base <= 10 ? 4 : base <= 21 ? 6 : 8;
  std::vector<const char*> map;
  for (size_t index = 0; index < labels.size(); ++index) {
    if (index > 0 && index % columns == 0) map.push_back("\n");
    map.push_back(labels[index]);
  }
  ui::KeypadOptions look;
  look.quietKeys = {".", "−", icons::backspace};
  look.repeatKeys = {icons::backspace};
  look.avoidsCorners = true;
  keys = ui::keypad(content(), map, look, [this](const char* key) {
    editNumber(state.baseNumber, key);
    update();
  });
  ui::fit(keys, [pad = keys] { lv_obj_set_size(pad, layout::width, layout::height - layout::contentTop - 124); });
  lv_obj_align(keys, LV_ALIGN_BOTTOM_MID, 0, 0);
  update();
}

void BaseConverterPage::update() {
  ui::setButtonText(fromButton, "Base " + std::to_string(state.fromBase));
  ui::setButtonText(toButton, "Base " + std::to_string(state.toBase));
  const std::string& number = state.baseNumber;
  ui::setText(source, number.empty() ? "0" : number);
  const BaseConversion converted = convertBase(number.empty() ? "0" : number, state.fromBase, state.toBase);
  ui::setText(target, converted.text + (converted.isRounded ? "..." : ""));
  ui::setColor(target, converted.isValid ? colors::text : colors::danger);
  for (lv_obj_t* value : {source, target}) {
    const size_t length = std::char_traits<char>::length(lv_label_get_text(value));
    lv_obj_set_style_text_font(value, length > 34 ? fonts::monoSmall : length > 14 ? fonts::mono : fonts::monoLarge, 0);
    // Two lines fit; the rest is available through the full view.
    lv_obj_set_style_max_height(value, 56, 0);
  }
}

void UnitConverterPage::build() {
  lv_obj_t* top = ui::column(content(), 8);
  lv_obj_set_width(top, LV_PCT(93));
  lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 0);
  source = valueRow(top, fromButton, 176, [this] { chooseUnit(state.fromUnit); }, colors::text);
  target = valueRow(top, toButton, 176, [this] { chooseUnit(state.toUnit); }, colors::text);
  addAction(icons::swap, [this] {
    std::swap(state.fromUnit, state.toUnit);
    update();
  });
  addAction(icons::tune, [this] {
    std::vector<std::string> names;
    for (size_t index = 0; index < unitCategoryCount; ++index) names.push_back(unitCategories[index].name);
    ui::dialogs::pick("Quantity", names, state.unitCategory, [this](int index) {
      state.unitCategory = index;
      state.fromUnit = 0;
      state.toUnit = 1;
      update();
    });
  });
  ui::KeypadOptions look;
  look.font = fonts::numberSmall;
  look.quietKeys = {".", "−", icons::backspace, "C"};
  look.repeatKeys = {icons::backspace};
  look.avoidsCorners = true;
  lv_obj_t* pad = ui::keypad(content(), {"7", "8", "9", icons::backspace, "\n", "4", "5", "6", "C", "\n", "1", "2", "3", "−", "\n", "0", "."}, look,
                             [this](const char* key) {
                               if (std::string(key) == "C") {
                                 state.unitValue.clear();
                               } else {
                                 editNumber(state.unitValue, key);
                               }
                               update();
                             });
  ui::fit(pad, [pad] { lv_obj_set_size(pad, layout::width, layout::height - layout::contentTop - 124); });
  lv_obj_align(pad, LV_ALIGN_BOTTOM_MID, 0, 0);
  update();
}

void UnitConverterPage::chooseUnit(int& unit) {
  const UnitCategory& quantity = unitCategories[state.unitCategory];
  std::vector<std::string> names;
  for (size_t index = 0; index < quantity.count; ++index) names.push_back(std::string(quantity.units[index].name) + "  " + quantity.units[index].symbol);
  ui::dialogs::pick(quantity.name, names, unit, [this, &unit](int index) {
    unit = index;
    update();
  });
}

void UnitConverterPage::update() {
  const UnitCategory& quantity = unitCategories[state.unitCategory];
  const Unit &from = quantity.units[state.fromUnit], &to = quantity.units[state.toUnit];
  setTitle(quantity.name);
  ui::setButtonText(fromButton, from.name);
  ui::setButtonText(toButton, to.name);
  ui::setText(source, (state.unitValue.empty() ? "0" : state.unitValue) + " " + from.symbol);
  ui::setText(target, formatNumber(convertUnit(std::atof(state.unitValue.c_str()), from, to), 9) + " " + to.symbol);
}

}  // namespace cyborg
