#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "RadioAddress.h"

namespace cyborg {

struct BleDevice {
  std::string address;
  std::string name;
  int8_t signal = -127;
  uint8_t addressType = 0;
  bool isCyborgGadget = false;  // Advertises the Cyborg Link service.
};

// Bluetooth Low Energy in both roles. Every gadget offers the Cyborg Link service: one characteristic to
// write messages to and one that notifies replies. Callbacks run on Bluetooth tasks; connect() blocks.
class BleRadio {
 public:
  static constexpr const char* linkService = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000001";
  static constexpr const char* linkInput = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000002";
  static constexpr const char* linkOutput = "7c0f5e10-3b1d-4c6e-9a52-c1b06e000003";
  static constexpr size_t longestMessage = 180;

  struct Handlers {
    std::function<void(const BleDevice&)> deviceFound;
    std::function<void()> scanFinished;
    std::function<void()> linkChanged;
    std::function<void(std::vector<uint8_t>)> messageReceived;
  };

  BleRadio();
  ~BleRadio();

  void begin(Handlers eventHandlers);
  bool on();
  void off();
  // Whether others can find this watch, by the given name. It says nothing on its own while they cannot.
  void setVisible(bool isVisible, const std::string& deviceName);
  // Signs from now on with this address. Not possible while linked.
  bool useAddress(const RadioAddress& address);
  bool startScan(uint32_t seconds);
  void stopScan();
  bool connect(const std::string& address, uint8_t addressType);
  void disconnect();
  bool isLinked() const;           // As a client or with a gadget that connected to this watch.
  bool hasRemoteLinkService() const;
  bool send(const uint8_t* data, size_t length);

 private:
  struct Stack;
  std::unique_ptr<Stack> stack;
};

}  // namespace cyborg
