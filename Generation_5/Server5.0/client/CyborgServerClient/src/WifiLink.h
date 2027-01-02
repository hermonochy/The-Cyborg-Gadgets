#pragma once

// Only programs that include this file carry the Wi-Fi library of the Arduino core with them.
#include <WiFi.h>

#include "TcpLink.h"

namespace cyborg {

// Joins the network that the server has opened for a stream. Other Wi-Fi of the program has to rest meanwhile.
class WifiLink : public TcpLink {
 public:
  uint32_t joinWithinMs = 15'000;

  bool join(const std::string& network, const std::string& password) override {
    if (WiFi.isConnected() && WiFi.SSID() == network.c_str()) return true;
    WiFi.persistent(false);  // It is gone after the last title.
    WiFi.mode(WIFI_STA);
    WiFi.begin(network.c_str(), password.c_str());
    for (const uint32_t startedAtMs = nowMs(); nowMs() - startedAtMs < joinWithinMs; delay(20)) {
      if (WiFi.isConnected()) return true;
    }
    leave();
    return false;
  }

  void leave() {
    close();
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  }
};

}  // namespace cyborg
