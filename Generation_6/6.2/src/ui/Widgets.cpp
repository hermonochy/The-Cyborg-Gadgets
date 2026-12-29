#include "Widgets.h"

#include <algorithm>
#include <cstring>
#include <memory>

namespace cyborg::ui {

namespace {

constexpr int rowPadding = 16;
constexpr int iconColumn = 40;
constexpr int backReach = 14;  // How far around its box the back button takes touches.

struct Handler {
  std::shared_ptr<std::function<void(lv_event_t*)>> function;
};

void runHandler(lv_event_t* event) {
  // Holding a reference keeps the function alive when it deletes the object it belongs to.
  const auto function = static_cast<Handler*>(lv_event_get_user_data(event))->function;
  (*function)(event);
}

void releaseHandler(lv_event_t* event) { delete static_cast<Handler*>(lv_event_get_user_data(event)); }

void clearStyle(lv_obj_t* object) {
  lv_obj_remove_style_all(object);
  lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLLABLE);
}

void styleSurface(lv_obj_t* object, uint32_t fill) {
  lv_obj_set_style_bg_color(object, color(fill), 0);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(object, layout::radius, 0);
}

struct Fit {
  lv_obj_t* object;
  std::shared_ptr<Action> apply;
};

std::vector<Fit>& fits() {
  static std::vector<Fit> registered;
  return registered;
}

}  // namespace

void on(lv_obj_t* object, lv_event_code_t code, std::function<void(lv_event_t*)> handler) {
  auto* stored = new Handler{std::make_shared<std::function<void(lv_event_t*)>>(std::move(handler))};
  lv_obj_add_event_cb(object, runHandler, code, stored);
  lv_obj_add_event_cb(object, releaseHandler, LV_EVENT_DELETE, stored);
}

void onClick(lv_obj_t* object, Action action) {
  lv_obj_add_flag(object, LV_OBJ_FLAG_CLICKABLE);
  on(object, LV_EVENT_CLICKED, [action = std::move(action)](lv_event_t*) { action(); });
}

void fit(lv_obj_t* object, Action apply) {
  apply();
  fits().push_back({object, std::make_shared<Action>(std::move(apply))});
  on(object, LV_EVENT_DELETE, [object](lv_event_t*) {
    fits().erase(std::remove_if(fits().begin(), fits().end(), [object](const Fit& item) { return item.object == object; }), fits().end());
  });
}

void applyFits() {
  // Applying one may delete or add objects.
  const std::vector<Fit> present = fits();
  for (const Fit& item : present) {
    const bool stillExists = std::any_of(fits().begin(), fits().end(), [&item](const Fit& other) { return other.apply == item.apply; });
    if (stillExists) (*item.apply)();
  }
}

lv_obj_t* box(lv_obj_t* parent) {
  lv_obj_t* object = lv_obj_create(parent);
  clearStyle(object);
  lv_obj_remove_flag(object, LV_OBJ_FLAG_CLICKABLE);
  return object;
}

