#include "SearchProviders.h"

#include <algorithm>
#include <cstdlib>

namespace cyborg {

namespace {

constexpr int resultsPerPage = 20;

std::string escaped(std::string_view text) {
  std::string result;
  for (const char c : text) c == '<' ? result += "&lt;" : c == '&' ? result += "&amp;" : c == '"' ? result += "&quot;" : result += c;
  return result;
}

}  // namespace

const char* SearchProviders::nameOf(SearchProvider provider) {
  static constexpr const char* names[] = {"DuckDuckGo", "Marginalia", "Own address"};
  return names[static_cast<int>(provider)];
}

const char* SearchProviders::describe(SearchProvider provider) {
  static constexpr const char* texts[] = {"The whole web, without a profile of you", "Small, independent websites, mostly texts", "Any search page, such as a SearXNG server"};
  return texts[static_cast<int>(provider)];
}

web::Url SearchProviders::ownPage(const std::string& words, int page) {
  web::Url url;
  url.scheme = "search";
  url.path = web::formEncode(words);
  url.query = "?page=" + std::to_string(page);
  return url;
}

web::Url SearchProviders::addressFor(const std::string& words) const {
  web::Url url;
  if (options.provider == SearchProvider::Marginalia) return ownPage(words, 1);
  if (options.provider == SearchProvider::Own) {
    std::string address = options.ownSearch;
    const size_t place = address.find("%s");
    if (place != std::string::npos && web::parseUrl(address.replace(place, 2, web::formEncode(words)), url) && url.isWeb()) return url;
  }
  web::parseUrl("https://html.duckduckgo.com/html/?q=" + web::formEncode(words), url);
  return url;
}

std::string SearchProviders::wordsIn(const web::Url& url) {
  if (isOwnPage(url)) return web::percentDecode(url.path, true);
  return url.site() == "duckduckgo.com" ? web::queryValue(url, "q") : "";
}

void SearchProviders::fetch(const web::Url& url, Handler whenDone) {
  const std::string words = wordsIn(url);
  const int page = std::max(1, std::atoi(web::queryValue(url, "page").c_str()));
  HttpRequest request;
  request.url = "https://api2.marginalia-search.com/search?query=" + web::formEncode(words) + "&count=" + std::to_string(resultsPerPage) + "&page=" + std::to_string(page);
  request.headers = {{"API-Key", options.marginaliaKey.empty() ? "public" : options.marginaliaKey}, {"Accept", "application/json"}};
  request.timeoutMs = 20000;
  request.acceptsPacked = true;
  ticket = system.web.get(request, [words, page, whenDone = std::move(whenDone)](const WebResponse& response) {
    if (response.error != WebError::None) {
      const bool isBusy = response.status == 429 || response.status == 503;
      return whenDone("", isBusy ? "Marginalia is busy: everyone without a key of their own shares one allowance. Try again in a minute, or choose another search engine in the settings." : cyborg::describe(response.error));
    }
    JsonDocument document(LargeJsonAllocator::instance());
    if (deserializeJson(document, response.body.data(), response.body.size())) return whenDone("", "The answer of the search engine could not be read.");
    const JsonArrayConst results = document["results"];
    std::string html = "<title>" + escaped(words) + "</title><style>h3{font-size:19px;margin:18px 0 2px}p{margin:2px 0}.a{font-size:13px;opacity:.7}.n{margin:24px 0}</style><h1 style='font-size:22px'>" + escaped(words) + "</h1>";
    int count = 0;
    for (const JsonObjectConst result : results) {
      const std::string address = result["url"] | "", title = result["title"] | "", description = result["description"] | "";
      web::Url target;
      if (!web::parseUrl(address, target) || !target.isWeb()) continue;
      ++count;
      html += "<h3><a href=\"" + escaped(address) + "\">" + escaped(title.empty() ? address : title) + "</a></h3><p class=a>" + escaped(target.host + target.path) + "</p><p>" + escaped(description) + "</p>";
    }
    if (count == 0) html += page == 1 ? "<p>Nothing was found. This search engine only knows a small part of the web; shorter questions work best.</p>" : "<p>There are no more results.</p>";
    if (page > 1 || count >= resultsPerPage) {
      html += "<p class=n>";
      if (page > 1) html += "<a href=\"" + ownPage(words, page - 1).text() + "\">Previous</a> &nbsp; ";
      if (count >= resultsPerPage) html += "<a href=\"" + ownPage(words, page + 1).text() + "\">More results</a>";
      html += "</p>";
    }
    html += "<hr><p class=a>Results by <a href=\"https://marginalia-search.com/\">Marginalia Search</a>, CC BY-NC-SA 4.0</p>";
    whenDone(html, "");
  });
}

web::Url SearchProviders::withoutDetour(const web::Url& url) {
  if (url.site() != "duckduckgo.com" || !url.path.starts_with("/l/")) return url;
  web::Url target;
  return web::parseUrl(web::queryValue(url, "uddg"), target) && target.isWeb() ? target : url;
}

const char* SearchProviders::compactStyle(const web::Url& url) {
  if (url.host != "html.duckduckgo.com") return nullptr;
  return ".frm__select,.feedback-btn,.result__icon,.header__logo-wrap,.zci__more-at__icon{display:none}"
         ".result{margin:0 0 20px}.result__title{font-size:19px;margin:0 0 2px}.result__title a{text-decoration:none}"
         ".result__url{font-size:13px;color:#4a7a4a;text-decoration:none}.result__snippet{color:#000;text-decoration:none}.nav-link{margin:16px 0}";
}

bool SearchProviders::asksForHuman(const web::Url& url, const web::Document& document, int status) {
  return url.site() == "duckduckgo.com" && (document.findById("challenge-form") != web::noNode || status == 202);
}

}  // namespace cyborg
