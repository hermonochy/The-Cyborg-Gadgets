#pragma once

#include <cstdint>

#include "../services/Settings.h"

namespace cyborg {

enum class PowerState : uint8_t {
  Startup = 0,
  Idle = 1,           // Awake and calling, because somebody was here a moment ago.
  Discovery = 2,      // A short window between two naps, or looking for networks and gadgets.
  Connected = 3,
  Processing = 4,
  Transferring = 5,
  Synchronising = 6,  // Online.
  LightSleep = 7,
  DeepSleep = 8,
  Maintenance = 9,    // Somebody has held the button.
  Updating = 10,
  Streaming = 11,     // Wi-Fi is on for sound or video.
};

const char* textOf(PowerState state);

// What is going on, gathered anew for each decision.
struct PowerFacts {
  int connections = 0;
  bool isProcessing = false;
  bool isTransferring = false;
  bool isUpdating = false;
  bool isStreaming = false;
  bool isWifiBusy = false;
  bool isOnline = false;
  bool isListening = false;
  bool isMaintenance = false;
  bool isUsbConnected = false;
  bool isButtonPressed = false;
  bool isOnTrial = false;       // A new firmware that has not proven itself yet.
  bool isMemoryLow = false;     // A fresh start would help.
  bool isWindowOpen = false;
  uint64_t quietMs = 0;         // Since a trusted gadget or the button was there.
  uint64_t dueInMs = UINT64_MAX;  // Until the next scheduled work.
};

struct PowerDecision {
  enum class Sleep : uint8_t { None, Light, Deep };
  PowerState state = PowerState::Idle;
  Sleep sleep = Sleep::None;
  uint64_t sleepMs = 0;
};

// Whether the server may sleep, how, and for how long. Contains nothing but the rules, so that a test can go through
// all of them.
PowerDecision decidePower(const PowerFacts& facts, const Config& config);

}  // namespace cyborg
