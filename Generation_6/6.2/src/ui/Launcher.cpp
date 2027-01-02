#include "Launcher.h"

#include <algorithm>
#include <cstdlib>

#include "../core/System.h"
#include "../scripting/ScriptService.h"
#include "Dialogs.h"
#include "Widgets.h"

namespace cyborg {

namespace {

constexpr int cellWidth = 118, cellHeight = 122;
constexpr int edge = 70, fastestScroll = 14;  // Dragging near the top or bottom scrolls.
constexpr const char* storeName = "launcher";
const std::string scriptPrefix = "script:";

lv_point_t fingerAt() {
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  return point;
}

}  // namespace

std::vector<std::string> arranged(const std::vector<std::string>& byDefault, const std::vector<std::string>& chosen) {
  const auto has = [](const std::vector<std::string>& list, const std::string& key) { return std::find(list.begin(), list.end(), key) != list.end(); };
  std::vector<std::string> result;
  for (const std::string& key : chosen) {
    if (has(byDefault, key) && !has(result, key)) result.push_back(key);
  }
  auto after = result.begin();
  for (const std::string& key : byDefault) {
    const auto place = std::find(result.begin(), result.end(), key);
    after = place == result.end() ? result.insert(after, key) + 1 : place + 1;
  }
  return result;
}

lv_obj_t* Launcher::create(System& system, lv_obj_t* parent, std::function<void()> close) {
  // The handlers of its objects keep it alive, and go away with them.
  const auto launcher = std::make_shared<Launcher>(system);
  launcher->build(parent, std::move(close));
  return launcher->grid;
}

std::vector<Launcher::Entry> Launcher::entries() const {
  std::vector<Entry> all;
  for (const AppDescriptor& descriptor : AppRegistration::all()) {
    if (descriptor.order >= 0) all.push_back({descriptor.id, descriptor.icon, descriptor.name});
  }
  // Scripts that the user has put among the applications.
  for (const ScriptApp& script : system.scripts->apps()) all.push_back({scriptPrefix + script.path, script.icon, script.name});
  return all;
}

void Launcher::build(lv_obj_t* parent, std::function<void()> close) {
  grid = ui::scrollColumn(parent);
  lv_obj_set_pos(grid, 0, layout::statusBarHeight);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  ui::fit(grid, [target = grid] {
    lv_obj_set_size(target, layout::width, layout::height - layout::statusBarHeight);
    lv_obj_set_style_pad_hor(target, (layout::width - layout::width / cellWidth * cellWidth) / 2, 0);
  });
  lv_obj_set_style_pad_top(grid, 14, 0);
  lv_obj_set_style_pad_row(grid, 8, 0);
  lv_obj_set_style_pad_column(grid, 0, 0);

  const std::vector<Entry> all = entries();
  std::vector<std::string> byDefault, chosen;
  for (const Entry& entry : all) byDefault.push_back(entry.key);
  JsonDocument stored(LargeJsonAllocator::instance());
  if (system.store.load(storeName, stored)) {
    for (const JsonVariantConst key : stored.as<JsonArrayConst>()) chosen.push_back(key | "");
  } else {
    system.shell.toast("Hold an icon to move it");
    store({});  // Says so only once.
  }
  for (const std::string& key : arranged(byDefault, chosen)) {
    const Entry& entry = *std::find_if(all.begin(), all.end(), [&key](const Entry& item) { return item.key == key; });
    lv_obj_t* cell = addTile(grid, entry);
    lv_obj_set_style_opa(cell, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_add_flag(cell, LV_OBJ_FLAG_CLICKABLE);
    const auto self = shared_from_this();
    ui::on(cell, LV_EVENT_PRESSED, [self](lv_event_t*) { self->ignoresClick = false; });
    ui::on(cell, LV_EVENT_CLICKED, [self, key](lv_event_t*) {
      if (!self->ignoresClick) self->start(key);
    });
    ui::on(cell, LV_EVENT_LONG_PRESSED, [self, cell](lv_event_t*) { self->pickUp(cell); });
    ui::on(cell, LV_EVENT_PRESSING, [self](lv_event_t*) { self->drag(); });
    for (const lv_event_code_t code : {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
      ui::on(cell, code, [self](lv_event_t*) { self->drop(); });
    }
    cells.push_back({cell, entry});
  }
  // Pulling down at the top returns to the watch face.
  ui::on(grid, LV_EVENT_SCROLL, [target = grid, close = std::move(close), self = shared_from_this()](lv_event_t*) {
    if (!self->moving && lv_obj_get_scroll_y(target) < -70 && lv_indev_active()) {
      lv_indev_wait_release(lv_indev_active());
      close();
    }
  });
}

lv_obj_t* Launcher::addTile(lv_obj_t* parent, const Entry& entry) {
  lv_obj_t* cell = ui::column(parent, 6);
  lv_obj_set_size(cell, cellWidth, cellHeight);
  lv_obj_set_flex_align(cell, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_t* tile = ui::box(cell);
  lv_obj_set_size(tile, 84, 84);
  lv_obj_set_style_radius(tile, 26, 0);
  lv_obj_set_style_bg_color(tile, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(tile, 1, 0);
  lv_obj_set_style_border_color(tile, color(colors::outline), 0);
  lv_obj_center(ui::accentLabel(tile, entry.icon, fonts::iconLarge));
  lv_obj_t* caption = ui::label(cell, entry.name, fonts::caption);
  lv_label_set_long_mode(caption, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_max_width(caption, cellWidth - 6, 0);
  lv_obj_set_height(caption, lv_font_get_line_height(fonts::caption));
  return cell;
}

void Launcher::start(const std::string& key) {
  if (!key.starts_with(scriptPrefix)) return system.apps.open(key);
  LaunchArguments arguments;
  arguments.path = key.substr(scriptPrefix.size());
  arguments.text = "app";
  system.apps.open("scripts", arguments);
}

// ---- Moving an icon ----

void Launcher::pickUp(lv_obj_t* cell) {
  const auto entry = std::find_if(cells.begin(), cells.end(), [cell](const auto& item) { return item.first == cell; });
  if (moving || entry == cells.end()) return;
  moving = cell;
  hasMoved = false;
  ignoresClick = true;
  pickedAt = fingerAt();
  lv_obj_remove_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
  lv_area_t area;
  lv_obj_get_coords(cell, &area);
  lv_obj_set_style_opa(cell, LV_OPA_TRANSP, 0);
  copy = addTile(lv_obj_get_parent(grid), entry->second);
  lv_obj_set_pos(copy, area.x1, area.y1 - 8);
  lv_obj_t* tile = lv_obj_get_child(copy, 0);
  lv_obj_set_style_bg_color(tile, color(colors::raised), 0);
  lv_obj_set_style_border_color(tile, Theme::instance().accent(), 0);
  lv_obj_set_style_border_width(tile, 3, 0);
}

void Launcher::drag() {
  if (!moving) return;
  const lv_point_t finger = fingerAt();
  if (!hasMoved && std::abs(finger.x - pickedAt.x) + std::abs(finger.y - pickedAt.y) < 14) return;
  hasMoved = true;
  lv_obj_set_pos(copy, finger.x - cellWidth / 2, finger.y - cellHeight / 2 - 10);
  lv_area_t area;
  lv_obj_get_coords(grid, &area);
  const int above = area.y1 + edge - finger.y, below = finger.y - (area.y2 - edge);
  if (above > 0 && lv_obj_get_scroll_y(grid) > 0) lv_obj_scroll_by(grid, 0, std::min({above / 4 + 2, fastestScroll, static_cast<int>(lv_obj_get_scroll_y(grid))}), LV_ANIM_OFF);
  if (below > 0 && lv_obj_get_scroll_bottom(grid) > 0) lv_obj_scroll_by(grid, 0, -std::min({below / 4 + 2, fastestScroll, static_cast<int>(lv_obj_get_scroll_bottom(grid))}), LV_ANIM_OFF);
  const int index = indexUnder(finger);
  if (index >= 0 && index != lv_obj_get_index(moving)) lv_obj_move_to_index(moving, index);
}

void Launcher::drop() {
  if (!moving) return;
  lv_obj_t* cell = moving;
  moving = nullptr;
  lv_obj_delete(copy);
  copy = nullptr;
  lv_obj_set_style_opa(cell, LV_OPA_COVER, 0);
  lv_obj_add_flag(grid, LV_OBJ_FLAG_SCROLLABLE);
  if (hasMoved) {
    save();
  } else {
    offerPlaces(cell);
  }
}

int Launcher::indexUnder(lv_point_t point) const {
  for (const auto& [cell, entry] : cells) {
    (void)entry;
    lv_area_t area;
    lv_obj_get_coords(cell, &area);
    if (point.x >= area.x1 && point.x <= area.x2 && point.y >= area.y1 && point.y <= area.y2) return lv_obj_get_index(cell);
  }
  return -1;
}

// For everyone who would rather not drag.
void Launcher::offerPlaces(lv_obj_t* cell) {
  const auto entry = std::find_if(cells.begin(), cells.end(), [cell](const auto& item) { return item.first == cell; });
  const auto self = shared_from_this();
  const int last = static_cast<int>(cells.size()) - 1, index = lv_obj_get_index(cell);
  ui::dialogs::ChooseOptions options;
  options.text = "Hold an icon and drag it to any place, or choose one here.";
  ui::dialogs::choose(entry->second.name,
                      {{icons::arrowUp, "To the beginning", [self, cell] { self->moveTo(cell, 0); }},
                       {icons::arrowLeft, "One place back", [self, cell, index] { self->moveTo(cell, std::max(0, index - 1)); }},
                       {icons::arrowRight, "One place on", [self, cell, index, last] { self->moveTo(cell, std::min(last, index + 1)); }},
                       {icons::arrowDown, "To the end", [self, cell, last] { self->moveTo(cell, last); }},
                       {icons::restart, "Original order of all", [self] {
                          if (!lv_obj_is_valid(self->grid)) return;
                          int place = 0;
                          for (const Entry& item : self->entries()) {
                            for (const auto& [other, shown] : self->cells) {
                              if (shown.key == item.key) lv_obj_move_to_index(other, place++);
                            }
                          }
                          self->store({});
                        }}},
                      options);
}

void Launcher::moveTo(lv_obj_t* cell, int index) {
  if (!lv_obj_is_valid(grid)) return;
  lv_obj_move_to_index(cell, index);
  lv_obj_update_layout(grid);
  lv_obj_scroll_to_view(cell, LV_ANIM_ON);
  save();
}

void Launcher::save() {
  std::vector<std::string> order(cells.size());
  for (const auto& [cell, entry] : cells) order[static_cast<size_t>(lv_obj_get_index(cell))] = entry.key;
  store(order);
}

void Launcher::store(const std::vector<std::string>& order) {
  JsonDocument document(LargeJsonAllocator::instance());
  document.to<JsonArray>();
  for (const std::string& key : order) document.add(key);
  system.store.save(storeName, document);
}

}  // namespace cyborg
