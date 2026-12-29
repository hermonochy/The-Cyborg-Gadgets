#pragma once

#include <memory>
#include <vector>

#include "../../core/App.h"
#include "../../services/DocumentCache.h"
#include "../../services/WebService.h"
#include "../../ui/Widgets.h"
#include "Forecast.h"

namespace cyborg {

struct WeatherState {
  std::vector<WeatherPlace> places;
  size_t defaultPlace = 0;
  size_t shownPlace = 0;
  WeatherUnits units;
  int refreshMinutes = 60;  // Zero refreshes only on request.
  std::unique_ptr<DocumentCache> cache;

  void load(System& system);
  void save(System& system) const;
  void add(System& system, const WeatherPlace& place);  // And shows it.
  void remove(System& system, size_t index);
};

class ForecastPage : public Page {
 public:
  explicit ForecastPage(WeatherState& shared) : state(shared) {}
  std::string title() const override { return state.places.empty() ? "Weather" : state.places[state.shownPlace].name; }
  void build() override;
  void onShow() override;
  void onHide() override { request.cancel(); }
  void onEvent(const Event& event) override;
  void onTurn() override { rebuild(); }

 private:
  void refresh(bool isForced);
  void accept(const WebResponse& response, const WeatherPlace& place);
  void loadCached();
  void rebuild();
  void addHeadline();
  void addHourly();
  void addDetails();
  void addDays();
  void drawHours(lv_event_t* event, lv_obj_t* chart) const;
  void showStatus();
  bool isOutdated() const;

  WeatherState& state;
  Forecast forecast;
  int64_t fetchedAtUtc = 0;
  std::string shownKey;
  std::string problem;
  uint32_t failures = 0;
  uint32_t triedAtMs = 0;
  bool isLoading = false;
  WebService::Ticket request;
  lv_obj_t* list = nullptr;
  lv_obj_t* status = nullptr;
  lv_obj_t* refreshButton = nullptr;
};

class PlacesPage : public Page {
 public:
  explicit PlacesPage(WeatherState& shared) : state(shared) {}
  std::string title() const override { return "Places"; }
  void build() override;
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  void search();
  void enterCoordinates();
  void showMenu(size_t index);

  WeatherState& state;
  lv_obj_t* list = nullptr;
};

class PlaceSearchPage : public Page {
 public:
  PlaceSearchPage(WeatherState& shared, std::string searchText) : state(shared), text(std::move(searchText)) {}
  std::string title() const override { return text; }
  void build() override;

 private:
  void show(const WebResponse& response);

  WeatherState& state;
  std::string text;
  lv_obj_t* list = nullptr;
  WebService::Ticket request;
};

class WeatherSettingsPage : public Page {
 public:
  explicit WeatherSettingsPage(WeatherState& shared) : state(shared) {}
  std::string title() const override { return "Units"; }
  void build() override;

 private:
  void addChoice(const char* icon, const char* caption, std::vector<std::string> options, int selected, std::function<void(int)> apply);

  WeatherState& state;
  lv_obj_t* list = nullptr;
};

}  // namespace cyborg
