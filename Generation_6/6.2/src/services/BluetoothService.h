#pragma once

#include <deque>
#include <string>
#include <vector>

#include "../core/EventBus.h"
#include "../core/JobRunner.h"
#include "../hardware/BleRadio.h"
#include "SettingsService.h"

namespace cyborg {

// Discovery, connection and messages between gadgets. Links are neither paired nor encrypted, so treat every
// received message as untrusted input.
class BluetoothService {
 public:
  static constexpr uint32_t scanSeconds = 8;

  BluetoothService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, SettingsService& settingsService)
      : loop(mainLoop), events(eventBus), jobs(jobRunner), settings(settingsService) {}

  void begin();

  void setEnabled(bool enabled);
  bool isEnabled() const { return settings.get().bluetoothEnabled; }
  bool isReady() const { return ready; }
  void scan();
  bool isScanning() const { return scanning; }
  const std::vector<BleDevice>& devices() const { return found; }

  void connect(const BleDevice& device);
  void disconnect();
  bool isConnecting() const { return connecting; }
  bool isLinked() const { return ready && radio.isLinked(); }
  const std::string& peerName() const { return peer; }
  bool send(const std::vector<uint8_t>& message);

  // Received messages wait here; EventType::BluetoothMessage announces each one.
  bool takeMessage(std::vector<uint8_t>& message);

  void suspend();
  void resume();

 private:
  void turnOn();
  void turnOff();
  void addDevice(const BleDevice& device);

  MainLoop& loop;
  EventBus& events;
  JobRunner& jobs;
  SettingsService& settings;
  BleRadio radio;
  std::vector<BleDevice> found;
  std::deque<std::vector<uint8_t>> inbox;
  std::string peer;
  bool ready = false;
  bool scanning = false;
  bool connecting = false;
  bool suspended = false;
};

}  // namespace cyborg
