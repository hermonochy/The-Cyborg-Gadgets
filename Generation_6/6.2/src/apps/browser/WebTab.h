#pragma once

#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "LoadedPage.h"
#include "PageRunner.h"
#include "PagePictures.h"
#include "SearchProviders.h"
#include "WebLoader.h"

namespace cyborg {

struct Destination {
  web::Url url;
  bool isPost = false;
  std::string body, bodyType;
};

struct DownloadOffer {
  WebRequest request;
  std::string name;
  std::string contentType;
  int64_t length = -1;
};

// The page being read, the way to it, and how it came about. Knows nothing about the screen.
class WebTab {
 public:
  enum class Phase : uint8_t { Empty, Connecting, Receiving, Arranging, Ready, Failed };

  struct Handlers {
    std::function<void()> whenChanged;                           // Phase, title, address or progress.
    std::function<void(bool isNewPage)> whenLaidOut;             // There is a new layout.
    std::function<void()> whenDrawn;                             // A picture has arrived.
    std::function<void(const DownloadOffer&)> whenDownload;      // The address leads to a file.
    std::function<void(const std::string&)> notice;
    std::function<void(web::NodeId element)> whenClicked;        // By a script, to do what a click usually does.
    std::function<void(web::NodeId form, web::NodeId button)> whenSubmitted;
    std::function<void(int top)> whenScrolled;                   // Where a script wants the page to be.
  };

  WebTab(System& owner, BrowserStore& browserStore, WebLoader& webLoader, SearchProviders& searchProviders, Handlers tabHandlers);
  ~WebTab() { stop(); }

  void go(Destination destination);
  void back();
  void forward();
  void reload();
  void stop();
  void tick();                                                   // Often, for timers and to give up on what is too slow.
  bool canGoBack() const { return position > 0; }
  bool isFormResult() const { return position >= 0 && steps[static_cast<size_t>(position)].destination.isPost; }
  bool canGoForward() const { return position + 1 < static_cast<int>(steps.size()); }

  Phase phase() const { return state; }
  bool isLoading() const { return state == Phase::Connecting || state == Phase::Receiving || state == Phase::Arranging; }
  int percent() const { return progress; }
  const web::Url& address() const { return shownUrl; }
  const std::string& title() const { return shownTitle; }
  WebError error() const { return failure; }
  const std::string& problem() const { return failureText; }
  bool isFromCard() const { return fromCard; }
  int httpStatus() const { return status; }

  std::shared_ptr<LoadedPage> page() const { return shownPage; }
  std::shared_ptr<const web::PageLayout> layout() const { return shownLayout; }
  const PageLook& look() const { return input.look; }
  float scale() const { return static_cast<float>(textSizes[input.look.textSize].pixels) / 16; }
  PagePictures& pictures() { return images; }

  void setSize(int width, int height);
  void applyOptions();                                           // After changes of the browser's options.
  void setReader(bool wanted);
  void toggleDetails(web::NodeId node);
  bool isExpanded(web::NodeId node) const;

  // ---- Scripts ----
  bool canRunScripts() const;                                    // There are some, and they have not been started.
  void startScripts(std::function<void()> whenReady = nullptr);
  // Tells the page's scripts, if any want to know. then runs unless they take care of everything themselves.
  void dispatch(web::NodeId target, const char* type, uint32_t kind, std::function<void()> then);
  bool hasPendingScripts() const { return runner && runner->isPending(); }
  bool hasScripts() const { return runner && runner->isReady(); }
  void reloadPlain();                                            // Without scripts.
  bool isListening(uint32_t events) const { return runner && runner->isListening(events); }
  void runCode(const std::string& code);
  void noteScroll();

  int scrollX = 0, scrollY = 0;                                  // Kept here so that going back finds the place again.

 private:
  struct Step {
    Destination destination;
    std::string title;
    int scrollX = 0, scrollY = 0;
    bool isReader = false;
    std::shared_ptr<const WebResource> kept;  // The answer to a form, which must not be sent again just to go back.
  };

  bool isOnShownPage(const Step& step) const;
  void showPlace(const Step& step);
  void load(bool ignoresCache);
  void loadOwnPage();
  std::shared_ptr<LoadedPage> beginPage();
  void feed(const std::shared_ptr<LoadedPage>& page, LargeVector<char> bytes);
  void finishPage(const std::shared_ptr<LoadedPage>& page, const web::Url& url);
  void fetchSheets(const std::shared_ptr<LoadedPage>& page);
  void sheetArrived(const std::shared_ptr<LoadedPage>& page);
  void requestBuild();
  void build();
  void accept(const std::shared_ptr<LoadedPage>& page, std::shared_ptr<const web::PageLayout> layout);
  void complete();
  void fail(WebError error, const std::string& text);
  void noteProgress();
  void rememberPlace();
  void considerScripts();
  void stopScripts();

  System& system;
  BrowserStore& store;
  WebLoader& loader;
  SearchProviders& search;
  Handlers handlers;
  PagePictures images;

  std::vector<Step> steps;
  int position = -1;

  Phase state = Phase::Empty;
  int progress = 0;
  web::Url shownUrl;
  std::string shownTitle;
  WebError failure = WebError::None;
  std::string failureText;
  bool fromCard = false;
  int status = 0;

  WebLoader::Ticket ticket;
  std::vector<WebLoader::Ticket> sheetTickets;
  int sheetsMissing = 0;
  std::shared_ptr<LoadedPage> arriving;     // The page being read.
  std::shared_ptr<LoadedPage> shownPage;    // The page on the screen, which stays until the next one has a layout.
  std::shared_ptr<const web::PageLayout> shownLayout;
  PageInput input;
  bool isBuilding = false, needsBuild = false, mayBuild = false;
  bool hasRestored = false;                 // The place to scroll to has been found.
  uint32_t startedAtMs = 0, builtAtMs = 0, buildTookMs = 0, sheetsAskedAtMs = 0, toldScrollAtMs = 0;
  int refreshes = 0;                        // Pages that sent on to the next without being asked.
  std::shared_ptr<PageRunner> runner;
  std::function<void()> whenScriptsReady;
  bool hasConsidered = false;               // Whether the page needs its scripts.
  std::string plainAddress;                 // A page that is better off without them.
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

}  // namespace cyborg
