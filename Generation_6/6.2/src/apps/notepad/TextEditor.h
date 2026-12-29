#pragma once

#include <lvgl.h>

#include <functional>
#include <string>

#include "TextDocument.h"

namespace cyborg {

// Shows and edits a TextDocument. Only the rows on screen are drawn, so size matters little.
class TextEditor {
 public:
  struct Handlers {
    std::function<void()> changed;    // Text, cursor or selection.
    std::function<void()> tapped;
  };

  TextEditor(lv_obj_t* parent, TextDocument& edited, Handlers eventHandlers);

  void setStyle(const lv_font_t* textFont, bool wrapsLines);
  void setReadOnly(bool value) { isReadOnly = value; }
  void setCursorVisible(bool visible);
  void documentReplaced();  // After assigning new content.
  void resized();
  void rewrap();  // After the width has changed.

  void insert(const std::string& text);  // Replaces the selection.
  void backspace();
  void moveCursor(int step);
  void undo();
  void redo();

  bool hasSelection() const { return anchor != cursor; }
  std::string selectedText() const;
  void select(size_t from, size_t to);
  void selectAll() { select(0, document.size()); }
  void clearSelection();
  size_t cursorPosition() const { return cursor; }
  size_t selectionStart() const { return std::min(anchor, cursor); }
  void setCursor(size_t position);

  lv_obj_t* root() const { return container; }

 private:
  void replaceRange(size_t from, size_t to, const std::string& text);
  void refreshExtent();
  void showCursor();
  void draw(lv_event_t* event) const;
  size_t positionAtFinger() const;
  void handleTouch(lv_event_code_t code);
  void notify();

  TextDocument& document;
  Handlers handlers;
  TextRows rows;
  lv_obj_t* container;
  lv_obj_t* page;
  const lv_font_t* font = nullptr;
  int columnWidth = 1;
  int rowHeight = 1;
  bool wraps = true;
  bool isReadOnly = false;
  bool cursorVisible = false;
  bool isDragging = false;  // Extending the selection after a long press.
  size_t cursor = 0;
  size_t anchor = 0;
};

}  // namespace cyborg
