#include "Forecast.h"

#include <algorithm>
#include <cstdio>

#include "../../config/Icons.h"
#include "../../services/TimeZones.h"
#include "../../services/WebService.h"

namespace cyborg {

namespace {

constexpr int forecastHours = 25;
constexpr int forecastDays = 7;
constexpr int foundPlaces = 12;

float number(JsonVariantConst value) { return value.is<float>() ? value.as<float>() : notKnown; }
int integer(JsonVariantConst value, int otherwise) { return value.is<float>() ? static_cast<int>(value.as<float>()) : otherwise; }

std::string withNumber(const char* format, double value) {
  char text[32];
  snprintf(text, sizeof(text), format, value);
  return text;
}

}  // namespace

std::string WeatherPlace::key() const {
  char text[40];
  snprintf(text, sizeof(text), "%.3f,%.3f", latitude, longitude);
  return text;
}

CivilTime Forecast::localAt(int64_t utcSeconds) const {
  // The watch's own table also gets a clock change in the middle of the forecast right.
  const ZoneInfo* zone = findZone(timeZone.c_str());
  return zone ? TimeZone(zone->rule).toLocal(utcSeconds) : fromUnixSeconds(utcSeconds + utcOffset);
}

std::string forecastUrl(const WeatherPlace& place, bool isPrecise) {
  char text[900];
  const int places = isPrecise ? 4 : 2;
  snprintf(text, sizeof(text),
           "https://api.open-meteo.com/v1/forecast?latitude=%.*f&longitude=%.*f"
           "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,precipitation,weather_code,pressure_msl,wind_speed_10m,"
           "wind_direction_10m,wind_gusts_10m"
           "&hourly=temperature_2m,precipitation_probability,precipitation,weather_code,is_day"
           "&daily=weather_code,temperature_2m_max,temperature_2m_min,sunrise,sunset,precipitation_probability_max,precipitation_sum,uv_index_max"
           "&timeformat=unixtime&timezone=auto&forecast_days=%d&forecast_hours=%d",
           places, place.latitude, places, place.longitude, forecastDays, forecastHours);
  return text;
}

std::string placeSearchUrl(const std::string& text) {
  return "https://geocoding-api.open-meteo.com/v1/search?name=" + urlEncode(text) + "&count=" + std::to_string(foundPlaces) + "&language=en&format=json";
}

Forecast parseForecast(JsonObjectConst answer) {
  Forecast forecast;
  forecast.timeZone = answer["timezone"] | "";
  forecast.utcOffset = answer["utc_offset_seconds"] | 0;

  const JsonObjectConst current = answer["current"];
  forecast.current.timeUtc = current["time"] | int64_t{0};
  forecast.current.temperature = number(current["temperature_2m"]);
  forecast.current.feelsLike = number(current["apparent_temperature"]);
  forecast.current.humidity = number(current["relative_humidity_2m"]);
  forecast.current.pressure = number(current["pressure_msl"]);
  forecast.current.windSpeed = number(current["wind_speed_10m"]);
  forecast.current.windDirection = number(current["wind_direction_10m"]);
  forecast.current.windGusts = number(current["wind_gusts_10m"]);
  forecast.current.precipitation = number(current["precipitation"]);
  forecast.current.code = integer(current["weather_code"], -1);
  forecast.current.isDay = integer(current["is_day"], 1) != 0;

  const JsonObjectConst hourly = answer["hourly"];
  const JsonArrayConst hours = hourly["time"];
  for (size_t index = 0; index < hours.size() && index < static_cast<size_t>(forecastHours); ++index) {
    Forecast::Hour hour;
    hour.timeUtc = hours[index] | int64_t{0};
    hour.temperature = number(hourly["temperature_2m"][index]);
    hour.precipitationChance = number(hourly["precipitation_probability"][index]);
    hour.precipitation = number(hourly["precipitation"][index]);
    hour.code = integer(hourly["weather_code"][index], -1);
    hour.isDay = integer(hourly["is_day"][index], 1) != 0;
    forecast.hours.push_back(hour);
  }

  const JsonObjectConst daily = answer["daily"];
  const JsonArrayConst days = daily["time"];
  for (size_t index = 0; index < days.size() && index < static_cast<size_t>(forecastDays); ++index) {
    Forecast::Day day;
    day.timeUtc = days[index] | int64_t{0};
    day.highest = number(daily["temperature_2m_max"][index]);
    day.lowest = number(daily["temperature_2m_min"][index]);
    day.precipitationChance = number(daily["precipitation_probability_max"][index]);
    day.precipitation = number(daily["precipitation_sum"][index]);
    day.uvIndex = number(daily["uv_index_max"][index]);
    day.sunriseUtc = daily["sunrise"][index] | int64_t{0};
    day.sunsetUtc = daily["sunset"][index] | int64_t{0};
    day.code = integer(daily["weather_code"][index], -1);
    forecast.days.push_back(day);
  }
  return forecast;
}

std::vector<WeatherPlace> parsePlaces(JsonObjectConst answer) {
  std::vector<WeatherPlace> places;
  for (const JsonObjectConst item : answer["results"].as<JsonArrayConst>()) {
    if (!item["latitude"].is<double>() || !item["longitude"].is<double>()) continue;
    WeatherPlace place;
    place.name = item["name"] | "Unnamed place";
    place.latitude = item["latitude"];
    place.longitude = item["longitude"];
    for (const char* part : {"admin1", "country"}) {
      const std::string text = item[part] | "";
      if (text.empty() || text == place.name) continue;
      place.region += (place.region.empty() ? "" : ", ") + text;
    }
    places.push_back(std::move(place));
  }
  return places;
}

WeatherLook lookOf(int code, bool isDay) {
  constexpr uint32_t sunny = 0xFFD166, cloudy = 0xC4CDD5, wet = 0x5AB2FF, icy = 0xBFE9FF, stormy = 0xB794F6;
  switch (code) {
    case 0:
      return {"Clear", isDay ? icons::sun : icons::clearNight, isDay ? sunny : cloudy};
    case 1:
      return {"Mainly clear", isDay ? icons::sun : icons::clearNight, isDay ? sunny : cloudy};
    case 2:
      return {"Partly cloudy", isDay ? icons::partlyCloudy : icons::cloudyNight, cloudy};
    case 3:
      return {"Overcast", icons::cloud, cloudy};
    case 45:
    case 48:
      return {"Fog", icons::cloudFog, cloudy};
    case 51:
    case 53:
    case 55:
      return {"Drizzle", icons::cloudRain, wet};
    case 56:
    case 57:
      return {"Freezing drizzle", icons::cloudRain, icy};
    case 61:
      return {"Light rain", icons::cloudRain, wet};
    case 63:
      return {"Rain", icons::cloudRain, wet};
    case 65:
      return {"Heavy rain", icons::cloudRain, wet};
    case 66:
    case 67:
      return {"Freezing rain", icons::cloudRain, icy};
    case 71:
      return {"Light snow", icons::cloudSnow, icy};
    case 73:
      return {"Snow", icons::cloudSnow, icy};
    case 75:
      return {"Heavy snow", icons::cloudSnow, icy};
    case 77:
      return {"Snow grains", icons::cloudSnow, icy};
    case 80:
    case 81:
      return {"Showers", icons::cloudRain, wet};
    case 82:
      return {"Violent showers", icons::cloudRain, wet};
    case 85:
    case 86:
      return {"Snow showers", icons::cloudSnow, icy};
    case 95:
      return {"Thunderstorm", icons::cloudStorm, stormy};
    case 96:
    case 97:
    case 99:
      return {"Heavy thunderstorm", icons::cloudStorm, stormy};
    default:
      return {"Not known", icons::cloud, cloudy};
  }
}

std::string formatTemperature(float celsius, const WeatherUnits& units, bool withUnit) {
  if (std::isnan(celsius)) return "–";
  const bool isFahrenheit = units.temperature == TemperatureUnit::Fahrenheit;
  const long value = std::lround(isFahrenheit ? celsius * 1.8f + 32 : celsius);
  return (value < 0 ? "−" : "") + std::to_string(std::labs(value)) + (withUnit ? isFahrenheit ? "°F" : "°C" : "°");
}

std::string formatWind(float kilometresPerHour, const WeatherUnits& units) {
  if (std::isnan(kilometresPerHour)) return "–";
  switch (units.wind) {
    case WindUnit::MilesPerHour:
      return withNumber("%.0f mph", kilometresPerHour / 1.609344);
    case WindUnit::MetresPerSecond:
      return withNumber("%.1f m/s", kilometresPerHour / 3.6);
    case WindUnit::Knots:
      return withNumber("%.0f kn", kilometresPerHour / 1.852);
    case WindUnit::KilometresPerHour:
      break;
  }
  return withNumber("%.0f km/h", kilometresPerHour);
}

std::string formatPressure(float hectopascal, const WeatherUnits& units) {
  if (std::isnan(hectopascal)) return "–";
  switch (units.pressure) {
    case PressureUnit::InchesOfMercury:
      return withNumber("%.2f inHg", hectopascal * 0.0295299831);
    case PressureUnit::MillimetresOfMercury:
      return withNumber("%.0f mmHg", hectopascal * 0.750061683);
    case PressureUnit::Hectopascal:
      break;
  }
  return withNumber("%.0f hPa", hectopascal);
}

const char* compassPoint(float degrees) {
  static constexpr const char* names[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  return std::isnan(degrees) ? "" : names[static_cast<int>(std::lround(degrees / 45)) & 7];
}

}  // namespace cyborg
