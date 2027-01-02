#pragma once

#include <functional>
#include <string>

#include "../../web/Document.h"
#include "BrowserStore.h"
#include "WebLoader.h"

namespace cyborg {

// Turns words into a page of results. DuckDuckGo's page for browsers without scripts is opened like any other page;
// Marginalia offers its results to programs, and the browser writes a page of its own from them.
class SearchProviders {
 public:
  using Handler = std::function<void(const std::string& html, const std::string& problem)>;

  SearchProviders(System& owner, const BrowserOptions& browserOptions) : system(owner), options(browserOptions) {}

  static const char* nameOf(SearchProvider provider);
  static const char* describe(SearchProvider provider);

  web::Url addressFor(const std::string& words) const;    // "search:words?page=1" for pages the browser writes itself.
  static bool isOwnPage(const web::Url& url) { return url.scheme == "search"; }
  static web::Url ownPage(const std::string& words, int page);
  static std::string wordsIn(const web::Url& url);        // What was searched for on a page of results; empty for others.

  void fetch(const web::Url& url, Handler whenDone);      // For the browser's own pages of results.
  void cancel() { ticket.cancel(); }

  // Some search engines lead through an address of their own. Gives the real one.
  static web::Url withoutDetour(const web::Url& url);
  // Style rules that make a known page of results fit a small screen; null for every other page.
  static const char* compactStyle(const web::Url& url);
  static bool asksForHuman(const web::Url& url, const web::Document& document, int status);

 private:
  System& system;
  const BrowserOptions& options;
  WebService::Ticket ticket;
};

}  // namespace cyborg
