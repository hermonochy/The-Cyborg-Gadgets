#include "WifiRadio.h"

#include <WiFi.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_wifi.h>

#include <algorithm>
#include <cstring>
#include <utility>

#include "../core/Log.h"
#include "../core/Rtos.h"

namespace cyborg {

namespace {

constexpr uint32_t driverWaitMs = 500;
constexpr uint32_t listenMs = 130;  // On each channel. Access points announce themselves every 102 ms.

template <typename Condition>
bool waitFor(Condition condition) {
  for (const uint32_t startedAtMs = uptimeMs(); !condition(); sleepMs(5)) {
    if (uptimeMs() - startedAtMs > driverWaitMs) return false;
  }
  return true;
}

WifiSecurity toSecurity(wifi_auth_mode_t mode) {
  switch (mode) {
    case WIFI_AUTH_OPEN:
      return WifiSecurity::Open;
    case WIFI_AUTH_WEP:
      return WifiSecurity::Wep;
    case WIFI_AUTH_WPA_PSK:
      return WifiSecurity::Wpa;
    case WIFI_AUTH_WPA2_PSK:
    case WIFI_AUTH_WPA_WPA2_PSK:
      return WifiSecurity::Wpa2;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:
      return WifiSecurity::Wpa3;
    case WIFI_AUTH_WPA2_ENTERPRISE:
      return WifiSecurity::Enterprise;
    default:
      return WifiSecurity::Other;
  }
}

bool isCredentialError(uint8_t reason) {
  return reason == WIFI_REASON_AUTH_FAIL || reason == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || reason == WIFI_REASON_HANDSHAKE_TIMEOUT;
}

bool isMissing(uint8_t reason) {
  return reason == WIFI_REASON_NO_AP_FOUND || reason == WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY ||
         reason == WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD || reason == WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD;
}

}  // namespace

const char* describe(WifiSecurity security) {
  switch (security) {
    case WifiSecurity::Open:
      return "Open";
    case WifiSecurity::Wep:
      return "WEP";
    case WifiSecurity::Wpa:
      return "WPA";
    case WifiSecurity::Wpa2:
      return "WPA2";
    case WifiSecurity::Wpa3:
      return "WPA3";
    case WifiSecurity::Enterprise:
      return "Enterprise";
    case WifiSecurity::Other:
      break;
  }
  return "Secured";
}

void WifiRadio::begin(Handler whenChanged) {
  handler = std::move(whenChanged);
  WiFi.persistent(false);  // Credentials are kept by WifiService only.
  WiFi.onEvent([this](arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
      case ARDUINO_EVENT_WIFI_SCAN_DONE:
        handler(WifiRadioEvent::ScanFinished);
        break;
      case ARDUINO_EVENT_WIFI_STA_GOT_IP:
        handler(WifiRadioEvent::Connected);
        break;
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
        const uint8_t reason = info.wifi_sta_disconnected.reason;
        // The driver also reports the disconnections this class asked for. Those are no news.
        if (reason == WIFI_REASON_ASSOC_LEAVE) break;
        handler(isCredentialError(reason) ? WifiRadioEvent::WrongPassword : isMissing(reason) ? WifiRadioEvent::NotFound : WifiRadioEvent::Disconnected);
        break;
      }
      case ARDUINO_EVENT_WIFI_STA_LOST_IP:
        handler(WifiRadioEvent::Disconnected);
        break;
      default:
        break;
    }
  });
}

bool WifiRadio::on(const WifiRadioOptions& wanted) {
  options = wanted;
  if (!options.hostName.empty()) WiFi.setHostname(options.hostName.c_str());
  if (!WiFi.mode(WIFI_STA)) return false;
  // Without a name of its own the library would send one made from the factory address.
  if (options.hostName.empty()) esp_netif_set_hostname(WiFi.STA.netif(), "");
  WiFi.setAutoReconnect(false);  // WifiService decides when and where to reconnect.
  applyPower();
  return takeAddress(options.address);
}

