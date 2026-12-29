#pragma once

#include "../framework/Game.h"

namespace cyborg {

// The buttons of a strategy game. They are described anew for every step, so that they always fit what is selected.
class CommandBar {
 public:
  struct Button {
    Box area;
    std::string text;
    uint16_t color = paint::white;
    int command = 0;
    bool isEnabled = true;
    const char* icon = nullptr;
  };

  void clear() { buttons.clear(); }
  void add(Button button) { buttons.push_back(std::move(button)); }

  // The command of the button that was tapped, 0 for none and -1 if the finger is elsewhere on the bar.
  int update(const GameTouch& touch) const {
    if (!touch.tapped) return 0;
    for (const Button& button : buttons) {
      if (button.area.contains(touch.start)) return button.isEnabled ? button.command : -1;
    }
    return 0;
  }
  bool contains(Vec2 point) const {
    return std::any_of(buttons.begin(), buttons.end(), [point](const Button& button) { return button.area.contains(point); });
  }

  void draw(Painter& painter) const {
    for (const Button& button : buttons) {
      const Box& area = button.area;
      const auto x = static_cast<int>(area.x), y = static_cast<int>(area.y), w = static_cast<int>(area.width), h = static_cast<int>(area.height);
      painter.fillRounded(x + 2, y + 2, w - 4, h - 4, 13, button.isEnabled ? rgb(0x1C2A38) : rgb(0x111A23));
      const uint16_t color = button.isEnabled ? button.color : paint::steel;
      if (button.icon) painter.text(x + (button.text.empty() ? w / 2 : 22), y + h / 2 - 13, button.icon, fonts::iconSmall, color, Align::Center);
      painter.text(button.icon ? x + 38 + (w - 44) / 2 : x + w / 2, y + h / 2 - 12, button.text, fonts::caption, color, Align::Center);
    }
  }

 private:
  std::vector<Button> buttons;
};

// How fast a strategy game runs: paused, normal, or faster. One button steps through the speeds.
class SimulationSpeed {
 public:
  void next() { index = (index + 1) % 4; }
  void pause() { index = 3; }
  int steps() const { return index == 3 ? 0 : 1 << index; }  // 1, 2, 4 or 0
  std::string label() const { return index == 3 ? "" : std::to_string(1 << index) + "x"; }
  const char* icon() const { return index == 3 ? icons::pause : nullptr; }
  void reset() { index = 0; }

 private:
  int index = 0;
};

inline std::string shortNumber(float value) { return value >= 10000 ? std::to_string(static_cast<int>(value / 1000)) + "k" : std::to_string(static_cast<int>(value)); }

}  // namespace cyborg
