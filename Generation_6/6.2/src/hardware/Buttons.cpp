#include "Buttons.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "../config/Board.h"

namespace cyborg {

namespace {

constexpr uint64_t samplePeriodUs = 10000;
constexpr ButtonId buttonIds[] = {ButtonId::Boot, ButtonId::Power};

}  // namespace

bool Buttons::isDown(ButtonId id) {
  return id == ButtonId::Boot ? digitalRead(board::bootButton) == LOW : digitalRead(board::powerButton) == HIGH;
}

bool Buttons::begin(Handler whenGesture, std::function<void()> whenPressed) {
  gesture = std::move(whenGesture);
  pressed = std::move(whenPressed);
  pinMode(board::bootButton, INPUT_PULLUP);
  pinMode(board::powerButton, INPUT);  // The board's own pull-up drives SYS_OUT.

  esp_timer_create_args_t arguments = {};
  arguments.callback = [](void* context) { static_cast<Buttons*>(context)->sample(); };
  arguments.arg = this;
  arguments.name = "buttons";
  if (esp_timer_create(&arguments, &timer) != ESP_OK) return false;
  attachInterruptArg(board::bootButton, handleEdge, this, CHANGE);
  attachInterruptArg(board::powerButton, handleEdge, this, CHANGE);
  return true;
}

void IRAM_ATTR Buttons::handleEdge(void* context) {
  auto* buttons = static_cast<Buttons*>(context);
  if (buttons->sampling) return;
  buttons->sampling = true;
  esp_timer_start_periodic(buttons->timer, samplePeriodUs);
}

void Buttons::sample() {
  LockGuard guard(mutex);
  bool idle = true;
  for (const ButtonId id : buttonIds) {
    ButtonRecognizer& recognizer = recognizers[static_cast<int>(id)];
    const bool wasIdle = recognizer.isIdle();
    const bool down = isDown(id);
    const ButtonGesture result = recognizer.sample(down, uptimeMs());
    if (wasIdle && down && pressed) pressed();
    if (result != ButtonGesture::None && gesture) gesture(id, result);
    idle = idle && recognizer.isIdle();
  }
  if (idle) {
    esp_timer_stop(timer);
    sampling = false;
  }
}

void Buttons::swallowCurrentPress() {
  LockGuard guard(mutex);
  for (const ButtonId id : buttonIds) {
    if (isDown(id)) recognizers[static_cast<int>(id)].swallowCurrentPress();
  }
}

}  // namespace cyborg
