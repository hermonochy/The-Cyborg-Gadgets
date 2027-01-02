#include "Cookies.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "../core/CivilTime.h"
#include "Document.h"

namespace cyborg::web {

int64_t parseHttpDate(std::string_view text) {
  static constexpr const char* months = "janfebmaraprmayjunjulaugsepoctnovdec";
  CivilTime time;
  time.day = 0;
  int month = 0, year = -1;
  bool hasClock = false;
  size_t at = 0;
  while (at < text.size()) {
    const size_t start = at;
    while (at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) || text[at] == ':')) ++at;
    if (at == start) {
      ++at;
      continue;
    }
    const std::string part = lowerCase(text.substr(start, at - start));
    if (part.find(':') != std::string::npos) {
      hasClock = std::sscanf(part.c_str(), "%d:%d:%d", &time.hour, &time.minute, &time.second) >= 2;
    } else if (std::isdigit(static_cast<unsigned char>(part[0]))) {
      const int number = std::atoi(part.c_str());
      if (time.day == 0 && part.size() <= 2) {
        time.day = number;
      } else if (year < 0) {
        year = part.size() <= 2 ? number + (number < 70 ? 2000 : 1900) : number;
      }
    } else if (part.size() >= 3 && month == 0) {
      if (const char* found = std::strstr(months, part.substr(0, 3).c_str()); found && (found - months) % 3 == 0) month = static_cast<int>(found - months) / 3 + 1;
    }
  }
  if (month == 0 || year < 1970 || year > 9999 || time.day < 1 || time.day > 31 || !hasClock) return 0;
  time.year = year;
  time.month = month;
  return toUnixSeconds(time);
}

namespace {

bool isWithin(const std::string& host, const std::string& domain) {
  return host == domain || (host.size() > domain.size() && host.ends_with(domain) && host[host.size() - domain.size() - 1] == '.');
}

bool isUnder(const std::string& path, const std::string& folder) {
  return path.compare(0, folder.size(), folder) == 0 && (path.size() == folder.size() || folder.ends_with('/') || path[folder.size()] == '/');
}

std::string siteOf(const std::string& host) {
  Url url;
  url.scheme = "https";
  url.host = host;
  return url.site();
}

}  // namespace

void CookieJar::add(Cookie cookie) {
  std::erase_if(cookies, [&](const Cookie& other) { return other.name == cookie.name && other.domain == cookie.domain && other.path == cookie.path; });
  const std::string site = siteOf(cookie.domain);
  const auto belongs = [&](const Cookie& other) { return siteOf(other.domain) == site; };
  if (std::count_if(cookies.begin(), cookies.end(), belongs) >= static_cast<std::ptrdiff_t>(mostPerSite)) cookies.erase(std::find_if(cookies.begin(), cookies.end(), belongs));
  if (cookies.size() >= mostCookies) cookies.erase(cookies.begin());
  cookies.push_back(std::move(cookie));
}

void CookieJar::store(const Url& url, const Url& page, const std::vector<std::string>& headers, int64_t nowUtc) {
  if (!isAllowed(url, page)) return;
  for (const std::string& header : headers) {
    if (header.size() > largest) continue;
    Cookie cookie;
    cookie.domain = url.host;
    const size_t slash = url.path.rfind('/');
    cookie.path = slash == std::string::npos || slash == 0 ? "/" : url.path.substr(0, slash);
    bool isFirst = true, isValid = true, hasAge = false;
    for (size_t at = 0; at <= header.size();) {
      const size_t end = std::min(header.find(';', at), header.size());
      const std::string_view part = trimmed(std::string_view(header).substr(at, end - at));
      at = end + 1;
      const size_t equals = part.find('=');
      const std::string_view name = trimmed(part.substr(0, equals)), value = equals == std::string_view::npos ? std::string_view() : trimmed(part.substr(equals + 1));
      if (isFirst) {
        isFirst = false;
        cookie.name = std::string(name);
        cookie.value = std::string(value);
        isValid = !name.empty() && equals != std::string_view::npos;
      } else if (equalsIgnoringCase(name, "domain") && !value.empty()) {
        const std::string domain = lowerCase(value.starts_with('.') ? value.substr(1) : value);
        // A site may share cookies among its own hosts, but not with everyone below "co.uk".
        isValid = isValid && isWithin(url.host, domain) && domain.size() >= url.site().size();
        cookie.domain = domain;
        cookie.isHostOnly = false;
      } else if (equalsIgnoringCase(name, "path") && value.starts_with('/')) {
        cookie.path = std::string(value);
      } else if (equalsIgnoringCase(name, "max-age")) {
        const long long seconds = std::strtoll(std::string(value).c_str(), nullptr, 10);
        cookie.expiresUtc = seconds <= 0 ? 1 : nowUtc + std::min<long long>(seconds, 400LL * secondsPerDay);
        hasAge = true;
      } else if (equalsIgnoringCase(name, "expires") && !hasAge) {
        cookie.expiresUtc = std::min(parseHttpDate(value), nowUtc + 400 * secondsPerDay);
      } else if (equalsIgnoringCase(name, "secure")) {
        cookie.isSecure = true;
      } else if (equalsIgnoringCase(name, "samesite")) {
        cookie.isStrict = equalsIgnoringCase(value, "strict");
        cookie.isLax = equalsIgnoringCase(value, "lax");
      } else if (equalsIgnoringCase(name, "httponly")) {
        cookie.isHttpOnly = true;
      }
    }
    if (!isValid || (cookie.isSecure && !url.isSecure())) continue;
    const bool isPast = cookie.expiresUtc != 0 && cookie.expiresUtc <= nowUtc;
    if (isPast) {
      std::erase_if(cookies, [&](const Cookie& other) { return other.name == cookie.name && other.domain == cookie.domain && other.path == cookie.path; });
    } else {
      add(std::move(cookie));
    }
  }
}

