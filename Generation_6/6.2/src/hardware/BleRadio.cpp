#include "BleRadio.h"

#include <BLEDevice.h>

#include <algorithm>
#include <atomic>
#include <utility>

#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr uint32_t connectTimeoutMs = 8000;
constexpr const char* nameWhenHidden = "BLE";  // The stack insists on one. Only a linked gadget could read it.

std::vector<uint8_t> bytesOf(const String& text) { return {text.begin(), text.end()}; }

}  // namespace

struct BleRadio::Stack : BLEAdvertisedDeviceCallbacks, BLEServerCallbacks, BLEClientCallbacks, BLECharacteristicCallbacks {
  Handlers handlers;
  BLEServer* server = nullptr;
  BLECharacteristic* output = nullptr;
  BLEClient* client = nullptr;
  BLERemoteCharacteristic* remoteInput = nullptr;
  std::atomic<int> incomingLinks{0};
  std::atomic<bool> outgoingLink{false};
  std::atomic<bool> isVisible{false};
  static Stack* active;  // The library's scan and notify callbacks carry no context.

  void onResult(BLEAdvertisedDevice device) override {
    BleDevice result;
    result.address = device.getAddress().toString().c_str();
    result.name = device.haveName() ? device.getName().c_str() : "";
    result.signal = static_cast<int8_t>(device.getRSSI());
    result.addressType = device.getAddressType();
    result.isCyborgGadget = device.isAdvertisingService(BLEUUID(linkService));
    handlers.deviceFound(result);
  }

  void onConnect(BLEServer*) override {
    ++incomingLinks;
    handlers.linkChanged();
  }

  void onDisconnect(BLEServer*) override {
    --incomingLinks;
    if (isVisible) BLEDevice::startAdvertising();
    handlers.linkChanged();
  }

  void onConnect(BLEClient*) override {}

  void onDisconnect(BLEClient*) override {
    outgoingLink = false;
    remoteInput = nullptr;
    handlers.linkChanged();
  }

  void onWrite(BLECharacteristic* characteristic) override { handlers.messageReceived(bytesOf(characteristic->getValue())); }
};

BleRadio::Stack* BleRadio::Stack::active = nullptr;

BleRadio::BleRadio() : stack(std::make_unique<Stack>()) {}
BleRadio::~BleRadio() = default;

void BleRadio::begin(Handlers eventHandlers) {
  stack->handlers = std::move(eventHandlers);
  Stack::active = stack.get();
}

bool BleRadio::on() {
  if (!BLEDevice::init(nameWhenHidden)) {
    logError("ble", "stack did not start");
    return false;
  }
  stack->server = BLEDevice::createServer();
  stack->server->setCallbacks(stack.get());
  BLEService* service = stack->server->createService(linkService);
  BLECharacteristic* input = service->createCharacteristic(linkInput, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  input->setCallbacks(stack.get());
  stack->output = service->createCharacteristic(linkOutput, BLECharacteristic::PROPERTY_NOTIFY);
  service->start();
  return true;
}

void BleRadio::setVisible(bool isVisible, const std::string& deviceName) {
  if (!BLEDevice::getInitialized()) return;
  stack->isVisible = isVisible;
  BLEAdvertising* advertising = BLEDevice::getAdvertising();
  advertising->stop();
  ble_svc_gap_device_name_set(isVisible ? deviceName.c_str() : nameWhenHidden);
  if (!isVisible) return;
  advertising->reset();
  advertising->addServiceUUID(linkService);
  advertising->setScanResponse(true);
  advertising->setName(deviceName.c_str());
  BLEDevice::startAdvertising();
}

bool BleRadio::useAddress(const RadioAddress& address) {
  if (!BLEDevice::getInitialized() || isLinked()) return false;
  if (address.isFactory()) return BLEDevice::setOwnAddrType(BLE_OWN_ADDR_PUBLIC);
  // The controller refuses a new address while it advertises or searches.
  stopScan();
  if (stack->isVisible) BLEDevice::getAdvertising()->stop();
  uint8_t reversed[6];
  std::reverse_copy(address.bytes.begin(), address.bytes.end(), reversed);
  reversed[5] |= 0xC0;  // Marks it as random for this kind of radio.
  const bool isTaken = BLEDevice::setOwnAddr(reversed) && BLEDevice::setOwnAddrType(BLE_OWN_ADDR_RANDOM);
  if (stack->isVisible) BLEDevice::startAdvertising();
  return isTaken;
}

void BleRadio::off() {
  if (!BLEDevice::getInitialized()) return;
  stopScan();
  disconnect();
  BLEDevice::deinit(false);  // Keeps the controller's memory so that Bluetooth can be switched on again.
  stack->server = nullptr;
  stack->output = nullptr;
  stack->client = nullptr;
  stack->incomingLinks = 0;
  stack->outgoingLink = false;
  stack->isVisible = false;
}

bool BleRadio::startScan(uint32_t seconds) {
  BLEScan* scan = BLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(stack.get());
  scan->setActiveScan(true);
  scan->setInterval(100);
  scan->setWindow(60);
  return scan->start(seconds, [](BLEScanResults) {
    BLEDevice::getScan()->clearResults();
    Stack::active->handlers.scanFinished();
  });
}

void BleRadio::stopScan() {
  BLEScan* scan = BLEDevice::getScan();
  if (scan->isScanning()) scan->stop();
}

bool BleRadio::connect(const std::string& address, uint8_t addressType) {
  disconnect();
  if (!stack->client) {
    stack->client = BLEDevice::createClient();
    stack->client->setClientCallbacks(stack.get());
  }
  if (!stack->client->connect(BLEAddress(address.c_str(), addressType), addressType, connectTimeoutMs)) return false;
  stack->outgoingLink = true;
  if (BLERemoteService* service = stack->client->getService(linkService)) {
    stack->remoteInput = service->getCharacteristic(linkInput);
    BLERemoteCharacteristic* remoteOutput = service->getCharacteristic(linkOutput);
    if (remoteOutput && remoteOutput->canNotify()) {
      remoteOutput->registerForNotify([](BLERemoteCharacteristic*, uint8_t* data, size_t length, bool) {
        Stack::active->handlers.messageReceived({data, data + length});
      });
    }
  }
  return true;
}

void BleRadio::disconnect() {
  if (stack->client && stack->client->isConnected()) stack->client->disconnect();
  stack->remoteInput = nullptr;
}

bool BleRadio::isLinked() const { return stack->outgoingLink || stack->incomingLinks > 0; }

bool BleRadio::hasRemoteLinkService() const { return stack->remoteInput != nullptr; }

bool BleRadio::send(const uint8_t* data, size_t length) {
  if (length == 0 || length > longestMessage) return false;
  if (stack->remoteInput) {
    stack->remoteInput->writeValue(const_cast<uint8_t*>(data), length, false);
    return true;
  }
  if (stack->output && stack->incomingLinks > 0) {
    stack->output->setValue(const_cast<uint8_t*>(data), length);
    stack->output->notify();
    return true;
  }
  return false;
}

}  // namespace cyborg
