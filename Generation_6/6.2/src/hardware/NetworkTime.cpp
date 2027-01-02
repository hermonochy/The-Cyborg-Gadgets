#include "NetworkTime.h"

#include <esp_sntp.h>

#include <utility>

namespace cyborg {

namespace {

// Run by volunteers, and a different one each time.
constexpr const char* servers[] = {"0.pool.ntp.org", "1.pool.ntp.org", "2.pool.ntp.org"};
std::function<void()> synchronised;

}  // namespace

void NetworkTime::start(std::function<void()> whenSynchronised) {
  stop();
  if (!synchronised) synchronised = std::move(whenSynchronised);  // Kept for good: the network task may be about to call it.
  // These functions hand their work to the network task themselves. Calling them from inside esp_netif_tcpip_exec()
  // takes the network stack's lock twice, which stops the calling task for good.
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  for (size_t index = 0; index < SNTP_MAX_SERVERS && index < sizeof(servers) / sizeof(servers[0]); ++index) {
    esp_sntp_setservername(index, servers[index]);
  }
  sntp_set_time_sync_notification_cb([](timeval*) {
    if (synchronised) synchronised();
  });
  esp_sntp_init();
}

void NetworkTime::stop() {
  if (esp_sntp_enabled()) esp_sntp_stop();
}

}  // namespace cyborg
