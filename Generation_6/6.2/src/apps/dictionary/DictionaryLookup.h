#pragma once

#include <functional>
#include <string>
#include <vector>

#include "../../core/System.h"
#include "../../services/DocumentCache.h"
#include "DictionaryEntry.h"

namespace cyborg {

// Finds words: first among the saved ones, then at dictionaryapi.dev, and when that service does not answer or does
// not know the word, at freedictionaryapi.com. Both take their texts from Wiktionary.
class DictionaryLookup {
 public:
  enum class Outcome : uint8_t { Found, Unknown, Failed };
  struct Result {
    Outcome outcome = Outcome::Failed;
    DictionaryEntry entry;
    bool isSaved = false;      // From the cache.
    std::string problem;       // Why it failed.
  };
  using Handler = std::function<void(const Result&)>;

  explicit DictionaryLookup(System& owner);
  void begin();

  void find(const std::string& word, Handler whenDone);  // Replaces a search that is still running.
  void cancel() { request.cancel(); }

  const std::vector<std::string>& history() const { return searched; }  // Newest first.
  const std::vector<std::string>& favourites() const { return starred; }
  bool isFavourite(const std::string& word) const;
  void setFavourite(const std::string& word, bool favourite);
  void clearHistory();
  size_t savedWords() const { return cache.count(); }
  void clearSaved();  // Favourites stay.

 private:
  void askFirst(const std::string& word, Handler whenDone);
  void askSecond(const std::string& word, bool isUnknownToFirst, Handler whenDone);
  void finish(const std::string& word, Result result, const Handler& whenDone);
  void remember(const std::string& word);
  void save() const;

  System& system;
  DocumentCache cache;
  WebService::Ticket request;
  std::vector<std::string> searched;
  std::vector<std::string> starred;
};

}  // namespace cyborg
