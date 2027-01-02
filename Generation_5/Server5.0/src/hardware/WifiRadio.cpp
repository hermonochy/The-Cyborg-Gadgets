#include "WifiRadio.h"

#include <WiFi.h>
#include <esp_mac.h>
#include <esp_wifi.h>

#include <algorithm>
#include <utility>

#include "../core/Log.h"
#include "../core/Platform.h"

namespace cyborg {

namespace {

constexpr uint32_t driverWaitMs = 500;
constexpr uint8_t mostGuests = 4;
constexpr uint32_t listenMs = 120;  // On each channel. Access points announce themselves every 102 ms.

template <typename Condition>
bool waitFor(Condition condition) {
  for (const uint32_t startedAtMs = uptimeMs(); !condition(); delay(5)) {
    if (uptimeMs() - startedAtMs > driverWaitMs) return false;
  }
  return true;
}

WifiTrouble toTrouble(uint8_t reason) {
  switch (reason) {
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD:
      return WifiTrouble::NotFound;
    // An access point never says that a password is wrong. It just does not go on with the handshake.
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
      return WifiTrouble::WrongPassword;
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_NOT_AUTHED:
    case WIFI_REASON_802_1X_AUTH_FAILED:
      return WifiTrouble::AuthenticationFailed;
    case WIFI_REASON_ASSOC_TOOMANY:
    case WIFI_REASON_ASSOC_FAIL:
    case WIFI_REASON_NOT_AUTHORIZED_THIS_LOCATION:
      return WifiTrouble::AccessRefused;
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_CONNECTION_FAIL:
    case WIFI_REASON_TIMEOUT:
      return WifiTrouble::AssociationTimeout;
    default:
      return WifiTrouble::LinkLost;
  }
}

}  // namespace

bool isRandomAddress(const RadioAddress& address) { return (address[0] & 3) == 2; }

void WifiRadio::begin(Handler eventHandler) {
  handler = std::move(eventHandler);
  WiFi.persistent(false);  // Networks are kept by SavedNetworks only.
  WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
      case ARDUINO_EVENT_WIFI_SCAN_DONE:
        return handler(Event::ScanFinished, WifiTrouble::None);
      case ARDUINO_EVENT_WIFI_STA_CONNECTED:
        return handler(Event::Associated, WifiTrouble::None);
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        return handler(Event::GotAddress, WifiTrouble::None);
      case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        return handler(Event::Failed, WifiTrouble::LinkLost);
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        const uint8_t reason = info.wifi_sta_disconnected.reason;
        if (reason != WIFI_REASON_ASSOC_LEAVE) handler(Event::Failed, toTrouble(reason));  // That one was the server itself.
        return;
      }
      default:
        return;
    }
  });
}

bool WifiRadio::on(const RadioAddress& address) {
  if (!WiFi.mode(WIFI_STA)) return false;
  esp_netif_set_hostname(WiFi.STA.netif(), "");  // Otherwise it would be made from the factory address.
  WiFi.setAutoReconnect(false);
  WiFi.setSleep(WIFI_PS_MIN_MODEM);  // Bluetooth needs the radio in between.
  WiFi.setTxPower(WIFI_POWER_15dBm);  // Small regulators on cheap boards do not bear more.
  isRunning = true;
  if (takeAddress(address)) return true;
  off();
  return false;
}

bool WifiRadio::takeAddress(const RadioAddress& address) {
  RadioAddress wanted = address, current{};
  const bool isFactory = std::all_of(address.begin(), address.end(), [](uint8_t byte) { return byte == 0; });
  if (isFactory && esp_read_mac(wanted.data(), ESP_MAC_WIFI_STA) != ESP_OK) return false;
  const auto isInUse = [&] { return esp_wifi_get_mac(WIFI_IF_STA, current.data()) == ESP_OK && current == wanted; };
  if (isInUse()) return true;
  // The driver takes a new address only while the interface is stopped, which it never is during a connection.
  if (esp_wifi_stop() != ESP_OK) return false;
  waitFor([] { return !WiFi.STA.started(); });
  const esp_err_t taken = esp_wifi_set_mac(WIFI_IF_STA, wanted.data());
  if (esp_wifi_start() != ESP_OK) return false;
  waitFor([] { return WiFi.STA.started(); });
  WiFi.setTxPower(WIFI_POWER_15dBm);
  if (taken != ESP_OK) logWarning("wifi", "the driver refused the address: %s", esp_err_to_name(taken));
  return isInUse();
}

