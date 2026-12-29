#include "DictionaryEntry.h"

#include <algorithm>
#include <cctype>

#include "../../services/WebService.h"

namespace cyborg {

namespace {

// Some words have hundreds of senses. These limits keep an entry readable and its memory bounded.
constexpr size_t mostMeanings = 12;
constexpr size_t mostDefinitions = 12;
constexpr size_t mostRelated = 16;
constexpr size_t mostPhonetics = 3;
constexpr size_t longestText = 600;

std::string shortened(const char* text) {
  std::string result = text ? text : "";
  if (result.size() <= longestText) return result;
  size_t end = longestText;
  while (end > 0 && (static_cast<uint8_t>(result[end]) & 0xC0) == 0x80) --end;  // Not inside a character.
  return result.substr(0, end) + "...";
}

void addUnique(std::vector<std::string>& list, const std::string& text, size_t limit) {
  if (!text.empty() && list.size() < limit && std::find(list.begin(), list.end(), text) == list.end()) list.push_back(text);
}

void addAll(std::vector<std::string>& list, JsonArrayConst source) {
  for (const JsonVariantConst item : source) addUnique(list, shortened(item.as<const char*>()), mostRelated);
}

std::string completeUrl(const std::string& url) { return url.rfind("//", 0) == 0 ? "https:" + url : url.rfind("http://", 0) == 0 ? "https://" + url.substr(7) : url; }

bool endsWith(const std::string& text, const char* ending) {
  const std::string wanted = ending;
  return text.size() >= wanted.size() && text.compare(text.size() - wanted.size(), wanted.size(), wanted) == 0;
}

DictionaryMeaning& meaningFor(DictionaryEntry& entry, const std::string& partOfSpeech) {
  for (DictionaryMeaning& meaning : entry.meanings) {
    if (meaning.partOfSpeech == partOfSpeech) return meaning;
  }
  entry.meanings.push_back({partOfSpeech, {}, {}, {}});
  return entry.meanings.back();
}

void addSense(DictionaryMeaning& meaning, JsonObjectConst sense, int depth) {
  addAll(meaning.synonyms, sense["synonyms"]);
  addAll(meaning.antonyms, sense["antonyms"]);
  DictionaryDefinition definition;
  definition.text = shortened(sense["definition"]);
  definition.example = shortened(sense["examples"][0]);
  for (const JsonVariantConst tag : sense["tags"].as<JsonArrayConst>()) {
    if (definition.label.size() < 40) definition.label += (definition.label.empty() ? "" : ", ") + std::string(tag | "");
  }
  if (!definition.text.empty() && meaning.definitions.size() < mostDefinitions) meaning.definitions.push_back(std::move(definition));
  if (depth >= 2) return;
  for (const JsonObjectConst inner : sense["subsenses"].as<JsonArrayConst>()) addSense(meaning, inner, depth + 1);
}

void dropEmptyMeanings(DictionaryEntry& entry) {
  const auto isEmpty = [](const DictionaryMeaning& meaning) { return meaning.definitions.empty(); };
  entry.meanings.erase(std::remove_if(entry.meanings.begin(), entry.meanings.end(), isEmpty), entry.meanings.end());
}

}  // namespace

std::string tidyWord(const std::string& typed) {
  std::string result;
  for (const char character : typed) {
    const bool isSpace = std::isspace(static_cast<unsigned char>(character));
    if (!isSpace) result += character;
    if (isSpace && !result.empty() && result.back() != ' ') result += ' ';
  }
  if (!result.empty() && result.back() == ' ') result.pop_back();
  return result;
}

std::string cacheKey(const std::string& word) {
  std::string key = tidyWord(word);
  std::transform(key.begin(), key.end(), key.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
  return key;
}

std::string dictionaryApiUrl(const std::string& word) { return "https://api.dictionaryapi.dev/api/v2/entries/en/" + urlEncode(word); }
std::string freeDictionaryUrl(const std::string& word) { return "https://freedictionaryapi.com/api/v1/entries/en/" + urlEncode(word); }

bool saysNotFound(JsonObjectConst answer) { return std::string(answer["title"] | "").find("No Definitions") != std::string::npos; }

DictionaryEntry parseDictionaryApi(JsonArrayConst answer) {
  DictionaryEntry entry;
  for (const JsonObjectConst part : answer) {
    if (entry.word.empty()) entry.word = part["word"] | "";
    if (entry.sourceUrl.empty()) entry.sourceUrl = part["sourceUrls"][0] | "";
    if (entry.licence.empty()) entry.licence = part["license"]["name"] | "";
    addUnique(entry.phonetics, part["phonetic"] | "", mostPhonetics);
    for (const JsonObjectConst phonetic : part["phonetics"].as<JsonArrayConst>()) {
      addUnique(entry.phonetics, phonetic["text"] | "", mostPhonetics);
      const std::string audio = completeUrl(phonetic["audio"] | "");
      // British recordings first, any other MP3 otherwise.
      if (endsWith(audio, ".mp3") && (entry.audioUrl.empty() || endsWith(audio, "-uk.mp3"))) entry.audioUrl = audio;
    }
    for (const JsonObjectConst source : part["meanings"].as<JsonArrayConst>()) {
      if (entry.meanings.size() >= mostMeanings) break;
      DictionaryMeaning& meaning = meaningFor(entry, source["partOfSpeech"] | "");
      addAll(meaning.synonyms, source["synonyms"]);
      addAll(meaning.antonyms, source["antonyms"]);
      for (const JsonObjectConst item : source["definitions"].as<JsonArrayConst>()) {
        addAll(meaning.synonyms, item["synonyms"]);
        addAll(meaning.antonyms, item["antonyms"]);
        DictionaryDefinition definition;
        definition.text = shortened(item["definition"]);
        definition.example = shortened(item["example"]);
        if (!definition.text.empty() && meaning.definitions.size() < mostDefinitions) meaning.definitions.push_back(std::move(definition));
      }
    }
  }
  dropEmptyMeanings(entry);
  entry.service = "dictionaryapi.dev";
  return entry;
}

DictionaryEntry parseFreeDictionary(JsonObjectConst answer) {
  DictionaryEntry entry;
  entry.word = answer["word"] | "";
  entry.sourceUrl = answer["source"]["url"] | "";
  entry.licence = answer["source"]["license"]["name"] | "";
  for (const JsonObjectConst part : answer["entries"].as<JsonArrayConst>()) {
    if (entry.meanings.size() >= mostMeanings) break;
    for (const JsonObjectConst pronunciation : part["pronunciations"].as<JsonArrayConst>()) {
      if (std::string(pronunciation["type"] | "ipa") == "ipa") addUnique(entry.phonetics, pronunciation["text"] | "", mostPhonetics);
    }
    DictionaryMeaning& meaning = meaningFor(entry, part["partOfSpeech"] | "");
    for (const JsonObjectConst sense : part["senses"].as<JsonArrayConst>()) addSense(meaning, sense, 0);
    addAll(meaning.synonyms, part["synonyms"]);
    addAll(meaning.antonyms, part["antonyms"]);
  }
  dropEmptyMeanings(entry);
  entry.service = "FreeDictionaryAPI.com";
  return entry;
}

void DictionaryEntry::write(JsonObject target) const {
  target["word"] = word;
  target["audio"] = audioUrl;
  target["service"] = service;
  target["source"] = sourceUrl;
  target["licence"] = licence;
  for (const std::string& text : phonetics) target["phonetics"].add(text);
  for (const DictionaryMeaning& meaning : meanings) {
    const JsonObject item = target["meanings"].add<JsonObject>();
    item["part"] = meaning.partOfSpeech;
    for (const std::string& text : meaning.synonyms) item["synonyms"].add(text);
    for (const std::string& text : meaning.antonyms) item["antonyms"].add(text);
    for (const DictionaryDefinition& definition : meaning.definitions) {
      const JsonObject line = item["definitions"].add<JsonObject>();
      line["text"] = definition.text;
      if (!definition.label.empty()) line["label"] = definition.label;
      if (!definition.example.empty()) line["example"] = definition.example;
    }
  }
}

DictionaryEntry DictionaryEntry::read(JsonObjectConst source) {
  DictionaryEntry entry;
  entry.word = source["word"] | "";
  entry.audioUrl = source["audio"] | "";
  entry.service = source["service"] | "";
  entry.sourceUrl = source["source"] | "";
  entry.licence = source["licence"] | "";
  for (const JsonVariantConst text : source["phonetics"].as<JsonArrayConst>()) entry.phonetics.push_back(text | "");
  for (const JsonObjectConst item : source["meanings"].as<JsonArrayConst>()) {
    DictionaryMeaning meaning;
    meaning.partOfSpeech = item["part"] | "";
    for (const JsonVariantConst text : item["synonyms"].as<JsonArrayConst>()) meaning.synonyms.push_back(text | "");
    for (const JsonVariantConst text : item["antonyms"].as<JsonArrayConst>()) meaning.antonyms.push_back(text | "");
    for (const JsonObjectConst line : item["definitions"].as<JsonArrayConst>()) meaning.definitions.push_back({line["text"] | "", line["label"] | "", line["example"] | ""});
    entry.meanings.push_back(std::move(meaning));
  }
  return entry;
}

}  // namespace cyborg
