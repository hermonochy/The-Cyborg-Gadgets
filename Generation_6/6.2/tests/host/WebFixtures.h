#pragma once
// Answers shaped like those of the real services, for tests without a network.
#include <cmath>
#include <string>

namespace fixtures {

inline std::string forecast(int64_t startUtc, const std::string& zone = "Europe/London", int offset = 0) {
  const auto list = [](int count, auto&& value) {
    std::string text = "[";
    for (int index = 0; index < count; ++index) text += (index ? "," : "") + value(index);
    return text + "]";
  };
  const auto number = [](double value) { return std::to_string(std::round(value * 10) / 10); };
  const int64_t hour = startUtc - startUtc % 3600, midnight = (startUtc + offset) - (startUtc + offset) % 86400 - offset;
  static constexpr int hourCodes[] = {2, 2, 3, 61, 63, 80, 3, 1, 0, 0, 45, 71}, dayCodes[] = {61, 3, 2, 0, 95, 73, 45};
  return "{\"latitude\":51.5,\"longitude\":-0.12,\"generationtime_ms\":0.2,\"utc_offset_seconds\":" + std::to_string(offset) + ",\"timezone\":\"" + zone +
         "\",\"timezone_abbreviation\":\"GMT\",\"elevation\":23.0,\"current\":{\"time\":" + std::to_string(startUtc) +
         ",\"interval\":900,\"temperature_2m\":7.4,\"relative_humidity_2m\":81,\"apparent_temperature\":4.6,\"is_day\":1,\"precipitation\":0.1,\"weather_code\":2,"
         "\"pressure_msl\":1009.6,\"wind_speed_10m\":18.7,\"wind_direction_10m\":231,\"wind_gusts_10m\":37.1},\"hourly\":{\"time\":" +
         list(25, [&](int i) { return std::to_string(hour + i * 3600); }) + ",\"temperature_2m\":" + list(25, [&](int i) { return number(7.4 + 3.5 * std::sin(i * 0.4)); }) +
         ",\"precipitation_probability\":" + list(25, [&](int i) { return i > 2 && i < 9 ? std::to_string(i * 11) : std::string("0"); }) +
         ",\"precipitation\":" + list(25, [&](int) { return std::string("0.0"); }) + ",\"weather_code\":" + list(25, [&](int i) { return std::to_string(hourCodes[i % 12]); }) +
         ",\"is_day\":" + list(25, [&](int i) { return std::string(i < 4 || i > 18 ? "1" : "0"); }) + "},\"daily\":{\"time\":" +
         list(7, [&](int i) { return std::to_string(midnight + i * 86400); }) + ",\"weather_code\":" + list(7, [&](int i) { return std::to_string(dayCodes[i]); }) +
         ",\"temperature_2m_max\":[10.9,9.1,7.2,3.4,2.0,1.1,5.6],\"temperature_2m_min\":[4.0,3.1,1.2,-2.4,-5.0,-1.1,0.6],\"sunrise\":" +
         list(7, [&](int i) { return std::to_string(midnight + i * 86400 + 29100); }) + ",\"sunset\":" + list(7, [&](int i) { return std::to_string(midnight + i * 86400 + 57480); }) +
         ",\"precipitation_probability_max\":[88,20,null,0,65,70,30],\"precipitation_sum\":[4.2,0.1,0,0,8,3,0.2],\"uv_index_max\":[0.7,0.8,0.9,1,0.4,0.3,0.5]}}";
}

constexpr const char* places = R"({"results":[
 {"id":2643743,"name":"London","latitude":51.50853,"longitude":-0.12574,"elevation":25.0,"feature_code":"PPLC","country_code":"GB","timezone":"Europe/London","population":8961989,"country":"United Kingdom","admin1":"England"},
 {"id":6058560,"name":"London","latitude":42.98339,"longitude":-81.23304,"elevation":252.0,"country_code":"CA","timezone":"America/Toronto","country":"Canada","admin1":"Ontario"},
 {"id":1,"name":"Nowhere","country":"Broken entry without a position"}],"generationtime_ms":0.6})";

constexpr const char* firstDictionary = R"([{"word":"watch","phonetic":"/wɒtʃ/","phonetics":[
  {"text":"/wɒtʃ/","audio":""},
  {"text":"/wɔtʃ/","audio":"https://api.dictionaryapi.dev/media/pronunciations/en/watch-us.mp3","sourceUrl":"https://commons.wikimedia.org/w/index.php?curid=755355","license":{"name":"BY-SA 3.0","url":"https://creativecommons.org/licenses/by-sa/3.0"}},
  {"text":"/wɒtʃ/","audio":"https://api.dictionaryapi.dev/media/pronunciations/en/watch-uk.mp3"}],
 "meanings":[
  {"partOfSpeech":"noun","definitions":[
    {"definition":"A portable or wearable timepiece.","synonyms":["ticker"],"antonyms":[],"example":"More people today carry a watch on their wrists than in their pockets."},
    {"definition":"The act of guarding and observing someone or something.","synonyms":[],"antonyms":[]}],"synonyms":["timepiece","lookout","guard"],"antonyms":[]},
  {"partOfSpeech":"verb","definitions":[
    {"definition":"To look at, see, or view for a period of time.","synonyms":[],"antonyms":[],"example":"Watching the clock doesn't make time go faster."},
    {"definition":"To attend or guard."}],"synonyms":["observe","view"],"antonyms":["ignore","neglect"]}],
 "license":{"name":"CC BY-SA 3.0","url":"https://creativecommons.org/licenses/by-sa/3.0"},"sourceUrls":["https://en.wiktionary.org/wiki/watch"]},
 {"word":"watch","meanings":[{"partOfSpeech":"noun","definitions":[{"definition":"A period of duty on a ship."}]}]}])";

constexpr const char* firstNotFound =
    R"({"title":"No Definitions Found","message":"Sorry pal, we couldn't find definitions for the word you were looking for.","resolution":"You can try the search again at later time or head to the web instead."})";

constexpr const char* secondDictionary = R"({"word":"gadget","entries":[{"language":{"code":"en","name":"English"},"partOfSpeech":"noun",
 "pronunciations":[{"type":"ipa","text":"/ˈɡæd͡ʒ.ɪt/","tags":["Received-Pronunciation"]},{"type":"enpr","text":"găj'ĭt","tags":[]}],"forms":[{"word":"gadgets","tags":["plural"]}],
 "senses":[{"definition":"Any device or machine, especially one whose name cannot be recalled.","tags":["informal"],"examples":["He bought a neat new gadget."],"quotes":[],"synonyms":["gizmo"],"antonyms":[],
   "subsenses":[{"definition":"A small tool with a practical use.","tags":[],"examples":[],"quotes":[],"synonyms":[],"antonyms":[],"subsenses":[]}]}],"synonyms":["contraption"],"antonyms":[]}],
 "source":{"url":"https://en.wiktionary.org/wiki/gadget","license":{"name":"CC BY-SA 4.0","url":"https://creativecommons.org/licenses/by-sa/4.0/"}}})";

}  // namespace fixtures
