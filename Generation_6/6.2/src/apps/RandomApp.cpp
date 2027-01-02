#include <algorithm>
#include <cmath>

#include "../AppKit.h"
#include "../maths/Expression.h"
#include "../maths/RandomGenerator.h"
#include "../ui/Clipboard.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "random";
constexpr double furthest = 1e9;
constexpr size_t mostShown = 1000;

struct RandomSettings {
  double lowest = 1;
  double highest = 6;
  int places = 0;
  int count = 1;
  bool unique = false;
};

// Makes passwords from the chip's own noise. Nothing of them is kept.
class PasswordPage : public Page {
 public:
  std::string title() const override { return "Password"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    lv_obj_t* card = ui::card(list);
    lv_obj_set_style_min_height(card, 120, 0);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    result = ui::label(card, "", fonts::monoLarge);
    lv_obj_set_width(result, LV_PCT(100));
    lv_label_set_long_mode(result, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(result, LV_TEXT_ALIGN_CENTER, 0);
    strength = ui::label(card, "", fonts::caption, colors::muted);
    lv_obj_t* buttons = ui::row(list);
    ui::grow(ui::button(buttons, "Another", ui::ButtonLook::Primary, [this] { make(); }, icons::refresh));
    ui::grow(ui::button(buttons, "Copy", ui::ButtonLook::Secondary, [this] {
      ui::clipboard() = lv_label_get_text(result);
      system().shell.toast("Copied");
    }, icons::copy));
    ui::SliderOptions options;
    options.lowest = 8;
    options.highest = 40;
    options.value = length;
    ui::sliderRow(list, icons::ruler, "Length", options, [this](int value) {
      length = value;
      make();
    });
    ui::toggleRow(list, icons::textSize, "Capital letters", hasCapitals, [this](bool on) { hasCapitals = on, make(); });
    ui::toggleRow(list, icons::binary, "Digits", hasDigits, [this](bool on) { hasDigits = on, make(); });
    ui::toggleRow(list, icons::code, "Signs", hasSigns, [this](bool on) { hasSigns = on, make(); });
    ui::paragraph(list, "Without letters that look alike, such as l, I, 1, O and 0.", fonts::caption);
    make();
  }

 private:
  void make() {
    std::vector<std::string> groups = {"abcdefghijkmnopqrstuvwxyz"};
    if (hasCapitals) groups.push_back("ABCDEFGHJKLMNPQRSTUVWXYZ");
    if (hasDigits) groups.push_back("23456789");
    if (hasSigns) groups.push_back("!#%+-/:=?@_*");
    std::string all, password;
    for (const std::string& group : groups) all += group;
    const auto contains = [&password](const std::string& group) { return password.find_first_of(group) != std::string::npos; };
    std::vector<int64_t> places;
    do {
      password.clear();
      randomIntegers(0, static_cast<int64_t>(all.size()) - 1, length, false, places);
      for (const int64_t place : places) password += all[static_cast<size_t>(place)];
    } while (!std::all_of(groups.begin(), groups.end(), contains));  // Many websites insist on some of each.
    ui::setText(result, password);
    ui::setText(strength, "About " + std::to_string(static_cast<int>(length * std::log2(static_cast<double>(all.size())))) + " bits");
  }

  int length = 16;
  bool hasCapitals = true, hasDigits = true, hasSigns = false;
  lv_obj_t *result = nullptr, *strength = nullptr;
};

class RandomPage : public Page {
 public:
  std::string title() const override { return "Random"; }

