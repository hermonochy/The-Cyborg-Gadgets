#pragma once

#include <functional>
#include <list>
#include <memory>
#include <string>

#include "../../core/System.h"
#include "../../web/Cookies.h"
#include "../../web/Url.h"
#include "BrowserStore.h"

namespace cyborg {

struct WebResource {
  web::Url url;  // After redirections.
  int status = 0;
  std::string contentType;
  std::string allowedOrigin;  // Whose scripts may read it, besides those of its own site.
  LargeVector<char> body;
  bool isWhole = true;  // Otherwise the body was only handed on, or its end is missing.
};

// The resources used last, up to a number of bytes.
class ResourceCache {
 public:
  std::shared_ptr<const WebResource> find(const std::string& address);
  void add(const std::string& address, std::shared_ptr<const WebResource> resource, size_t largestTotal);
  void clear();
  size_t bytes() const { return total; }

 private:
  struct Entry {
    std::string address;
    std::shared_ptr<const WebResource> resource;
  };
  std::list<Entry> entries;  // Latest first.
  size_t total = 0;
};

// An optional second cache on the SD card, for reading without a connection.
class CardCache {
 public:
  explicit CardCache(System& owner) : system(owner) {}
  void find(const std::string& address, bool mayBeOld, std::function<void(std::shared_ptr<const WebResource>)> whenDone);
  void add(const std::string& address, const std::shared_ptr<const WebResource>& resource);
  void prune();  // Deletes the oldest files beyond a certain total.
  void clear();

 private:
  std::string pathOf(const std::string& address) const;
  System& system;
};

struct WebRequest {
  enum class Kind : uint8_t { Page, Sheet, Picture, Script, Data };
  Kind kind = Kind::Page;
  web::Url url;
  web::Url page;                  // The page that needs it. For a page itself, the one that led here.
  bool isPost = false;
  std::string body, bodyType;
  bool ignoresCache = false;
  std::vector<std::pair<std::string, std::string>> headers;  // Further ones that a script asks for.
  bool sendsCookies = true;
};

struct WebAnswer {
  WebError error = WebError::None;
  std::string problem;            // Words for the reader.
  bool isBlocked = false;         // A tracker, or an insecure part of a secure page.
  bool isFromCard = false;        // Because there is no connection.
  int status = 0;
  bool isCut = false;             // At the largest size the reader allows.
  std::string detail;             // More about a failure, for the page report.
  std::shared_ptr<const WebResource> resource;  // Also of error pages.
};

// What became of everything a page asked for, newest last. For readers who want to know why something is missing.
class PageReport {
 public:
  void clear() { lines.clear(); }
  void add(std::string line);
  const std::vector<std::string>& all() const { return lines; }

 private:
  static constexpr size_t mostLines = 60;
  std::vector<std::string> lines;
};

// Fetches everything a page needs: keeps to the limits, follows redirections, takes care of cookies and caches, and
// leaves out what the reader does not want.
class WebLoader {
 public:
  using Handler = std::function<void(const WebAnswer&)>;
  // Runs on a web task as data arrives, for pages. Refusing the headers ends the request with WebError::Cancelled.
  struct Stream {
    std::function<bool(const HttpHeaders&, const web::Url&)> onHeaders = nullptr;
    std::function<bool(const uint8_t*, size_t)> onData = nullptr;
  };
  struct Load;                         // Dropping it cancels the request.
  using Ticket = std::shared_ptr<Load>;

  WebLoader(System& owner, BrowserStore& browserStore) : system(owner), store(browserStore), card(owner) {}

  [[nodiscard]] Ticket fetch(WebRequest request, Stream stream, Handler whenDone);

  bool isPrivate() const { return privately; }
  void setPrivate(bool wanted);        // Leaving private mode forgets everything from it.
  web::CookieJar& cookies() { return privately ? privateCookies : ordinaryCookies; }
  // For scripts, on any task. Cookies that are none of their business stay out.
  std::string cookiesFor(const web::Url& page);
  void setCookieFrom(const web::Url& page, const std::string& text);
  void applyOptions();
  void clearCaches();
  void freeMemory() { cache.clear(); }
  size_t cachedBytes() const { return cache.bytes(); }
  PageReport report;
  // What browsers send with every request, for downloads.
  HttpRequest prepare(const WebRequest& request);

 private:
  void send(const Ticket& load);
  void receive(const Ticket& load, const WebResponse& response);
  void finish(const Ticket& load, const WebAnswer& answer);
  void answerFrom(const Ticket& load, const std::shared_ptr<const WebResource>& resource, bool isFromCard);

  System& system;
  BrowserStore& store;
  web::CookieJar ordinaryCookies, privateCookies;
  ResourceCache cache;
  CardCache card;
  Mutex cookieLock;
  std::atomic<bool> privately{false};
};

}  // namespace cyborg
