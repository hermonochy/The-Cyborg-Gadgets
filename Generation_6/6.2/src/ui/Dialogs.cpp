#include "Dialogs.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>

#include "Keyboard.h"

namespace cyborg::ui::dialogs {

namespace {

constexpr int firstYear = 2020;
constexpr int lastYear = 2099;
constexpr int widestSheet = 430;

struct Layer {
  lv_obj_t* root;
  Action whenDismissed;
};

std::vector<Layer>& layers() {
  static std::vector<Layer> open;
  return open;
}

void close(lv_obj_t* root) {
  std::vector<Layer>& open = layers();
  const auto found = std::find_if(open.begin(), open.end(), [root](const Layer& layer) { return layer.root == root; });
  if (found == open.end()) return;
  open.erase(found);
  lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
  lv_obj_delete_async(root);  // The call usually comes from a button inside the dialog.
}

// Leaves a dialog without an answer.
void dismiss(lv_obj_t* root) {
  std::vector<Layer>& open = layers();
  const auto found = std::find_if(open.begin(), open.end(), [root](const Layer& layer) { return layer.root == root; });
  if (found == open.end()) return;
  const Action action = found->whenDismissed;
  action ? action() : close(root);
}

lv_obj_t* openLayer(lv_opa_t opacity, Action whenDismissed = nullptr) {
  lv_obj_t* root = box(lv_layer_top());
  lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(root, color(colors::background), 0);
  lv_obj_set_style_bg_opa(root, opacity, 0);
  lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);  // Keeps touches from reaching the page below.
  layers().push_back({root, std::move(whenDismissed)});
  return root;
}

// A sheet at the bottom with a title. Tapping outside it dismisses the dialog.
lv_obj_t* openSheet(const std::string& title, lv_obj_t*& root) {
  root = openLayer(LV_OPA_80);
  lv_obj_t* sheet = column(root, layout::gap);
  fit(sheet, [sheet] {
    lv_obj_set_width(sheet, std::min(layout::width - 2 * layout::margin, widestSheet));
    lv_obj_set_style_max_height(sheet, layout::height - (layout::isLandscape() ? 24 : 70), 0);
  });
  lv_obj_set_style_bg_color(sheet, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(sheet, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(sheet, 34, 0);
  lv_obj_set_style_border_width(sheet, 1, 0);
  lv_obj_set_style_border_color(sheet, color(colors::outline), 0);
  lv_obj_set_style_pad_all(sheet, 20, 0);
  lv_obj_add_flag(sheet, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_align(sheet, LV_ALIGN_CENTER, 0, 0);
  if (!title.empty()) {
    lv_obj_t* heading = paragraph(sheet, title, fonts::title, colors::text);
    lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
  }
  onClick(root, [] { closeTop(); });
  slideIn(sheet, 0, 50);
  return sheet;
}

// A full-screen editor with cancel and confirm buttons around its title.
lv_obj_t* openEditor(const std::string& title, Action whenConfirmed) {
  lv_obj_t* root = openLayer(LV_OPA_COVER);
  lv_obj_t* header = row(root, 4);
  fit(header, [header] {
    // The higher it sits, the more of the rounded corners it has to avoid.
    lv_obj_set_pos(header, 0, layout::isLandscape() ? 10 : 26);
    lv_obj_set_style_pad_hor(header, layout::isLandscape() ? 44 : 18, 0);
  });
  lv_obj_set_height(header, layout::headerHeight);
  iconButton(header, icons::close, ButtonLook::Quiet, [root] { dismiss(root); }, 58);
  lv_obj_t* heading = label(header, title, fonts::body, colors::muted);
  grow(heading);
  lv_obj_set_style_text_align(heading, LV_TEXT_ALIGN_CENTER, 0);
  lv_label_set_long_mode(heading, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(heading, lv_font_get_line_height(fonts::body));
  iconButton(header, icons::check, ButtonLook::Primary, std::move(whenConfirmed), 58);
  return root;
}

lv_obj_t* rollerRow(lv_obj_t* root) {
  lv_obj_t* container = row(root, 10);
  lv_obj_set_flex_align(container, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_align(container, LV_ALIGN_CENTER, 0, 34);
  return container;
}

std::string numbers(int first, int last, const char* format) {
  std::string options;
  char text[8];
  for (int value = first; value <= last; ++value) {
    snprintf(text, sizeof(text), format, value);
    if (!options.empty()) options += "\n";
    options += text;
  }
  return options;
}

int chosen(lv_obj_t* wheel) { return static_cast<int>(lv_roller_get_selected(wheel)); }

}  // namespace

bool isOpen() { return !layers().empty(); }

bool closeTop() {
  if (layers().empty()) return false;
  const Layer top = layers().back();
  if (top.whenDismissed) {
    top.whenDismissed();
  } else {
    close(top.root);
  }
  return true;
}

void closeAll() {
  while (!layers().empty()) {
    const Layer top = layers().back();
    close(top.root);
    if (top.whenDismissed) top.whenDismissed();
  }
}

void onDismissal(Action action) {
  if (layers().empty()) return;
  Layer& top = layers().back();
  top.whenDismissed = [root = top.root, action = std::move(action)] {
    close(root);
    action();
  };
}

void message(const std::string& title, const std::string& text) {
  lv_obj_t* root;
  lv_obj_t* sheet = openSheet(title, root);
  lv_obj_t* body = paragraph(sheet, text);
  lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(button(sheet, "OK", ButtonLook::Primary, [root = root] { close(root); }), LV_PCT(100));
}

void confirm(const std::string& title, const std::string& text, const std::string& confirmText, bool isDangerous, Action whenConfirmed) {
  lv_obj_t* root;
  lv_obj_t* sheet = openSheet(title, root);
  lv_obj_t* body = paragraph(sheet, text);
  lv_obj_set_style_text_align(body, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(button(sheet, confirmText, isDangerous ? ButtonLook::Danger : ButtonLook::Primary,
                          [root = root, whenConfirmed = std::move(whenConfirmed)] {
                            close(root);
                            whenConfirmed();
                          }),
                   LV_PCT(100));
  lv_obj_set_width(button(sheet, "Cancel", ButtonLook::Secondary, [root = root] { close(root); }), LV_PCT(100));
}

void choose(const std::string& title, std::vector<Choice> choices, const ChooseOptions& options) {
  lv_obj_t* root;
  lv_obj_t* sheet = openSheet(title, root);
  if (options.whenDismissed) {
    layers().back().whenDismissed = [root = root, dismissed = options.whenDismissed] {
      close(root);
      dismissed();
    };
  }
  if (!options.text.empty()) {
    lv_obj_set_style_text_align(paragraph(sheet, options.text, fonts::caption), LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_obj_t* list = column(sheet, 6);
  lv_obj_add_flag(list, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  fit(list, [list, hasMore = !options.text.empty() || options.toggled] {
    lv_obj_set_style_max_height(list, layout::isLandscape() ? (hasMore ? 200 : 270) : 330, 0);
  });
  for (Choice& choice : choices) {
    lv_obj_t* item = button(list, choice.text, ButtonLook::Secondary,
                            [root = root, action = std::move(choice.action)] {
                              close(root);
                              action();
                            },
                            choice.icon);
    lv_obj_set_width(item, LV_PCT(100));
    lv_obj_align(lv_obj_get_child(item, 0), LV_ALIGN_LEFT_MID, 0, 0);
    if (choice.isDangerous) lv_obj_set_style_text_color(item, color(colors::danger), 0);
  }
  if (options.toggled) toggleRow(sheet, nullptr, options.toggleText, *options.toggled, [state = options.toggled](bool on) { *state = on; });
}

void pick(const std::string& title, const std::vector<std::string>& options, int selected, std::function<void(int)> whenPicked) {
  lv_obj_t* root = openLayer(LV_OPA_COVER);
  lv_obj_t* header = row(root, 6);
  lv_obj_set_pos(header, 0, layout::statusBarHeight - 8);
  lv_obj_set_height(header, layout::headerHeight);
  lv_obj_set_style_pad_hor(header, layout::margin, 0);
  iconButton(header, icons::close, ButtonLook::Quiet, [root] { dismiss(root); }, 58);
  grow(label(header, title, fonts::title));
  lv_obj_t* body = box(root);
  fit(body, [body] {
    lv_obj_set_pos(body, 0, layout::contentTop - 8);
    lv_obj_set_size(body, layout::width, layout::height - layout::contentTop + 8);
  });
  const auto shared = std::make_shared<std::vector<std::string>>(options);
  const auto list = std::make_shared<std::unique_ptr<VirtualList>>();
  *list = std::make_unique<VirtualList>(
      body,
      [shared, selected](const ListRow& target, size_t index) {
        setText(target.icon, static_cast<int>(index) == selected ? icons::check : "");
        setText(target.title, (*shared)[index]);
        setDetail(target, "");
        setText(target.trailing, "");
      },
      [root, whenPicked = std::move(whenPicked)](size_t index) {
        close(root);
        whenPicked(static_cast<int>(index));
      });
  // The list object must live exactly as long as the dialog.
  on(root, LV_EVENT_DELETE, [list](lv_event_t*) {});
  (*list)->setCount(options.size());
  if (selected > 2) (*list)->showIndex(static_cast<size_t>(selected));
}

void enterText(const std::string& title, const TextOptions& options, std::function<void(const std::string&)> whenEntered) {
  const auto field = std::make_shared<lv_obj_t*>(nullptr);
  const auto root = std::make_shared<lv_obj_t*>(nullptr);
  const Action submit = [field, root, whenEntered = std::move(whenEntered)] {
    const std::string text = lv_textarea_get_text(*field);
    close(*root);
    whenEntered(text);
  };
  *root = openEditor(title, submit);
  lv_obj_t* entry = row(*root, 6);

  lv_obj_t* area = lv_textarea_create(entry);
  *field = area;
  lv_obj_remove_style_all(area);
  grow(area);
  fit(entry, [entry, area, isPassword = options.isPassword] {
    lv_obj_set_width(entry, layout::width - 2 * layout::margin);
    lv_obj_align(entry, LV_ALIGN_TOP_MID, 0, layout::isLandscape() ? 72 : 96);
    lv_obj_set_height(area, isPassword ? 64 : layout::isLandscape() ? 104 : 130);
  });
  lv_obj_set_style_bg_color(area, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(area, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(area, 14, 0);
  lv_obj_set_style_border_width(area, 2, 0);
  lv_obj_add_style(area, Theme::instance().accentLine(), 0);
  lv_obj_set_style_pad_all(area, 14, 0);
  lv_obj_set_style_text_font(area, fonts::body, 0);
  lv_obj_set_style_text_color(area, color(colors::text), 0);
  lv_obj_set_style_text_color(area, color(colors::faint), LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_set_style_border_side(area, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(area, 2, LV_PART_CURSOR);
  lv_obj_set_style_border_color(area, color(colors::text), LV_PART_CURSOR);
  lv_textarea_set_max_length(area, static_cast<uint32_t>(options.longest));
  lv_textarea_set_one_line(area, options.isPassword);
  lv_textarea_set_password_mode(area, options.isPassword);
  lv_textarea_set_placeholder_text(area, options.placeholder.c_str());
  lv_textarea_set_text(area, options.initial.c_str());
  lv_obj_add_state(area, LV_STATE_FOCUSED);  // Shows the cursor.
  if (options.isPassword) {
    lv_obj_t* reveal = iconButton(entry, icons::eye, ButtonLook::Quiet, nullptr);
    onClick(reveal, [area, reveal] {
      const bool hidden = lv_textarea_get_password_mode(area);
      lv_textarea_set_password_mode(area, !hidden);
      setButtonText(reveal, "", hidden ? icons::eyeOff : icons::eye);
    });
  }
  keyboard(*root, [area, submit](const Key& key) { key.type == Key::Type::Enter ? submit() : applyKey(area, key); });
}

void enterNumber(const std::string& title, const NumberOptions& options, std::function<void(double)> whenEntered) {
  const auto text = std::make_shared<std::string>();
  const auto root = std::make_shared<lv_obj_t*>(nullptr);
  const auto hint = std::make_shared<lv_obj_t*>(nullptr);
  *root = openEditor(title, [=] {
    const double value = text->empty() ? options.initial : std::atof(text->c_str());
    if (value < options.lowest || value > options.highest) {
      setColor(*hint, colors::danger);
      return;
    }
    close(*root);
    whenEntered(value);
  });
  char initial[32], range[80];
  snprintf(initial, sizeof(initial), "%.*f", options.decimals, options.initial);
  snprintf(range, sizeof(range), "%.*f to %.*f", options.decimals, options.lowest, options.decimals, options.highest);
  lv_obj_t* reading = label(*root, std::string(initial) + options.unit, fonts::number, colors::faint);
  *hint = label(*root, range, fonts::caption, colors::muted);

  std::vector<const char*> keys = {"1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n"};
  keys.push_back(options.lowest < 0 ? "−" : options.decimals > 0 ? "." : "C");
  keys.push_back("0");
  keys.push_back(icons::backspace);
  if (options.lowest < 0 && options.decimals > 0) keys.insert(keys.end() - 1, ".");
  KeypadOptions look;
  look.font = fonts::numberSmall;
  look.quietKeys = {"−", ".", "C", icons::backspace};
  look.repeatKeys = {icons::backspace};
  lv_obj_t* pad = keypad(*root, keys, look, [=](const char* key) {
    const std::string pressed = key;
    if (pressed == icons::backspace) {
      if (!text->empty()) text->pop_back();
    } else if (pressed == "C") {
      text->clear();
    } else if (pressed == "−") {
      *text = !text->empty() && text->front() == '-' ? text->substr(1) : "-" + *text;
    } else if (pressed == "." && text->find('.') != std::string::npos) {
      return;
    } else if (text->size() < 14) {
      *text += pressed;
    }
    setText(reading, (text->empty() ? "0" : *text) + options.unit);
    setColor(reading, colors::text);
    setColor(*hint, colors::muted);
  });
  // Beside each other in landscape, one above the other in portrait.
  fit(pad, [pad, reading, hint = *hint] {
    const bool isWide = layout::isLandscape();
    lv_obj_set_size(pad, isWide ? 260 : 340, isWide ? 300 : 296);
    lv_obj_align(pad, isWide ? LV_ALIGN_BOTTOM_RIGHT : LV_ALIGN_BOTTOM_MID, isWide ? -30 : 0, -14);
    lv_obj_set_width(reading, isWide ? 200 : LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(reading, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(reading, isWide ? LV_ALIGN_LEFT_MID : LV_ALIGN_TOP_MID, isWide ? 10 : 0, isWide ? 0 : 96);
    lv_obj_set_width(hint, 200);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(hint, isWide ? LV_ALIGN_LEFT_MID : LV_ALIGN_TOP_MID, isWide ? 10 : 0, isWide ? 50 : 150);
  });
}

void enterTime(const std::string& title, int hour, int minute, bool use24Hour, std::function<void(int, int)> whenEntered) {
  struct Wheels {
    lv_obj_t *root, *hour, *minute, *half;
  };
  const auto wheels = std::make_shared<Wheels>();
  wheels->root = openEditor(title, [wheels, use24Hour, whenEntered = std::move(whenEntered)] {
    const int chosenHour = use24Hour ? chosen(wheels->hour) : (chosen(wheels->hour) + 1) % 12 + 12 * chosen(wheels->half);
    const int chosenMinute = chosen(wheels->minute);
    close(wheels->root);
    whenEntered(chosenHour, chosenMinute);
  });
  lv_obj_t* container = rollerRow(wheels->root);
  wheels->hour = roller(container, use24Hour ? numbers(0, 23, "%02d") : numbers(1, 12, "%d"), use24Hour ? hour : (hour + 11) % 12, 100);
  label(container, ":", fonts::numberSmall);
  wheels->minute = roller(container, numbers(0, 59, "%02d"), minute, 100);
  wheels->half = use24Hour ? nullptr : roller(container, "AM\nPM", hour / 12, 90);
}

void enterDuration(const std::string& title, uint32_t seconds, std::function<void(uint32_t)> whenEntered) {
  struct Wheels {
    lv_obj_t *root, *hours, *minutes, *seconds;
  };
  const auto wheels = std::make_shared<Wheels>();
  wheels->root = openEditor(title, [wheels, whenEntered = std::move(whenEntered)] {
    const int total = chosen(wheels->hours) * 3600 + chosen(wheels->minutes) * 60 + chosen(wheels->seconds);
    if (total == 0) return;
    close(wheels->root);
    whenEntered(static_cast<uint32_t>(total));
  });
  lv_obj_t* names = row(wheels->root, 0);
  lv_obj_set_width(names, 330);
  fit(names, [names] { lv_obj_align(names, LV_ALIGN_TOP_MID, 0, layout::isLandscape() ? 104 : 110); });
  for (const char* name : {"hours", "min", "sec"}) {
    lv_obj_t* caption = label(names, name, fonts::caption, colors::muted);
    grow(caption);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
  }
  lv_obj_t* container = rollerRow(wheels->root);
  const int total = static_cast<int>(std::min<uint32_t>(seconds, 99 * 3600 + 3599));
  wheels->hours = roller(container, numbers(0, 99, "%d"), total / 3600, 104);
  wheels->minutes = roller(container, numbers(0, 59, "%02d"), total / 60 % 60, 104);
  wheels->seconds = roller(container, numbers(0, 59, "%02d"), total % 60, 104);
}

void enterDate(const std::string& title, int year, int month, int day, std::function<void(int, int, int)> whenEntered) {
  struct Wheels {
    lv_obj_t *root, *day, *month, *year;
  };
  const auto wheels = std::make_shared<Wheels>();
  wheels->root = openEditor(title, [wheels, whenEntered = std::move(whenEntered)] {
    const int chosenYear = firstYear + chosen(wheels->year), chosenMonth = chosen(wheels->month) + 1;
    const int chosenDay = std::min(chosen(wheels->day) + 1, daysInMonth(chosenYear, chosenMonth));
    close(wheels->root);
    whenEntered(chosenYear, chosenMonth, chosenDay);
  });
  lv_obj_t* container = rollerRow(wheels->root);
  wheels->day = roller(container, numbers(1, 31, "%d"), day - 1, 84);
  wheels->month = roller(container, "Jan\nFeb\nMar\nApr\nMay\nJun\nJul\nAug\nSep\nOct\nNov\nDec", month - 1, 110);
  wheels->year = roller(container, numbers(firstYear, lastYear, "%d"), std::clamp(year, firstYear, lastYear) - firstYear, 126);
}

Progress::Progress(const std::string& title, Action whenCancelled) {
  root = openLayer(LV_OPA_90, whenCancelled);
  lv_obj_t* body = column(root, 18);
  lv_obj_set_width(body, LV_PCT(84));
  lv_obj_center(body);
  lv_obj_set_flex_align(body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  label(body, title, fonts::title);
  bar = lv_bar_create(body);
  lv_obj_remove_style_all(bar);
  lv_obj_set_size(bar, LV_PCT(100), 10);
  lv_obj_set_style_radius(bar, 5, 0);
  lv_obj_set_style_bg_color(bar, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(bar, 5, LV_PART_INDICATOR);
  lv_obj_add_style(bar, Theme::instance().accentFill(), LV_PART_INDICATOR);
  detail = paragraph(body, "", fonts::caption);
  lv_obj_set_style_text_align(detail, LV_TEXT_ALIGN_CENTER, 0);
  button(body, "Cancel", ButtonLook::Secondary, std::move(whenCancelled));
}

void Progress::update(const std::string& text, int percent) {
  const auto isMine = [this](const Layer& layer) { return layer.root == root; };
  if (std::none_of(layers().begin(), layers().end(), isMine)) return;  // Closed together with its page.
  setText(detail, text);
  lv_bar_set_value(bar, percent, LV_ANIM_OFF);
}

void Progress::close() { dialogs::close(root); }

}  // namespace cyborg::ui::dialogs
