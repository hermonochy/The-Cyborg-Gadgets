#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../../AppKit.h"
#include "BrowserSession.h"
#include "PageView.h"
#include "WebTab.h"

namespace cyborg {

// The start page: search field, bookmarks and, when they are kept, recent searches and pages.
class BrowserHomePage : public Page {
 public:
  explicit BrowserHomePage(BrowserSession& shared) : session(shared) {}
  std::string title() const override { return session.loader.isPrivate() ? "Private browsing" : "Browser"; }
  void build() override;
  void onShow() override { rebuild(); }

 private:
  void rebuild();
  void ask();
  void open(const std::string& address);
  void showMenu();
  void showBookmarkMenu(const Bookmark& bookmark);

  BrowserSession& session;
  lv_obj_t* list = nullptr;
};

// Takes an address or words to search for. Suggestions come from the watch alone; nothing is sent while typing.
class AddressPage : public Page {
 public:
  AddressPage(BrowserSession& shared, std::string startText, std::function<void(const web::Url&)> chosen)
      : session(shared), initial(std::move(startText)), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "Search or address"; }
  bool isFullscreen() const override { return true; }
  void build() override;

 private:
  void suggest();
  void submit(const std::string& typed);

  BrowserSession& session;
  std::string initial;
  std::function<void(const web::Url&)> whenChosen;
  lv_obj_t *field = nullptr, *suggestions = nullptr;
};

class WebViewPage : public Page {
 public:
  WebViewPage(BrowserSession& shared, web::Url startUrl) : session(shared), first(std::move(startUrl)) {}
  ~WebViewPage() override;
  std::string title() const override { return "Page"; }
  bool isFullscreen() const override { return true; }
  void build() override;
  void onShow() override;
  bool onBack() override;
  void onTurn() override;
  void onEvent(const Event& event) override;

 private:
  void buildToolbar();
  void buildFindBar();
  void updateToolbar();
  void setToolbar(bool visible);
  void placeBars();
  void showPanel(const char* icon, const std::string& title, const std::string& text);  // In the place of a page.
  void showProblem();
  void hideProblem();
  void checkArrival();
  void askAddress();
  void follow(web::NodeId link);
  void open(const web::Url& url);
  void tapped(const PageView::Target& target);
  void held(const PageView::Target& target);
  void useControl(web::NodeId control);
  void askScripts(std::function<void()> then);
  void clickForScripts(web::NodeId element);
  void tellChanged(web::NodeId control);
  void submit(web::NodeId form, web::NodeId submitter);
  void confirmAndSend(web::NodeId form, web::NodeId submitter);
  void send(web::NodeId form, web::NodeId submitter);
  void showMenu();
  void showTextSizes();
  void showInformation();
  std::string reportText() const;
  void startFind();
  void endFind();
  void moveMatch(int step);
  void offerDownload(const DownloadOffer& offer);
  void saveAs(const WebRequest& request, const std::string& name);
  void openPicture(web::NodeId node);
  void openMedia(web::NodeId node);
  web::Url pictureUrl(web::NodeId node) const;
  WebRequest requestFor(const web::Url& url) const;

  BrowserSession& session;
  web::Url first;
  std::unique_ptr<WebTab> tab;
  std::unique_ptr<PageView> view;
  lv_obj_t *toolbar = nullptr, *backButton = nullptr, *forwardButton = nullptr, *stopButton = nullptr, *pill = nullptr, *lockIcon = nullptr, *pillText = nullptr, *line = nullptr;
  lv_obj_t* showToolbarButton = nullptr;
  lv_obj_t *findBar = nullptr, *findText = nullptr;
  lv_obj_t* panel = nullptr;             // Says why there is no page.
  bool isToolbarShown = true, isToolbarHidden = false;  // For now, or until the reader wants it back.
  int scrolledUp = 0;
  size_t matchCount = 0, currentMatch = 0;
  bool hasChecked = false;               // The page now shown has been looked at for things worth saying.
  uint32_t toOpen = 0;                   // A download to open when it is done.
  WebLoader::Ticket pictureTicket;
};

// Everything the page now shown asked for, and what became of it.
class PageReportPage : public Page {
 public:
  explicit PageReportPage(std::string reportText) : text(std::move(reportText)) {}
  std::string title() const override { return "What was loaded"; }
  void build() override;

 private:
  std::string text;
};

class DownloadsPage : public Page {
 public:
  std::string title() const override { return "Downloads"; }
  void build() override;
  void onShow() override { rebuild(); }
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  void update();
  void showActions(const DownloadService::Item& item);

  lv_obj_t* list = nullptr;
  std::vector<std::pair<uint32_t, ui::ListRow>> rows;
};

class HistoryPage : public Page {
 public:
  HistoryPage(BrowserSession& shared, std::function<void(const std::string&)> chosen) : session(shared), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "History"; }
  void build() override;

 private:
  void rebuild();
  BrowserSession& session;
  std::function<void(const std::string&)> whenChosen;
  std::unique_ptr<ui::VirtualList> list;
  lv_obj_t* message = nullptr;
};

class BrowserSettingsPage : public Page {
 public:
  explicit BrowserSettingsPage(BrowserSession& shared) : session(shared) {}
  std::string title() const override { return "Browser settings"; }
  void build() override;

 private:
  void rebuild();
  void chooseProvider();
  void askOwnAddress();
  void chooseCookies();
  void clearData();
  void showLimits();

  BrowserSession& session;
  lv_obj_t* list = nullptr;
};

}  // namespace cyborg
