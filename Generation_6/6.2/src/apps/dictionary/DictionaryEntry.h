#pragma once

#include <ArduinoJson.h>

#include <string>
#include <vector>

namespace cyborg {

struct DictionaryDefinition {
  std::string text;
  std::string label;  // "archaic", "transitive"; may be empty.
  std::string example;
};

struct DictionaryMeaning {
  std::string partOfSpeech;
  std::vector<DictionaryDefinition> definitions;
  std::vector<std::string> synonyms;
  std::vector<std::string> antonyms;
};

struct DictionaryEntry {
  std::string word;
  std::vector<std::string> phonetics;  // IPA, such as "/həˈləʊ/".
  std::string audioUrl;                // An MP3 file; empty when none is offered.
  std::vector<DictionaryMeaning> meanings;
  std::string service;                 // Who answered.
  std::string sourceUrl;               // The Wiktionary page both services take their texts from.
  std::string licence;

  bool isValid() const { return !word.empty() && !meanings.empty(); }
  void write(JsonObject target) const;            // The compact form kept in the cache.
  static DictionaryEntry read(JsonObjectConst source);
};

std::string dictionaryApiUrl(const std::string& word);
DictionaryEntry parseDictionaryApi(JsonArrayConst answer);  // dictionaryapi.dev
bool saysNotFound(JsonObjectConst answer);                  // Its explicit "No Definitions Found", unlike a mere failure.

std::string freeDictionaryUrl(const std::string& word);
DictionaryEntry parseFreeDictionary(JsonObjectConst answer);  // freedictionaryapi.com

std::string tidyWord(const std::string& typed);  // Without spaces around it and doubled ones inside.
std::string cacheKey(const std::string& word);   // The same for "Hello" and "hello".

}  // namespace cyborg
