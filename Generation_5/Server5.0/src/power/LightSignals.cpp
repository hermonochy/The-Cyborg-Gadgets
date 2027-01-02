#include "LightSignals.h"

namespace cyborg {

namespace {

constexpr uint32_t onMs = 60, betweenMs = 180, waitingMs = 1'200;

}  // namespace

void LightSignals::setUsed(bool isWanted) {
  isUsed = isWanted;
  if (!isUsed) off();
}

void LightSignals::flash(int times) {
  if (!isUsed) return;
  remaining = times;
  if (timer == 0) step();
}

void LightSignals::setWaiting(bool isWanted) {
  isWaiting = isWanted && isUsed;
  if (isWaiting && timer == 0) step();
}

void LightSignals::off() {
  loop.cancel(timer);
  light.set(isOn = false);
  remaining = 0;
}

void LightSignals::step() {
  timer = 0;
  if (isOn) {
    light.set(isOn = false);
    if (remaining > 0) --remaining;
    if (remaining == 0 && !isWaiting) return;
    timer = loop.after(remaining > 0 ? betweenMs : waitingMs, [this] { step(); });
    return;
  }
  if (remaining == 0 && !isWaiting) return;
  light.set(isOn = true);
  timer = loop.after(onMs, [this] { step(); });
}

}  // namespace cyborg
