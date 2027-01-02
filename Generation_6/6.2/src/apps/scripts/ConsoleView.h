#pragma once

#include <lvgl.h>

#include <vector>

#include "../../scripting/ScriptConsole.h"

namespace cyborg {

// Shows a console in a small fixed-width font. One object draws the lines on the screen, however many there are.
class ConsoleView {
 public:
  explicit ConsoleView(lv_obj_t* parent);

  void show(const ScriptConsole& console);  // Keeps to the end unless the reader has scrolled up.
  void rearrange();                         // After a change of size.
  lv_obj_t* root() const { return container; }

 private:
  struct Row {
    uint32_t line;
    uint16_t start, length;  // In characters of the line's text, as bytes.
  };
  void draw(lv_event_t* event) const;

  lv_obj_t* container;
  lv_obj_t* sheet;
  std::vector<ScriptConsole::Line> lines;
  std::vector<Row> rows;
  uint32_t revision = UINT32_MAX;
  int rowHeight, columnWidth;
};

}  // namespace cyborg
