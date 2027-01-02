#include <algorithm>

#include "BrowserPages.h"

namespace cyborg {

// ---- Session ----

web::Url BrowserSession::destinationFor(const std::string& typed) {
  web::Url url;
  if (web::parseTypedAddress(typed, url)) return url;
  const std::string words(web::trimmed(typed));
  if (!loader.isPrivate()) store.noteSearch(words);
  return search.addressFor(words);
}

std::string BrowserSession::downloadFolder() const {
  if (!store.options.downloadFolder.empty() && system.files.isAvailable(store.options.downloadFolder)) return store.options.downloadFolder;
  return paths::join(system.files.defaultFolder(), "Downloads");
}

void BrowserSession::changed() {
  store.save();
  loader.applyOptions();
}

void BrowserSession::download(const WebRequest& request, const std::string& folder, const std::string& name, std::function<void(uint32_t id)> whenStarted) {
  HttpRequest wanted = loader.prepare(request);
  const auto chosen = std::make_shared<std::string>();
  System& owner = system;
  owner.fileJobs.submit(
      [&owner, folder, name, chosen] {
        if (!owner.files.exists(folder) && owner.files.createFolder(paths::parent(folder), paths::name(folder)) != FileError::None) return;
        std::string unused = owner.files.unusedName(folder, name);
        *chosen = paths::join(folder, unused);
      },
      [&owner, wanted = std::move(wanted), chosen, whenStarted = std::move(whenStarted)]() mutable {
        if (chosen->empty()) return owner.shell.toast("The download folder is not available");
        // Two downloads of the same name can be under way at once.
        std::string path = *chosen;
        for (int number = 2; owner.downloads.isTaken(path); ++number) {
          const std::string extension = paths::extension(*chosen);
          path = paths::join(paths::parent(*chosen), paths::stem(*chosen) + " (" + std::to_string(number) + ")" + (extension.empty() ? "" : "." + extension));
        }
        const uint32_t id = owner.downloads.start(std::move(wanted), path);
        owner.shell.toast("Downloading " + paths::name(path));
        if (whenStarted) whenStarted(id);
      });
}

// ---- Start page ----

void BrowserHomePage::build() {
  addAction(icons::more, [this] { showMenu(); });
  list = ui::scrollColumn(content());
}

void BrowserHomePage::open(const std::string& address) {
  web::Url url;
  if (web::parseUrl(address, url)) app().show<WebViewPage>(session, url);
}

void BrowserHomePage::ask() {
  app().show<AddressPage>(session, "", [this](const web::Url& url) { app().show<WebViewPage>(session, url); });
}

void BrowserHomePage::rebuild() {
  lv_obj_clean(list);
  setTitle(title());
  lv_obj_t* search = ui::button(list, "Search or address", ui::ButtonLook::Secondary, [this] { ask(); }, icons::search);
  lv_obj_set_width(search, LV_PCT(100));
  lv_obj_set_style_radius(search, LV_RADIUS_CIRCLE, 0);
  if (session.loader.isPrivate()) {
    ui::paragraph(list, "Nothing about this visit stays on the watch: no history, no searches, no cookies. The websites, the search engine and the network still see what you do.", fonts::caption);
  }
  if (!session.store.bookmarks().empty()) ui::sectionLabel(list, "Bookmarks");
  for (const Bookmark& bookmark : session.store.bookmarks()) {
    web::Url url;
    web::parseUrl(bookmark.address, url);
    const ui::ListRow row = ui::listRow(list, icons::bookmark, bookmark.title, url.host, [this, address = bookmark.address] { open(address); });
    ui::on(row.root, LV_EVENT_LONG_PRESSED, [this, bookmark](lv_event_t*) { showBookmarkMenu(bookmark); });
  }
  if (!session.loader.isPrivate()) {
    const auto& searches = session.store.searches();
    if (!searches.empty()) ui::sectionLabel(list, "Recent searches");
    for (size_t index = 0; index < std::min<size_t>(5, searches.size()); ++index) {
      ui::listRow(list, icons::history, searches[index], "", [this, words = searches[index]] { app().show<WebViewPage>(session, session.destinationFor(words)); });
    }
    const auto& visits = session.store.history();
    if (!visits.empty()) ui::sectionLabel(list, "Recent pages");
    for (size_t index = 0; index < std::min<size_t>(5, visits.size()); ++index) {
      web::Url url;
      web::parseUrl(visits[index].address, url);
      ui::listRow(list, icons::browser, visits[index].title.empty() ? url.host : visits[index].title, url.host, [this, address = visits[index].address] { open(address); });
    }
    if (session.store.bookmarks().empty() && visits.empty() && searches.empty()) {
      ui::emptyState(list, icons::browser, "Search the web", std::string("Searches go to ") + SearchProviders::nameOf(session.store.options.provider) + ". The watch keeps no history unless you switch it on in the settings.");
    }
  }
}

void BrowserHomePage::showMenu() {
  const bool isPrivate = session.loader.isPrivate();
  std::vector<ui::dialogs::Choice> choices = {{icons::incognito, isPrivate ? "Leave private browsing" : "Private browsing",
                                               [this, isPrivate] {
                                                 session.loader.setPrivate(!isPrivate);
                                                 rebuild();
                                               }},
                                              {icons::download, "Downloads", [this] { app().show<DownloadsPage>(); }}};
  if (session.store.options.keepsHistory && !isPrivate) choices.push_back({icons::history, "History", [this] { app().show<HistoryPage>(session, [this](const std::string& address) { open(address); }); }});
  choices.push_back({icons::settings, "Settings", [this] { app().show<BrowserSettingsPage>(session); }});
  ui::dialogs::choose("Browser", std::move(choices));
}

void BrowserHomePage::showBookmarkMenu(const Bookmark& bookmark) {
  ui::dialogs::ChooseOptions options;
  options.text = bookmark.address;
  ui::dialogs::choose(bookmark.title,
                      {{icons::edit, "Rename",
                        [this, bookmark] {
                          ui::dialogs::TextOptions text;
                          text.initial = bookmark.title;
                          ui::dialogs::enterText("Name", text, [this, bookmark](const std::string& name) {
                            session.store.renameBookmark(bookmark.address, name);
                            rebuild();
                          });
                        }},
                       {icons::arrowUp, "Move up",
                        [this, bookmark] {
                          session.store.moveBookmarkUp(bookmark.address);
                          rebuild();
                        }},
                       {icons::trash, "Remove",
                        [this, bookmark] {
                          session.store.setBookmark(bookmark.address, "", false);
                          rebuild();
                        },
                        true}},
                      options);
}

// ---- Address ----

void AddressPage::build() {
  lv_obj_t* top = ui::row(content(), 6);
  lv_obj_set_pos(top, layout::margin, 12);
  ui::fit(top, [top] { lv_obj_set_width(top, layout::width - 2 * layout::margin); });
  ui::backButton(top, [this] { back(); });
  field = lv_textarea_create(top);
  lv_obj_remove_style_all(field);
  lv_textarea_set_one_line(field, true);
  lv_textarea_set_max_length(field, 1000);
  lv_textarea_set_placeholder_text(field, "Search or address");
  lv_obj_set_height(field, 56);
  ui::grow(field);
  lv_obj_set_style_radius(field, 28, 0);
  lv_obj_set_style_bg_color(field, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_hor(field, 18, 0);
  lv_obj_set_style_pad_top(field, (56 - lv_font_get_line_height(fonts::body)) / 2, 0);
  lv_obj_set_style_text_font(field, fonts::body, 0);
  lv_obj_set_style_text_color(field, color(colors::text), 0);
  lv_obj_set_style_text_color(field, color(colors::faint), LV_PART_TEXTAREA_PLACEHOLDER);
  lv_obj_set_style_border_side(field, LV_BORDER_SIDE_LEFT, LV_PART_CURSOR);
  lv_obj_set_style_border_width(field, 2, LV_PART_CURSOR);
  lv_obj_set_style_border_color(field, color(colors::text), LV_PART_CURSOR);
  lv_obj_add_state(field, LV_STATE_FOCUSED);
  ui::on(field, LV_EVENT_VALUE_CHANGED, [this](lv_event_t*) { suggest(); });
  suggestions = ui::column(content(), 6);
  lv_obj_add_flag(suggestions, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(suggestions, LV_DIR_VER);
  lv_obj_set_pos(suggestions, layout::margin, 78);
  ui::fit(suggestions, [target = suggestions] { lv_obj_set_size(target, layout::width - 2 * layout::margin, layout::height - 78 - ui::keyboardHeight() - 6); });
  ui::keyboard(content(), [this](const ui::Key& key) {
    if (key.type == ui::Key::Type::Enter) return submit(lv_textarea_get_text(field));
    ui::applyKey(field, key);
  });
  lv_textarea_set_text(field, initial.c_str());
  suggest();
}

void AddressPage::submit(const std::string& typed) {
  if (web::trimmed(typed).empty()) return back();
  const web::Url url = session.destinationFor(typed);
  const auto chosen = whenChosen;
  // The page that asked may put another one in the place of this one, which therefore has to go first.
  system().loop.post([chosen, url] { chosen(url); });
  back();
}

void AddressPage::suggest() {
  lv_obj_clean(suggestions);
  const std::string typed = web::lowerCase(web::trimmed(lv_textarea_get_text(field)));
  int shown = 0;
  const auto add = [&](const char* icon, const std::string& title, const std::string& target) {
    if (++shown > 8) return;
    lv_obj_t* item = ui::button(suggestions, title, ui::ButtonLook::Secondary, [this, target] { submit(target); }, icon);
    lv_obj_set_size(item, LV_PCT(100), 50);
    lv_obj_align(lv_obj_get_child(item, 0), LV_ALIGN_LEFT_MID, 0, 0);
    lv_label_set_long_mode(lv_obj_get_child(item, 0), LV_LABEL_LONG_DOT);
    lv_obj_set_width(lv_obj_get_child(item, 0), LV_PCT(100));
  };
  const auto fits = [&](const std::string& text) { return typed.empty() || typed == web::lowerCase(initial) || web::lowerCase(text).find(typed) != std::string::npos; };
  for (const Bookmark& bookmark : session.store.bookmarks()) {
    if (fits(bookmark.title) || fits(bookmark.address)) add(icons::bookmark, bookmark.title, bookmark.address);
  }
  if (session.loader.isPrivate()) return;
  for (const std::string& words : session.store.searches()) {
    if (fits(words)) add(icons::search, words, words);
  }
  for (const Visit& visit : session.store.history()) {
    if (shown >= 8) break;
    if (fits(visit.title) || fits(visit.address)) add(icons::history, visit.title.empty() ? visit.address : visit.title, visit.address);
  }
}

// ---- History ----

void HistoryPage::build() {
  addAction(icons::trash, [this] {
    ui::dialogs::confirm("Clear history?", "All pages in this list are forgotten.", "Clear", true, [this] {
      session.store.clearHistory();
      rebuild();
    });
  });
  list = std::make_unique<ui::VirtualList>(
      content(),
      [this](const ui::ListRow& row, size_t index) {
        const Visit& visit = session.store.history()[index];
        web::Url url;
        web::parseUrl(visit.address, url);
        ui::setText(row.icon, icons::browser);
        ui::setText(row.title, visit.title.empty() ? url.host : visit.title);
        ui::setDetail(row, url.host + " · " + system().time.formatDate(system().time.localAt(visit.timeUtc)));
      },
      [this](size_t index) { whenChosen(session.store.history()[index].address); },
      [this](size_t index) {
        const std::string address = session.store.history()[index].address;
        ui::dialogs::choose("Page", {{icons::trash, "Forget this page", [this, address] {
                                        session.store.forgetVisit(address);
                                        rebuild();
                                      }, true}});
      });
  message = ui::emptyState(content(), icons::history, "No history", "Pages you visit appear here.");
  rebuild();
}

void HistoryPage::rebuild() {
  list->setCount(session.store.history().size());
  list->refresh();
  lv_obj_set_flag(message, LV_OBJ_FLAG_HIDDEN, !session.store.history().empty());
}

// ---- Downloads ----

void DownloadsPage::build() {
  addAction(icons::trash, [this] {
    system().downloads.clearFinished();
    rebuild();
  });
  list = ui::scrollColumn(content());
  every(700, [this] { update(); });
}

void DownloadsPage::onEvent(const Event& event) {
  if (event.type == EventType::DownloadsChanged) rebuild();
}

void DownloadsPage::rebuild() {
  lv_obj_clean(list);
  rows.clear();
  for (const DownloadService::Item& item : system().downloads.items()) {
    const ui::ListRow row = ui::listRow(list, iconOf(kindOfFile(item.path)), paths::name(item.path), "…", [this, id = item.id] {
      for (const DownloadService::Item& current : system().downloads.items()) {
        if (current.id == id) return showActions(current);
      }
    });
    rows.emplace_back(item.id, row);
  }
  if (rows.empty()) ui::emptyState(list, icons::download, "No downloads", "Files you save from websites are listed here until the watch restarts.");
  update();
}

void DownloadsPage::update() {
  using State = DownloadService::State;
  for (const DownloadService::Item& item : system().downloads.items()) {
    const auto known = std::find_if(rows.begin(), rows.end(), [&](const auto& row) { return row.first == item.id; });
    if (known == rows.end()) continue;
    std::string text;
    if (item.state == State::Waiting) text = "Connecting";
    if (item.state == State::Running) {
      text = formatBytes(item.received);
      if (item.total > 0) text += " of " + formatBytes(static_cast<uint64_t>(item.total)) + " · " + std::to_string(item.received * 100 / static_cast<uint64_t>(item.total)) + "%";
    }
    if (item.state == State::Done) text = formatBytes(item.received) + " · " + paths::name(paths::parent(item.path));
    if (item.state >= State::Failed) text = item.problem;
    ui::setDetail(known->second, text);
    ui::setColor(known->second.detail, item.state == State::Failed ? colors::danger : colors::muted);
  }
}

void DownloadsPage::showActions(const DownloadService::Item& item) {
  using State = DownloadService::State;
  const uint32_t id = item.id;
  std::vector<ui::dialogs::Choice> choices;
  if (item.state == State::Done) {
    if (FileAssociations::instance().appFor(item.path)) choices.push_back({icons::externalLink, "Open", [this, path = item.path] { system().apps.openFile(path); }});
    LaunchArguments place;
    place.path = paths::parent(item.path);
    choices.push_back({icons::folder, "Show in File Explorer", [this, place] { system().apps.openOnTop("files", place); }});
  }
  if (item.state < State::Done) choices.push_back({icons::close, "Cancel", [this, id] { system().downloads.cancel(id); }, true});
  if (item.state >= State::Failed) choices.push_back({icons::refresh, "Try again", [this, id] { system().downloads.retry(id); }});
  if (item.state >= State::Done) choices.push_back({icons::trash, "Remove from list", [this, id] { system().downloads.remove(id); }});
  ui::dialogs::ChooseOptions options;
  options.text = item.address.substr(0, 160);
  ui::dialogs::choose(paths::name(item.path), std::move(choices), options);
}

// ---- Application ----

namespace {

// The page that was open. Not in saveState(), which reaches the flash before deep sleep, and history is off by default.
std::string lastAddress;

class BrowserApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    session.store.load();
    session.loader.applyOptions();
    session.store.loadCookies(session.loader.cookies());
    show<BrowserHomePage>(session);
    const std::string address = arguments.text.empty() ? lastAddress : arguments.text;
    if (!address.empty()) show<WebViewPage>(session, session.destinationFor(address));
  }

  void onClose() override { lastAddress = session.loader.isPrivate() ? "" : session.openAddress; }

 private:
  BrowserSession session{system()};
};

void eraseTraces(System& system) {
  BrowserSession session(system);
  session.store.load();
  session.store.clearHistory();
  session.store.clearSearches();
  session.store.saveCookies(session.loader.cookies());  // Of which a new session has none.
  session.loader.clearCaches();
  lastAddress.clear();
}

const AppRegistration registration({"browser", "Browser", icons::browser, 105, [] { return std::make_unique<BrowserApp>(); }, {}, {}, eraseTraces});

}  // namespace

}  // namespace cyborg
