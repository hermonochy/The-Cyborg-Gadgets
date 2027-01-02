#include "BrowserStore.h"

#include <algorithm>

namespace cyborg {

namespace {
constexpr const char* storeName = "browser";
constexpr const char* cookieStore = "browser-cookies";

template <typename T>
void read(JsonObjectConst source, const char* name, T& value) {
  value = source[name] | value;
}
void read(JsonObjectConst source, const char* name, std::string& value) {
  if (const char* text = source[name]) value = text;
}
void read(JsonObjectConst source, const char* name, int& value, int lowest, int highest) { value = std::clamp(source[name] | value, lowest, highest); }
}  // namespace

void BrowserStore::load() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!system.store.load(storeName, document)) return;
  const JsonObjectConst source = document["options"];
  options.provider = static_cast<SearchProvider>(std::clamp(source["provider"] | 0, 0, 2));
  options.cookies = static_cast<CookieRule>(std::clamp(source["cookies"] | 1, 0, 2));
  read(source, "ownSearch", options.ownSearch);
  read(source, "marginaliaKey", options.marginaliaKey);
  read(source, "textSize", options.textSize, 0, textSizeCount - 1);
  read(source, "images", options.showsImages);
  read(source, "reader", options.startsInReader);
  read(source, "dark", options.darkPages);
  read(source, "styles", options.usesPageStyles);
  read(source, "keepHistory", options.keepsHistory);
  read(source, "keepSearches", options.keepsSearches);
  read(source, "blockTrackers", options.blocksTrackers);
  read(source, "thirdParties", options.thirdPartyCookies);
  read(source, "cardCache", options.cachesOnCard);
  read(source, "downloads", options.downloadFolder);
  read(source, "pageKb", options.largestPageKb, 64, 3072);
  read(source, "fileKb", options.largestFileKb, 64, 4096);
  read(source, "widest", options.widestPicture, 500, 12000);
  read(source, "redirects", options.mostRedirects, 1, 20);
  read(source, "deepest", options.deepest, 20, 90);
  read(source, "cacheKb", options.cacheKb, 0, 2048);
  read(source, "seconds", options.longestSeconds, 10, 300);
  read(source, "scriptsKb", options.scriptsKb, 64, 2048);
  int scripts = static_cast<int>(options.scripts);
  read(source, "scripts", scripts, 0, 2);
  options.scripts = static_cast<ScriptRule>(scripts);
  read(source, "parallel", options.parallelRequests, 1, WebService::mostParallel);
  read(source, "parallelDownloads", options.parallelDownloads, 1, WebService::mostDownloads);
  for (const JsonObjectConst item : document["bookmarks"].as<JsonArrayConst>()) marked.push_back({item["a"] | "", item["t"] | ""});
  for (const JsonObjectConst item : document["history"].as<JsonArrayConst>()) visits.push_back({item["a"] | "", item["t"] | "", item["w"] | int64_t{0}});
  for (const JsonVariantConst item : document["searches"].as<JsonArrayConst>()) searched.emplace_back(item | "");
}

void BrowserStore::save() const {
  JsonDocument document(LargeJsonAllocator::instance());
  const JsonObject target = document["options"].to<JsonObject>();
  target["provider"] = static_cast<int>(options.provider);
  target["cookies"] = static_cast<int>(options.cookies);
  target["ownSearch"] = options.ownSearch;
  target["marginaliaKey"] = options.marginaliaKey;
  target["textSize"] = options.textSize;
  target["images"] = options.showsImages;
  target["reader"] = options.startsInReader;
  target["dark"] = options.darkPages;
  target["styles"] = options.usesPageStyles;
  target["keepHistory"] = options.keepsHistory;
  target["keepSearches"] = options.keepsSearches;
  target["blockTrackers"] = options.blocksTrackers;
  target["thirdParties"] = options.thirdPartyCookies;
  target["cardCache"] = options.cachesOnCard;
  target["downloads"] = options.downloadFolder;
  target["pageKb"] = options.largestPageKb;
  target["fileKb"] = options.largestFileKb;
  target["widest"] = options.widestPicture;
  target["redirects"] = options.mostRedirects;
  target["deepest"] = options.deepest;
  target["cacheKb"] = options.cacheKb;
  target["seconds"] = options.longestSeconds;
  target["scriptsKb"] = options.scriptsKb;
  target["scripts"] = static_cast<int>(options.scripts);
  target["parallel"] = options.parallelRequests;
  target["parallelDownloads"] = options.parallelDownloads;
  const JsonArray bookmarks = document["bookmarks"].to<JsonArray>();
  for (const Bookmark& bookmark : marked) {
    const JsonObject item = bookmarks.add<JsonObject>();
    item["a"] = bookmark.address;
    item["t"] = bookmark.title;
  }
  if (options.keepsHistory) {
    const JsonArray history = document["history"].to<JsonArray>();
    for (const Visit& visit : visits) {
      const JsonObject item = history.add<JsonObject>();
      item["a"] = visit.address;
      item["t"] = visit.title;
      item["w"] = visit.timeUtc;
    }
  }
  if (options.keepsSearches) {
    const JsonArray searches = document["searches"].to<JsonArray>();
    for (const std::string& words : searched) searches.add(words);
  }
  system.store.save(storeName, document);
}