std::string CookieJar::headerFor(const Url& url, const Url& page, const Url* from, bool isPost, int64_t nowUtc, bool forScripts) const {
  if (!isAllowed(url, page)) return "";
  const bool isFromElsewhere = from && from->isWeb() && from->site() != url.site();
  std::vector<const Cookie*> chosen;
  for (const Cookie& cookie : cookies) {
    if (cookie.isHostOnly ? cookie.domain != url.host : !isWithin(url.host, cookie.domain)) continue;
    if (!isUnder(url.path.empty() ? "/" : url.path, cookie.path) || (cookie.isSecure && !url.isSecure()) || (cookie.expiresUtc != 0 && cookie.expiresUtc <= nowUtc)) continue;
    if (forScripts && cookie.isHttpOnly) continue;
    if (isFromElsewhere && (cookie.isStrict || (cookie.isLax && isPost))) continue;
    chosen.push_back(&cookie);
  }
  std::stable_sort(chosen.begin(), chosen.end(), [](const Cookie* a, const Cookie* b) { return a->path.size() > b->path.size(); });
  std::string header;
  for (const Cookie* cookie : chosen) {
    if (header.size() + cookie->name.size() + cookie->value.size() > 3000) break;
    header += (header.empty() ? "" : "; ") + cookie->name + "=" + cookie->value;
  }
  return header;
}

void CookieJar::clearSite(const std::string& site) {
  std::erase_if(cookies, [&](const Cookie& cookie) { return siteOf(cookie.domain) == site; });
}

// ---- Trackers ----

bool isTracker(const Url& url) {
  // Sorted, so that it can be searched quickly.
  static constexpr std::string_view sites[] = {
      "2o7.net", "3lift.com", "addthis.com", "adform.net", "adjust.com", "adnxs.com", "adroll.com", "ads-twitter.com", "adsrvr.org", "advertising.com", "agkn.com", "amazon-adsystem.com", "amplitude.com", "appsflyer.com", "bidswitch.net",
      "bluekai.com", "bounceexchange.com", "branch.io", "casalemedia.com", "chartbeat.com", "chartbeat.net", "clarity.ms", "contextweb.com", "crazyegg.com", "criteo.com", "criteo.net", "crwdcntrl.net", "demdex.net", "doubleclick.net",
      "etracker.com", "everesttech.net", "exelator.com", "facebook.net", "flashtalking.com", "fullstory.com", "gemius.pl", "google-analytics.com", "googleadservices.com", "googlesyndication.com", "googletagmanager.com",
      "googletagservices.com", "gumgum.com", "histats.com", "hotjar.com", "imrworldwide.com", "indexww.com", "ioam.de", "krxd.net", "lijit.com", "mathtag.com", "mgid.com", "mixpanel.com", "moatads.com", "mouseflow.com", "nr-data.net",
      "omtrdc.net", "onesignal.com", "openx.net", "optimizely.com", "outbrain.com", "parsely.com", "permutive.com", "popads.net", "pubmatic.com", "quantserve.com", "revcontent.com", "rlcdn.com", "rubiconproject.com",
      "sail-horizon.com", "scorecardresearch.com", "seedtag.com", "segment.com", "segment.io", "serving-sys.com", "sharethis.com", "sharethrough.com", "smartadserver.com", "spotxchange.com", "statcounter.com", "taboola.com", "tapad.com",
      "teads.tv", "webtrekk.net", "yieldmo.com", "zergnet.com"};
  // Services of companies whose other addresses are ordinary websites.
  static constexpr std::string_view hosts[] = {"adservice.google.com", "an.yandex.ru", "analytics.tiktok.com", "analytics.twitter.com", "bat.bing.com", "counter.yadro.ru", "mc.yandex.ru", "pixel.wp.com", "px.ads.linkedin.com", "stats.wp.com"};
  static_assert(std::is_sorted(std::begin(sites), std::end(sites)) && std::is_sorted(std::begin(hosts), std::end(hosts)));
  if (std::binary_search(std::begin(hosts), std::end(hosts), std::string_view(url.host))) return true;
  if (std::binary_search(std::begin(sites), std::end(sites), std::string_view(url.site()))) return true;
  return url.site() == "facebook.com" && url.path.starts_with("/tr");
}

Url withoutTracking(const Url& url) {
  static constexpr std::string_view names[] = {"_hsenc", "_hsmi", "_openstat", "dclid", "fbclid", "gbraid", "gclid", "gclsrc", "igshid", "mc_cid", "mc_eid", "mkt_tok", "ml_subscriber", "ml_subscriber_hash", "msclkid", "oly_anon_id",
                                                "oly_enc_id", "rb_clickid", "s_cid", "s_kwcid", "srsltid", "ttclid", "twclid", "vero_conv", "vero_id", "wbraid", "wickedid", "yclid", "ysclid"};
  static_assert(std::is_sorted(std::begin(names), std::end(names)));
  Url cleaned = url;
  if (!url.isWeb() || url.query.size() < 2) return cleaned;
  cleaned.query.clear();
  for (size_t at = 1; at <= url.query.size();) {
    const size_t end = std::min(url.query.find('&', at), url.query.size());
    const std::string_view field = std::string_view(url.query).substr(at, end - at);
    const std::string name = lowerCase(field.substr(0, field.find('=')));
    if (!name.starts_with("utm_") && !std::binary_search(std::begin(names), std::end(names), std::string_view(name))) {
      cleaned.query += cleaned.query.empty() ? '?' : '&';
      cleaned.query += field;
    }
    at = end + 1;
  }
  return cleaned;
}

}  // namespace cyborg::web
