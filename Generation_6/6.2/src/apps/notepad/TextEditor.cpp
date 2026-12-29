#include "TextEditor.h"

#include <algorithm>

#include "../../AppKit.h"

namespace cyborg {

namespace {

constexpr int sidePadding = 16;
constexpr int autoScrollEdge = 24;

void appendUtf8(std::string& text, uint32_t character) {
  if (character < 0x80) {
    text += static_cast<char>(character);
  } else if (character < 0x800) {
    text += {static_cast<char>(0xC0 | character >> 6), static_cast<char>(0x80 | (character & 0x3F))};
  } else if (character < 0x10000) {
    text += {static_cast<char>(0xE0 | character >> 12), static_cast<char>(0x80 | (character >> 6 & 0x3F)), static_cast<char>(0x80 | (character & 0x3F))};
  } else {
    text += {static_cast<char>(0xF0 | character >> 18), static_cast<char>(0x80 | (character >> 12 & 0x3F)), static_cast<char>(0x80 | (character >> 6 & 0x3F)),
             static_cast<char>(0x80 | (character & 0x3F))};
  }
}

}  // namespace

TextEditor::TextEditor(lv_obj_t* parent, TextDocument& edited, Handlers eventHandlers) : document(edited), handlers(std::move(eventHandlers)) {
  container = ui::scrollColumn(parent, 0);
  lv_obj_set_layout(container, LV_LAYOUT_NONE);
  lv_obj_set_style_pad_all(container, 0, 0);
  lv_obj_set_scroll_dir(container, LV_DIR_ALL);
  page = ui::box(container);
  lv_obj_add_flag(page, LV_OBJ_FLAG_CLICKABLE);
  ui::on(page, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
  for (const lv_event_code_t code : {LV_EVENT_SHORT_CLICKED, LV_EVENT_LONG_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(page, code, [this, code](lv_event_t*) { handleTouch(code); });
  }
}

void TextEditor::setStyle(const lv_font_t* textFont, bool wrapsLines) {
  font = textFont;
  wraps = wrapsLines;
  lv_font_glyph_dsc_t glyph;
  lv_font_get_glyph_dsc(font, &glyph, '0', 0);
  columnWidth = glyph.adv_w;
  rowHeight = lv_font_get_line_height(font) + 3;
  documentReplaced();
}

void TextEditor::documentReplaced() {
  const int width = lv_obj_get_width(container) > 100 ? lv_obj_get_width(container) : layout::width;
  rows.rebuild(document, wraps ? (width - 2 * sidePadding) / columnWidth : 0);
  cursor = std::min(cursor, document.size());
  anchor = std::min(anchor, document.size());
  refreshExtent();
}

void TextEditor::rewrap() {
  lv_obj_update_layout(container);
  documentReplaced();
  showCursor();
}

void TextEditor::resized() {
  lv_obj_update_layout(container);
  showCursor();
}

void TextEditor::refreshExtent() {
  const int width = wraps ? layout::width : std::max<int>(layout::width, rows.longestRow() * columnWidth + 2 * sidePadding);
  // Space below the last row keeps it clear of the rounded corners.
  lv_obj_set_size(page, width, static_cast<int>(rows.count()) * rowHeight + layout::bottomSpace);
  lv_obj_invalidate(page);
}

void TextEditor::setCursorVisible(bool visible) {
  cursorVisible = visible;
  lv_obj_invalidate(page);
}

// ---- Editing ----

void TextEditor::notify() {
  lv_obj_invalidate(page);
  if (handlers.changed) handlers.changed();
}

void TextEditor::replaceRange(size_t from, size_t to, const std::string& text) {
  if (isReadOnly) return;
  document.replace(from, to, text);
  rows.update(document, from, to - from, text.size());
  cursor = anchor = from + text.size();
  refreshExtent();
  showCursor();
  notify();
}

void TextEditor::insert(const std::string& text) { replaceRange(selectionStart(), std::max(anchor, cursor), text); }

void TextEditor::backspace() {
  if (hasSelection()) {
    replaceRange(selectionStart(), std::max(anchor, cursor), "");
  } else if (cursor > 0) {
    replaceRange(document.previous(cursor), cursor, "");
  }
}

void TextEditor::moveCursor(int step) { setCursor(step < 0 ? document.previous(cursor) : document.next(cursor)); }

void TextEditor::undo() {
  const size_t position = document.undo();
  if (position == TextDocument::npos) return;
  cursor = anchor = position;
  documentReplaced();
  showCursor();
  notify();
}

void TextEditor::redo() {
  const size_t position = document.redo();
  if (position == TextDocument::npos) return;
  cursor = anchor = position;
  documentReplaced();
  showCursor();
  notify();
}

std::string TextEditor::selectedText() const { return document.slice(selectionStart(), std::max(anchor, cursor)); }

void TextEditor::select(size_t from, size_t to) {
  anchor = from;
  cursor = std::min(to, document.size());
  showCursor();
  notify();
}

void TextEditor::clearSelection() {
  anchor = cursor;
  notify();
}

void TextEditor::setCursor(size_t position) {
  cursor = anchor = std::min(position, document.size());
  showCursor();
  notify();
}

void TextEditor::showCursor() {
  if (rows.count() == 0) return;
  const int top = static_cast<int>(rows.rowAt(cursor)) * rowHeight, left = rows.columnOf(document, cursor) * columnWidth;
  const int height = lv_obj_get_height(container), scrolled = lv_obj_get_scroll_y(container);
  if (top < scrolled || top + rowHeight > scrolled + height) lv_obj_scroll_to_y(container, std::max(0, top - (top < scrolled ? 0 : height - 2 * rowHeight)), LV_ANIM_OFF);
  if (wraps) return;
  const int scrolledX = lv_obj_get_scroll_x(container), width = lv_obj_get_width(container) - 2 * sidePadding;
  if (left < scrolledX || left > scrolledX + width) lv_obj_scroll_to_x(container, std::max(0, left - width / 2), LV_ANIM_OFF);
}

// ---- Touch ----

size_t TextEditor::positionAtFinger() const {
  lv_point_t point;
  lv_area_t area;
  lv_indev_get_point(lv_indev_active(), &point);
  lv_obj_get_coords(page, &area);
  const int row = std::clamp(static_cast<int>(point.y - area.y1) / rowHeight, 0, static_cast<int>(rows.count()) - 1);
  return rows.positionAt(document, static_cast<size_t>(row), std::max(0, static_cast<int>(point.x - area.x1 - sidePadding) + columnWidth / 2) / columnWidth);
}

void TextEditor::handleTouch(lv_event_code_t code) {
  switch (code) {
    case LV_EVENT_SHORT_CLICKED:
      setCursor(positionAtFinger());
      if (handlers.tapped) handlers.tapped();
      break;
    case LV_EVENT_LONG_PRESSED: {
      if (lv_indev_get_scroll_obj(lv_indev_active())) break;
      size_t from, to;
      document.wordAround(positionAtFinger(), from, to);
      select(from, to);
      // From here on the finger moves the end of the selection instead of the page.
      isDragging = true;
      lv_obj_remove_flag(container, LV_OBJ_FLAG_SCROLLABLE);
      break;
    }
    case LV_EVENT_PRESSING: {
      if (!isDragging) break;
      const size_t position = positionAtFinger();
      if (position != cursor && position != anchor) {
        cursor = position;
        notify();
      }
      lv_point_t point;
      lv_area_t area;
      lv_indev_get_point(lv_indev_active(), &point);
      lv_obj_get_coords(container, &area);
      if (point.y < area.y1 + autoScrollEdge) lv_obj_scroll_to_y(container, std::max(0, static_cast<int>(lv_obj_get_scroll_y(container)) - 8), LV_ANIM_OFF);
      if (point.y > area.y2 - autoScrollEdge) lv_obj_scroll_to_y(container, lv_obj_get_scroll_y(container) + std::min<int>(8, lv_obj_get_scroll_bottom(container)), LV_ANIM_OFF);
      break;
    }
    default:
      isDragging = false;
      lv_obj_add_flag(container, LV_OBJ_FLAG_SCROLLABLE);
      break;
  }
}

// ---- Drawing ----

void TextEditor::draw(lv_event_t* event) const {
  lv_layer_t* layer = lv_event_get_layer(event);
  lv_area_t area;
  lv_obj_get_coords(page, &area);
  const lv_area_t& clip = layer->_clip_area;
  const int first = std::max(0, static_cast<int>(clip.y1 - area.y1) / rowHeight);
  const int last = std::min(static_cast<int>(rows.count()) - 1, static_cast<int>(clip.y2 - area.y1) / rowHeight);
  const int firstColumn = std::max(0, static_cast<int>(clip.x1 - area.x1 - sidePadding) / columnWidth);
  const int lastColumn = static_cast<int>(clip.x2 - area.x1 - sidePadding) / columnWidth + 1;
  const size_t from = selectionStart(), to = std::max(anchor, cursor);

  lv_draw_label_dsc_t text;
  lv_draw_label_dsc_init(&text);
  text.font = font;
  text.color = color(colors::text);
  text.text_local = true;
  lv_draw_rect_dsc_t box;
  lv_draw_rect_dsc_init(&box);
  const lv_color_t accent = Theme::instance().accent();
  for (int row = first; row <= last; ++row) {
    const int top = area.y1 + row * rowHeight, left = area.x1 + sidePadding;
    const size_t start = rows.startOf(static_cast<size_t>(row)), end = rows.endOf(document, static_cast<size_t>(row));
    std::string line;
    int column = 0, selectedFrom = -1, selectedTo = 0;
    for (size_t position = start; position < end && column <= lastColumn; position = document.next(position)) {
      const uint32_t character = document.characterAt(position);
      const int width = TextRows::widthOf(character, column);
      if (position >= from && position < to) {
        if (selectedFrom < 0) selectedFrom = column;
        selectedTo = column + width;
      }
      if (column + width > firstColumn) {
        const bool isDrawable = character >= 0x20 && character != 0x7F && character != 0xFFFD && character != 0xFEFF;
        lv_font_glyph_dsc_t glyph;
        if (character == '\t') {
          line.append(static_cast<size_t>(width - std::max(0, firstColumn - column)), ' ');
        } else if (width > 0) {
          // One placeholder of the usual width keeps the columns aligned.
          appendUtf8(line, isDrawable && lv_font_get_glyph_dsc(font, &glyph, character, 0) && glyph.adv_w == columnWidth ? character : '?');
        }
      }
      column += width;
    }
    if (selectedFrom >= 0) {
      box.bg_color = accent;
      box.bg_opa = LV_OPA_40;
      const lv_area_t marked = {left + selectedFrom * columnWidth, top, left + selectedTo * columnWidth - 1, top + rowHeight - 1};
      lv_draw_rect(layer, &box, &marked);
    }
    if (!line.empty()) {
      text.text = line.c_str();
      const int x = left + firstColumn * columnWidth;
      const lv_area_t spot = {x, top + 1, x + static_cast<int>(line.size()) * columnWidth + 20, top + rowHeight};
      lv_draw_label(layer, &text, &spot);
    }
  }
  if (cursorVisible && !hasSelection()) {
    const int top = area.y1 + static_cast<int>(rows.rowAt(cursor)) * rowHeight;
    const int left = area.x1 + sidePadding + rows.columnOf(document, cursor) * columnWidth;
    box.bg_color = accent;
    box.bg_opa = LV_OPA_COVER;
    const lv_area_t bar = {left - 1, top, left + 1, top + rowHeight - 1};
    lv_draw_rect(layer, &box, &bar);
  }
}

}  // namespace cyborg
