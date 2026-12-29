#pragma once

#include <lvgl.h>

#include <functional>
#include <string>
#include <vector>

#include "../config/Icons.h"
#include "Theme.h"

// The building blocks every screen is made of.
namespace cyborg::ui {

using Action = std::function<void()>;

// Attaches a handler that is released together with the object. The handler may delete the object.
void on(lv_obj_t* object, lv_event_code_t code, std::function<void(lv_event_t*)> handler);
void onClick(lv_obj_t* object, Action action);

// Runs apply now and again each time the screen turns, for as long as the object exists. For whatever percentages
// and flexible layouts cannot express.
void fit(lv_obj_t* object, Action apply);
void applyFits();

lv_obj_t* box(lv_obj_t* parent);  // An invisible container that neither scrolls nor takes touches.
lv_obj_t* column(lv_obj_t* parent, int gap = layout::gap);
lv_obj_t* row(lv_obj_t* parent, int gap = layout::gap);
lv_obj_t* inlineRow(lv_obj_t* parent, int gap = layout::gap);  // As wide as what it holds.
lv_obj_t* card(lv_obj_t* parent);
lv_obj_t* scrollColumn(lv_obj_t* parent, int gap = layout::gap);  // Fills its parent and leaves room at the bottom.
void grow(lv_obj_t* object, int share = 1);

lv_obj_t* label(lv_obj_t* parent, const std::string& text, const lv_font_t* font = fonts::body, uint32_t textColor = colors::text);
lv_obj_t* accentLabel(lv_obj_t* parent, const std::string& text, const lv_font_t* font = fonts::body);
lv_obj_t* paragraph(lv_obj_t* parent, const std::string& text, const lv_font_t* font = fonts::body, uint32_t textColor = colors::muted);
lv_obj_t* sectionLabel(lv_obj_t* parent, const std::string& text);
void setText(lv_obj_t* target, const std::string& text);  // Redraws only when the text differs.
void setColor(lv_obj_t* target, uint32_t textColor);

enum class ButtonLook : uint8_t { Primary, Secondary, Quiet, Danger };
lv_obj_t* button(lv_obj_t* parent, const std::string& text, ButtonLook look, Action action, const char* icon = nullptr);
lv_obj_t* iconButton(lv_obj_t* parent, const char* icon, ButtonLook look, Action action, int size = layout::touchSize);
// The arrow at the top left of every page. It takes touches well beyond what it shows.
lv_obj_t* backButton(lv_obj_t* parent, Action action);
// The same arrow and its neighbours for pages that draw to the edges of the screen, half transparent.
lv_obj_t* floatingButton(lv_obj_t* parent, const char* icon, Action action);
lv_obj_t* floatingBackButton(lv_obj_t* parent, Action action);
void setButtonText(lv_obj_t* target, const std::string& text, const char* icon = nullptr);
void setEnabled(lv_obj_t* target, bool enabled);
void setLook(lv_obj_t* target, ButtonLook look);

struct ListRow {
  lv_obj_t* root = nullptr;
  lv_obj_t* icon = nullptr;
  lv_obj_t* title = nullptr;
  lv_obj_t* detail = nullptr;    // Second line; hidden while empty.
  lv_obj_t* trailing = nullptr;  // Value or chevron at the right edge.
};
ListRow listRow(lv_obj_t* parent, const char* icon, const std::string& title, const std::string& detail = "", Action action = nullptr,
                const std::string& trailing = "");
void setDetail(const ListRow& target, const std::string& detail);

lv_obj_t* toggleRow(lv_obj_t* parent, const char* icon, const std::string& title, bool value, std::function<void(bool)> whenChanged);
void setToggle(lv_obj_t* toggle, bool value);

struct SliderOptions {
  int lowest = 0;
  int highest = 100;
  int value = 0;
  const char* suffix = "";
  bool reportsWhileDragging = true;
};
lv_obj_t* sliderRow(lv_obj_t* parent, const char* icon, const std::string& title, const SliderOptions& options, std::function<void(int)> whenChanged);
lv_obj_t* slider(lv_obj_t* parent, int lowest, int highest, int value);

// Buttons side by side of which exactly one is chosen.
class Segments {
 public:
  Segments(lv_obj_t* parent, const std::vector<std::string>& names, int selected, std::function<void(int)> whenChosen);
  void select(int index);
  int selected() const { return current; }
  lv_obj_t* root() const { return container; }

 private:
  lv_obj_t* container;
  std::vector<lv_obj_t*> buttons;
  int current;
};

lv_obj_t* divider(lv_obj_t* parent);
lv_obj_t* emptyState(lv_obj_t* parent, const char* icon, const std::string& title, const std::string& message);
lv_obj_t* busySpinner(lv_obj_t* parent, int size = 56);
lv_obj_t* roller(lv_obj_t* parent, const std::string& options, int selected, int width);

// Moves a freshly built view into place. Does nothing when animations are off.
void slideIn(lv_obj_t* object, int fromX, int fromY);

// Keeps lists of thousands of entries fast by moving a handful of row objects as the user scrolls.
class VirtualList {
 public:
  using Fill = std::function<void(const ListRow& target, size_t index)>;

  // fill runs each time a row is given a new entry. Handlers receive the entry's index.
  VirtualList(lv_obj_t* parent, Fill fill, std::function<void(size_t)> whenTapped, std::function<void(size_t)> whenHeld = nullptr);

  void setCount(size_t count);
  void refresh();  // Fills the visible rows again.
  int scrollPosition() const { return lv_obj_get_scroll_y(container); }
  void setScrollPosition(int position);
  void showIndex(size_t index);
  lv_obj_t* root() const { return container; }

 private:
  static constexpr int spacing = 8;
  static constexpr size_t unused = SIZE_MAX;

  struct Slot {
    ListRow row;
    size_t index = unused;
  };

  void arrange(bool refill);

  lv_obj_t* container;
  lv_obj_t* extent;
  Fill fillRow;
  std::vector<Slot> slots;
  size_t entryCount = 0;
};

}  // namespace cyborg::ui
