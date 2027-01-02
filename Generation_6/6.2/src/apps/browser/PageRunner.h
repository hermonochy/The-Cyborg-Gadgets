#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../web/Script.h"
#include "LoadedPage.h"
#include "WebLoader.h"

namespace cyborg {

// Runs the scripts of one page: fetches them, feeds them to the interpreter on the deep task, and carries their wishes
// to the interface. Everything public belongs to the interface task.
class PageRunner : public web::ScriptHost, public std::enable_shared_from_this<PageRunner> {
 public:
  // All of them run on the interface task, and none after stop().
  struct Handlers {
    std::function<void(bool hasNewStyles)> whenChanged;            // The document is no longer what the layout was made from.
    std::function<void()> whenEntered;                             // Something else stands in a form.
    std::function<void(bool isTextLost)> whenReady;                // The page's own scripts are through.
    std::function<void(const web::Url& url, bool replaces)> navigate;
    std::function<void(int steps)> goBack;
    std::function<void(const web::Url& url)> rename;
    std::function<void(const std::string& title)> setTitle;
    std::function<void(const std::string& text)> tell;
    std::function<void(web::NodeId element)> click;                // Do what a click on it usually does.
    std::function<void(web::NodeId form, web::NodeId button)> submit;
    std::function<void(int top)> scrollTo;
  };

  PageRunner(System& owner, WebLoader& webLoader, const BrowserOptions& browserOptions, std::shared_ptr<LoadedPage> loadedPage, Handlers runnerHandlers)
      : system(owner), loader(webLoader), options(browserOptions), page(std::move(loadedPage)), handlers(std::move(runnerHandlers)) {}

  void begin(const web::Url& address, const PageLook& look);
  void stop();
  void tick();                                                     // Often, for the timers.
  void look(std::shared_ptr<const web::PageLayout> layout, int scrollTop, float scale);  // After every layout and scroll.
  bool isReady() const { return isStarted; }
  bool isPending() const { return !isOver; }                       // The page's own scripts are not through yet.
  bool isListening(uint32_t events) const { return isStarted && !isStopped && scripts && scripts->isListening(events); }
  // Tells the page about something the reader did. then learns whether the page wants the usual consequence left out.
  void dispatch(web::NodeId target, const char* type, std::function<void(bool isPrevented)> then = nullptr);
  void runCode(const std::string& code);                           // Of a "javascript:" link.

 private:
  struct Piece {
    web::NodeId element = web::noNode;
    web::Url url;
    bool isModule = false;
    std::shared_ptr<const WebResource> source;
    bool isMissing = false;
  };

  // Of ScriptHost, on the deep task.
  void fetch(Request request) override;
  void loadScript(web::NodeId element, const web::Url& url) override;
  void loadSheet(web::NodeId element, const web::Url& url) override;
  void navigate(const web::Url& url, bool replaces) override;
  void goBack(int steps) override;
  void rename(const web::Url& url) override;
  void setTitle(const std::string& title) override;
  void click(web::NodeId element) override;
  void submit(web::NodeId form, web::NodeId button) override;
  void resetForm(web::NodeId form) override;
  void wake(uint32_t milliseconds) override;
  void scrollTo(int top) override;
  void log(bool isError, const std::string& text) override;
  void tell(const std::string& text) override;
  std::string cookies() override;
  void setCookie(const std::string& text) override;
  bool boxOf(web::NodeId element, Box& box) override;
  int scrollTop() override;
  int pageHeight() override;
  std::string styleOf(web::NodeId element, std::string_view property) override;
  bool pictureSize(web::NodeId image, web::ImageSize& size) override;
  std::string valueOf(web::NodeId control) override;
  void setValue(web::NodeId control, const std::string& value) override;
  bool isChecked(web::NodeId control) override;
  void setChecked(web::NodeId control, bool isOn) override;

  void collect();                                                  // On the deep task.
  void fetchPieces();
  void start();
  // Runs work on the deep task, unless everything has been stopped meanwhile, and then done here.
  void run(std::function<void(web::PageScripts& scripts)> work, std::function<void()> done = nullptr);
  void post(std::function<void()> work);                           // From the deep task to the interface.
  void answer(const Request& request, const WebAnswer& result);
  std::string refusal(const Request& request) const;
  size_t memoryToSpare() const;

  System& system;
  WebLoader& loader;
  const BrowserOptions& options;
  const std::shared_ptr<LoadedPage> page;
  const Handlers handlers;
  web::Url address;
  web::StyleEnvironment environment;

  std::unique_ptr<web::PageScripts> scripts;                       // Made and used on the deep task.
  std::atomic<bool> isStopped{false};
  std::vector<Piece> pieces;
  std::vector<WebLoader::Ticket> tickets;
  size_t nextPiece = 0;
  int piecesOnTheWay = 0;
  size_t scriptBytes = 0;
  int extraRequests = 0;
  bool isStarted = false, isOver = false, hasFailed = false;
  size_t lettersBefore = 0;
  int working = 0;                                                 // Jobs on the deep task that have not come back.
  bool hasChanged = false, hasNewStyles = false;
  uint32_t wakeAtMs = 0;
  bool isAwaited = false;

  Mutex viewLock;                                                  // For what follows.
  std::shared_ptr<const web::PageLayout> shownLayout;
  int shownTop = 0;
  float scale = 1.44f;
  std::shared_ptr<const web::PageLayout> measuredLayout;           // What boxes was made from.
  struct Bounds {
    int16_t left, right;
    int32_t top, bottom;
  };
  LargeVector<Bounds> boxes;                                       // For each node.
};

// Whether the scripts of a page should run without being asked for.
bool wantsScripts(const LoadedPage& page, ScriptRule rule);

}  // namespace cyborg
