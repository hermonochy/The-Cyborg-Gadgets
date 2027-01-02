#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace cyborg {

struct PeerAddress {
  uint8_t type = 0;
  std::array<uint8_t, 6> bytes{};  // Lowest first, as the radio has them.
  bool operator==(const PeerAddress&) const = default;
  std::string text() const;
};

struct LinkSecurity {
  bool isEncrypted = false;
  bool isAuthenticated = false;  // The code was entered, and nobody stood in between.
  bool isBonded = false;
  PeerAddress peer;  // The lasting address, also of a gadget that changes the one it shows.
};

struct NearbyGadget {
  PeerAddress address;
  std::string name;
  int8_t signal = -127;  // dBm
  bool isSeekingServer = false;
};

struct Advertisement {
  std::string name;
  uint8_t flags = 0;  // See docs/PROTOCOL.md.
  uint32_t shortId = 0;
  uint16_t intervalMs = 100;
  bool operator==(const Advertisement&) const = default;
};

enum class LinkPace : uint8_t { Relaxed, Fast };

class TrustedGadgets;  // Keeps the keys.

// The Bluetooth stack of the ESP32-C3, used as a peripheral that others connect to. It also listens for gadgets that
// call for a server. Handlers run on the Bluetooth task and must be quick.
class BleRadio {
 public:
  static constexpr uint16_t noConnection = 0xFFFF;
  static constexpr int mostConnections = 3;  // Fixed in the libraries of the Arduino core.

  struct Handlers {
    std::function<bool(uint16_t connection)> connected;  // False turns the gadget away.
    std::function<void(uint16_t connection)> disconnected;
    std::function<void(uint16_t connection, const LinkSecurity& security)> secured;
    std::function<void(uint16_t connection, const uint8_t* frame, size_t length)> received;
    std::function<void(uint16_t connection)> pairingFailed;
    std::function<void(const NearbyGadget& gadget)> gadgetSeen;
    std::function<bool()> mayPair;
    std::function<uint32_t()> pairingCode;
    std::function<std::string()> info;  // What the open characteristic says.
    std::function<uint8_t(const LinkSecurity& security)> accessOf;
  };

  BleRadio();
  ~BleRadio();
  void begin(Handlers handlers, TrustedGadgets& trusted);
  bool on();
  void off();  // Ends all connections. The chip may sleep afterwards.
  bool isOn() const { return isRunning; }

  bool startAdvertising(const Advertisement& advertisement);
  void stopAdvertising();
  bool isAdvertising() const;
  bool startListening(uint32_t durationMs);  // For other gadgets.
  void stopListening();
  bool isListening() const;

  size_t longestFrame(uint16_t connection) const;
  bool send(uint16_t connection, const uint8_t* frame, size_t length);  // False when there is no room at the moment.
  void setPace(uint16_t connection, LinkPace pace);
  void disconnect(uint16_t connection);
  int8_t signalOf(uint16_t connection) const;
  int connections() const;  // Also those that have only just begun and are not reported yet.
  void endUnreported();      // Ends exactly those.

 private:
  struct Stack;
  std::unique_ptr<Stack> stack;
  bool isRunning = false;
};

}  // namespace cyborg
