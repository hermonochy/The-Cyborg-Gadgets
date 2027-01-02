#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace cyborg {

// Why a connection did not come about, as well as the access point lets one tell.
enum class WifiTrouble : uint8_t {
  None = 0,
  NotFound = 1,            // The network is out of reach.
  WrongPassword = 2,
  AuthenticationFailed = 3,
  AssociationTimeout = 4,
  NoAddress = 5,           // The network gives out no IP address.
  LinkLost = 6,
  AccessRefused = 7,       // Full, or this device is not admitted.
  NoInternet = 8,          // Perhaps behind a sign-in page.
  DriverFailed = 9,
};

const char* textOf(WifiTrouble trouble);

struct WifiNetwork {
  std::string name;
  int8_t signal = -127;  // dBm
  uint8_t channel = 0;
  bool isOpen = false;
  std::array<uint8_t, 6> station{};  // The strongest access point with this name.
};

// A hardware address. All zero stands for the one from the factory.
using RadioAddress = std::array<uint8_t, 6>;
bool isRandomAddress(const RadioAddress& address);  // Locally administered, and of one device rather than a group.

class WifiRadio {
 public:
  enum class Event : uint8_t { ScanFinished, Associated, GotAddress, Failed };
  using Handler = std::function<void(Event, WifiTrouble)>;  // Called on the network task.

  void begin(Handler handler);
  bool on(const RadioAddress& address);  // Refuses rather than show another address than the wanted one.
  void off();
  bool isOn() const { return isRunning; }
  bool startScan();  // Only listens; the server calls out nobody's name.
  void stopScan();
  std::vector<WifiNetwork> takeScanResults();  // The strongest first, one entry for each name.
  // Joins with the address, or not at all. seen comes from a scan and may be null.
  bool join(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork* seen);
  void leave();
  // Opens a network of the server's own in place of whatever the radio did, and returns once others can see it.
  bool openNetwork(const std::string& name, const std::string& password, const RadioAddress& address);
  std::string addressText() const;  // Of this device in the network.
  int8_t signal() const;

 private:
  bool takeAddress(const RadioAddress& address);

  Handler handler;
  bool isRunning = false;
  bool isHost = false;
};

}  // namespace cyborg
