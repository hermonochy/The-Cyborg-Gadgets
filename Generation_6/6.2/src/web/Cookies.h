#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Url.h"

namespace cyborg::web {

struct Cookie {
  std::string name, value, domain, path;
  int64_t expiresUtc = 0;  // Zero for as long as the visit lasts.
  bool isHostOnly = true;
  bool isSecure = false;
  bool isStrict = false;   // Not sent when another site leads here.
  bool isLax = false;      // Not sent with forms of another site.
  bool isHttpOnly = false; // None of a script's business.
};

// Small notes that websites leave on the watch and get back with every request. Only the site in the address bar may
// leave any, unless third parties are allowed.
class CookieJar {
 public:
  bool isEnabled = true;
  bool allowsThirdParties = false;

  // page is the address of the page a request belongs to; for the page itself it is the same as url.
  void store(const Url& url, const Url& page, const std::vector<std::string>& headers, int64_t nowUtc);
  // from is the page that led to the request, if any.
  std::string headerFor(const Url& url, const Url& page, const Url* from, bool isPost, int64_t nowUtc, bool forScripts = false) const;

  const std::vector<Cookie>& all() const { return cookies; }
  void add(Cookie cookie);  // From storage.
  void clear() { cookies.clear(); }
  void clearSite(const std::string& site);

 private:
  static constexpr size_t mostCookies = 300, mostPerSite = 40, largest = 4096;
  bool isAllowed(const Url& url, const Url& page) const { return isEnabled && url.isWeb() && (allowsThirdParties || url.site() == page.site()); }

  std::vector<Cookie> cookies;  // Oldest first.
};

int64_t parseHttpDate(std::string_view text);  // Zero when it is not a date.

// Whether an address belongs to a company that follows people from site to site.
bool isTracker(const Url& url);
// The same address without what tells its owner who sent the visitor, in which mail or advertisement, and which visitor
// it is.
Url withoutTracking(const Url& url);

}  // namespace cyborg::web