lv_obj_t* column(lv_obj_t* parent, int gap) {
  lv_obj_t* object = box(parent);
  lv_obj_set_size(object, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(object, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_row(object, gap, 0);
  return object;
}

lv_obj_t* row(lv_obj_t* parent, int gap) {
  lv_obj_t* object = box(parent);
  lv_obj_set_size(object, LV_PCT(100), LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(object, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(object, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(object, gap, 0);
  return object;
}

lv_obj_t* inlineRow(lv_obj_t* parent, int gap) {
  lv_obj_t* object = row(parent, gap);
  lv_obj_set_width(object, LV_SIZE_CONTENT);
  lv_obj_set_flex_align(object, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  return object;
}

lv_obj_t* card(lv_obj_t* parent) {
  lv_obj_t* object = column(parent, 6);
  styleSurface(object, colors::surface);
  lv_obj_set_style_pad_all(object, rowPadding, 0);
  return object;
}

lv_obj_t* scrollColumn(lv_obj_t* parent, int gap) {
  lv_obj_t* object = column(parent, gap);
  lv_obj_set_size(object, LV_PCT(100), LV_PCT(100));
  lv_obj_add_flag(object, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(object, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(object, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_style_pad_hor(object, layout::margin, 0);
  lv_obj_set_style_pad_top(object, 4, 0);
  lv_obj_set_style_pad_bottom(object, layout::bottomSpace, 0);
  lv_obj_set_style_bg_color(object, color(colors::faint), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_width(object, 5, LV_PART_SCROLLBAR);
  lv_obj_set_style_radius(object, 3, LV_PART_SCROLLBAR);
  lv_obj_set_style_pad_right(object, 4, LV_PART_SCROLLBAR);
  return object;
}

void grow(lv_obj_t* object, int share) { lv_obj_set_flex_grow(object, static_cast<uint8_t>(share)); }

lv_obj_t* label(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t textColor) {
  lv_obj_t* object = lv_label_create(parent);
  lv_label_set_text(object, text.c_str());
  lv_obj_set_style_text_font(object, font, 0);
  lv_obj_set_style_text_color(object, color(textColor), 0);
  return object;
}

lv_obj_t* accentLabel(lv_obj_t* parent, const std::string& text, const lv_font_t* font) {
  lv_obj_t* object = lv_label_create(parent);
  lv_label_set_text(object, text.c_str());
  lv_obj_set_style_text_font(object, font, 0);
  lv_obj_add_style(object, Theme::instance().accentText(), 0);
  return object;
}

lv_obj_t* paragraph(lv_obj_t* parent, const std::string& text, const lv_font_t* font, uint32_t textColor) {
  lv_obj_t* object = label(parent, text, font, textColor);
  lv_obj_set_width(object, LV_PCT(100));
  lv_label_set_long_mode(object, LV_LABEL_LONG_MODE_WRAP);
  return object;
}

lv_obj_t* sectionLabel(lv_obj_t* parent, const std::string& text) {
  lv_obj_t* object = accentLabel(parent, text, fonts::caption);
  lv_obj_set_style_pad_top(object, 12, 0);
  lv_obj_set_style_pad_left(object, 6, 0);
  return object;
}

void setText(lv_obj_t* target, const std::string& text) {
  if (std::strcmp(lv_label_get_text(target), text.c_str()) != 0) lv_label_set_text(target, text.c_str());
}

void setColor(lv_obj_t* target, uint32_t textColor) { lv_obj_set_style_text_color(target, color(textColor), 0); }

void setLook(lv_obj_t* target, ButtonLook look) {
  Theme& theme = Theme::instance();
  lv_obj_remove_style(target, theme.accentFill(), 0);
  lv_obj_set_style_opa(target, LV_OPA_40, LV_STATE_DISABLED);
  lv_obj_set_style_bg_opa(target, look == ButtonLook::Quiet ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  switch (look) {
    case ButtonLook::Primary:
      lv_obj_remove_local_style_prop(target, LV_STYLE_BG_COLOR, 0);
      lv_obj_remove_local_style_prop(target, LV_STYLE_TEXT_COLOR, 0);
      lv_obj_add_style(target, theme.accentFill(), 0);
      break;
    case ButtonLook::Secondary:
      lv_obj_set_style_bg_color(target, color(colors::raised), 0);
      lv_obj_set_style_text_color(target, color(colors::text), 0);
      break;
    case ButtonLook::Quiet:
      lv_obj_set_style_text_color(target, color(colors::text), 0);
      break;
    case ButtonLook::Danger:
      lv_obj_set_style_bg_color(target, color(colors::danger), 0);
      lv_obj_set_style_text_color(target, lv_color_black(), 0);
      break;
  }
}

lv_obj_t* button(lv_obj_t* parent, const std::string& text, ButtonLook look, Action action, const char* icon) {
  lv_obj_t* object = lv_button_create(parent);
  clearStyle(object);
  lv_obj_set_height(object, layout::touchSize);
  lv_obj_set_style_radius(object, layout::radius, 0);
  lv_obj_set_style_pad_hor(object, 18, 0);
  lv_obj_set_style_opa(object, LV_OPA_70, LV_STATE_PRESSED);
  setLook(object, look);
  // No colour of its own, so the text follows whichever look the button has.
  lv_obj_t* caption = lv_label_create(object);
  lv_obj_set_style_text_font(caption, fonts::body, 0);
  lv_obj_center(caption);
  setButtonText(object, text, icon);
  if (action) onClick(object, std::move(action));
  return object;
}

lv_obj_t* iconButton(lv_obj_t* parent, const char* icon, ButtonLook look, Action action, int size) {
  lv_obj_t* object = button(parent, "", look, std::move(action), icon);
  lv_obj_set_size(object, size, size);
  lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_all(object, 0, 0);
  lv_obj_set_style_text_font(lv_obj_get_child(object, 0), size >= 80 ? fonts::iconLarge : fonts::icon, 0);
  return object;
}

lv_obj_t* backButton(lv_obj_t* parent, Action action) {
  lv_obj_t* object = iconButton(parent, icons::chevronLeft, ButtonLook::Quiet, std::move(action), layout::headerHeight);
  lv_obj_set_width(object, layout::backWidth);
  lv_obj_set_style_radius(object, layout::radius, 0);
  lv_obj_set_style_text_font(lv_obj_get_child(object, 0), fonts::iconMedium, 0);
  lv_obj_set_ext_click_area(object, backReach);
  return object;
}

lv_obj_t* floatingButton(lv_obj_t* parent, const char* icon, Action action) {
  lv_obj_t* object = iconButton(parent, icon, ButtonLook::Secondary, std::move(action), 56);
  lv_obj_set_style_bg_opa(object, LV_OPA_80, 0);
  return object;
}

lv_obj_t* floatingBackButton(lv_obj_t* parent, Action action) {
  lv_obj_t* object = floatingButton(parent, icons::chevronLeft, std::move(action));
  lv_obj_set_width(object, layout::backWidth);
  lv_obj_set_style_text_font(lv_obj_get_child(object, 0), fonts::iconMedium, 0);
  lv_obj_set_style_margin_right(object, 8, 0);
  lv_obj_set_ext_click_area(object, backReach);
  return object;
}

void setButtonText(lv_obj_t* target, const std::string& text, const char* icon) {
  std::string content = icon ? icon : "";
  if (icon && !text.empty()) content += " ";
  setText(lv_obj_get_child(target, 0), content + text);
}

void setEnabled(lv_obj_t* target, bool enabled) { lv_obj_set_state(target, LV_STATE_DISABLED, !enabled); }

ListRow listRow(lv_obj_t* parent, const char* icon, const std::string& title, const std::string& detail, Action action, const std::string& trailing) {
  ListRow result;
  result.root = box(parent);
  styleSurface(result.root, colors::surface);
  lv_obj_set_size(result.root, LV_PCT(100), layout::rowHeight);
  lv_obj_set_flex_flow(result.root, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(result.root, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_hor(result.root, rowPadding, 0);
  lv_obj_set_style_pad_column(result.root, 12, 0);
  if (icon) {
    result.icon = accentLabel(result.root, icon, fonts::icon);
    lv_obj_set_width(result.icon, iconColumn);
  }
  lv_obj_t* texts = column(result.root, 0);
  grow(texts);
  result.title = label(texts, title);
  lv_obj_set_width(result.title, LV_PCT(100));
  lv_label_set_long_mode(result.title, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(result.title, lv_font_get_line_height(fonts::body));
  result.detail = label(texts, "", fonts::caption, colors::muted);
  lv_obj_set_width(result.detail, LV_PCT(100));
  lv_label_set_long_mode(result.detail, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(result.detail, lv_font_get_line_height(fonts::caption));
  setDetail(result, detail);
  if (!trailing.empty() || action) result.trailing = label(result.root, trailing.empty() ? icons::chevronRight : trailing, fonts::body, colors::muted);
  if (action) {
    lv_obj_add_style(result.root, Theme::instance().pressed(), LV_STATE_PRESSED);
    onClick(result.root, std::move(action));
  }
  return result;
}

void setDetail(const ListRow& target, const std::string& detail) {
  setText(target.detail, detail);
  lv_obj_set_flag(target.detail, LV_OBJ_FLAG_HIDDEN, detail.empty());
}

void setToggle(lv_obj_t* toggle, bool value) { lv_obj_set_state(toggle, LV_STATE_CHECKED, value); }

lv_obj_t* toggleRow(lv_obj_t* parent, const char* icon, const std::string& title, bool value, std::function<void(bool)> whenChanged) {
  const ListRow parts = listRow(parent, icon, title);
  lv_obj_t* toggle = lv_switch_create(parts.root);
  lv_obj_remove_style_all(toggle);
  lv_obj_set_size(toggle, 68, 38);
  lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(toggle, color(colors::outline), 0);
  lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_add_style(toggle, Theme::instance().accentFill(), static_cast<uint32_t>(LV_PART_INDICATOR) | static_cast<uint32_t>(LV_STATE_CHECKED));
  lv_obj_set_style_radius(toggle, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_bg_color(toggle, color(colors::text), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(toggle, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_pad_all(toggle, -4, LV_PART_KNOB);
  setToggle(toggle, value);
  // The whole row reacts, so the switch itself needs no precise aim.
  lv_obj_remove_flag(toggle, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_style(parts.root, Theme::instance().pressed(), LV_STATE_PRESSED);
  onClick(parts.root, [toggle, whenChanged = std::move(whenChanged)] {
    const bool enabled = !lv_obj_has_state(toggle, LV_STATE_CHECKED);
    setToggle(toggle, enabled);
    whenChanged(enabled);
  });
  return toggle;
}

lv_obj_t* slider(lv_obj_t* parent, int lowest, int highest, int value) {
  lv_obj_t* object = lv_slider_create(parent);
  lv_obj_remove_style_all(object);
  lv_obj_set_size(object, LV_PCT(100), 14);
  lv_slider_set_range(object, lowest, highest);
  lv_slider_set_value(object, value, LV_ANIM_OFF);
  lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(object, color(colors::outline), 0);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_INDICATOR);
  lv_obj_add_style(object, Theme::instance().accentFill(), LV_PART_INDICATOR);
  lv_obj_set_style_radius(object, LV_RADIUS_CIRCLE, LV_PART_KNOB);
  lv_obj_set_style_bg_color(object, color(colors::text), LV_PART_KNOB);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_KNOB);
  lv_obj_set_style_pad_all(object, 9, LV_PART_KNOB);
  lv_obj_set_ext_click_area(object, 20);
  // A drag along the slider must not scroll the list around it.
  lv_obj_remove_flag(object, LV_OBJ_FLAG_SCROLL_CHAIN);
  return object;
}

lv_obj_t* sliderRow(lv_obj_t* parent, const char* icon, const std::string& title, const SliderOptions& options, std::function<void(int)> whenChanged) {
  lv_obj_t* container = card(parent);
  lv_obj_set_style_pad_row(container, 8, 0);
  lv_obj_t* heading = row(container);
  lv_obj_t* name = inlineRow(heading, 12);
  if (icon) accentLabel(name, icon, fonts::icon);
  label(name, title);
  lv_obj_t* reading = label(heading, std::to_string(options.value) + options.suffix, fonts::body, colors::muted);
  lv_obj_t* holder = box(container);
  lv_obj_set_size(holder, LV_PCT(100), 36);
  lv_obj_set_style_pad_hor(holder, 16, 0);
  lv_obj_t* control = slider(holder, options.lowest, options.highest, options.value);
  lv_obj_center(control);
  const std::string suffix = options.suffix;
  on(control, LV_EVENT_VALUE_CHANGED, [control, reading, suffix, report = options.reportsWhileDragging, whenChanged](lv_event_t*) {
    const int value = static_cast<int>(lv_slider_get_value(control));
    setText(reading, std::to_string(value) + suffix);
    if (report) whenChanged(value);
  });
  if (!options.reportsWhileDragging) {
    on(control, LV_EVENT_RELEASED, [control, whenChanged](lv_event_t*) { whenChanged(static_cast<int>(lv_slider_get_value(control))); });
  }
  return control;
}

Segments::Segments(lv_obj_t* parent, const std::vector<std::string>& names, int selected, std::function<void(int)> whenChosen) : current(-1) {
  container = row(parent, 6);
  styleSurface(container, colors::surface);
  lv_obj_set_style_pad_all(container, 5, 0);
  const auto report = std::make_shared<std::function<void(int)>>(std::move(whenChosen));
  for (size_t index = 0; index < names.size(); ++index) {
    lv_obj_t* item = button(container, names[index], ButtonLook::Quiet, nullptr);
    lv_obj_set_height(item, 48);
    lv_obj_set_style_pad_hor(item, 4, 0);
    grow(item);
    if (names.size() > 3) lv_obj_set_style_text_font(lv_obj_get_child(item, 0), fonts::caption, 0);
    buttons.push_back(item);
  }
  for (size_t index = 0; index < buttons.size(); ++index) {
    const std::vector<lv_obj_t*> all = buttons;
    onClick(buttons[index], [all, index, report] {
      for (size_t other = 0; other < all.size(); ++other) setLook(all[other], other == index ? ButtonLook::Primary : ButtonLook::Quiet);
      (*report)(static_cast<int>(index));
    });
  }
  select(selected);
}

void Segments::select(int index) {
  current = index;
  for (size_t other = 0; other < buttons.size(); ++other) {
    setLook(buttons[other], static_cast<int>(other) == index ? ButtonLook::Primary : ButtonLook::Quiet);
  }
}

lv_obj_t* divider(lv_obj_t* parent) {
  lv_obj_t* object = box(parent);
  lv_obj_set_size(object, LV_PCT(100), 1);
  lv_obj_set_style_bg_color(object, color(colors::outline), 0);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
  return object;
}

lv_obj_t* emptyState(lv_obj_t* parent, const char* icon, const std::string& title, const std::string& message) {
  lv_obj_t* container = column(parent, 8);
  lv_obj_set_style_pad_all(container, 24, 0);
  lv_obj_set_flex_align(container, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* symbol = label(container, icon, fonts::iconLarge, colors::faint);
  lv_obj_set_style_pad_top(symbol, 24, 0);
  for (lv_obj_t* text : {paragraph(container, title, fonts::body, colors::text), paragraph(container, message, fonts::caption)}) {
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
  }
  return container;
}

lv_obj_t* busySpinner(lv_obj_t* parent, int size) {
  lv_obj_t* object = lv_spinner_create(parent);
  lv_obj_remove_style_all(object);
  lv_obj_set_size(object, size, size);
  lv_spinner_set_anim_params(object, 1100, 240);
  lv_obj_set_style_arc_width(object, 5, 0);
  lv_obj_set_style_arc_color(object, color(colors::raised), 0);
  lv_obj_set_style_arc_width(object, 5, LV_PART_INDICATOR);
  lv_obj_add_style(object, Theme::instance().accentLine(), LV_PART_INDICATOR);
  return object;
}

lv_obj_t* roller(lv_obj_t* parent, const std::string& options, int selected, int width) {
  lv_obj_t* object = lv_roller_create(parent);
  lv_obj_remove_style_all(object);
  lv_obj_set_style_text_font(object, fonts::numberSmall, 0);
  lv_obj_set_style_text_color(object, color(colors::faint), 0);
  lv_obj_set_style_text_line_space(object, 22, 0);
  lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_font(object, fonts::numberSmall, LV_PART_SELECTED);
  lv_obj_add_style(object, Theme::instance().accentText(), LV_PART_SELECTED);
  lv_obj_set_style_bg_color(object, color(colors::surface), LV_PART_SELECTED);
  lv_obj_set_style_bg_opa(object, LV_OPA_COVER, LV_PART_SELECTED);
  lv_obj_set_style_radius(object, 12, LV_PART_SELECTED);
  lv_roller_set_options(object, options.c_str(), LV_ROLLER_MODE_NORMAL);
  lv_roller_set_visible_row_count(object, 3);
  lv_roller_set_selected(object, static_cast<uint32_t>(selected), LV_ANIM_OFF);
  lv_obj_set_width(object, width);
  return object;
}

void slideIn(lv_obj_t* object, int fromX, int fromY) {
  const uint32_t duration = Theme::instance().duration(180);
  if (duration == 0) return;
  lv_anim_t animation;
  lv_anim_init(&animation);
  lv_anim_set_var(&animation, object);
  lv_anim_set_duration(&animation, duration);
  lv_anim_set_path_cb(&animation, lv_anim_path_ease_out);
  if (fromX != 0) {
    lv_anim_set_values(&animation, fromX, 0);
    lv_anim_set_exec_cb(&animation, [](void* target, int32_t value) { lv_obj_set_style_translate_x(static_cast<lv_obj_t*>(target), value, 0); });
    lv_anim_start(&animation);
  }
  if (fromY != 0) {
    lv_anim_set_values(&animation, fromY, 0);
    lv_anim_set_exec_cb(&animation, [](void* target, int32_t value) { lv_obj_set_style_translate_y(static_cast<lv_obj_t*>(target), value, 0); });
    lv_anim_start(&animation);
  }
}

VirtualList::VirtualList(lv_obj_t* parent, Fill fill, std::function<void(size_t)> whenTapped, std::function<void(size_t)> whenHeld)
    : fillRow(std::move(fill)) {
  container = scrollColumn(parent, 0);
  lv_obj_set_layout(container, LV_LAYOUT_NONE);
  extent = box(container);
  lv_obj_set_size(extent, 1, 1);
  const auto tapped = std::make_shared<std::function<void(size_t)>>(std::move(whenTapped));
  const auto held = std::make_shared<std::function<void(size_t)>>(std::move(whenHeld));
  // Enough for the taller of the two orientations.
  const int visible = std::max(layout::width, layout::height) / (layout::rowHeight + spacing) + 3;
  slots.resize(visible);
  for (int position = 0; position < visible; ++position) {
    Slot& slot = slots[position];
    slot.row = listRow(container, icons::file, "", "", nullptr, " ");
    lv_obj_add_flag(slot.row.root, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_HIDDEN | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_add_style(slot.row.root, Theme::instance().pressed(), LV_STATE_PRESSED);
    on(slot.row.root, LV_EVENT_SHORT_CLICKED, [this, position, tapped](lv_event_t*) {
      if (slots[position].index != unused) (*tapped)(slots[position].index);
    });
    on(slot.row.root, LV_EVENT_LONG_PRESSED, [this, position, held](lv_event_t*) {
      if (*held && slots[position].index != unused) (*held)(slots[position].index);
    });
  }
  on(container, LV_EVENT_SCROLL, [this](lv_event_t*) { arrange(false); });
}

void VirtualList::setCount(size_t count) {
  entryCount = count;
  lv_obj_set_pos(extent, 0, std::max(0, static_cast<int>(count) * (layout::rowHeight + spacing) - spacing - 1));
  lv_obj_update_layout(container);
  // A shorter list must not stay scrolled past its end.
  const int below = static_cast<int>(lv_obj_get_scroll_bottom(container));
  if (below < 0) lv_obj_scroll_to_y(container, std::max(0, static_cast<int>(lv_obj_get_scroll_y(container)) + below), LV_ANIM_OFF);
  arrange(true);
}

void VirtualList::refresh() { arrange(true); }

void VirtualList::setScrollPosition(int position) {
  lv_obj_scroll_to_y(container, position, LV_ANIM_OFF);
  arrange(false);
}

void VirtualList::showIndex(size_t index) { setScrollPosition(std::max(0, static_cast<int>(index) * (layout::rowHeight + spacing) - layout::rowHeight)); }

void VirtualList::arrange(bool refill) {
  const int pitch = layout::rowHeight + spacing;
  const size_t first = static_cast<size_t>(std::max(0, static_cast<int>(lv_obj_get_scroll_y(container)) / pitch));
  // Entry n always uses slot n modulo the slot count, so scrolling refills only the rows that enter the screen.
  for (size_t offset = 0; offset < slots.size(); ++offset) {
    const size_t index = first + offset;
    Slot& slot = slots[index % slots.size()];
    const size_t wanted = index < entryCount ? index : unused;
    if (slot.index == wanted && !refill) continue;
    slot.index = wanted;
    lv_obj_set_flag(slot.row.root, LV_OBJ_FLAG_HIDDEN, wanted == unused);
    if (wanted == unused) continue;
    lv_obj_set_pos(slot.row.root, 0, static_cast<int>(index) * pitch);
    fillRow(slot.row, index);
  }
}

}  // namespace cyborg::ui
