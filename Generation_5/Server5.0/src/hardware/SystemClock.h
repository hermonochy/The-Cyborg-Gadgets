#pragma once

#include <cstdint>

// The chip's own clock. Awake it follows the crystal of the board. Asleep it follows an oscillator inside the chip, which
// is off by up to several percent, and it loses the time altogether without power.
namespace cyborg::systemclock {

int64_t nowUs();  // Since 1970 when it has been set, otherwise since power was connected. Runs on through deep sleep.
void set(int64_t utcUs);

}  // namespace cyborg::systemclock
