#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "RadioAddress.h"

namespace cyborg {

enum class WifiSecurity : uint8_t { Open, Wep, Wpa, Wpa2, Wpa3, Enterprise, Other };

struct WifiNetwork {
  std::string name;
  int8_t signal = -127;  // dBm
  WifiSecurity security = WifiSecurity::Open;
  uint8_t channel = 0;
  std::array<uint8_t, 6> station{};  // Which of the access points with this name.
};

struct WifiLinkInfo {
  std::string name;
  std::string address;
  std::string gateway;
  std::string subnet;
  std::string dns;
  std::string hardwareAddress;
  int8_t signal = -127;
  uint8_t channel = 0;
};

enum class WifiRadioEvent : uint8_t { ScanFinished, Connected, Disconnected, WrongPassword, NotFound, AddressRefused };

struct WifiRadioOptions {
  std::string hostName;    // Told to the network. Empty to say nothing.
  RadioAddress address;    // Until a network is joined.
  bool savesPower = false;
  bool isGentle = false;   // Limits the transmission power, for a watch that restarted because its supply voltage collapsed.
};

// Thin wrapper over the ESP32 Wi-Fi driver. Any call may wait for the driver, so all of them except begin() belong on
// the radio task and never on the interface task. Events arrive on the network task.
class WifiRadio {
 public:
  using Handler = std::function<void(WifiRadioEvent)>;

  void begin(Handler whenChanged);
  bool on(const WifiRadioOptions& options);
  void off();
  // A quiet scan only listens. The other kind asks every access point in reach to answer, which is faster and heard by all.
  bool startScan(bool isQuiet);
  std::vector<WifiNetwork> takeScanResults();  // Strongest first, one entry per name.
  // Joins with the given address or, when the driver does not take it, not at all. seen comes from a scan, if there is one,
  // and spares the driver from calling out the name on every channel.
  void connect(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork* seen);
  void disconnect();
  WifiLinkInfo linkInfo() const;

 private:
  bool takeAddress(const RadioAddress& address);
  void applyPower() const;

  Handler handler;
  WifiRadioOptions options;
};

const char* describe(WifiSecurity security);

}  // namespace cyborg
