#pragma once

#include <lvgl.h>

#include <functional>
#include <memory>
#include <vector>

#include "PagePainter.h"
#include "WebTab.h"

namespace cyborg {

// Shows the page of a tab: one object that draws whatever part of the page is on the screen.
class PageView : public PageContent {
 public:
  enum class TargetKind : uint8_t { Nothing, Link, Control, Summary, Picture, Media };
  struct Target {
    TargetKind kind = TargetKind::Nothing;
    web::NodeId node = web::noNode;
    web::NodeId picture = web::noNode;  // Also set for a picture that is a link.
    web::NodeId under = web::noNode;    // What the finger is on, whatever it is, for scripts.
  };
  struct Handlers {
    std::function<void(const Target&)> tapped;   // Also for taps beside everything.
    std::function<void(const Target&)> held;
    std::function<void(int from, int to)> scrolled;
  };

  static constexpr int topSpace = 28;            // Keeps the first line clear of the rounded corners.

  PageView(lv_obj_t* parent, WebTab& shownTab, Handlers viewHandlers);

  void refresh();                                // After a new layout.
  void redraw() { lv_obj_invalidate(sheet); }
  void setBottomSpace(int pixels);
  void scrollTo(int top, bool isAnimated);
  int scrollTop() const { return lv_obj_get_scroll_y(container); }
  int pageHeight() const { return tab.layout() ? tab.layout()->height : 0; }
  lv_obj_t* root() const { return container; }

  size_t find(const std::string& words);         // How many there are.
  void showMatch(size_t number);
  void clearMatches();

  // What the reader has entered into the page's forms.
  std::string valueOf(web::NodeId control) const;
  void setValue(web::NodeId control, const std::string& value);
  bool isChecked(web::NodeId control) const;
  void toggle(web::NodeId control);
  void resetForm(web::NodeId form);

  Picture pictureOf(web::NodeId node) const override { return tab.pictures().pictureOf(node); }
  Control controlOf(web::NodeId node) const override;

 private:
  void draw(lv_event_t* event);
  Target targetAtFinger() const;
  void press(web::NodeId node);
  void noteScroll();

  WebTab& tab;
  Handlers handlers;
  lv_obj_t* container;
  lv_obj_t* sheet;
  int bottomSpace = 80;
  int lastTop = 0;
  bool isPlacing = false;
  web::NodeId pressed = web::noNode;
  Target heldTarget;
  std::vector<web::TextMatch> matches;
  size_t matchCount = 0;
  uint32_t currentMatch = 0;
};

}  // namespace cyborg
