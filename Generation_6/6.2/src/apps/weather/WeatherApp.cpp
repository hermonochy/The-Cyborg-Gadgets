#include <algorithm>

#include "../../AppKit.h"
#include "WeatherPages.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "weather";
constexpr const char* cacheName = "forecasts";
constexpr size_t cachedForecasts = 12;
constexpr size_t mostPlaces = 12;
constexpr int refreshChoices[] = {30, 60, 180, 360, 0};

}  // namespace

// ---- State ----

void WeatherState::load(System& system) {
  cache = std::make_unique<DocumentCache>(system.store, system.time, cacheName, cachedForecasts);
  cache->begin();
  JsonDocument document(LargeJsonAllocator::instance());
  if (!system.store.load(storeName, document)) return;
  for (const JsonObjectConst saved : document["places"].as<JsonArrayConst>()) {
    WeatherPlace place;
    place.name = saved["name"] | "";
    place.region = saved["region"] | "";
    place.latitude = saved["lat"] | 0.0;
    place.longitude = saved["lon"] | 0.0;
    places.push_back(std::move(place));
  }
  defaultPlace = std::min<size_t>(document["default"] | 0u, places.empty() ? 0 : places.size() - 1);
  shownPlace = defaultPlace;
  units.temperature = static_cast<TemperatureUnit>(std::clamp(document["temperature"] | 0, 0, 1));
  units.wind = static_cast<WindUnit>(std::clamp(document["wind"] | 0, 0, 3));
  units.pressure = static_cast<PressureUnit>(std::clamp(document["pressure"] | 0, 0, 2));
  refreshMinutes = document["refresh"] | refreshMinutes;
}

void WeatherState::save(System& system) const {
  JsonDocument document(LargeJsonAllocator::instance());
  const JsonArray saved = document["places"].to<JsonArray>();
  for (const WeatherPlace& place : places) {
    const JsonObject item = saved.add<JsonObject>();
    item["name"] = place.name;
    item["region"] = place.region;
    item["lat"] = place.latitude;
    item["lon"] = place.longitude;
  }
  document["default"] = defaultPlace;
  document["temperature"] = static_cast<int>(units.temperature);
  document["wind"] = static_cast<int>(units.wind);
  document["pressure"] = static_cast<int>(units.pressure);
  document["refresh"] = refreshMinutes;
  system.store.save(storeName, document);
}

void WeatherState::add(System& system, const WeatherPlace& place) {
  const auto existing = std::find_if(places.begin(), places.end(), [&place](const WeatherPlace& item) { return item.key() == place.key(); });
  shownPlace = static_cast<size_t>(existing - places.begin());
  if (existing == places.end()) places.push_back(place);
  save(system);
}

void WeatherState::remove(System& system, size_t index) {
  cache->remove(places[index].key());
  places.erase(places.begin() + static_cast<long>(index));
  const auto shift = [&](size_t& chosen) { chosen = chosen > index || (chosen == places.size() && chosen > 0) ? chosen - 1 : chosen; };
  shift(defaultPlace);
  shift(shownPlace);
  if (places.empty()) defaultPlace = shownPlace = 0;
  save(system);
}

// ---- Places ----

void PlacesPage::build() {
  addAction(icons::search, [this] { search(); });
  list = ui::scrollColumn(content());
}

