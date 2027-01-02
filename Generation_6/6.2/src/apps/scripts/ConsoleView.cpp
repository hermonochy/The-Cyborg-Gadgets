#include "ConsoleView.h"

#include <algorithm>

#include "../../ui/Widgets.h"

namespace cyborg {

namespace {
constexpr int sidePadding = 12;
const lv_font_t* const font = fonts::monoSmall;

size_t charactersFrom(const std::string& text, size_t start, int columns) {  // How many bytes fit into a row.
  size_t at = start;
  for (int column = 0; column < columns && at < text.size(); ++column) {
    ++at;
    while (at < text.size() && (static_cast<uint8_t>(text[at]) & 0xC0) == 0x80) ++at;
  }
  return at - start;
}
}  // namespace

ConsoleView::ConsoleView(lv_obj_t* parent) {
  lv_font_glyph_dsc_t glyph;
  lv_font_get_glyph_dsc(font, &glyph, '0', 0);
  columnWidth = glyph.adv_w;
  rowHeight = lv_font_get_line_height(font) + 1;
  container = ui::scrollColumn(parent, 0);
  lv_obj_set_layout(container, LV_LAYOUT_NONE);
  lv_obj_set_style_pad_all(container, 0, 0);
  sheet = ui::box(container);
  ui::on(sheet, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
}

void ConsoleView::show(const ScriptConsole& console) {
  if (console.revision() == revision) return;
  revision = console.revision();
  lines = console.lines();
  rearrange();
}

void ConsoleView::rearrange() {
  const bool wasAtEnd = lv_obj_get_scroll_bottom(container) < rowHeight * 3;
  const int width = std::max<int>(100, lv_obj_get_width(container)), columns = std::max(10, (width - 2 * sidePadding) / columnWidth);
  rows.clear();
  for (uint32_t index = 0; index < lines.size(); ++index) {
    const std::string& text = lines[index].text;
    size_t start = 0;
    do {
      const size_t length = charactersFrom(text, start, columns);
      rows.push_back({index, static_cast<uint16_t>(start), static_cast<uint16_t>(length)});
      start += length;
    } while (start < text.size());
  }
  lv_obj_set_size(sheet, width, static_cast<int>(rows.size()) * rowHeight + 12);
  lv_obj_update_layout(container);
  if (wasAtEnd && !lv_obj_is_scrolling(container)) lv_obj_scroll_to_y(container, std::max<int>(0, lv_obj_get_height(sheet) - lv_obj_get_height(container)), LV_ANIM_OFF);
  lv_obj_invalidate(sheet);
}

void ConsoleView::draw(lv_event_t* event) const {
  lv_layer_t* layer = lv_event_get_layer(event);
  lv_area_t area;
  lv_obj_get_coords(sheet, &area);
  const lv_area_t& clip = layer->_clip_area;
  const int first = std::max(0, static_cast<int>(clip.y1 - area.y1) / rowHeight), last = std::min(static_cast<int>(rows.size()) - 1, static_cast<int>(clip.y2 - area.y1) / rowHeight);
  lv_draw_label_dsc_t label;
  lv_draw_label_dsc_init(&label);
  label.font = font;
  label.text_local = true;
  label.flag = LV_TEXT_FLAG_EXPAND;
  for (int index = first; index <= last; ++index) {
    const Row& row = rows[static_cast<size_t>(index)];
    const ScriptConsole::Line& line = lines[row.line];
    if (row.length == 0) continue;
    const std::string part = line.text.substr(row.start, row.length);
    label.text = part.c_str();
    label.color = line.kind == ScriptConsole::Kind::Input ? Theme::instance().accent() : color(line.kind == ScriptConsole::Kind::Error ? colors::danger : line.kind == ScriptConsole::Kind::Notice ? colors::muted : colors::text);
    const lv_area_t spot = {area.x1 + sidePadding, area.y1 + index * rowHeight + 4, area.x2, area.y1 + (index + 1) * rowHeight + 4};
    lv_draw_label(layer, &label, &spot);
  }
}

}  // namespace cyborg
