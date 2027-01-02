#pragma once

#include <ArduinoJson.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../../core/CivilTime.h"

namespace cyborg {

struct WeatherPlace {
  std::string name;
  std::string region;  // "Scotland, United Kingdom"; may be empty.
  double latitude = 0;
  double longitude = 0;
  std::string key() const;  // Identifies its forecast in the cache.
};

enum class TemperatureUnit : uint8_t { Celsius, Fahrenheit };
enum class WindUnit : uint8_t { KilometresPerHour, MilesPerHour, MetresPerSecond, Knots };
enum class PressureUnit : uint8_t { Hectopascal, InchesOfMercury, MillimetresOfMercury };

// Forecasts are always fetched and kept in metric units; these only affect how numbers are written.
struct WeatherUnits {
  TemperatureUnit temperature = TemperatureUnit::Celsius;
  WindUnit wind = WindUnit::KilometresPerHour;
  PressureUnit pressure = PressureUnit::Hectopascal;
};

constexpr float notKnown = NAN;  // For anything the service left out. Shown as a dash.

struct Forecast {
  struct Current {
    int64_t timeUtc = 0;
    float temperature = notKnown, feelsLike = notKnown, humidity = notKnown, pressure = notKnown;
    float windSpeed = notKnown, windDirection = notKnown, windGusts = notKnown, precipitation = notKnown;
    int code = -1;
    bool isDay = true;
  };
  struct Hour {
    int64_t timeUtc = 0;
    float temperature = notKnown, precipitationChance = notKnown, precipitation = notKnown;
    int code = -1;
    bool isDay = true;
  };
  struct Day {
    int64_t timeUtc = 0;  // Local midnight.
    float highest = notKnown, lowest = notKnown, precipitationChance = notKnown, precipitation = notKnown, uvIndex = notKnown;
    int64_t sunriseUtc = 0, sunsetUtc = 0;  // Zero during polar day and night.
    int code = -1;
  };

  Current current;
  std::vector<Hour> hours;
  std::vector<Day> days;
  std::string timeZone;       // IANA name of the place.
  int32_t utcOffset = 0;      // As the service saw it, for zones that the watch does not know.

  bool isValid() const { return !std::isnan(current.temperature) && !days.empty(); }
  CivilTime localAt(int64_t utcSeconds) const;
};

// Without isPrecise it names a point within about a kilometre, which is finer than the forecast.
std::string forecastUrl(const WeatherPlace& place, bool isPrecise);
std::string placeSearchUrl(const std::string& text);
Forecast parseForecast(JsonObjectConst answer);
std::vector<WeatherPlace> parsePlaces(JsonObjectConst answer);

struct WeatherLook {
  const char* text;
  const char* icon;
  uint32_t color;
};
WeatherLook lookOf(int code, bool isDay);  // From the WMO weather code.

std::string formatTemperature(float celsius, const WeatherUnits& units, bool withUnit = false);
std::string formatWind(float kilometresPerHour, const WeatherUnits& units);
std::string formatPressure(float hectopascal, const WeatherUnits& units);
const char* compassPoint(float degrees);

}  // namespace cyborg
