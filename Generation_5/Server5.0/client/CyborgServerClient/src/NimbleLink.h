#pragma once

#include <memory>

#include "ClientLink.h"

namespace cyborg {

// Bluetooth for ESP32-C3, S3, C6 and all others whose Arduino core (3.3 or later) comes with NimBLE. It starts the
// Bluetooth stack by itself, or shares it with a program that has started it already, for example with BLEDevice::init().
class NimbleLink : public ClientLink {
 public:
  explicit NimbleLink(size_t receiveBuffer = 7 * 1024);  // Enough for three answers of full length.
  ~NimbleLink() override;

  link::Status connect(const LinkOptions& options) override;
  void disconnect() override;
  bool isConnected() const override;
  size_t longestFrame() const override;
  bool send(const uint8_t* frame, size_t length) override;
  size_t receive(uint8_t* frame, size_t room, uint32_t longestWaitMs) override;
  uint32_t nowMs() const override;
  uint64_t nowUs() const override;

  int8_t signal() const;  // dBm, 0 without a connection.
  // Ends Bluetooth altogether, if this link has started it, and gives its memory back.
  void end();
  // Trusts no server any more. Needed when the server has forgotten this gadget.
  static void forgetServers();

 private:
  struct Radio;
  std::unique_ptr<Radio> radio;
};

}  // namespace cyborg
