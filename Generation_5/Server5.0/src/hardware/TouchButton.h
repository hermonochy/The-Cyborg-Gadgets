#pragma once

#include <cstdint>
#include <functional>

namespace cyborg {

// The raw input. power/ButtonReader makes presses of it.
class TouchButton {
 public:
  // changed is called in an interrupt. mayLearn: the power has just come on, and nobody touches the button.
  void begin(std::function<void()> changed, bool mayLearn);
  bool isPressed() const;
};

}  // namespace cyborg
