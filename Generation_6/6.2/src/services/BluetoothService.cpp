#include "BluetoothService.h"

#include <algorithm>
#include <memory>
#include <utility>

namespace cyborg {

namespace {

constexpr size_t maximumDevices = 40;
constexpr size_t maximumWaitingMessages = 32;

}  // namespace

void BluetoothService::begin() {
  BleRadio::Handlers handlers;
  handlers.deviceFound = [this](const BleDevice& device) { loop.post([this, device] { addDevice(device); }); };
  handlers.scanFinished = [this] {
    loop.post([this] {
      scanning = false;
      events.post({EventType::BluetoothChanged});
    });
  };
  handlers.linkChanged = [this] {
    loop.post([this] {
      if (!radio.isLinked()) peer.clear();
      events.post({EventType::BluetoothChanged});
    });
  };
  handlers.messageReceived = [this](std::vector<uint8_t> message) {
    loop.post([this, received = std::move(message)]() mutable {
      if (inbox.size() >= maximumWaitingMessages) inbox.pop_front();
      inbox.push_back(std::move(received));
      events.post({EventType::BluetoothMessage});
    });
  };
  radio.begin(std::move(handlers));
  if (isEnabled()) turnOn();
}

void BluetoothService::setEnabled(bool enabled) {
  if (enabled == isEnabled()) return;
  settings.change([enabled](SystemSettings& s) { s.bluetoothEnabled = enabled; });
  suspended = false;
  if (enabled) {
    turnOn();
  } else {
    turnOff();
  }
}

void BluetoothService::turnOn() {
  auto started = std::make_shared<bool>(false);
  jobs.submit([this, started, name = settings.get().deviceName] { *started = radio.on(name); },
              [this, started] {
                ready = *started;
                events.post({EventType::BluetoothChanged});
              });
}

void BluetoothService::turnOff() {
  ready = scanning = connecting = false;
  found.clear();
  peer.clear();
  jobs.submit([this] { radio.off(); });
  events.post({EventType::BluetoothChanged});
}

void BluetoothService::suspend() {
  if (!ready) return;
  suspended = true;
  turnOff();
}

void BluetoothService::resume() {
  if (!std::exchange(suspended, false)) return;
  if (isEnabled()) turnOn();
}

void BluetoothService::scan() {
  if (!ready || scanning) return;
  found.clear();
  scanning = true;
  jobs.submit([this] {
    if (!radio.startScan(scanSeconds)) loop.post([this] { scanning = false; });
  });
  events.post({EventType::BluetoothChanged});
}

void BluetoothService::addDevice(const BleDevice& device) {
  const auto known = std::find_if(found.begin(), found.end(), [&device](const BleDevice& item) { return item.address == device.address; });
  if (known != found.end()) {
    known->signal = device.signal;
    known->isCyborgGadget |= device.isCyborgGadget;
    if (!device.name.empty()) known->name = device.name;
  } else if (found.size() < maximumDevices) {
    found.push_back(device);
  }
  events.post({EventType::BluetoothDeviceFound});
}

void BluetoothService::connect(const BleDevice& device) {
  if (!ready || connecting) return;
  connecting = true;
  peer = device.name.empty() ? device.address : device.name;
  auto linked = std::make_shared<bool>(false);
  jobs.submit(
      [this, linked, device] {
        radio.stopScan();
        *linked = radio.connect(device.address, device.addressType);
      },
      [this, linked] {
        connecting = scanning = false;
        if (!*linked) peer.clear();
        events.post({EventType::BluetoothChanged, *linked ? 1 : 0});
      });
  events.post({EventType::BluetoothChanged});
}

void BluetoothService::disconnect() {
  jobs.submit([this] { radio.disconnect(); });
}

bool BluetoothService::send(const std::vector<uint8_t>& message) {
  if (!isLinked() || message.empty() || message.size() > BleRadio::longestMessage) return false;
  jobs.submit([this, message] { radio.send(message.data(), message.size()); });
  return true;
}

bool BluetoothService::takeMessage(std::vector<uint8_t>& message) {
  if (inbox.empty()) return false;
  message = std::move(inbox.front());
  inbox.pop_front();
  return true;
}

}  // namespace cyborg
