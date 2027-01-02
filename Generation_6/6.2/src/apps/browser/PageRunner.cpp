#include "PageRunner.h"

#include <algorithm>
#include <cstdlib>

#include "../../config/Version.h"
#include "../../core/Log.h"
#include "../../hardware/SystemInfo.h"

namespace cyborg {

using web::Name;
using web::NodeId;

namespace {

constexpr size_t mostPieces = 40, largestInline = 48 * 1024;
constexpr size_t leastMemory = 700 * 1024, mostMemory = 2560 * 1024, memoryForThePage = 1400 * 1024;
constexpr int mostExtraRequests = 80, mostAtOnce = 2;
constexpr size_t lettersOfAnArticle = 3000;

// Addresses that only the reader's own network knows. No page from outside has any business there.
bool isPrivateHost(const std::string& host) {
  if (host == "localhost" || host.ends_with(".localhost") || host.ends_with(".local") || host.ends_with(".lan") || host.ends_with(".home") || host.ends_with(".internal") || host.find('.') == std::string::npos) return true;
  int parts[4] = {};
  char rest = 0;
  if (std::sscanf(host.c_str(), "%d.%d.%d.%d%c", &parts[0], &parts[1], &parts[2], &parts[3], &rest) != 4) return host.find(':') != std::string::npos;
  return parts[0] == 10 || parts[0] == 127 || parts[0] == 0 || (parts[0] == 192 && parts[1] == 168) || (parts[0] == 172 && parts[1] >= 16 && parts[1] < 32) || (parts[0] == 169 && parts[1] == 254);
}

bool isRunnable(const web::Document& document, NodeId element, bool& isModule) {
  return document.is(element, Name::script) && web::PageScripts::isRunnable(document.attributeOr(element, Name::type), isModule);
}

}  // namespace

bool wantsScripts(const LoadedPage& page, ScriptRule rule) {
  if (rule == ScriptRule::Never || page.scripts.scripts == 0) return false;
  if (rule == ScriptRule::Always || page.scripts.looksEmpty()) return true;
  if (page.scripts.asksForScripts && page.scripts.letters < lettersOfAnArticle / 2) return true;
  // A page with much to read is fine as it is. A small one with a small program may be nothing without it.
  if (page.scripts.letters >= lettersOfAnArticle) return false;
  int files = 0;
  size_t inlineBytes = 0;
  for (NodeId id = page.document.root(); id != web::noNode; id = page.document.following(id, web::noNode)) {
    bool isModule = false;
    if (!isRunnable(page.document, id, isModule)) continue;
    if (page.document.has(id, Name::src)) ++files;
    if (const NodeId text = page.document[id].firstChild; text != web::noNode) inlineBytes += page.document[text].text.size();
  }
  return files <= 2 && inlineBytes <= largestInline;
}

// ---- Getting started ----

void PageRunner::begin(const web::Url& pageAddress, const PageLook& pageLook) {
  address = pageAddress;
  environment.width = pageLook.width;
  environment.height = pageLook.height;
  environment.scale = static_cast<float>(textSizes[pageLook.textSize].pixels) / 16;
  environment.prefersDark = pageLook.isDark;
  lettersBefore = page->scripts.letters;
  system.deepJobs.submit([self = shared_from_this()] { self->collect(); },
                         [self = shared_from_this()] {
                           if (!self->isStopped) self->fetchPieces();
                         });
}

void PageRunner::stop() {
  if (isStopped.exchange(true)) return;
  tickets.clear();
  // The deep task may be in the middle of a script. That ends at once now, and then everything can go.
  system.deepJobs.submit([self = shared_from_this()] { self->scripts.reset(); });
}

void PageRunner::collect() {
  const web::Document& document = page->document;
  const Name noModule = document.names.find("nomodule");
  bool hasOldWay = false;  // The site has a version for browsers without modules, which is one file and not a hundred.
  std::vector<Piece> atOnce, afterwards;
  for (NodeId id = document.root(); id != web::noNode && atOnce.size() + afterwards.size() < mostPieces; id = document.following(id, web::noNode)) {
    Piece piece;
    piece.element = id;
    if (!isRunnable(document, id, piece.isModule)) continue;
    if (document.has(id, Name::src)) {
      piece.url = web::resolveUrl(page->base, document.attributeOr(id, Name::src));
      if (!piece.url.isWeb()) continue;
    } else if (document[id].firstChild == web::noNode) {
      continue;
    }
    hasOldWay = hasOldWay || (noModule != Name::none && document.has(id, noModule));
    const bool waits = piece.isModule || (piece.url.isWeb() && (document.has(id, document.names.find("defer")) || document.has(id, document.names.find("async"))));
    (waits ? afterwards : atOnce).push_back(std::move(piece));
  }
  atOnce.insert(atOnce.end(), std::make_move_iterator(afterwards.begin()), std::make_move_iterator(afterwards.end()));
  if (hasOldWay) std::erase_if(atOnce, [](const Piece& piece) { return piece.isModule; });
  pieces = std::move(atOnce);
}

void PageRunner::fetchPieces() {
  while (piecesOnTheWay < mostAtOnce && nextPiece < pieces.size()) {
    const size_t index = nextPiece++;
    if (!pieces[index].url.isWeb()) continue;
    if (scriptBytes >= static_cast<size_t>(options.scriptsKb) * 1024) {
      pieces[index].isMissing = hasFailed = true;
      continue;
    }
    ++piecesOnTheWay;
    WebRequest request;
    request.kind = WebRequest::Kind::Script;
    request.url = pieces[index].url;
    request.page = page->base;
    tickets.push_back(loader.fetch(std::move(request), {}, [this, self = weak_from_this(), index](const WebAnswer& result) {
      const auto still = self.lock();
      if (!still || isStopped) return;
      --piecesOnTheWay;
      Piece& piece = pieces[index];
      if (result.error == WebError::None && result.resource) {
        scriptBytes += result.resource->body.size();
        piece.source = result.resource;
      } else {
        piece.isMissing = true;
        hasFailed = hasFailed || !result.isBlocked;
      }
      fetchPieces();
    }));
  }
  if (piecesOnTheWay == 0 && nextPiece >= pieces.size()) start();
}

size_t PageRunner::memoryToSpare() const {
  const size_t free = systeminfo::largeMemory().free;
  return free > memoryForThePage ? std::min(free - memoryForThePage, mostMemory) : 0;
}

void PageRunner::start() {
  tickets.clear();
  const size_t limit = static_cast<size_t>(options.scriptsKb) * 1024;
  if (scriptBytes > limit) {
    loader.report.add("Scripts: more than " + formatBytes(limit) + ", so the page is shown without them");
    hasFailed = true;
  } else if (memoryToSpare() < leastMemory) {
    loader.report.add("Scripts: too little memory left for them");
    hasFailed = true;
  } else {
    web::ScriptLimits limits;
    limits.memory = memoryToSpare();
    limits.userAgent = browserUserAgent;
    auto made = std::make_shared<std::unique_ptr<web::PageScripts>>(std::make_unique<web::PageScripts>(page->document, page->lock, *this, limits, isStopped));
    ++working;
    system.deepJobs.submit(
        [self = shared_from_this(), made] {
          if (self->isStopped || !(*made)->start(self->address, self->page->base, self->environment)) return;
          self->scripts = std::move(*made);
        },
        [self = shared_from_this()] { --self->working; });
    for (const Piece& piece : pieces) {
      if (piece.isMissing) continue;
      run([this, piece](web::PageScripts& engine) {
        std::string_view source;
        if (piece.source) {
          source = {piece.source->body.data(), piece.source->body.size()};
        } else if (const NodeId text = page->document[piece.element].firstChild; text != web::noNode) {
          source = page->document[text].text;
        }
        engine.run(piece.element, source, piece.source ? piece.url.path.substr(piece.url.path.rfind('/') + 1) : "inline", piece.isModule);
      });
    }
    run([](web::PageScripts& engine) { engine.parsed(); });
    run([](web::PageScripts& engine) { engine.loaded(); });
  }
  const auto lettersAfter = std::make_shared<size_t>(lettersBefore);
  run([this, lettersAfter](web::PageScripts&) { *lettersAfter = web::scriptDependence(page->document).letters; },
      [this, lettersAfter] {
        pieces.clear();
        isOver = true;
        isStarted = scripts != nullptr;
        handlers.whenReady(lettersBefore > 500 && *lettersAfter < lettersBefore / 3);
      });
}

void PageRunner::run(std::function<void(web::PageScripts&)> work, std::function<void()> done) {
  struct Outcome {
    bool hasChanged = false, hasNewStyles = false;
  };
  const auto outcome = std::make_shared<Outcome>();
  ++working;
  system.deepJobs.submit(
      [self = shared_from_this(), outcome, work = std::move(work)] {
        if (self->isStopped || !self->scripts) return;
        work(*self->scripts);
        outcome->hasChanged = self->scripts->takeChanges();
        outcome->hasNewStyles = self->scripts->takeStyleChanges();
      },
      [self = shared_from_this(), outcome, done = std::move(done)] {
        --self->working;
        if (self->isStopped) return;
        self->hasChanged = self->hasChanged || outcome->hasChanged;
        self->hasNewStyles = self->hasNewStyles || outcome->hasNewStyles;
        if (done) done();
        // A new layout is a lot of work, so one is made for everything that belongs together.
        if (self->working > 0 || !self->hasChanged || self->isStopped) return;
        self->hasChanged = false;
        self->handlers.whenChanged(std::exchange(self->hasNewStyles, false));
      });
}

void PageRunner::post(std::function<void()> work) {
  system.loop.post([self = shared_from_this(), work = std::move(work)] {
    if (!self->isStopped) work();
  });
}

// ---- From the reader to the page ----

void PageRunner::tick() {
  if (!isAwaited || working > 0 || !isStarted || static_cast<int32_t>(uptimeMs() - wakeAtMs) < 0) return;
  isAwaited = false;
  run([](web::PageScripts& engine) { engine.runTimers(); });
}

void PageRunner::look(std::shared_ptr<const web::PageLayout> layout, int scrollTop, float pixelScale) {
  const bool hasMoved = scrollTop != shownTop;
  {
    LockGuard guard(viewLock);
    shownLayout = std::move(layout);
    shownTop = scrollTop;
    scale = pixelScale;
  }
  if (hasMoved && working == 0 && isListening(web::PageScripts::scroll)) dispatch(web::noNode, "scroll");
}

void PageRunner::dispatch(NodeId target, const char* type, std::function<void(bool)> then) {
  const auto isPrevented = std::make_shared<bool>(false);
  const bool isScroll = std::string_view(type) == "scroll";
  run(
      [target, type, isPrevented, isScroll](web::PageScripts& engine) {
        if (!isScroll) engine.renew();
        *isPrevented = engine.dispatch(target, type);
      },
      [isPrevented, then = std::move(then)] {
        if (then) then(*isPrevented);
      });
}

void PageRunner::runCode(const std::string& code) {
  run([code](web::PageScripts& engine) {
    engine.renew();
    engine.run(web::noNode, code, "link", false);
  });
}

// ---- From the page to the browser ----

std::string PageRunner::refusal(const Request& request) const {
  if (extraRequests >= mostExtraRequests) return "The page has made too many requests";
  if (!request.url.isWeb()) return "Not an address";
  if (request.method != "GET" && request.method != "POST") return "This browser only sends GET and POST";
  if (isPrivateHost(request.url.host) && !isPrivateHost(address.host)) return "Pages from outside may not reach the local network";
  if (page->base.isSecure() && !request.url.isSecure()) return "An insecure request from a secure page";
  return "";
}

void PageRunner::fetch(Request request) {
  post([this, request = std::move(request)] {
    WebAnswer refused;
    refused.error = WebError::Cancelled;
    refused.problem = refusal(request);
    const bool isElsewhere = request.url.origin() != page->base.origin();
    WebRequest wanted;
    wanted.kind = WebRequest::Kind::Data;
    wanted.url = request.url;
    wanted.page = page->base;
    wanted.isPost = request.method == "POST";
    wanted.body = request.body;
    wanted.sendsCookies = request.sendsCookies && !isElsewhere;
    for (size_t at = 0; at < request.headers.size();) {
      const size_t end = std::min(request.headers.find('\n', at), request.headers.size());
      const std::string line = request.headers.substr(at, end - at);
      at = end + 1;
      const size_t colon = line.find(':');
      if (colon == std::string::npos || line.find('\r') != std::string::npos) continue;
      const std::string name = web::lowerCase(line.substr(0, colon)), value(web::trimmed(line.substr(colon + 1)));
      if (name == "content-type") {
        wanted.bodyType = value;
        // Anything else needs a question to the other site first, which this browser does not ask.
        if (isElsewhere && !value.starts_with("text/plain") && !value.starts_with("application/x-www-form-urlencoded")) refused.problem = "The other site would have to allow this first";
        continue;
      }
      static constexpr std::string_view reserved[] = {"cookie", "host", "origin", "referer", "user-agent", "connection", "content-length", "transfer-encoding", "accept-encoding", "te", "upgrade", "via"};
      if (name.starts_with("sec-") || name.starts_with("proxy-") || std::find(std::begin(reserved), std::end(reserved), name) != std::end(reserved)) continue;
      if (isElsewhere && name != "accept" && name != "accept-language") continue;
      wanted.headers.emplace_back(name, value);
    }
    if (!refused.problem.empty()) return answer(request, refused);
    ++extraRequests;
    tickets.push_back(loader.fetch(std::move(wanted), {}, [this, self = weak_from_this(), request, isElsewhere](const WebAnswer& result) {
      const auto still = self.lock();
      if (!still || isStopped) return;
      if (!isElsewhere || !result.resource || result.resource->allowedOrigin == "*" || result.resource->allowedOrigin == page->base.origin()) return answer(request, result);
      WebAnswer closed;
      closed.error = WebError::Cancelled;
      closed.problem = "The other site does not let this page read its answer";
      answer(request, closed);
    }));
  });
}

void PageRunner::answer(const Request& request, const WebAnswer& result) {
  const bool hasAnswer = result.resource && (result.error == WebError::None || result.error == WebError::HttpStatus);
  run([number = request.number, problem = hasAnswer ? "" : result.problem.empty() ? "The request failed" : result.problem, resource = hasAnswer ? result.resource : nullptr](web::PageScripts& engine) {
    engine.answer(number, problem, resource ? resource->status : 0, resource ? resource->url.text() : "", resource ? resource->contentType : "",
                  resource ? std::string_view(resource->body.data(), resource->body.size()) : std::string_view());
  });
}

void PageRunner::loadScript(NodeId element, const web::Url& url) {
  post([this, element, url] {
    const bool isTooMuch = extraRequests >= mostExtraRequests || scriptBytes >= static_cast<size_t>(options.scriptsKb) * 1024;
    if (isTooMuch) {
      if (!std::exchange(hasFailed, true)) loader.report.add("Scripts: the page asked for more than the limits allow");
      return run([element](web::PageScripts& engine) { engine.scriptDone(element, false); });
    }
    ++extraRequests;
    WebRequest wanted;
    wanted.kind = WebRequest::Kind::Script;
    wanted.url = url;
    wanted.page = page->base;
    tickets.push_back(loader.fetch(std::move(wanted), {}, [this, self = weak_from_this(), element, url](const WebAnswer& result) {
      const auto still = self.lock();
      if (!still || isStopped) return;
      const auto resource = result.error == WebError::None ? result.resource : nullptr;
      if (resource) scriptBytes += resource->body.size();
      run([element, url, resource](web::PageScripts& engine) {
        if (resource) engine.run(element, {resource->body.data(), resource->body.size()}, url.path.substr(url.path.rfind('/') + 1), false);
        engine.scriptDone(element, resource != nullptr);
      });
    }));
  });
}

void PageRunner::loadSheet(NodeId element, const web::Url& url) {
  post([this, element, url] {
    if (extraRequests >= mostExtraRequests || !options.usesPageStyles) return;
    ++extraRequests;
    WebRequest wanted;
    wanted.kind = WebRequest::Kind::Sheet;
    wanted.url = url;
    wanted.page = page->base;
    tickets.push_back(loader.fetch(std::move(wanted), {}, [this, self = weak_from_this(), element, url](const WebAnswer& result) {
      const auto still = self.lock();
      if (!still || isStopped || result.error != WebError::None || !result.resource) return;
      system.deepJobs.submit([page = page, sheet = PageSheet{element, url, "", result.resource}]() mutable { page->addSheet(std::move(sheet)); },
                             [this, still] {
                               if (!isStopped) handlers.whenChanged(true);
                             });
    }));
  });
}

void PageRunner::navigate(const web::Url& url, bool replaces) {
  post([this, url, replaces] { handlers.navigate(url, replaces); });
}
void PageRunner::goBack(int steps) {
  post([this, steps] { handlers.goBack(steps); });
}
void PageRunner::rename(const web::Url& url) {
  post([this, url] { handlers.rename(url); });
}
void PageRunner::setTitle(const std::string& title) {
  post([this, title] { handlers.setTitle(title); });
}
void PageRunner::click(NodeId element) {
  post([this, element] { handlers.click(element); });
}
void PageRunner::submit(NodeId form, NodeId button) {
  post([this, form, button] { handlers.submit(form, button); });
}
void PageRunner::scrollTo(int top) {
  post([this, top] { handlers.scrollTo(static_cast<int>(static_cast<float>(top) * scale)); });
}
void PageRunner::tell(const std::string& text) {
  post([this, text] { handlers.tell(text); });
}

void PageRunner::log(bool isError, const std::string& text) {
  logInfo("script", "%s", text.substr(0, 200).c_str());
  post([this, isError, text] { loader.report.add((isError ? "Script problem: " : "Script: ") + text); });
}

void PageRunner::wake(uint32_t milliseconds) {
  post([this, at = uptimeMs() + milliseconds] {
    if (!isAwaited || static_cast<int32_t>(at - wakeAtMs) < 0) wakeAtMs = at;
    isAwaited = true;
  });
}

std::string PageRunner::cookies() { return loader.cookiesFor(address); }
void PageRunner::setCookie(const std::string& text) { loader.setCookieFrom(address, text); }

// ---- What the page looks like ----

int PageRunner::scrollTop() {
  LockGuard guard(viewLock);
  return static_cast<int>(static_cast<float>(shownTop) / scale);
}

int PageRunner::pageHeight() {
  LockGuard guard(viewLock);
  return shownLayout ? static_cast<int>(static_cast<float>(shownLayout->height) / scale) : 0;
}

bool PageRunner::boxOf(NodeId element, Box& box) {
  std::shared_ptr<const web::PageLayout> layout;
  int top = 0;
  float pixels = 1;
  {
    LockGuard guard(viewLock);
    layout = shownLayout;
    top = shownTop;
    pixels = scale;
  }
  if (!layout) return false;
  if (measuredLayout != layout) {
    // One walk through everything on the page answers all questions until the next layout.
    boxes.assign(page->document.nodeCount(), Bounds{INT16_MAX, INT16_MIN, INT32_MAX, INT32_MIN});
    for (const web::Fragment& fragment : layout->fragments) {
      for (NodeId id = fragment.node; id != web::noNode; id = page->document[id].parent) {
        Bounds& bounds = boxes[id];
        const auto right = static_cast<int16_t>(fragment.x + fragment.width);
        const int32_t bottom = fragment.y + fragment.height;
        if (bounds.left <= fragment.x && bounds.right >= right && bounds.top <= fragment.y && bounds.bottom >= bottom) break;
        bounds = {std::min(bounds.left, fragment.x), std::max(bounds.right, right), std::min(bounds.top, fragment.y), std::max(bounds.bottom, bottom)};
      }
    }
    measuredLayout = layout;
  }
  if (element >= boxes.size() || boxes[element].top > boxes[element].bottom) return false;
  const Bounds& bounds = boxes[element];
  const auto css = [pixels](int value) { return static_cast<int>(static_cast<float>(value) / pixels); };
  box = {css(bounds.left), css(bounds.top - top), css(bounds.right - bounds.left), css(bounds.bottom - bounds.top)};
  return true;
}

std::string PageRunner::styleOf(NodeId element, std::string_view property) { return page->styleText(element, property); }
bool PageRunner::pictureSize(NodeId image, web::ImageSize& size) { return page->pictureSize(image, size); }

std::string PageRunner::valueOf(NodeId control) {
  LockGuard guard(page->lock);
  return page->forms.valueOf(control);
}
void PageRunner::setValue(NodeId control, const std::string& value) {
  {
    LockGuard guard(page->lock);
    page->forms.setValue(control, value);
  }
  post([this] { handlers.whenEntered(); });
}
bool PageRunner::isChecked(NodeId control) {
  LockGuard guard(page->lock);
  return page->forms.isChecked(control);
}
void PageRunner::setChecked(NodeId control, bool isOn) {
  {
    LockGuard guard(page->lock);
    page->forms.setChecked(control, isOn);
  }
  post([this] { handlers.whenEntered(); });
}
void PageRunner::resetForm(NodeId form) {
  {
    LockGuard guard(page->lock);
    page->forms.reset(form);
  }
  post([this] { handlers.whenEntered(); });
}

}  // namespace cyborg