void PlacesPage::rebuild() {
  lv_obj_clean(list);
  for (size_t index = 0; index < state.places.size(); ++index) {
    const WeatherPlace& place = state.places[index];
    const ui::ListRow row = ui::listRow(list, index == state.defaultPlace ? icons::star : icons::mapPin, place.name, place.region, nullptr, icons::more);
    lv_obj_add_flag(row.root, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(row.root, Theme::instance().pressed(), LV_STATE_PRESSED);
    ui::onClick(row.root, [this, index] {
      state.shownPlace = index;
      back();
    });
    ui::on(row.root, LV_EVENT_LONG_PRESSED, [this, index](lv_event_t*) {
      lv_indev_wait_release(lv_indev_active());
      showMenu(index);
    });
    ui::onClick(row.trailing, [this, index] { showMenu(index); });
    lv_obj_set_ext_click_area(row.trailing, 20);
  }
  if (state.places.size() < mostPlaces) {
    ui::listRow(list, icons::search, "Search by name", "Town, village or postcode", [this] { search(); });
    ui::listRow(list, icons::crosshair, "Enter coordinates", "Latitude and longitude", [this] { enterCoordinates(); });
  }
  ui::paragraph(list, "The watch has no GPS, so it cannot find out by itself where you are.", fonts::caption);
}

void PlacesPage::showMenu(size_t index) {
  ui::dialogs::choose(state.places[index].name, {{icons::star, "Make it the default", [this, index] {
                                                    state.defaultPlace = index;
                                                    state.save(system());
                                                    rebuild();
                                                  }},
                                                 {icons::trash, "Remove", [this, index] {
                                                    state.remove(system(), index);
                                                    rebuild();
                                                  }, true}});
}

void PlacesPage::search() {
  ui::dialogs::TextOptions options;
  options.longest = 60;
  options.placeholder = "Name of the place";
  ui::dialogs::enterText("Search", options, [this](const std::string& text) {
    if (text.size() < 2) return system().shell.toast("Enter at least two letters");
    app().show<PlaceSearchPage>(state, text);
  });
}

void PlacesPage::enterCoordinates() {
  ui::dialogs::NumberOptions latitude;
  latitude.lowest = -90;
  latitude.highest = 90;
  latitude.decimals = 4;
  latitude.unit = "°";
  ui::dialogs::enterNumber("Latitude, north is +", latitude, [this, latitude](double north) {
    ui::dialogs::NumberOptions longitude = latitude;
    longitude.lowest = -180;
    longitude.highest = 180;
    ui::dialogs::enterNumber("Longitude, east is +", longitude, [this, north](double east) {
      ui::dialogs::TextOptions name;
      char text[40];
      snprintf(text, sizeof(text), "%.2f, %.2f", north, east);
      name.initial = text;
      ui::dialogs::enterText("Name", name, [this, north, east, text = std::string(text)](const std::string& entered) {
        WeatherPlace place;
        place.name = entered.empty() ? text : entered;
        place.region = text;
        place.latitude = north;
        place.longitude = east;
        state.add(system(), place);
        back();
      });
    });
  });
}

void PlaceSearchPage::build() {
  list = ui::scrollColumn(content());
  lv_obj_t* busy = ui::box(list);
  lv_obj_set_size(busy, LV_PCT(100), 200);
  lv_obj_center(ui::busySpinner(busy));
  HttpRequest wanted;
  wanted.url = placeSearchUrl(text);
  wanted.largestBody = 48 * 1024;
  request = system().web.get(wanted, [this](const WebResponse& response) { show(response); });
}

void PlaceSearchPage::show(const WebResponse& response) {
  lv_obj_clean(list);
  JsonDocument document(LargeJsonAllocator::instance());
  std::string problem = describe(response.error);
  if (response.error == WebError::None && deserializeJson(document, response.body.data(), response.body.size()) != DeserializationError::Ok) {
    problem = "The answer of the search service could not be read.";
  }
  if (!problem.empty()) {
    ui::emptyState(list, icons::warning, "Search failed", problem);
    return;
  }
  const std::vector<WeatherPlace> places = parsePlaces(document.as<JsonObjectConst>());
  if (places.empty()) ui::emptyState(list, icons::mapPin, "Nothing found", "Check the spelling or enter coordinates instead.");
  for (const WeatherPlace& place : places) {
    ui::listRow(list, icons::mapPin, place.name, place.region, [this, place] {
      state.add(system(), place);
      // Back past the list of places, to the new forecast.
      App& owner = app();
      owner.back();
      system().loop.post([&owner, &system = system()] {
        if (system.apps.current() == &owner) owner.back();
      });
    });
  }
}

// ---- Settings ----

void WeatherSettingsPage::build() {
  list = ui::scrollColumn(content());
  addChoice(icons::temperature, "Temperature", {"Celsius", "Fahrenheit"}, static_cast<int>(state.units.temperature),
            [this](int index) { state.units.temperature = static_cast<TemperatureUnit>(index); });
  addChoice(icons::wind, "Wind speed", {"km/h", "mph", "m/s", "knots"}, static_cast<int>(state.units.wind),
            [this](int index) { state.units.wind = static_cast<WindUnit>(index); });
  addChoice(icons::gauge, "Pressure", {"hPa", "inHg", "mmHg"}, static_cast<int>(state.units.pressure),
            [this](int index) { state.units.pressure = static_cast<PressureUnit>(index); });
  const auto present = std::find(std::begin(refreshChoices), std::end(refreshChoices), state.refreshMinutes);
  addChoice(icons::refresh, "Refresh", {"Every 30 minutes", "Every hour", "Every 3 hours", "Every 6 hours", "Only when I ask"},
            present == std::end(refreshChoices) ? 1 : static_cast<int>(present - std::begin(refreshChoices)), [this](int index) { state.refreshMinutes = refreshChoices[index]; });
  ui::paragraph(list, "Forecasts are only fetched while the weather is on the screen, which saves power.", fonts::caption);
  ui::paragraph(list, "Weather data and place search by Open-Meteo.com under CC BY 4.0, free for non-commercial use.", fonts::caption, colors::faint);
}

void WeatherSettingsPage::addChoice(const char* icon, const char* caption, std::vector<std::string> options, int selected, std::function<void(int)> apply) {
  const auto current = std::make_shared<int>(selected);
  const ui::ListRow row = ui::listRow(list, icon, caption, options[selected], [] {});
  ui::onClick(row.root, [this, row, caption, options = std::move(options), current, apply = std::move(apply)] {
    ui::dialogs::pick(caption, options, *current, [this, row, options, current, apply](int index) {
      *current = index;
      apply(index);
      ui::setDetail(row, options[index]);
      state.save(system());
    });
  });
}

namespace {

class WeatherApp : public App {
 public:
  void onOpen(const LaunchArguments&) override {
    state.load(system());
    show<ForecastPage>(state);
  }

 private:
  WeatherState state;
};

const AppRegistration registration({"weather", "Weather", icons::partlyCloudy, 17, [] { return std::make_unique<WeatherApp>(); }});

}  // namespace

}  // namespace cyborg