void WifiRadio::applyPower() const {
  WiFi.setTxPower(options.isGentle ? WIFI_POWER_8_5dBm : WIFI_POWER_15dBm);  // Full power adds current peaks but little range on a wrist.
  WiFi.setSleep(options.savesPower ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
}

bool WifiRadio::takeAddress(const RadioAddress& address) {
  uint8_t wanted[6], current[6] = {};
  std::memcpy(wanted, address.bytes.data(), sizeof(wanted));
  if (address.isFactory() && esp_read_mac(wanted, ESP_MAC_WIFI_STA) != ESP_OK) return false;
  const auto isInUse = [&] { return esp_wifi_get_mac(WIFI_IF_STA, current) == ESP_OK && std::memcmp(wanted, current, sizeof(wanted)) == 0; };
  if (isInUse()) return true;
  if (WiFi.scanComplete() == WIFI_SCAN_RUNNING) {
    esp_wifi_scan_stop();
    waitFor([] { return WiFi.scanComplete() != WIFI_SCAN_RUNNING; });
  }
  // The driver takes a new address only while the interface is stopped. Each step is reported by an event that others wait for.
  if (esp_wifi_stop() != ESP_OK) return false;
  waitFor([] { return !WiFi.STA.started(); });
  const esp_err_t taken = esp_wifi_set_mac(WIFI_IF_STA, wanted);
  if (esp_wifi_start() != ESP_OK) return false;
  waitFor([] { return WiFi.STA.started(); });
  applyPower();
  if (taken != ESP_OK) logWarning("wifi", "the driver refused the address: %s", esp_err_to_name(taken));
  return isInUse();
}

void WifiRadio::off() {
  WiFi.scanDelete();
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool WifiRadio::startScan(bool isQuiet) { return WiFi.scanNetworks(true, false, isQuiet, isQuiet ? listenMs : 300) != WIFI_SCAN_FAILED; }

std::vector<WifiNetwork> WifiRadio::takeScanResults() {
  std::vector<WifiNetwork> networks;
  const int16_t count = WiFi.scanComplete();
  for (int16_t index = 0; index < count; ++index) {
    WifiNetwork network{WiFi.SSID(index).c_str(), static_cast<int8_t>(WiFi.RSSI(index)), toSecurity(WiFi.encryptionType(index)),
                        static_cast<uint8_t>(WiFi.channel(index)), {}};
    if (const uint8_t* station = WiFi.BSSID(index)) std::copy_n(station, network.station.size(), network.station.begin());
    if (network.name.empty()) continue;
    const auto same = std::find_if(networks.begin(), networks.end(), [&network](const WifiNetwork& item) { return item.name == network.name; });
    if (same == networks.end()) {
      networks.push_back(std::move(network));
    } else if (network.signal > same->signal) {
      *same = std::move(network);
    }
  }
  if (count >= 0) WiFi.scanDelete();
  std::sort(networks.begin(), networks.end(), [](const WifiNetwork& a, const WifiNetwork& b) { return a.signal > b.signal; });
  return networks;
}

void WifiRadio::connect(const std::string& name, const std::string& password, const RadioAddress& address, const WifiNetwork* seen) {
  WiFi.scanDelete();  // Joining fails while a scan is running.
  WiFi.disconnect(false, false, 200);
  if (!takeAddress(address)) return handler(WifiRadioEvent::AddressRefused);
  WiFi.begin(name.c_str(), password.empty() ? nullptr : password.c_str(), seen ? seen->channel : 0, seen ? seen->station.data() : nullptr);
}

void WifiRadio::disconnect() { WiFi.disconnect(); }

WifiLinkInfo WifiRadio::linkInfo() const {
  WifiLinkInfo info;
  info.hardwareAddress = WiFi.macAddress().c_str();
  if (!WiFi.isConnected()) return info;
  info.name = WiFi.SSID().c_str();
  info.address = WiFi.localIP().toString().c_str();
  info.gateway = WiFi.gatewayIP().toString().c_str();
  info.subnet = WiFi.subnetMask().toString().c_str();
  info.dns = WiFi.dnsIP().toString().c_str();
  info.signal = static_cast<int8_t>(WiFi.RSSI());
  info.channel = static_cast<uint8_t>(WiFi.channel());
  return info;
}

}  // namespace cyborg
