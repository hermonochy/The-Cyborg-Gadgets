#pragma once
// Knobs and observations for tests: the state of the pretend hardware.
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/hardware/BleRadio.h"
#include "../../src/hardware/HttpClient.h"
#include "../../src/hardware/Imu.h"
#include "../../src/hardware/PowerChip.h"
#include "../../src/hardware/SecureConnection.h"
#include "../../src/hardware/Touch.h"
#include "../../src/hardware/WifiRadio.h"

namespace host {

// The other end of a secure connection. Answers at once, on the task that talks to it.
class SecurePeer {
 public:
  virtual ~SecurePeer() = default;
  virtual std::string greeting() { return ""; }
  virtual std::string receive(std::string_view bytes) = 0;
  std::atomic<bool> hasLeft{false};
};

struct State {
  int64_t clockOffsetUs = 0;      // Added to the monotonic clock.
  int64_t utcOffsetSeconds = 0;   // Added to the system clock.
  bool cardInserted = true;
  std::string root = "/tmp/cyborg";
  cyborg::BatteryReading battery;
  bool touching = false;
  cyborg::TouchPoint touch;
  std::vector<uint16_t> screen;
  int framesShown = 0;                // Pushed by games past the interface library.
  int brightness = 0;
  bool displayAsleep = false;
  std::atomic<int> audioFrames{0};
  std::atomic<bool> audioRunning{false};
  std::atomic<float> soundAround{440};  // What the microphones hear, in hertz.
  bool captureAudio = false;
  bool fastAudio = false;
  std::vector<int16_t> heard;
  int vibrations = 0;
  cyborg::Vector3 acceleration{0, 0, -1};
  std::vector<cyborg::WifiNetwork> networks;
  std::string wifiPassword;
  bool wifiAnswers = true;            // False: joining a network leads to no event at all.
  bool networkTimeAnswers = true;
  struct WifiJoin {
    std::string name;
    cyborg::RadioAddress address;
    bool hadSeenIt;
  };
  std::vector<WifiJoin> wifiJoins;
  cyborg::RadioAddress wifiAddress;
  std::string wifiHostName;
  std::atomic<bool> wifiIsOn{false};
  bool scannedQuietly = false;
  bool wifiRefusesAddress = false;
  std::string bleName;                // While others can find the watch.
  cyborg::RadioAddress bleAddress;
  std::function<std::shared_ptr<SecurePeer>(const cyborg::SecureConnection::Target&, cyborg::WebError&)> secureServer;
  int radioCalls = 0;                 // Calls into the driver made from the interface task would show up as blocking.
  struct WebPage {
    std::string prefix;               // Matches the start of an address.
    int status = 200;
    std::string body;
    cyborg::WebError error = cyborg::WebError::None;
    int delayMs = 5;
    uint32_t retryAfterSeconds = 0;
    cyborg::HttpHeaders headers = {};
  };
  std::vector<WebPage> web;           // Searched from the back, so that later pages replace earlier ones.
  std::function<bool(const cyborg::HttpRequest&, WebPage&)> webServer;  // Asked first. Runs on web tasks.
  std::vector<std::string> webRequests;
  std::vector<cyborg::HttpRequest> webDetails;
  std::vector<cyborg::BleDevice> gadgets;
  int lightSleeps = 0;
};
State& state();
void dropWifi();  // The access point disappears.

}  // namespace host
