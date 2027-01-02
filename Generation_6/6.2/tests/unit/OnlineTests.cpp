#include <cmath>

#include "../../src/apps/dictionary/DictionaryEntry.h"
#include "../../src/apps/weather/Forecast.h"
#include "../../src/services/JsonStore.h"
#include "../host/WebFixtures.h"
#include "Check.h"

using namespace cyborg;

namespace {

JsonDocument parsed(const std::string& text) {
  JsonDocument document(LargeJsonAllocator::instance());
  CHECK(deserializeJson(document, text) == DeserializationError::Ok);
  return document;
}

}  // namespace

TEST(readingAForecast) {
  const int64_t noon = 1766923200;  // 28 December 2025, 12:00 UTC
  const Forecast forecast = parseForecast(parsed(fixtures::forecast(noon)).as<JsonObjectConst>());
  CHECK(forecast.isValid());
  NEAR(forecast.current.temperature, 7.4, 0.01);
  NEAR(forecast.current.pressure, 1009.6, 0.01);
  EQUAL(forecast.hours.size(), 25u);
  EQUAL(forecast.days.size(), 7u);
  CHECK(std::isnan(forecast.days[2].precipitationChance));  // null
  EQUAL(forecast.localAt(forecast.days[0].sunriseUtc).hour, 8);
  EQUAL(forecast.localAt(forecast.days[1].timeUtc).day, 29);

  // Places far away, one with a zone that the watch does not know.
  const Forecast tokyo = parseForecast(parsed(fixtures::forecast(noon, "Asia/Tokyo", 32400)).as<JsonObjectConst>());
  EQUAL(tokyo.localAt(noon).hour, 21);
  EQUAL(tokyo.localAt(tokyo.days[0].timeUtc).hour, 0);
  const Forecast unknown = parseForecast(parsed(fixtures::forecast(noon, "Mars/Olympus", -12600)).as<JsonObjectConst>());
  EQUAL(unknown.localAt(noon).hour, 8);
  EQUAL(unknown.localAt(noon).minute, 30);

  // Nothing may be made up when parts are missing or of the wrong kind.
  CHECK(!parseForecast(parsed("{}").as<JsonObjectConst>()).isValid());
  CHECK(!parseForecast(parsed(R"({"error":true,"reason":"no"})").as<JsonObjectConst>()).isValid());
  const Forecast partial = parseForecast(parsed(R"({"current":{"temperature_2m":3},"daily":{"time":[0],"temperature_2m_max":["warm"]},"hourly":{"time":"soon"}})").as<JsonObjectConst>());
  CHECK(partial.isValid());
  CHECK(std::isnan(partial.current.humidity) && std::isnan(partial.days[0].highest) && partial.hours.empty());
  EQUAL(formatTemperature(partial.days[0].highest, {}), std::string("–"));
}

TEST(weatherUnitsAndPlaces) {
  const WeatherUnits metric, other{TemperatureUnit::Fahrenheit, WindUnit::MilesPerHour, PressureUnit::InchesOfMercury};
  EQUAL(formatTemperature(-2.4f, metric, true), std::string("−2°C"));
  EQUAL(formatTemperature(-0.4f, metric), std::string("0°"));
  EQUAL(formatTemperature(20, other, true), std::string("68°F"));
  EQUAL(formatWind(100, other), std::string("62 mph"));
  EQUAL(formatWind(36, {TemperatureUnit::Celsius, WindUnit::MetresPerSecond, PressureUnit::Hectopascal}), std::string("10.0 m/s"));
  EQUAL(formatPressure(1013.25f, other), std::string("29.92 inHg"));
  EQUAL(std::string(compassPoint(231)), std::string("SW"));
  EQUAL(std::string(compassPoint(359)), std::string("N"));
  const std::vector<WeatherPlace> places = parsePlaces(parsed(fixtures::places).as<JsonObjectConst>());
  EQUAL(places.size(), 2u);
  EQUAL(places[1].region, std::string("Ontario, Canada"));
  CHECK(parsePlaces(parsed(R"({"generationtime_ms":0.5})").as<JsonObjectConst>()).empty());
  CHECK(placeSearchUrl("St. Tropez & co").find("name=St.%20Tropez%20%26%20co&") != std::string::npos);
  CHECK(forecastUrl(places[0], true).find("latitude=51.5085&longitude=-0.1257&") != std::string::npos);
  CHECK(forecastUrl(places[0], false).find("latitude=51.51&longitude=-0.13&") != std::string::npos);
}

TEST(readingDictionaryAnswers) {
  const DictionaryEntry watch = parseDictionaryApi(parsed(fixtures::firstDictionary).as<JsonArrayConst>());
  CHECK(watch.isValid());
  EQUAL(watch.meanings.size(), 2u);  // Both noun parts together.
  EQUAL(watch.meanings[0].definitions.size(), 3u);
  EQUAL(watch.phonetics.size(), 2u);
  CHECK(watch.audioUrl.find("watch-uk.mp3") != std::string::npos);
  CHECK(watch.meanings[0].synonyms.size() == 4 && watch.meanings[1].antonyms.size() == 2);

  const DictionaryEntry gadget = parseFreeDictionary(parsed(fixtures::secondDictionary).as<JsonObjectConst>());
  CHECK(gadget.isValid());
  EQUAL(gadget.phonetics.size(), 1u);
  EQUAL(gadget.meanings[0].definitions.size(), 2u);
  EQUAL(gadget.meanings[0].definitions[0].label, std::string("informal"));
  EQUAL(gadget.meanings[0].definitions[0].example, std::string("He bought a neat new gadget."));

  // What is saved comes back the same.
  JsonDocument saved(LargeJsonAllocator::instance());
  watch.write(saved.to<JsonObject>());
  const DictionaryEntry again = DictionaryEntry::read(saved.as<JsonObjectConst>());
  EQUAL(again.meanings[0].definitions[0].example, watch.meanings[0].definitions[0].example);
  EQUAL(again.meanings[1].antonyms[1], std::string("neglect"));

  CHECK(saysNotFound(parsed(fixtures::firstNotFound).as<JsonObjectConst>()));
  for (const char* broken : {"[]", "[{}]", R"([{"word":"x","meanings":[{"definitions":[{}]}]}])", R"([{"word":5,"meanings":"none","phonetics":[7]}])"}) {
    CHECK(!parseDictionaryApi(parsed(broken).as<JsonArrayConst>()).isValid());
  }
  CHECK(!parseFreeDictionary(parsed(R"({"word":"qqq","entries":[]})").as<JsonObjectConst>()).isValid());
  EQUAL(tidyWord("  ice   cream "), std::string("ice cream"));
  EQUAL(dictionaryApiUrl("naïve café/bar"), std::string("https://api.dictionaryapi.dev/api/v2/entries/en/na%C3%AFve%20caf%C3%A9%2Fbar"));
}
