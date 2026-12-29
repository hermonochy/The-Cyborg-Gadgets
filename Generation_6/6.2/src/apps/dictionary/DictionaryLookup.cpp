#include "DictionaryLookup.h"

#include <algorithm>

namespace cyborg {

namespace {

constexpr const char* storeName = "dictionary";
constexpr const char* cacheName = "words";
constexpr size_t savedEntries = 200;
constexpr size_t historyEntries = 40;
constexpr size_t mostFavourites = 100;  // They must fit in the cache together with some room for new words.
constexpr uint32_t firstTimeoutMs = 6000;   // It has been out of order for days before; the second one should not wait long.
constexpr uint32_t avoidFirstMs = 600000;
constexpr size_t largestAnswer = 256 * 1024;

uint32_t firstFailedAtMs = 0;

bool parse(const WebResponse& response, JsonDocument& document) {
  return !response.body.empty() && deserializeJson(document, response.body.data(), response.body.size(), DeserializationOption::NestingLimit(16)) == DeserializationError::Ok;
}

void moveToFront(std::vector<std::string>& list, const std::string& word, size_t limit) {
  const auto isSame = [key = cacheKey(word)](const std::string& item) { return cacheKey(item) == key; };
  list.erase(std::remove_if(list.begin(), list.end(), isSame), list.end());
  list.insert(list.begin(), word);
  if (list.size() > limit) list.resize(limit);
}

}  // namespace

DictionaryLookup::DictionaryLookup(System& owner) : system(owner), cache(owner.store, owner.time, cacheName, savedEntries) {}

void DictionaryLookup::begin() {
  cache.begin();
  JsonDocument document(LargeJsonAllocator::instance());
  if (!system.store.load(storeName, document)) return;
  for (const JsonVariantConst word : document["history"].as<JsonArrayConst>()) searched.push_back(word | "");
  for (const JsonVariantConst word : document["favourites"].as<JsonArrayConst>()) starred.push_back(word | "");
}

void DictionaryLookup::save() const {
  JsonDocument document(LargeJsonAllocator::instance());
  document["history"].to<JsonArray>();
  document["favourites"].to<JsonArray>();
  for (const std::string& word : searched) document["history"].add(word);
  for (const std::string& word : starred) document["favourites"].add(word);
  system.store.save(storeName, document);
}

void DictionaryLookup::find(const std::string& typed, Handler whenDone) {
  request.cancel();
  const std::string word = tidyWord(typed);
  JsonDocument document(LargeJsonAllocator::instance());
  if (cache.load(cacheKey(word), document)) {
    Result result;
    result.entry = DictionaryEntry::read(document.as<JsonObjectConst>());
    if (result.entry.isValid()) {
      result.outcome = Outcome::Found;
      result.isSaved = true;
      remember(result.entry.word);
      whenDone(result);
      return;
    }
  }
  const bool avoidsFirst = firstFailedAtMs != 0 && uptimeMs() - firstFailedAtMs < avoidFirstMs;
  avoidsFirst ? askSecond(word, false, std::move(whenDone)) : askFirst(word, std::move(whenDone));
}

void DictionaryLookup::askFirst(const std::string& word, Handler whenDone) {
  HttpRequest wanted;
  wanted.url = dictionaryApiUrl(word);
  wanted.timeoutMs = firstTimeoutMs;
  wanted.largestBody = largestAnswer;
  request = system.web.get(wanted, [this, word, whenDone = std::move(whenDone)](const WebResponse& response) {
    if (response.error == WebError::Offline) {
      Result result;
      result.problem = std::string(describe(response.error)) + " Words you have looked up before can still be read.";
      return finish(word, std::move(result), whenDone);
    }
    JsonDocument document(LargeJsonAllocator::instance());
    const bool isReadable = parse(response, document);
    if (response.error == WebError::None && isReadable) {
      Result result;
      result.entry = parseDictionaryApi(document.as<JsonArrayConst>());
      if (result.entry.isValid()) {
        firstFailedAtMs = 0;
        result.outcome = Outcome::Found;
        return finish(word, std::move(result), whenDone);
      }
    }
    // While it was out of order, this service also answered "not found" for every word, but without its usual text.
    const bool isUnknown = isReadable && saysNotFound(document.as<JsonObjectConst>());
    if (!isUnknown) firstFailedAtMs = std::max<uint32_t>(1, uptimeMs());
    askSecond(word, isUnknown, whenDone);
  });
}

void DictionaryLookup::askSecond(const std::string& word, bool isUnknownToFirst, Handler whenDone) {
  HttpRequest wanted;
  wanted.url = freeDictionaryUrl(word);
  wanted.largestBody = largestAnswer;
  request = system.web.get(wanted, [this, word, isUnknownToFirst, whenDone = std::move(whenDone)](const WebResponse& response) {
    Result result;
    JsonDocument document(LargeJsonAllocator::instance());
    const bool isReadable = parse(response, document);
    if (response.error == WebError::None && isReadable) {
      result.entry = parseFreeDictionary(document.as<JsonObjectConst>());
      result.outcome = result.entry.isValid() ? Outcome::Found : Outcome::Unknown;
    } else if (isUnknownToFirst || response.status == 404) {
      result.outcome = Outcome::Unknown;
    } else {
      result.problem = response.error == WebError::None ? "The answer could not be read." : describe(response.error);
      if (response.status == 429) result.problem = "Too many words were looked up in a short time. Try again later.";
    }
    finish(word, std::move(result), whenDone);
  });
}

void DictionaryLookup::finish(const std::string& word, Result result, const Handler& whenDone) {
  if (result.outcome == Outcome::Found) {
    JsonDocument document(LargeJsonAllocator::instance());
    result.entry.write(document.to<JsonObject>());
    cache.save(cacheKey(word), document);
    if (isFavourite(word)) cache.setProtected(cacheKey(word), true);
    remember(result.entry.word);
  }
  whenDone(result);
}

void DictionaryLookup::remember(const std::string& word) {
  if (!searched.empty() && searched.front() == word) return;
  moveToFront(searched, word, historyEntries);
  save();
}

bool DictionaryLookup::isFavourite(const std::string& word) const {
  return std::any_of(starred.begin(), starred.end(), [key = cacheKey(word)](const std::string& item) { return cacheKey(item) == key; });
}

void DictionaryLookup::setFavourite(const std::string& word, bool favourite) {
  if (favourite) {
    moveToFront(starred, word, mostFavourites);
  } else {
    starred.erase(std::remove_if(starred.begin(), starred.end(), [key = cacheKey(word)](const std::string& item) { return cacheKey(item) == key; }), starred.end());
  }
  cache.setProtected(cacheKey(word), favourite);
  save();
}

void DictionaryLookup::clearHistory() {
  searched.clear();
  save();
}

void DictionaryLookup::clearSaved() { cache.clear(false); }

}  // namespace cyborg
