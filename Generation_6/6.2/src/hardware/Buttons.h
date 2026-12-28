#pragma once

#include <functional>

#include "../core/Rtos.h"
#include "ButtonRecognizer.h"

struct esp_timer;

namespace cyborg {

// The BOOT and PWR side buttons. Edges start a sampling timer that stops again once both are idle.
class Buttons {
 public:
  using Handler = std::function<void(ButtonId, ButtonGesture)>;

  bool begin(Handler whenGesture, std::function<void()> whenPressed);
  void swallowCurrentPress();
  static bool isDown(ButtonId id);

 private:
  static void handleEdge(void* context);
  void sample();

  Handler gesture;
  std::function<void()> pressed;
  ButtonRecognizer recognizers[2];
  esp_timer* timer = nullptr;
  Mutex mutex;
  volatile bool sampling = false;
};

}  // namespace cyborg