  void build() override {
    load();
    addAction(icons::key, [this] { app().show<PasswordPage>(); });
    lv_obj_t* list = ui::scrollColumn(content());
    lv_obj_t* card = ui::card(list);
    lv_obj_set_style_min_height(card, 150, 0);
    lv_obj_set_flex_align(card, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    result = ui::label(card, "?", fonts::numberLarge);
    lv_obj_set_width(result, LV_PCT(100));
    lv_label_set_long_mode(result, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_align(result, LV_TEXT_ALIGN_CENTER, 0);
    summary = ui::label(card, "", fonts::caption, colors::muted);
    ui::onClick(card, [this] { generate(); });
    lv_obj_t* roll = ui::button(list, "Generate", ui::ButtonLook::Primary, [this] { generate(); }, icons::dice);
    lv_obj_set_width(roll, LV_PCT(100));

    range = ui::listRow(list, icons::arrowRight, "Range", " ", [this] { editRange(); });
    decimals = ui::listRow(list, icons::tune, "Decimal places", " ", [this] {
      ui::dialogs::pick("Decimal places", {"None, whole numbers", "1", "2", "3", "4", "5", "6"}, options.places, [this](int places) {
        options.places = places;
        changed();
      });
    });
    amount = ui::listRow(list, icons::grid, "How many", " ", [this] {
      ui::dialogs::enterNumber("How many", {static_cast<double>(options.count), 1, maximumRandomCount, 0, ""}, [this](double count) {
        options.count = static_cast<int>(count);
        changed();
      });
    });
    ui::toggleRow(list, icons::shuffle, "No repeats", options.unique, [this](bool unique) {
      options.unique = unique;
      changed();
    });
    changed();
  }

 private:
  void generate() {
    std::string text;
    size_t shown = 0;
    const auto add = [&](const std::string& value) {
      if (shown++ < mostShown) text += (text.empty() ? "" : options.count > 1 ? ",  " : "") + value;
    };
    RandomError error;
    double total = 0;
    if (options.places == 0) {
      std::vector<int64_t> values;
      error = randomIntegers(static_cast<int64_t>(std::ceil(options.lowest)), static_cast<int64_t>(std::floor(options.highest)), options.count, options.unique, values);
      for (const int64_t value : values) {
        add(std::to_string(value));
        total += static_cast<double>(value);
      }
    } else {
      std::vector<double> values;
      error = randomDecimals(options.lowest, options.highest, options.places, options.count, options.unique, values);
      for (const double value : values) {
        char buffer[40];
        snprintf(buffer, sizeof(buffer), "%.*f", options.places, value);
        add(buffer);
        total += value;
      }
    }
    const bool failed = error != RandomError::None;
    if (failed) text = describe(error);
    lv_obj_set_style_text_font(result, text.size() <= 8 ? fonts::numberLarge : text.size() <= 14 && !failed ? fonts::number : fonts::body, 0);
    ui::setColor(result, failed ? colors::danger : colors::text);
    ui::setText(result, text);
    ui::setText(summary, failed || options.count < 2 ? "" : "Sum " + formatNumber(total, 10));
    if (!failed) system().audio.playEffect(SoundEffect::Tap);
  }

  void editRange() {
    ui::dialogs::enterNumber("Lowest", {options.lowest, -furthest, furthest, options.places, ""}, [this](double lowest) {
      ui::dialogs::enterNumber("Highest", {std::max(options.highest, lowest), lowest, furthest, options.places, ""}, [this, lowest](double highest) {
        options.lowest = lowest;
        options.highest = highest;
        changed();
      });
    });
  }

  void changed() {
    ui::setDetail(range, formatNumber(options.lowest, 12) + " to " + formatNumber(options.highest, 12));
    ui::setDetail(decimals, options.places == 0 ? "None, whole numbers" : std::to_string(options.places));
    ui::setDetail(amount, std::to_string(options.count));
    JsonDocument document(LargeJsonAllocator::instance());
    document["lowest"] = options.lowest;
    document["highest"] = options.highest;
    document["places"] = options.places;
    document["count"] = options.count;
    document["unique"] = options.unique;
    system().store.save(storeName, document);
  }

  void load() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().store.load(storeName, document)) return;
    options.lowest = document["lowest"] | options.lowest;
    options.highest = std::max(options.lowest, document["highest"] | options.highest);
    options.places = std::clamp(document["places"] | 0, 0, 6);
    options.count = std::clamp(document["count"] | 1, 1, maximumRandomCount);
    options.unique = document["unique"] | false;
  }

  RandomSettings options;
  lv_obj_t* result = nullptr;
  lv_obj_t* summary = nullptr;
  ui::ListRow range, decimals, amount;
};

class RandomApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<RandomPage>(); }
};

const AppRegistration registration({"random", "Random", icons::dice, 30, [] { return std::make_unique<RandomApp>(); }});

}  // namespace

}  // namespace cyborg
