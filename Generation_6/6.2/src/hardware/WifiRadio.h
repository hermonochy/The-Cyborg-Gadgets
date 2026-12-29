#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cyborg {

enum class WifiSecurity : uint8_t { Open, Wep, Wpa, Wpa2, Wpa3, Enterprise, Other };

struct WifiNetwork {
  std::string name;
  int8_t signal = -127;  // dBm
  WifiSecurity security = WifiSecurity::Open;
  uint8_t channel = 0;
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

enum class WifiRadioEvent : uint8_t { ScanFinished, Connected, Disconnected, WrongPassword, NotFound };

// Thin wrapper over the ESP32 Wi-Fi driver. Any call may wait for the driver, so all of them except begin() belong on
// the radio task and never on the interface task. Events arrive on the network task.
class WifiRadio {
 public:
  using Handler = std::function<void(WifiRadioEvent)>;

  void begin(Handler whenChanged);
  // gentle limits the transmission power, for a watch that restarted because its supply voltage collapsed.
  bool on(const std::string& hostName, bool savePower, bool gentle);
  void off();
  bool startScan();
  std::vector<WifiNetwork> takeScanResults();  // Strongest first, one entry per name.
  void connect(const std::string& name, const std::string& password);
  void disconnect();
  WifiLinkInfo linkInfo() const;

 private:
  Handler handler;
};

const char* describe(WifiSecurity security);

}  // namespace cyborg
