#pragma once

#include <string>
#include <vector>

#include "../../core/System.h"
#include "../../web/Cookies.h"

namespace cyborg {

enum class SearchProvider : uint8_t { DuckDuckGo, Marginalia, Own };
enum class ScriptRule : uint8_t { Never, WhenNeeded, Always };
enum class CookieRule : uint8_t { Off, ThisVisit, Kept };

struct BrowserOptions {
  SearchProvider provider = SearchProvider::DuckDuckGo;
  std::string ownSearch;                 // An address with %s in the place of the words.
  std::string marginaliaKey = "public";  // The key that service shares among everyone without one of their own.

  int textSize = 1;            // Index into textSizes.
  bool showsImages = true;
  bool startsInReader = false;
  bool darkPages = true;       // Reverses the lightness of light pages.
  bool usesPageStyles = true;
  ScriptRule scripts = ScriptRule::WhenNeeded;

  bool keepsHistory = false;
  bool keepsSearches = false;
  bool blocksTrackers = true;
  CookieRule cookies = CookieRule::ThisVisit;
  bool thirdPartyCookies = false;
  bool cachesOnCard = false;
  std::string downloadFolder;  // Empty for "Downloads" on the card, or on internal storage without one.

  // Limits
  int largestPageKb = 1024;
  int largestFileKb = 2048;    // Style sheets and pictures.
  int widestPicture = 4000;    // Of the original, in pixels.
  int mostRedirects = 10;
  int deepest = 90;
  int cacheKb = 768;
  int longestSeconds = 60;
  int scriptsKb = 768;         // Of one page together.
  int parallelRequests = 2;
  int parallelDownloads = 1;
};

struct TextSize {
  const char* name;
  int pixels;  // Of 16 CSS pixels, the usual size of text.
};
inline constexpr TextSize textSizes[] = {{"Small", 20}, {"Medium", 23}, {"Large", 26}, {"Very large", 32}};
inline constexpr int textSizeCount = 4;

struct Bookmark {
  std::string address, title;
};
struct Visit {
  std::string address, title;
  int64_t timeUtc = 0;
};

// What the browser remembers between visits: options and bookmarks always, everything else only when asked to.
class BrowserStore {
 public:
  explicit BrowserStore(System& owner) : system(owner) {}
  void load();
  void save() const;

  BrowserOptions options;

  const std::vector<Bookmark>& bookmarks() const { return marked; }
  bool isBookmarked(const std::string& address) const;
  void setBookmark(const std::string& address, const std::string& title, bool isWanted);
  void renameBookmark(const std::string& address, const std::string& title);
  void moveBookmarkUp(const std::string& address);

  const std::vector<Visit>& history() const { return visits; }       // Newest first.
  const std::vector<std::string>& searches() const { return searched; }
  void noteVisit(const std::string& address, const std::string& title);
  void noteSearch(const std::string& words);
  void forgetVisit(const std::string& address);
  void clearHistory();
  void clearSearches();

  void loadCookies(web::CookieJar& jar) const;
  void saveCookies(const web::CookieJar& jar) const;

 private:
  static constexpr size_t mostVisits = 200, mostSearches = 30, mostBookmarks = 200;

  System& system;
  std::vector<Bookmark> marked;
  std::vector<Visit> visits;
  std::vector<std::string> searched;
};

}  // namespace cyborg
