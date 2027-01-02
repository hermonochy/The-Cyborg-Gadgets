// Adds a line to a file on the server every ten minutes, and sleeps in between. A gadget without a card of its own can
// so keep measurements for years.

#include <CyborgServerClient.h>

constexpr uint32_t pairingCode = 0;  // Needed for the first time only.
constexpr uint64_t betweenUs = 10ULL * 60 * 1000000;

RTC_DATA_ATTR char waiting[1024];  // Lines that could not be delivered yet. Survives deep sleep.

void setup() {
  char line[64];
  const int length = snprintf(line, sizeof(line), "%lld;%d\n", static_cast<long long>(time(nullptr)), analogRead(0));
  if (strlen(waiting) + length < sizeof(waiting)) strcat(waiting, line);

  cyborg::NimbleLink radio;
  cyborg::ServerClient server(radio);
  cyborg::ConnectOptions options;
  options.gadgetName = "Logger";
  options.pairingCode = pairingCode;
  if (server.connect(options) == cyborg::Status::Ok) {
    cyborg::ServerTime now;
    if (server.getTime(now) == cyborg::Status::Ok) {
      const timeval value{static_cast<time_t>(now.utcUs / 1000000), 0};
      settimeofday(&value, nullptr);
    }
    if (server.appendFile("/Logs/measurements.csv", waiting, strlen(waiting), cyborg::makeFolders) == cyborg::Status::Ok) waiting[0] = '\0';
    server.disconnect();
  }
  radio.end();
  esp_deep_sleep(betweenUs);
}

void loop() {}
