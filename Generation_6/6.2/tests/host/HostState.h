#pragma once
// Knobs and observations for tests: the state of the pretend hardware.
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

#include "../../src/hardware/BleRadio.h"
#include "../../src/hardware/Imu.h"
#include "../../src/hardware/PowerChip.h"
#include "../../src/hardware/Touch.h"
#include "../../src/hardware/WifiRadio.h"

namespace host {

struct State {
  int64_t clockOffsetUs = 0;      // Added to the monotonic clock.
  int64_t utcOffsetSeconds = 0;   // Added to the system clock.
  bool cardInserted = true;
  std::string root = "/tmp/cyborg";
  cyborg::BatteryReading battery;
  bool touching = false;
  cyborg::TouchPoint touch;
  std::vector<uint16_t> screen;
  int brightness = 0;
  bool displayAsleep = false;
  std::atomic<int> audioFrames{0};
  std::atomic<bool> audioRunning{false};
  bool captureAudio = false;
  bool fastAudio = false;
  std::vector<int16_t> heard;
  int vibrations = 0;
  cyborg::Vector3 acceleration{0, 0, -1};
  std::vector<cyborg::WifiNetwork> networks;
  std::string wifiPassword;
  std::vector<cyborg::BleDevice> gadgets;
  int lightSleeps = 0;
};
State& state();

}  // namespace host
