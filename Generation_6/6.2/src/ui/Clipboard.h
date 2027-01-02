#pragma once

#include <string>

namespace cyborg::ui {

// Text that has been copied, shared by all applications until the watch restarts.
inline std::string& clipboard() {
  static std::string text;
  return text;
}

}  // namespace cyborg::ui