bool BrowserStore::isBookmarked(const std::string& address) const {
  return std::any_of(marked.begin(), marked.end(), [&](const Bookmark& bookmark) { return bookmark.address == address; });
}

void BrowserStore::setBookmark(const std::string& address, const std::string& title, bool isWanted) {
  std::erase_if(marked, [&](const Bookmark& bookmark) { return bookmark.address == address; });
  if (isWanted && marked.size() < mostBookmarks) marked.insert(marked.begin(), {address, title.empty() ? address : title});
  save();
}

void BrowserStore::renameBookmark(const std::string& address, const std::string& title) {
  for (Bookmark& bookmark : marked) {
    if (bookmark.address == address) bookmark.title = title;
  }
  save();
}

void BrowserStore::moveBookmarkUp(const std::string& address) {
  for (size_t index = 1; index < marked.size(); ++index) {
    if (marked[index].address != address) continue;
    std::swap(marked[index], marked[index - 1]);
    return save();
  }
}

void BrowserStore::noteVisit(const std::string& address, const std::string& title) {
  if (!options.keepsHistory) return;
  std::erase_if(visits, [&](const Visit& visit) { return visit.address == address; });
  visits.insert(visits.begin(), {address, title, system.time.nowUtc()});
  if (visits.size() > mostVisits) visits.resize(mostVisits);
  save();
}

void BrowserStore::noteSearch(const std::string& words) {
  if (!options.keepsSearches) return;
  std::erase(searched, words);
  searched.insert(searched.begin(), words);
  if (searched.size() > mostSearches) searched.resize(mostSearches);
  save();
}

void BrowserStore::forgetVisit(const std::string& address) {
  std::erase_if(visits, [&](const Visit& visit) { return visit.address == address; });
  save();
}

void BrowserStore::clearHistory() {
  visits.clear();
  save();
}

void BrowserStore::clearSearches() {
  searched.clear();
  save();
}

void BrowserStore::loadCookies(web::CookieJar& jar) const {
  JsonDocument document(LargeJsonAllocator::instance());
  if (options.cookies != CookieRule::Kept || !system.store.load(cookieStore, document)) return;
  for (const JsonObjectConst item : document["cookies"].as<JsonArrayConst>()) {
    web::Cookie cookie;
    cookie.name = item["n"] | "";
    cookie.value = item["v"] | "";
    cookie.domain = item["d"] | "";
    cookie.path = item["p"] | "/";
    cookie.expiresUtc = item["e"] | int64_t{0};
    const int flags = item["f"] | 0;
    cookie.isHostOnly = flags & 1;
    cookie.isSecure = flags & 2;
    cookie.isStrict = flags & 4;
    cookie.isLax = flags & 8;
    cookie.isHttpOnly = flags & 16;
    if (cookie.expiresUtc > system.time.nowUtc()) jar.add(std::move(cookie));
  }
}

void BrowserStore::saveCookies(const web::CookieJar& jar) const {
  if (options.cookies != CookieRule::Kept) {
    if (system.store.contains(cookieStore)) system.store.erase(cookieStore);
    return;
  }
  JsonDocument document(LargeJsonAllocator::instance());
  const JsonArray list = document["cookies"].to<JsonArray>();
  for (const web::Cookie& cookie : jar.all()) {
    if (cookie.expiresUtc == 0) continue;
    const JsonObject item = list.add<JsonObject>();
    item["n"] = cookie.name;
    item["v"] = cookie.value;
    item["d"] = cookie.domain;
    item["p"] = cookie.path;
    item["e"] = cookie.expiresUtc;
    item["f"] = (cookie.isHostOnly ? 1 : 0) | (cookie.isSecure ? 2 : 0) | (cookie.isStrict ? 4 : 0) | (cookie.isLax ? 8 : 0) | (cookie.isHttpOnly ? 16 : 0);
  }
  system.store.save(cookieStore, document);
}

}  // namespace cyborg
