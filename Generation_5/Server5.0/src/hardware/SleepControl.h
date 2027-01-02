#pragma once

#include <cstdint>

namespace cyborg {

enum class WakeReason : uint8_t { PowerOn, Timer, Button, Restart, Crash, BrownOut };

namespace sleepcontrol {

WakeReason startReason();  // Why the program began.

// Both radios must be off. Returns when the time is over or the button is touched.
WakeReason lightSleep(uint64_t durationUs, bool buttonMayWake);
// The program starts anew afterwards.
[[noreturn]] void deepSleep(uint64_t durationUs, bool buttonMayWake);
[[noreturn]] void restart();

bool isUsbConnected();  // To a computer. A charger does not count.

}  // namespace sleepcontrol

}  // namespace cyborg
