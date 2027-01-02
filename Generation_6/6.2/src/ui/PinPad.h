#pragma once

#include <functional>
#include <string>

#include "Widgets.h"

namespace cyborg::ui {

// Fills its parent with ten digits, a line of text, and a dot for each digit typed.
class PinPad {
 public:
  PinPad(lv_obj_t* parent, const std::string& title, std::function<void(const std::string& pin)> whenEntered);

  void setMessage(const std::string& text, bool isProblem = false);
  void setEnabled(bool enabled);
  void clear();

 private:
  void press(const std::string& key);
  void showDots();

  std::function<void(const std::string&)> handler;
  std::string typed;
  lv_obj_t *message, *dots, *pad;
  bool isEnabled = true;
};

}  // namespace cyborg::ui