bool WifiRadio::openNetwork(const std::string& name, const std::string& password, const RadioAddress& address) {
  off();
  if (!WiFi.mode(WIFI_STA)) return false;
  isRunning = isHost = true;
  // The driver is stopped while it changes sides. Otherwise it would call for a moment with the name and the address
  // that it has from the factory.
  const bool isStopped = esp_wifi_stop() == ESP_OK && waitFor([] { return !WiFi.STA.started(); });
  wifi_config_t config{};
  name.copy(reinterpret_cast<char*>(config.ap.ssid), sizeof(config.ap.ssid));
  config.ap.ssid_len = static_cast<uint8_t>(name.size());
  password.copy(reinterpret_cast<char*>(config.ap.password), sizeof(config.ap.password) - 1);
  uint8_t dice = 0;
  fillRandom(&dice, sizeof(dice));
  config.ap.channel = static_cast<uint8_t>(1 + 5 * (dice % 3));  // 1, 6 or 11. The others overlap with these.
  config.ap.authmode = WIFI_AUTH_WPA2_PSK;
  config.ap.pairwise_cipher = WIFI_CIPHER_TYPE_CCMP;
  config.ap.pmf_cfg.capable = true;
  config.ap.max_connection = mostGuests;
  config.ap.beacon_interval = 100;
  RadioAddress shown{};
  if (isStopped && WiFi.mode(WIFI_AP) && esp_wifi_set_mac(WIFI_IF_AP, address.data()) == ESP_OK && esp_wifi_set_config(WIFI_IF_AP, &config) == ESP_OK &&
      esp_wifi_start() == ESP_OK && waitFor([] { return WiFi.AP.started(); }) && esp_wifi_get_mac(WIFI_IF_AP, shown.data()) == ESP_OK && shown == address) {
    WiFi.setTxPower(WIFI_POWER_15dBm);
    return true;
  }
  off();
  return false;
}

void WifiRadio::off() {
  if (!isRunning) return;
  isRunning = false;
  WiFi.scanDelete();
  if (!std::exchange(isHost, false)) WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool WifiRadio::startScan() { return WiFi.scanNetworks(true, false, true, listenMs) != WIFI_SCAN_FAILED; }

void WifiRadio::stopScan() { esp_wifi_scan_stop(); }

std::vector<WifiNetwork> WifiRadio::takeScanResults() {
  std::vector<WifiNetwork> networks;
  const int16_t count = WiFi.scanComplete();
  for (int16_t index = 0; index < count; ++index) {
    WifiNetwork network;
    network.name = WiFi.SSID(index).c_str();
    network.signal = static_cast<int8_t>(WiFi.RSSI(index));
    network.channel = static_cast<uint8_t>(WiFi.channel(index));
    network.isOpen = WiFi.encryptionType(index) == WIFI_AUTH_OPEN;
    if (const uint8_t* station = WiFi.BSSID(index)) std::copy_n(station, network.station.size(), network.station.begin());
    if (network.name.empty()) continue;
    const auto same = std::find_if(networks.begin(), networks.end(), [&](const WifiNetwork& item) { return item.name == network.name; });
    if (same == networks.end()) {
      networks.push_back(std::move(network));
    } else if (network.signal > same->signal) {
      *same = std::move(network);
    }
  }
  WiFi.scanDelete();
  std::sort(networks.begin(), networks.end(), [](const WifiNetwork& a, const WifiNetwork& b) { return a.signal > b.signal; });
  return networks;
}

bool WifiRadio::join(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork* seen) {
  WiFi.disconnect(false, false, 200);
  if (!takeAddress(address)) return false;
  return WiFi.begin(name.c_str(), password.empty() ? nullptr : password.c_str(), seen ? seen->channel : 0, seen ? seen->station.data() : nullptr) != WL_CONNECT_FAILED;
}

void WifiRadio::leave() { WiFi.disconnect(); }
std::string WifiRadio::addressText() const { return (isHost ? WiFi.softAPIP() : WiFi.localIP()).toString().c_str(); }
int8_t WifiRadio::signal() const { return static_cast<int8_t>(WiFi.RSSI()); }

}  // namespace cyborg
