#include "WifiRadio.h"

#include <WiFi.h>

#include <algorithm>
#include <utility>

namespace cyborg {

namespace {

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
      case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        handler(isCredentialError(info.wifi_sta_disconnected.reason) ? WifiRadioEvent::WrongPassword : WifiRadioEvent::Disconnected);
        break;
      default:
        break;
    }
  });
}

bool WifiRadio::on(const std::string& hostName, bool savePower) {
  WiFi.setHostname(hostName.c_str());
  if (!WiFi.mode(WIFI_STA)) return false;
  WiFi.setAutoReconnect(false);  // WifiService decides when and where to reconnect.
  WiFi.setSleep(savePower ? WIFI_PS_MAX_MODEM : WIFI_PS_MIN_MODEM);
  return true;
}

void WifiRadio::off() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool WifiRadio::startScan() { return WiFi.scanNetworks(true, false) != WIFI_SCAN_FAILED; }

std::vector<WifiNetwork> WifiRadio::takeScanResults() {
  std::vector<WifiNetwork> networks;
  const int16_t count = WiFi.scanComplete();
  for (int16_t index = 0; index < count; ++index) {
    WifiNetwork network{WiFi.SSID(index).c_str(), static_cast<int8_t>(WiFi.RSSI(index)), toSecurity(WiFi.encryptionType(index)),
                        static_cast<uint8_t>(WiFi.channel(index))};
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

void WifiRadio::connect(const std::string& name, const std::string& password) {
  WiFi.begin(name.c_str(), password.empty() ? nullptr : password.c_str());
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
