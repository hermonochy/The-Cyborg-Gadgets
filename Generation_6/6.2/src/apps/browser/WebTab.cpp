#include "WebTab.h"

#include <algorithm>

namespace cyborg {

using web::NodeId;

namespace {

constexpr uint32_t firstBuildMs = 900, nextBuildMs = 4000, sheetPatienceMs = 6000;
constexpr size_t firstBuildBytes = 6 * 1024, mostWaiting = 192 * 1024;
constexpr size_t mostSteps = 40;
constexpr int mostRefreshes = 4;
constexpr uint32_t toldAboutScrollingMs = 250;

bool isReadable(const std::string& contentType) {
  const std::string type = web::lowerCase(contentType.substr(0, contentType.find(';')));
  return type.empty() || type.starts_with("text/") || type.find("html") != std::string::npos || type.find("xml") != std::string::npos || type.find("json") != std::string::npos || type.find("javascript") != std::string::npos;
}

bool isPicture(const std::string& contentType) { return web::startsWithIgnoringCase(contentType, "image/") && contentType.find("svg") == std::string::npos; }

}  // namespace

WebTab::WebTab(System& owner, BrowserStore& browserStore, WebLoader& webLoader, SearchProviders& searchProviders, Handlers tabHandlers)
    : system(owner), store(browserStore), loader(webLoader), search(searchProviders), handlers(std::move(tabHandlers)),
      images(owner, webLoader, browserStore.options, [this] { requestBuild(); }, [this] { handlers.whenDrawn(); }) {
  applyOptions();
}

// ---- Getting around ----

void WebTab::rememberPlace() {
  if (position < 0) return;
  Step& step = steps[static_cast<size_t>(position)];
  step.scrollX = scrollX;
  step.scrollY = scrollY;
  step.title = shownTitle;
  step.isReader = input.look.isReader;
}

void WebTab::go(Destination destination) {
  destination.url = SearchProviders::withoutDetour(destination.url);
  if (store.options.blocksTrackers) destination.url = web::withoutTracking(destination.url);
  rememberPlace();
  steps.resize(static_cast<size_t>(position + 1));
  if (steps.size() >= mostSteps) steps.erase(steps.begin());
  steps.push_back({std::move(destination), "", 0, 0, false, nullptr});
  position = static_cast<int>(steps.size()) - 1;
  refreshes = 0;
  load(false);
}

void WebTab::back() {
  if (!canGoBack()) return;
  rememberPlace();
  --position;
  load(false);
}

void WebTab::forward() {
  if (!canGoForward()) return;
  rememberPlace();
  ++position;
  load(false);
}

void WebTab::reload() {
  if (position < 0) return;
  rememberPlace();
  load(true);
}

void WebTab::stop() {
  stopScripts();
  ticket.reset();
  sheetTickets.clear();
  search.cancel();
  sheetsMissing = 0;
  if (arriving && arriving != shownPage) arriving->cancelled = true;
  if (isLoading()) {
    // Whatever has come so far can still be read.
    if (arriving && arriving == shownPage && shownLayout) {
      state = Phase::Ready;
    } else {
      state = shownLayout ? Phase::Ready : Phase::Empty;
      arriving = shownPage;
    }
    handlers.whenChanged();
  }
}

void WebTab::fail(WebError error, const std::string& text) {
  failure = error;
  failureText = text;
  stopScripts();
  state = Phase::Failed;
  shownPage.reset();
  shownLayout.reset();
  arriving.reset();
  images.open(nullptr);
  handlers.whenLaidOut(true);
  handlers.whenChanged();
}

// ---- Loading ----

std::shared_ptr<LoadedPage> WebTab::beginPage() {
  if (arriving) arriving->cancelled = true;
  stopScripts();
  hasConsidered = false;
  arriving = std::make_shared<LoadedPage>(store.options);
  mayBuild = false;
  hasRestored = false;
  input.toggled.clear();
  startedAtMs = uptimeMs();
  builtAtMs = buildTookMs = 0;
  loader.report.clear();
  return arriving;
}

bool WebTab::isOnShownPage(const Step& step) const {
  return state == Phase::Ready && shownPage && shownLayout && !step.destination.isPost && step.destination.url.withoutFragment() == shownUrl.withoutFragment();
}

// Moves to where a step was left, or to the part of the page that its address names.
void WebTab::showPlace(const Step& step) {
  if (step.scrollY > 0 && shownLayout->height > step.scrollY) {
    scrollX = step.scrollX;
    scrollY = step.scrollY;
    hasRestored = true;
    return;
  }
  if (step.scrollY > 0 || shownUrl.fragment.size() < 2) return;
  LockGuard guard(shownPage->lock);
  const NodeId target = shownPage->document.findById(web::percentDecode(std::string_view(shownUrl.fragment).substr(1)));
  const int top = target != web::noNode ? shownLayout->topOf(shownPage->document, target) : -1;
  if (top < 0) return;
  scrollY = top;
  hasRestored = shownPage->isFinished;
}

void WebTab::load(bool ignoresCache) {
  if (!ignoresCache && isOnShownPage(steps[static_cast<size_t>(position)])) {
    const Step& place = steps[static_cast<size_t>(position)];
    shownUrl = place.destination.url;
    scrollX = scrollY = 0;
    showPlace(place);
    handlers.whenLaidOut(false);
    return handlers.whenChanged();
  }
  ticket.reset();
  sheetTickets.clear();
  sheetsMissing = 0;
  Step& step = steps[static_cast<size_t>(position)];
  state = Phase::Connecting;
  progress = 0;
  failure = WebError::None;
  fromCard = false;
  status = 200;
  shownUrl = step.destination.url;
  shownTitle = step.title;
  input.look.isReader = step.isReader || (store.options.startsInReader && SearchProviders::wordsIn(shownUrl).empty());
  handlers.whenChanged();
  if (SearchProviders::isOwnPage(step.destination.url)) return loadOwnPage();

  const std::shared_ptr<LoadedPage> page = beginPage();
  if (step.kept && !ignoresCache) {
    feed(page, step.kept->body);
    return finishPage(page, step.kept->url);
  }
  WebRequest request;
  request.url = step.destination.url;
  request.isPost = step.destination.isPost;
  request.body = step.destination.body;
  request.bodyType = step.destination.bodyType;
  request.ignoresCache = ignoresCache;
  if (shownPage) request.page = shownPage->base;

  struct Offer {
    bool isFile = false;
    bool isPicture = false;
    HttpHeaders headers;
    web::Url url;
  };
  const auto offer = std::make_shared<Offer>();
  WebLoader::Stream stream;
  // Both run on a web task.
  stream.onHeaders = [this, page, offer, life = std::weak_ptr<bool>(alive)](const HttpHeaders& headers, const web::Url& url) {
    offer->headers = headers;
    offer->url = url;
    offer->isPicture = isPicture(headers.contentType) && headers.status == 200;
    offer->isFile = !offer->isPicture && (!isReadable(headers.contentType) || web::startsWithIgnoringCase(headers.contentDisposition, "attachment"));
    if (offer->isFile || offer->isPicture) return false;
    page->expected = headers.isPacked ? -1 : headers.length;
    system.deepJobs.submit([page, type = headers.contentType, url] { page->begin(type, url); });
    system.loop.post([this, page, life] {
      if (life.expired() || arriving != page) return;
      state = Phase::Receiving;
      handlers.whenChanged();
    });
    return true;
  };
  stream.onData = [this, page](const uint8_t* data, size_t length) {
    while (page->waiting > mostWaiting && !page->cancelled) sleepMs(5);
    if (page->cancelled) return false;
    feed(page, LargeVector<char>(data, data + length));
    return true;
  };
  ticket = loader.fetch(std::move(request), std::move(stream), [this, page, offer](const WebAnswer& answer) {
    if (offer->isFile || offer->isPicture) {
      if (offer->isPicture) {  // A page with nothing but the picture.
        const std::string html = "<title>" + web::fileNameFor(offer->url, "", offer->headers.contentType) + "</title><body style='margin:0;text-align:center'><img src=\"" + offer->url.withoutFragment() + "\">";
        shownUrl = offer->url;
        feed(page, LargeVector<char>(html.begin(), html.end()));
        return finishPage(page, offer->url);
      }
      DownloadOffer file;
      const Destination& destination = steps[static_cast<size_t>(position)].destination;
      file.request.url = destination.url;
      file.request.isPost = destination.isPost;
      file.request.body = destination.body;
      file.request.bodyType = destination.bodyType;
      if (shownPage) file.request.page = shownPage->base;
      file.name = web::fileNameFor(offer->url, offer->headers.contentDisposition, offer->headers.contentType);
      file.contentType = offer->headers.contentType;
      file.length = offer->headers.isPacked ? -1 : offer->headers.length;
      // The page that led here stays.
      steps.resize(static_cast<size_t>(position));
      --position;
      arriving = shownPage;
      state = shownLayout ? Phase::Ready : Phase::Empty;
      if (position >= 0) {
        shownUrl = steps[static_cast<size_t>(position)].destination.url;
        shownTitle = shownPage ? shownPage->title : "";
      }
      handlers.whenChanged();
      return handlers.whenDownload(file);
    }
    status = answer.status;
    if (answer.error != WebError::None || !answer.resource) return fail(answer.error, answer.problem.empty() ? describe(answer.error) : answer.problem);
    fromCard = answer.isFromCard;
    Step& current = steps[static_cast<size_t>(position)];
    if (current.destination.isPost && answer.resource->isWhole) current.kept = answer.resource;
    page->isCut = answer.isCut;
    finishPage(page, answer.resource->url);
  });
}

void WebTab::loadOwnPage() {
  const web::Url url = steps[static_cast<size_t>(position)].destination.url;
  const std::shared_ptr<LoadedPage> page = beginPage();
  search.fetch(url, [this, page, url](const std::string& html, const std::string& trouble) {
    if (arriving != page) return;
    if (html.empty()) return fail(WebError::HttpStatus, trouble);
    feed(page, LargeVector<char>(html.begin(), html.end()));
    finishPage(page, url);
  });
}

// Called on a web task for pages from the net.
void WebTab::feed(const std::shared_ptr<LoadedPage>& page, LargeVector<char> bytes) {
  const size_t length = bytes.size();
  page->waiting += length;
  page->received += length;
  const auto chunk = std::make_shared<LargeVector<char>>(std::move(bytes));
  system.deepJobs.submit(
      [page, chunk] {
        if (!page->cancelled) {
          try {
            page->feed(std::string_view(chunk->data(), chunk->size()));
          } catch (const std::bad_alloc&) {
            page->isTruncated = true;
          }
        }
        page->waiting -= chunk->size();
      },
      [this, page, life = std::weak_ptr<bool>(alive)] {
        if (life.expired() || arriving != page || state != Phase::Receiving) return;
        noteProgress();
        const uint32_t now = uptimeMs();
        if (!page->isFinished && page->received > firstBuildBytes && (builtAtMs == 0 ? now - startedAtMs > firstBuildMs : now - builtAtMs > std::max(nextBuildMs, buildTookMs * 3))) {
          mayBuild = true;
          requestBuild();
        }
      });
}

void WebTab::noteProgress() {
  const int64_t expected = arriving ? arriving->expected.load() : -1;
  const auto received = static_cast<int64_t>(arriving ? arriving->received.load() : 0);
  const int before = progress;
  progress = expected > 0 ? static_cast<int>(std::min<int64_t>(80, 10 + received * 70 / expected)) : static_cast<int>(std::min<int64_t>(75, 10 + received / 4096));
  if (progress != before) handlers.whenChanged();
}

void WebTab::finishPage(const std::shared_ptr<LoadedPage>& page, const web::Url& url) {
  state = Phase::Arranging;
  progress = 82;
  shownUrl = url;
  handlers.whenChanged();
  system.deepJobs.submit(
      [page, url] {
        if (!page->cancelled) page->finish(url);
      },
      [this, page, life = std::weak_ptr<bool>(alive)] {
        if (life.expired() || arriving != page) return;
        if (!page->title.empty()) shownTitle = page->title;
        if (!page->refresh.empty() && page->refreshSeconds <= 5 && ++refreshes <= mostRefreshes) {
          const web::Url next = web::resolveUrl(page->base, page->refresh);
          if (next.isWeb() && next.withoutFragment() != shownUrl.withoutFragment()) {
            steps[static_cast<size_t>(position)].destination = {next, false, "", ""};
            return load(false);
          }
        }
        mayBuild = true;
        requestBuild();  // Readable at once; the page's style sheets follow.
        fetchSheets(page);
      });
}

void WebTab::fetchSheets(const std::shared_ptr<LoadedPage>& page) {
  if (const char* style = SearchProviders::compactStyle(shownUrl)) {
    const auto resource = std::make_shared<WebResource>();
    resource->body.assign(style, style + std::char_traits<char>::length(style));
    page->wantedSheets.assign(1, {web::noNode, {}, "", resource});
    return sheetArrived(page);
  }
  if (!store.options.usesPageStyles || page->wantedSheets.empty()) return sheetArrived(page);
  sheetsMissing = static_cast<int>(page->wantedSheets.size());
  for (size_t index = 0; index < page->wantedSheets.size(); ++index) {
    WebRequest request;
    request.kind = WebRequest::Kind::Sheet;
    request.url = page->wantedSheets[index].url;
    request.page = page->base;
    sheetTickets.push_back(loader.fetch(std::move(request), {}, [this, page, index](const WebAnswer& answer) {
      if (answer.error == WebError::None && answer.resource) page->wantedSheets[index].resource = answer.resource;
      if (sheetsMissing > 0 && --sheetsMissing == 0) sheetArrived(page);
    }));
  }
  sheetsAskedAtMs = uptimeMs();
}

void WebTab::tick() {
  if (runner) runner->tick();
  if (sheetsMissing == 0 || uptimeMs() - sheetsAskedAtMs < sheetPatienceMs) return;
  sheetsMissing = 0;  // The slow ones are not worth more waiting.
  sheetArrived(arriving);
}

void WebTab::sheetArrived(const std::shared_ptr<LoadedPage>& page) {
  if (arriving != page) return;
  sheetTickets.clear();
  progress = 90;
  const bool hasAny = std::any_of(page->wantedSheets.begin(), page->wantedSheets.end(), [](const PageSheet& sheet) { return sheet.resource != nullptr; });
  if (!hasAny) {
    page->wantedSheets.clear();
    return complete();
  }
  system.deepJobs.submit([page, sheets = page->wantedSheets]() mutable { page->setSheets(std::move(sheets)); },
                         [this, page, life = std::weak_ptr<bool>(alive)] {
                           if (life.expired() || arriving != page) return;
                           page->wantedSheets.clear();
                           requestBuild();
                           complete();
                         });
}

// Everything has arrived. The page counts as loaded once the last layout is there.
void WebTab::complete() {
  if (isBuilding || needsBuild) return;  // accept() comes back here.
  if (state != Phase::Arranging) return;
  state = Phase::Ready;
  progress = 100;
  Step& step = steps[static_cast<size_t>(position)];
  step.title = shownTitle;
  if (!loader.isPrivate() && !step.destination.isPost && status < 400 && shownUrl.isWeb()) store.noteVisit(shownUrl.text(), shownTitle);
  store.saveCookies(loader.isPrivate() ? web::CookieJar() : loader.cookies());
  considerScripts();
  handlers.whenChanged();
}

// ---- Scripts ----

bool WebTab::canRunScripts() const {
  return !runner && shownPage && shownPage == arriving && state == Phase::Ready && store.options.scripts != ScriptRule::Never && shownPage->scripts.scripts > 0 && shownUrl.isWeb();
}

// The page can be read already. Its scripts only run when it seems to need them.
void WebTab::considerScripts() {
  if (std::exchange(hasConsidered, true) || !canRunScripts() || status >= 400 || plainAddress == shownUrl.withoutFragment()) return;
  if (wantsScripts(*shownPage, store.options.scripts)) startScripts();
}

void WebTab::startScripts(std::function<void()> whenReady) {
  if (!canRunScripts()) return;
  whenScriptsReady = std::move(whenReady);
  PageRunner::Handlers wishes;
  wishes.whenChanged = [this](bool hasNewStyles) {
    if (hasNewStyles) system.deepJobs.submit([page = arriving] { page->forgetStyles(); });
    requestBuild();
  };
  wishes.whenEntered = [this] { handlers.whenDrawn(); };
  wishes.whenReady = [this](bool isTextLost) {
    if (isTextLost) {
      loader.report.add("Scripts: they removed the text of the page, so it is shown without them");
      plainAddress = shownUrl.withoutFragment();
      return load(false);
    }
    if (const auto then = std::exchange(whenScriptsReady, nullptr)) then();
    handlers.whenChanged();
  };
  wishes.navigate = [this](const web::Url& url, bool replaces) {
    if (url.withoutFragment() == shownUrl.withoutFragment() && !url.fragment.empty()) return go({url, false, "", ""});
    if (++refreshes > mostRefreshes) return;
    if (!replaces) return go({url, false, "", ""});
    steps[static_cast<size_t>(position)].destination = {url, false, "", ""};
    load(true);
  };
  wishes.goBack = [this](int wanted) { wanted < 0 ? back() : forward(); };
  wishes.rename = [this](const web::Url& url) {
    shownUrl = url;
    if (position >= 0 && !steps[static_cast<size_t>(position)].destination.isPost) steps[static_cast<size_t>(position)].destination.url = url;
    handlers.whenChanged();
  };
  wishes.setTitle = [this](const std::string& title) {
    shownTitle = title;
    handlers.whenChanged();
  };
  wishes.tell = [this](const std::string& text) { handlers.notice(text); };
  wishes.click = [this](NodeId element) { handlers.whenClicked(element); };
  wishes.submit = [this](NodeId form, NodeId button) { handlers.whenSubmitted(form, button); };
  wishes.scrollTo = [this](int top) { handlers.whenScrolled(top); };
  runner = std::make_shared<PageRunner>(system, loader, store.options, shownPage, std::move(wishes));
  runner->look(shownLayout, scrollY, scale());
  runner->begin(shownUrl, input.look);
}

void WebTab::reloadPlain() {
  plainAddress = shownUrl.withoutFragment();
  rememberPlace();
  load(false);
}

void WebTab::stopScripts() {
  if (runner) runner->stop();
  runner.reset();
  whenScriptsReady = nullptr;
}

void WebTab::dispatch(NodeId target, const char* type, uint32_t kind, std::function<void()> then) {
  refreshes = 0;
  if (!isListening(kind)) return then();
  runner->dispatch(target, type, [then = std::move(then)](bool isPrevented) {
    if (!isPrevented) then();
  });
}

void WebTab::runCode(const std::string& code) {
  if (runner && runner->isReady()) runner->runCode(code);
}

void WebTab::noteScroll() {
  if (!runner || uptimeMs() - toldScrollAtMs < toldAboutScrollingMs) return;
  toldScrollAtMs = uptimeMs();
  runner->look(shownLayout, scrollY, scale());
}

// ---- Arranging ----

void WebTab::requestBuild() {
  if (!arriving || !mayBuild) return;
  needsBuild = true;
  if (!isBuilding) build();
}

void WebTab::build() {
  needsBuild = false;
  isBuilding = true;
  if (arriving == shownPage) input.pictures = images.sizes();
  if (arriving != shownPage) input.pictures.clear();
  struct Outcome {
    std::shared_ptr<const web::PageLayout> layout;
    bool ranOut = false;
  };
  const auto outcome = std::make_shared<Outcome>();
  const std::shared_ptr<LoadedPage> page = arriving;
  const bool isComplete = page->isFinished;
  const uint32_t askedAtMs = uptimeMs();
  system.deepJobs.submit(
      [page, outcome, wanted = input] {
        if (page->cancelled) return;
        try {
          outcome->layout = page->build(wanted);
        } catch (const std::bad_alloc&) {
          outcome->ranOut = true;
        }
      },
      [this, page, outcome, isComplete, askedAtMs, life = std::weak_ptr<bool>(alive)] {
        if (life.expired()) return;
        isBuilding = false;
        builtAtMs = uptimeMs();
        buildTookMs = builtAtMs - askedAtMs;
        if (arriving == page && outcome->ranOut) {
          if (!page->simplify()) return fail(WebError::NoMemory, "The page is too large for the memory of the watch.");
          loader.report.add(page->simplicity() == 1 ? "Memory: too little for the styles of the page, so it is shown without them" : "Memory: too little for the whole page, so only its beginning is shown");
          loader.freeMemory();
          images.freeMemory();
          return build();
        }
        if (arriving == page && outcome->layout) accept(page, outcome->layout);
        if (needsBuild && arriving) return build();
        if (isComplete && sheetsMissing == 0 && page->wantedSheets.empty()) complete();
      });
}

void WebTab::accept(const std::shared_ptr<LoadedPage>& page, std::shared_ptr<const web::PageLayout> layout) {
  const bool isNewPage = shownPage != page;
  // Whatever is at the top of the screen stays there, however the lines around it have changed.
  int anchorOffset = 0;
  NodeId anchor = web::noNode;
  if (!isNewPage && shownLayout && scrollY > 0) {
    for (size_t index = shownLayout->firstVisible(scrollY); index < shownLayout->fragments.size(); ++index) {
      const web::Fragment& fragment = shownLayout->fragments[index];
      if (fragment.y < scrollY || fragment.kind == web::Fragment::Kind::Box) continue;
      anchor = fragment.node;
      anchorOffset = shownLayout->topOf(page->document, anchor) - scrollY;
      break;
    }
  }
  if (isNewPage) {
    if (shownPage) shownPage->cancelled = true;
    images.open(page);
    shownPage = page;
    scrollX = scrollY = 0;
  }
  shownLayout = std::move(layout);
  if (anchor != web::noNode) {
    const int top = shownLayout->topOf(page->document, anchor);
    if (top >= 0) scrollY = std::max(0, top - anchorOffset);
  }
  if (!hasRestored && scrollY == 0) showPlace(steps[static_cast<size_t>(position)]);
  images.show(shownLayout, scale());
  if (runner) runner->look(shownLayout, scrollY, scale());
  handlers.whenLaidOut(isNewPage);
}

void WebTab::setSize(int width, int height) {
  if (input.look.width == width && input.look.height == height) return;
  input.look.width = width;
  input.look.height = height;
  requestBuild();
}

void WebTab::applyOptions() {
  PageLook wanted = input.look;
  wanted.textSize = store.options.textSize;
  wanted.usesPageStyles = store.options.usesPageStyles;
  wanted.showsImages = store.options.showsImages;
  wanted.isDark = store.options.darkPages;
  if (wanted == input.look) return;
  input.look = wanted;
  requestBuild();
}

void WebTab::setReader(bool wanted) {
  if (input.look.isReader == wanted) return;
  input.look.isReader = wanted;
  scrollX = scrollY = 0;
  if (position >= 0) steps[static_cast<size_t>(position)].scrollY = 0;
  requestBuild();
}

bool WebTab::isExpanded(NodeId node) const { return shownPage && shownPage->document.has(node, web::Name::open) != (input.toggled.count(node) > 0); }

void WebTab::toggleDetails(NodeId node) {
  if (input.toggled.erase(node) == 0) input.toggled.insert(node);
  requestBuild();
}

}  // namespace cyborg
