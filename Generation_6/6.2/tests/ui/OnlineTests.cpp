#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "../host/WebFixtures.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

void connect() {
  robot::start();
  host::state().networks = {{"Cafe", -52, WifiSecurity::Open, 6}};
  host::state().web.clear();
  host::state().webRequests.clear();
  robot::system().wifi.setEnabled(true);
  robot::system().wifi.connect("Cafe", "");
  CHECK(robot::waitFor([] { return robot::system().wifi.isConnected(); }));
}

void disconnect() {
  robot::system().wifi.setEnabled(false);
  robot::waitFor([] { return !robot::system().wifi.isConnected(); });
}

bool settle() {
  const bool settled = robot::waitFor([] { return !robot::system().web.isBusy() && !robot::system().fileJobs.isBusy(); }, 20000);
  robot::run(300);
  return settled;
}

size_t requestsTo(const std::string& part) {
  return static_cast<size_t>(std::count_if(host::state().webRequests.begin(), host::state().webRequests.end(), [&](const std::string& url) { return url.find(part) != std::string::npos; }));
}

}  // namespace

TEST(weatherFromSearchToOffline) {
  connect();
  auto& web = host::state().web;
  web.push_back({"https://geocoding-api.open-meteo.com/v1/search", 200, fixtures::places});
  web.push_back({"https://api.open-meteo.com/v1/forecast", 200, fixtures::forecast(robot::system().time.nowUtc())});
  robot::open("weather");
  CHECK(robot::sees("No place yet"));
  robot::tapText("Add a place");
  robot::tapText("Search by name");
  robot::typeText("Lon");
  robot::pressKeypad(icons::enter);
  settle();
  robot::screenshot("weather-search");
  CHECK(robot::sees("Ontario, Canada"));
  robot::tapText("England, United Kingdom");
  settle();
  robot::screenshot("weather");
  CHECK(robot::sees("7°") && robot::sees("feels 5°C") && robot::sees("Partly cloudy"));
  CHECK(robot::sees("1010 hPa") && robot::sees("19 km/h SW") && robot::sees("Open-Meteo.com"));
  robot::drag(205, 420, 205, 60, 300);
  robot::screenshot("weather-details");
  robot::drag(205, 420, 205, 60, 300);
  robot::drag(205, 420, 205, 60, 300);
  robot::screenshot("weather-days");
  robot::turn(ScreenOrientation::LeftEdgeUp);
  robot::screenshot("weather-wide");
  robot::turn(ScreenOrientation::Portrait);

  // Another unit needs no new request.
  EQUAL(requestsTo("/v1/forecast"), 1u);
  robot::tapText(icons::tune);
  robot::tapText("Temperature");
  robot::tapText("Fahrenheit");
  robot::back();
  CHECK(robot::sees("45°"));
  EQUAL(requestsTo("/v1/forecast"), 1u);

  // Without a connection, the saved forecast stays readable and says how old it is.
  disconnect();
  host::state().clockOffsetUs += int64_t{5} * 3600 * 1000000;
  robot::open("weather");
  robot::waitFor([] { return robot::sees("may be out of date"); }, 40000);
  robot::screenshot("weather-offline");
  CHECK(robot::sees("45°") && robot::sees("may be out of date"));
  robot::home();
}

TEST(weatherProblemsAreShown) {
  connect();
  auto& web = host::state().web;
  web.push_back({"https://api.open-meteo.com/v1/forecast", 400, R"({"error":true,"reason":"Latitude must be in range of -90 to 90"})"});
  robot::open("weather");
  robot::tapText(icons::mapPin);
  robot::tapText("Enter coordinates");
  for (const char* key : {"5", "5", ".", "9"}) robot::pressKeypad(key);
  robot::tapText(icons::check);
  robot::pressKeypad("−");
  robot::pressKeypad("3");
  robot::tapText(icons::check);
  robot::pressKeypad(icons::enter);
  settle();
  robot::screenshot("weather-problem");
  CHECK(robot::sees("No forecast") && robot::sees("Latitude must be in range"));
  web.push_back({"https://api.open-meteo.com/v1/forecast", 200, "{\"current\":{\"temperature"});
  host::state().clockOffsetUs += 10000000;
  robot::tapText("Try again");
  settle();
  CHECK(robot::sees("could not be read"));
  robot::tapText(icons::mapPin);
  robot::screenshot("weather-places");
  robot::holdText("55.90, -3.00");
  robot::tapText("Remove");
  CHECK(!robot::sees("55.90, -3.00"));
  robot::home();
  disconnect();
}

TEST(dictionaryLookups) {
  connect();
  auto& web = host::state().web;
  std::ifstream file(std::string(MEDIA_FOLDER) + "/plain22k.mp3", std::ios::binary);
  std::stringstream sound;
  sound << file.rdbuf();
  web.push_back({"https://api.dictionaryapi.dev/api/v2/entries/en/", 404, fixtures::firstNotFound});
  web.push_back({"https://api.dictionaryapi.dev/api/v2/entries/en/watch", 200, fixtures::firstDictionary});
  web.push_back({"https://api.dictionaryapi.dev/media/", 200, sound.str()});
  web.push_back({"https://freedictionaryapi.com/api/v1/entries/en/", 200, R"({"word":"x","entries":[]})"});
  web.push_back({"https://freedictionaryapi.com/api/v1/entries/en/gadget", 200, fixtures::secondDictionary});
  const auto look = [](const char* word) {
    robot::open("dictionary");
    robot::tapText("Look up a word");
    robot::typeText(word);
    robot::pressKeypad(icons::enter);
    settle();
  };
  look("watch");
  robot::screenshot("dictionary");
  CHECK(robot::sees("portable or wearable timepiece") && robot::sees("/wɒtʃ/") && robot::sees("Opposite"));
  robot::tapText(icons::volume);
  settle();
  CHECK(robot::system().audio.isActive(AudioChannel::Effect));
  robot::tapText(icons::star);
  robot::drag(205, 420, 205, 100, 300);
  robot::screenshot("dictionary-more");

  look("gadget");  // Only the second service knows it.
  CHECK(robot::sees("(informal)") && robot::sees("FreeDictionaryAPI.com"));
  look("xyzzy");
  CHECK(robot::sees("No definition found"));
  robot::screenshot("dictionary-unknown");

  // The first service stops answering, as it did for days in October 2026. The second one takes over at once.
  web.push_back({"https://api.dictionaryapi.dev/", 0, "", WebError::Timeout});
  look("gizmo");
  const size_t asked = requestsTo("api.dictionaryapi.dev/api");
  look("gadgets");
  EQUAL(requestsTo("api.dictionaryapi.dev/api"), asked);

  disconnect();
  look("Watch");  // Saved, whatever the capitals.
  CHECK(robot::sees("portable or wearable timepiece") && robot::sees("Saved on the watch"));
  look("piano");
  robot::waitFor([] { return robot::sees("Not available"); }, 40000);
  CHECK(robot::sees("There is no Wi-Fi connection"));
  robot::open("dictionary");
  CHECK(robot::sees("Favourites") && robot::sees("Recent"));
  robot::screenshot("dictionary-home");
  robot::home();
}
