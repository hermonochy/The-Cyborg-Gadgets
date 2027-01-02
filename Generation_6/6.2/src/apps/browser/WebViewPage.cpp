#include <algorithm>
#include <cstdlib>

#include "../../hardware/SystemInfo.h"
#include "../files/SaveAsPage.h"
#include "BrowserPages.h"

namespace cyborg {

using web::ControlKind;
using web::Name;
using web::NodeId;

namespace {

constexpr int barHeight = 52, barMargin = 20, barBottom = 10;
constexpr size_t largestTemporary = 4 * 1024 * 1024;

std::string hostText(const web::Url& url) {
  if (SearchProviders::isOwnPage(url)) return SearchProviders::wordsIn(url);
  return url.host.starts_with("www.") ? url.host.substr(4) : url.host;
}

}  // namespace

WebViewPage::~WebViewPage() { session.openAddress.clear(); }

void WebViewPage::build() {
  WebTab::Handlers handlers;
  handlers.whenChanged = [this] { updateToolbar(); };
  handlers.whenLaidOut = [this](bool isNewPage) {
    if (isNewPage) {
      hasChecked = false;
      endFind();
      setToolbar(true);
    }
    view->refresh();
    updateToolbar();
  };
  handlers.whenDrawn = [this] { view->redraw(); };
  handlers.whenDownload = [this](const DownloadOffer& offer) { offerDownload(offer); };
  handlers.notice = [this](const std::string& text) { system().shell.toast(text); };
  handlers.whenClicked = [this](NodeId element) {
    const web::Document& document = tab->page()->document;
    if (const NodeId link = document.ancestor(element, Name::a); link != web::noNode && document.has(link, Name::href)) return follow(link);
    if (web::controlKindOf(document, element) != ControlKind::None) useControl(element);
  };
  handlers.whenSubmitted = [this](NodeId form, NodeId button) { send(form, button); };
  handlers.whenScrolled = [this](int top) { view->scrollTo(top, true); };
  tab = std::make_unique<WebTab>(system(), session.store, session.loader, session.search, std::move(handlers));
  PageView::Handlers gestures;
  gestures.tapped = [this](const PageView::Target& target) { tapped(target); };
  gestures.held = [this](const PageView::Target& target) { held(target); };
  gestures.scrolled = [this](int from, int to) {
    if (findBar && !lv_obj_has_flag(findBar, LV_OBJ_FLAG_HIDDEN)) return;
    scrolledUp = to < from ? scrolledUp + from - to : 0;
    if (to > from + 2 && to > 60) setToolbar(false);
    if (scrolledUp > 40 || to <= 10 || to + layout::height >= view->pageHeight()) setToolbar(true);
  };
  view = std::make_unique<PageView>(content(), *tab, std::move(gestures));
  lv_obj_set_size(view->root(), LV_PCT(100), LV_PCT(100));
  tab->setSize(layout::width, layout::height);
  buildToolbar();
  buildFindBar();
  every(100, [this] { tab->tick(); });
  Destination destination;
  destination.url = first;
  tab->go(std::move(destination));
}

void WebViewPage::onShow() {
  tab->applyOptions();
  updateToolbar();
}

void WebViewPage::onTurn() {
  tab->setSize(layout::width, layout::height);
  placeBars();
}

bool WebViewPage::onBack() {
  if (!lv_obj_has_flag(findBar, LV_OBJ_FLAG_HIDDEN)) {
    endFind();
    return true;
  }
  if (!tab->canGoBack()) return false;
  tab->back();
  return true;
}

void WebViewPage::onEvent(const Event& event) {
  if (event.type != EventType::DownloadsChanged || toOpen == 0) return;
  for (const DownloadService::Item& item : system().downloads.items()) {
    if (item.id != toOpen || item.state < DownloadService::State::Done) continue;
    toOpen = 0;
    if (item.state == DownloadService::State::Done && !system().apps.openFile(item.path)) system().shell.toast("Nothing on the watch opens this file");
    return;
  }
}

// ---- Toolbar ----

void WebViewPage::buildToolbar() {
  toolbar = ui::row(content(), 4);
  lv_obj_set_height(toolbar, barHeight);
  lv_obj_set_style_bg_color(toolbar, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(toolbar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(toolbar, barHeight / 2, 0);
  lv_obj_set_style_clip_corner(toolbar, true, 0);
  lv_obj_add_flag(toolbar, LV_OBJ_FLAG_CLICKABLE);  // Touches must not reach the page behind it.
  const auto button = [this](const char* icon, std::function<void()> action) {
    lv_obj_t* object = ui::iconButton(toolbar, icon, ui::ButtonLook::Quiet, std::move(action), barHeight);
    lv_obj_set_style_text_font(lv_obj_get_child(object, 0), fonts::iconSmall, 0);
    return object;
  };
  backButton = button(icons::arrowLeft, [this] { tab->canGoBack() ? tab->back() : back(); });
  forwardButton = button(icons::arrowRight, [this] { tab->forward(); });
  pill = ui::row(toolbar, 6);
  ui::grow(pill);
  lv_obj_set_height(pill, barHeight);
  lv_obj_set_flex_align(pill, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  ui::onClick(pill, [this] { askAddress(); });
  lockIcon = ui::label(pill, icons::lock, fonts::iconSmall, colors::muted);
  pillText = ui::label(pill, "", fonts::caption);
  lv_label_set_long_mode(pillText, LV_LABEL_LONG_DOT);
  lv_obj_set_height(pillText, lv_font_get_line_height(fonts::caption));
  ui::grow(pillText);
  stopButton = button(icons::refresh, [this] {
    if (tab->isLoading()) return tab->stop();
    if (!tab->isFormResult()) return tab->reload();
    ui::dialogs::confirm("Send the form again?", "This page is the answer to a form. Loading it again sends everything you entered once more.", "Send again", false, [this] { tab->reload(); });
  });
  button(icons::more, [this] { showMenu(); });
  line = ui::box(toolbar);
  lv_obj_add_flag(line, LV_OBJ_FLAG_IGNORE_LAYOUT);
  lv_obj_set_pos(line, 0, 0);
  lv_obj_set_size(line, 0, 3);
  lv_obj_add_style(line, Theme::instance().accentFill(), 0);

  showToolbarButton = ui::floatingButton(content(), icons::more, [this] {
    isToolbarHidden = false;
    setToolbar(true);
  });
  lv_obj_add_flag(showToolbarButton, LV_OBJ_FLAG_HIDDEN);
  placeBars();
}

void WebViewPage::placeBars() {
  lv_obj_set_width(toolbar, layout::width - 2 * barMargin);
  lv_obj_align(toolbar, LV_ALIGN_BOTTOM_MID, 0, -barBottom);
  lv_obj_align(showToolbarButton, LV_ALIGN_BOTTOM_RIGHT, -barMargin, -barMargin);
  if (!findBar) return;
  lv_obj_set_width(findBar, layout::width - 2 * barMargin);
  lv_obj_align(findBar, LV_ALIGN_BOTTOM_MID, 0, -barBottom);
}

void WebViewPage::setToolbar(bool visible) {
  const bool isWanted = visible && !isToolbarHidden;
  if (isToolbarShown == isWanted && lv_obj_has_flag(showToolbarButton, LV_OBJ_FLAG_HIDDEN) == !(isToolbarHidden && visible)) return;
  isToolbarShown = isWanted;
  lv_obj_set_flag(toolbar, LV_OBJ_FLAG_HIDDEN, !isWanted);
  lv_obj_set_flag(showToolbarButton, LV_OBJ_FLAG_HIDDEN, !(isToolbarHidden && visible));
}

void WebViewPage::updateToolbar() {
  const web::Url& url = tab->address();
  const bool isSecure = url.isSecure() || SearchProviders::isOwnPage(url);
  const char* mark = session.loader.isPrivate() ? icons::incognito : isSecure ? icons::lock : icons::lockOpen;
  ui::setText(lockIcon, mark);
  ui::setColor(lockIcon, isSecure ? colors::muted : colors::warning);
  std::string text = hostText(url);
  if (!isSecure) text = "Not secure · " + text;
  if (tab->isFromCard()) text += " (saved)";
  ui::setText(pillText, text);
  lv_obj_set_flag(forwardButton, LV_OBJ_FLAG_HIDDEN, !tab->canGoForward());
  ui::setText(lv_obj_get_child(stopButton, 0), tab->isLoading() ? icons::close : icons::refresh);
  lv_obj_set_width(line, tab->isLoading() ? LV_PCT(std::max(4, tab->percent())) : 0);
  if (tab->isLoading()) setToolbar(true);
  session.openAddress = url.isWeb() && tab->phase() == WebTab::Phase::Ready ? url.text() : "";
  tab->phase() == WebTab::Phase::Failed ? showProblem() : hideProblem();
  if (tab->phase() == WebTab::Phase::Ready && !hasChecked && !tab->hasPendingScripts()) checkArrival();
}

// ---- Messages in the place of a page ----

void WebViewPage::hideProblem() {
  if (panel) lv_obj_delete(panel);
  panel = nullptr;
}

void WebViewPage::showPanel(const char* icon, const std::string& title, const std::string& text) {
  hideProblem();
  panel = ui::scrollColumn(content());
  lv_obj_set_style_bg_color(panel, color(colors::background), 0);
  lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
  lv_obj_set_style_pad_top(panel, 40, 0);
  lv_obj_move_to_index(panel, 1);
  ui::emptyState(panel, icon, title, text);
}

void WebViewPage::showProblem() {
  std::string text = tab->problem();
  const WebError error = tab->error();
  const bool isClockWrong = error == WebError::Insecure && !system().time.isTrusted();
  if (isClockWrong) text = "Certificates are only valid for a certain time, and the clock of the watch has not been set. Set the date and time, or connect to Wi-Fi and wait until the watch has done so.";
  if (error == WebError::Insecure && !isClockWrong) {
    text = "The website could not prove that it is " + tab->address().host + ". Someone may be reading along, its certificate may have run out, or the date of the watch (" + system().time.formatDate(system().time.now()) + ") may be wrong. The page was not opened.";
  }
  showPanel(error == WebError::Insecure ? icons::lockOpen : error == WebError::Offline ? icons::wifiOff : icons::warning,
            error == WebError::Insecure ? "The connection is not safe" : error == WebError::Offline ? "No connection" : "The page did not open", text);
  const auto button = [this](const std::string& caption, const char* icon, std::function<void()> action) {
    lv_obj_set_width(ui::button(panel, caption, ui::ButtonLook::Secondary, whileAlive([this, action = std::move(action)] { system().loop.post(whileAlive(action)); }), icon), LV_PCT(100));
  };
  button("Try again", icons::refresh, [this] { tab->reload(); });
  if (!session.loader.report.all().empty()) button("Details", icons::list, [this] { app().show<PageReportPage>(reportText()); });
  if (error == WebError::Offline) button("Wi-Fi settings", icons::wifi, [this] { system().apps.openOnTop("wifi"); });
  if (isClockWrong) button("Date and time", icons::clock, [this] { system().apps.openOnTop("settings"); });
  if ((error == WebError::NoConnection || error == WebError::Timeout) && tab->address().isSecure()) {
    button("Open without encryption", icons::lockOpen, [this] {
      ui::dialogs::confirm("Open without encryption?", "Anyone on the way can read and change what the website sends. Do not enter anything private.", "Open", true, [this] {
        web::Url url = tab->address();
        url.scheme = "http";
        url.port = 0;
        open(url);
      });
    });
  }
}

// Says what the reader should know about a page that has just arrived.
void WebViewPage::checkArrival() {
  hasChecked = true;
  const auto page = tab->page();
  if (!page) return;
  if (SearchProviders::asksForHuman(tab->address(), page->document, tab->httpStatus())) {
    ui::dialogs::ChooseOptions options;
    options.text = "DuckDuckGo wants to be sure that a person is searching. Its check is more than this browser can do. It usually goes away after a while.";
    const std::string words = SearchProviders::wordsIn(tab->address());
    ui::dialogs::choose("No results for now", {{icons::search, "Search with Marginalia", [this, words] { open(SearchProviders::ownPage(words, 1)); }}, {icons::check, "Show the page", [] {}}}, options);
    return;
  }
  if (page->isUnreadable) return system().shell.toast("The page uses an encoding the watch cannot read");
  bool isEmpty = page->scripts.looksEmpty();
  if (isEmpty && tab->hasScripts()) {
    LockGuard guard(page->lock);
    constexpr size_t fewLetters = 25;  // They did their work, so what is there now is the page, even if it is small.
    isEmpty = web::scriptDependence(page->document).letters < fewLetters;
  }
  if (isEmpty && tab->httpStatus() < 400) {
    const bool isOff = session.store.options.scripts == ScriptRule::Never;
    showPanel(icons::code, "This page needs JavaScript",
              isOff ? "The website sends a program instead of a page, and scripts are switched off in the browser's settings." : "The website sends a program instead of a page, and it is more than the watch can run. The details say why.");
    if (!isOff) lv_obj_set_width(ui::button(panel, "Details", ui::ButtonLook::Secondary, [this] { app().show<PageReportPage>(reportText()); }, icons::list), LV_PCT(100));
    lv_obj_set_width(ui::button(panel, "Show what there is", ui::ButtonLook::Secondary, [this] { system().loop.post(whileAlive([this] { hideProblem(); })); }, icons::eye), LV_PCT(100));
    return;
  }
  if (page->isTruncated) return system().shell.toast("The page is too long; its end is missing");
  if (page->scripts.asksForScripts && page->scripts.letters < 1500 && !tab->hasScripts()) system().shell.toast("Parts of this page need JavaScript");
}

// ---- Going places ----

void WebViewPage::askAddress() {
  const std::string words = SearchProviders::wordsIn(tab->address());
  app().show<AddressPage>(session, words.empty() ? tab->address().text() : words, [this](const web::Url& url) {
    if (app().isAmongPages(this)) open(url);
  });
}

void WebViewPage::open(const web::Url& url) {
  Destination destination;
  destination.url = url;
  tab->go(std::move(destination));
}

void WebViewPage::follow(NodeId link) {
  const auto page = tab->page();
  const std::string address(web::trimmed(page->document.attributeOr(link, Name::href)));
  if ((address.empty() || address == "#") && !tab->hasScripts() && page->scripts.scripts > 0) return clickForScripts(link);
  if (SearchProviders::isOwnPage(tab->address()) && address.starts_with("search:")) {
    web::Url url;
    url.scheme = "search";
    const size_t mark = std::min(address.find('?'), address.size());
    url.path = address.substr(7, mark - 7);
    url.query = address.substr(mark);
    return open(url);
  }
  const web::Url url = web::resolveUrl(page->base, address);
  if (url.isWeb()) return open(url);
  if (web::startsWithIgnoringCase(address, "javascript:")) {
    const auto run = [this, code = web::percentDecode(address.substr(11))] { tab->runCode(code); };
    return tab->hasScripts() ? run() : askScripts(run);
  }
  if (web::startsWithIgnoringCase(address, "mailto:")) return system().apps.openOnTop("mail", {"", "mailto:" + address.substr(7)});
  system().shell.toast("This kind of link cannot be opened here");
}

// Something only works with the page's scripts, and they are not running yet.
void WebViewPage::askScripts(std::function<void()> then) {
  if (session.store.options.scripts == ScriptRule::Never) return system().shell.toast("This needs JavaScript, which is switched off");
  if (!tab->canRunScripts()) return system().shell.toast(tab->hasPendingScripts() ? "The page's scripts are still starting" : "This does not work in this browser");
  system().shell.toast("Starting the page's scripts");
  tab->startScripts([this, then = std::move(then)] {
    if (!tab->hasScripts()) return system().shell.toast("The page's scripts did not start");
    then();
  });
}

// A click on something that does nothing without scripts.
void WebViewPage::clickForScripts(NodeId element) {
  const auto click = [this, element] { tab->dispatch(element, "click", web::PageScripts::click, [] {}); };
  if (!tab->hasScripts()) return askScripts(click);
  if (!tab->isListening(web::PageScripts::click)) return system().shell.toast("This does not work in this browser");
  click();
}

WebRequest WebViewPage::requestFor(const web::Url& url) const {
  WebRequest request;
  request.url = SearchProviders::withoutDetour(url);
  if (tab->page()) request.page = tab->page()->base;
  return request;
}

web::Url WebViewPage::pictureUrl(NodeId node) const {
  web::Url url;
  web::parseUrl(tab->pictures().addressOf(node), url);
  return url;
}

void WebViewPage::tapped(const PageView::Target& target) {
  using Kind = PageView::TargetKind;
  constexpr uint32_t clicks = web::PageScripts::click;
  switch (target.kind) {
    case Kind::Link:
      return tab->dispatch(target.node, "click", clicks, [this, target] { follow(target.node); });
    case Kind::Control:
      return useControl(target.node);
    case Kind::Summary: {
      const NodeId details = tab->page()->document.ancestor(target.node, Name::details);
      if (details != web::noNode) tab->dispatch(target.node, "click", clicks, [this, details] { tab->toggleDetails(details); });
      return;
    }
    case Kind::Media:
      return openMedia(target.node);
    case Kind::Picture:
      if (tab->pictures().pictureOf(target.node).state != PageContent::PictureState::Ready) return tab->pictures().fetchAnyway(target.node);
      return tab->dispatch(target.node, "click", clicks, [this, target] { openPicture(target.node); });
    case Kind::Nothing:
      if (target.under != web::noNode && tab->isListening(clicks)) tab->dispatch(target.under, "click", clicks, [] {});
      if (!findBar || lv_obj_has_flag(findBar, LV_OBJ_FLAG_HIDDEN)) setToolbar(!isToolbarShown && !(isToolbarHidden && !lv_obj_has_flag(showToolbarButton, LV_OBJ_FLAG_HIDDEN)));
      return;
  }
}

void WebViewPage::held(const PageView::Target& target) {
  using Kind = PageView::TargetKind;
  const auto page = tab->page();
  if (!page || target.kind == Kind::Nothing) return;
  std::vector<ui::dialogs::Choice> choices;
  ui::dialogs::ChooseOptions options;
  std::string caption = "Picture";
  if (target.kind == Kind::Link) {
    const web::Url url = web::withoutTracking(SearchProviders::withoutDetour(web::resolveUrl(page->base, page->document.attributeOr(target.node, Name::href))));
    if (url.isWeb()) {
      caption = page->document.textOf(target.node, 60);
      if (caption.empty()) caption = "Link";
      options.text = url.text().substr(0, 200);
      choices.push_back({icons::externalLink, "Open", [this, url] { open(url); }});
      choices.push_back({icons::bookmark, "Add to bookmarks", [this, url, caption] { session.store.setBookmark(url.text(), caption, true); }});
      choices.push_back({icons::download, "Save as a file", [this, url] { saveAs(requestFor(url), web::fileNameFor(url, "", "")); }});
    }
  }
  if (target.picture != web::noNode) {
    const NodeId picture = target.picture;
    const web::Url url = pictureUrl(picture);
    const std::string description = page->document.textOf(picture, 10) + std::string(page->document.attributeOr(picture, Name::alt));
    if (options.text.empty()) options.text = description.empty() ? url.text().substr(0, 200) : description.substr(0, 300);
    if (tab->pictures().pictureOf(picture).state != PageContent::PictureState::Ready) choices.push_back({icons::refresh, "Load picture", [this, picture] { tab->pictures().fetchAnyway(picture); }});
    if (url.isWeb()) {
      choices.push_back({icons::photo, "Open in Pictures", [this, picture] { openPicture(picture); }});
      choices.push_back({icons::save, "Save picture", [this, url] { saveAs(requestFor(url), web::fileNameFor(url, "", "image/jpeg")); }});
    }
  }
  if (choices.empty()) return;
  ui::dialogs::choose(caption, std::move(choices), options);
}

// ---- Forms ----

void WebViewPage::useControl(NodeId control) {
  const web::Document& document = tab->page()->document;
  if (document.has(control, Name::disabled)) return;
  const ControlKind kind = web::controlKindOf(document, control);
  const NodeId form = web::formOf(document, control);
  switch (kind) {
    case ControlKind::Checkbox:
    case ControlKind::Radio:
      view->toggle(control);
      tab->dispatch(control, "click", web::PageScripts::click, [] {});
      return tellChanged(control);
    case ControlKind::Submit:
      if (form == web::noNode) return clickForScripts(control);
      return tab->dispatch(control, "click", web::PageScripts::click, [this, form, control] { submit(form, control); });
    case ControlKind::Reset:
      return view->resetForm(form);
    case ControlKind::Button:
      return clickForScripts(control);
    case ControlKind::File:
      return system().shell.toast("Files cannot be sent to websites");
    case ControlKind::Select: {
      std::vector<std::string> names, values;
      int chosen = -1;
      const std::string current = view->valueOf(control);
      for (NodeId option = document.following(control, control); option != web::noNode; option = document.following(option, control)) {
        if (!document.is(option, Name::option) || document.has(option, Name::disabled)) continue;
        names.push_back(document.textOf(option, 80));
        values.push_back(document.has(option, Name::value) ? std::string(document.attributeOr(option, Name::value)) : names.back());
        if (values.back() == current) chosen = static_cast<int>(values.size()) - 1;
      }
      return ui::dialogs::pick("Choose", names, chosen, [this, control, values](int index) {
        view->setValue(control, values[static_cast<size_t>(index)]);
        tellChanged(control);
      });
    }
    case ControlKind::None:
      return;
    default:
      break;
  }
  if (document.has(control, Name::readonly)) return;
  ui::dialogs::TextOptions options;
  options.initial = view->valueOf(control);
  options.placeholder = std::string(document.attributeOr(control, Name::placeholder));
  options.isPassword = kind == ControlKind::Password;
  const int longest = std::atoi(std::string(document.attributeOr(control, Name::maxlength)).c_str());
  options.longest = longest > 0 ? static_cast<size_t>(std::min(longest, 2000)) : 2000;
  std::string caption(web::trimmed(document.attributeOr(control, Name::ariaLabel)));
  if (caption.empty()) caption = options.placeholder;
  if (caption.empty()) caption = kind == ControlKind::Password ? "Password" : "Text";
  const auto enter = [this, control, form, caption, options] {
    ui::dialogs::enterText(caption, options, [this, control, form](const std::string& text) {
      view->setValue(control, text);
      tab->dispatch(control, "keyup", web::PageScripts::key, [] {});
      tellChanged(control);
      if (form == web::noNode) return;
      // A field on its own, without a button, is sent as soon as it is filled in.
      const web::Document& page = tab->page()->document;
      int fields = 0, buttons = 0;
      for (NodeId node = page.root(); node != web::noNode; node = page.following(node, web::noNode)) {
        const ControlKind other = web::controlKindOf(page, node);
        if (other == ControlKind::None || web::formOf(page, node) != form) continue;
        if (other == ControlKind::Submit) {
          const auto& fragments = tab->layout()->fragments;
          buttons += std::any_of(fragments.begin(), fragments.end(), [node](const web::Fragment& fragment) { return fragment.node == node; });
        } else if (other == ControlKind::Text || other == ControlKind::Password || other == ControlKind::TextArea) {
          ++fields;
        }
      }
      if (fields == 1 && buttons == 0) submit(form, web::noNode);
    });
  };
  if (kind == ControlKind::Password && !tab->address().isSecure()) {
    return ui::dialogs::confirm("This page is not encrypted", "Anyone on the way can read a password that you enter here.", "Enter anyway", true, enter);
  }
  enter();
}

void WebViewPage::tellChanged(NodeId control) {
  tab->dispatch(control, "input", web::PageScripts::input, [] {});
  tab->dispatch(control, "change", web::PageScripts::change, [] {});
}

void WebViewPage::submit(NodeId form, NodeId submitter) {
  tab->dispatch(form, "submit", web::PageScripts::submit, [this, form, submitter] { confirmAndSend(form, submitter); });
}

void WebViewPage::confirmAndSend(NodeId form, NodeId submitter) {
  const auto page = tab->page();
  const web::Url target = web::resolveUrl(page->base, page->document.attributeOr(form, Name::action));
  if (tab->address().isSecure() && target.isWeb() && !target.isSecure()) {
    return ui::dialogs::confirm("Send without encryption?", "This page is encrypted, but the form goes to " + target.host + " without encryption. Anyone on the way can read it.", "Send", true, [this, form, submitter] { send(form, submitter); });
  }
  send(form, submitter);
}

void WebViewPage::send(NodeId form, NodeId submitter) {
  const auto page = tab->page();
  const web::FormData data = web::collectForm(page->document, form, submitter, [this](NodeId node) { return view->valueOf(node); }, [this](NodeId node) { return view->isChecked(node); });
  Destination destination;
  destination.url = data.address.empty() ? tab->address() : web::resolveUrl(page->base, data.address);
  if (!destination.url.isWeb()) return system().shell.toast("This form does not work in this browser");
  destination.url.fragment.clear();
  if (!data.isPost) {
    destination.url.query = "?" + web::encodeForm(data.fields);
    return tab->go(std::move(destination));
  }
  destination.isPost = true;
  if (data.isMultipart) {
    const std::string boundary = "----CyborgOS" + std::to_string(uptimeUs());
    for (const auto& [name, value] : data.fields) destination.body += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + name + "\"\r\n\r\n" + value + "\r\n";
    destination.body += "--" + boundary + "--\r\n";
    destination.bodyType = "multipart/form-data; boundary=" + boundary;
  } else {
    destination.body = web::encodeForm(data.fields);
    destination.bodyType = "application/x-www-form-urlencoded";
  }
  tab->go(std::move(destination));
}

// ---- Files ----

void WebViewPage::offerDownload(const DownloadOffer& offer) {
  ui::dialogs::ChooseOptions options;
  options.text = (offer.length > 0 ? formatBytes(static_cast<uint64_t>(offer.length)) + " from " : "From ") + offer.request.url.host + (offer.request.url.isSecure() ? "" : ", without encryption");
  std::vector<ui::dialogs::Choice> choices;
  choices.push_back({icons::download, "Save to " + paths::name(session.downloadFolder()), [this, offer] { session.download(offer.request, session.downloadFolder(), offer.name); }});
  choices.push_back({icons::folder, "Save as…", [this, offer] { saveAs(offer.request, offer.name); }});
  if (FileAssociations::instance().appFor(offer.name)) {
    choices.push_back({icons::externalLink, "Save and open", [this, offer] {
                         const auto started = std::make_shared<uint32_t>(0);
                         session.download(offer.request, session.downloadFolder(), offer.name, [started, note = whileAlive([this, started] { toOpen = *started; })](uint32_t id) {
                           *started = id;
                           note();
                         });
                       }});
  }
  if (tab->phase() == WebTab::Phase::Empty) showPanel(icons::download, offer.name, "This address leads to a file and not to a page.");
  ui::dialogs::choose(offer.name, std::move(choices), options);
}

void WebViewPage::saveAs(const WebRequest& request, const std::string& name) {
  const HttpRequest wanted = session.loader.prepare(request);
  const std::string folder = session.downloadFolder();
  FileService& files = system().files;
  inBackground(
      system().fileJobs, [&files, folder] {
        if (!files.exists(folder)) files.createFolder(paths::parent(folder), paths::name(folder));
      },
      [this, wanted, folder, name] {
        app().show<SaveAsPage>(folder, name, [this, wanted](const std::string& path) {
          system().downloads.start(wanted, path, true);
          system().shell.toast("Downloading " + paths::name(path));
        });
      });
}

void WebViewPage::openPicture(NodeId node) {
  WebRequest request = requestFor(pictureUrl(node));
  request.kind = WebRequest::Kind::Picture;
  if (!request.url.isWeb()) return;
  pictureTicket = session.loader.fetch(std::move(request), {}, [this](const WebAnswer& answer) {
    if (!answer.resource || answer.resource->body.size() > largestTemporary) return system().shell.toast("The picture is not available");
    std::string extension = paths::extension(web::fileNameFor(answer.resource->url, "", answer.resource->contentType));
    if (extension.empty()) extension = "jpg";
    // On the card when there is one, because internal storage wears out.
    const std::string folder = system().files.isCardAvailable() ? paths::join(system().files.defaultFolder(), "Web cache") : "/flash/system";
    const std::string path = paths::join(folder, "picture." + extension);
    const auto error = std::make_shared<FileError>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, folder, path, resource = answer.resource, error] {
          if (!files.exists(folder)) files.createFolder(paths::parent(folder), paths::name(folder));
          *error = files.replaceContent(path, resource->body.data(), resource->body.size());
        },
        [this, path, error] {
          if (*error != FileError::None) return system().shell.toast(describe(*error));
          system().apps.openFile(path);
        });
  });
}

void WebViewPage::openMedia(NodeId node) {
  const auto page = tab->page();
  const web::Document& document = page->document;
  std::string address(document.attributeOr(node, Name::src));
  for (NodeId source = document[node].firstChild; source != web::noNode && address.empty(); source = document[source].next) {
    if (document.is(source, Name::source)) address = std::string(document.attributeOr(source, Name::src));
  }
  const web::Url url = web::resolveUrl(page->base, address);
  if (!url.isWeb()) return system().shell.toast("The website plays this in a way the watch cannot");
  if (!document.is(node, Name::audio) && !document.is(node, Name::video)) return open(url);
  DownloadOffer offer;
  offer.request = requestFor(url);
  offer.name = web::fileNameFor(url, "", "");
  offerDownload(offer);
}

// ---- Finding words ----

void WebViewPage::buildFindBar() {
  findBar = ui::row(content(), 4);
  lv_obj_set_height(findBar, barHeight);
  lv_obj_set_style_bg_color(findBar, color(colors::raised), 0);
  lv_obj_set_style_bg_opa(findBar, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(findBar, barHeight / 2, 0);
  lv_obj_set_style_pad_left(findBar, 20, 0);
  lv_obj_add_flag(findBar, LV_OBJ_FLAG_CLICKABLE);
  findText = ui::label(findBar, "", fonts::caption);
  ui::grow(findText);
  ui::iconButton(findBar, icons::arrowUp, ui::ButtonLook::Quiet, [this] { moveMatch(-1); }, barHeight);
  ui::iconButton(findBar, icons::arrowDown, ui::ButtonLook::Quiet, [this] { moveMatch(1); }, barHeight);
  ui::iconButton(findBar, icons::close, ui::ButtonLook::Quiet, [this] { endFind(); }, barHeight);
  lv_obj_add_flag(findBar, LV_OBJ_FLAG_HIDDEN);
  placeBars();
}

void WebViewPage::startFind() {
  ui::dialogs::enterText("Find on this page", {}, [this](const std::string& words) {
    if (words.empty() || !tab->layout()) return;
    matchCount = view->find(words);
    currentMatch = 0;
    if (matchCount == 0) return system().shell.toast("Not on this page");
    lv_obj_add_flag(toolbar, LV_OBJ_FLAG_HIDDEN);
    isToolbarShown = false;
    lv_obj_remove_flag(findBar, LV_OBJ_FLAG_HIDDEN);
    moveMatch(0);
  });
}

void WebViewPage::moveMatch(int step) {
  currentMatch = (currentMatch + matchCount + static_cast<size_t>(step + static_cast<int>(matchCount))) % matchCount;
  view->showMatch(currentMatch);
  ui::setText(findText, std::to_string(currentMatch + 1) + " of " + std::to_string(matchCount));
}

void WebViewPage::endFind() {
  if (!findBar || lv_obj_has_flag(findBar, LV_OBJ_FLAG_HIDDEN)) return;
  lv_obj_add_flag(findBar, LV_OBJ_FLAG_HIDDEN);
  view->clearMatches();
  setToolbar(true);
}

// ---- Menu ----

void WebViewPage::showMenu() {
  std::vector<ui::dialogs::Choice> choices;
  const std::string address = tab->address().text();
  const bool isWeb = tab->address().isWeb();
  if (tab->layout()) {
    const bool isReader = tab->look().isReader;
    choices.push_back({icons::reader, isReader ? "Show the whole page" : "Reader view", [this, isReader] {
                         tab->setReader(!isReader);
                         if (!isReader && tab->page()) system().shell.toast("Reader view");
                       }});
    choices.push_back({icons::search, "Find on page", [this] { startFind(); }});
    choices.push_back({icons::textSize, "Text size", [this] { showTextSizes(); }});
  }
  if (isWeb) {
    const bool isMarked = session.store.isBookmarked(address);
    choices.push_back({isMarked ? icons::bookmarks : icons::bookmark, isMarked ? "Remove bookmark" : "Add bookmark", [this, address, isMarked] {
                         session.store.setBookmark(address, tab->title(), !isMarked);
                         system().shell.toast(isMarked ? "Bookmark removed" : "Bookmark added");
                       }});
  }
  choices.push_back({isToolbarHidden ? icons::eye : icons::eyeOff, isToolbarHidden ? "Keep the toolbar" : "Hide the toolbar", [this] {
                       isToolbarHidden = !isToolbarHidden;
                       setToolbar(!isToolbarHidden);
                     }});
  BrowserOptions& options = session.store.options;
  choices.push_back({options.showsImages ? icons::photoOff : icons::photo, options.showsImages ? "Leave out pictures" : "Show pictures", [this] {
                       session.store.options.showsImages = !session.store.options.showsImages;
                       session.changed();
                       tab->applyOptions();
                     }});
  choices.push_back({options.darkPages ? icons::sun : icons::moon, options.darkPages ? "Original colours" : "Dark pages", [this] {
                       session.store.options.darkPages = !session.store.options.darkPages;
                       session.changed();
                       tab->applyOptions();
                     }});
  if (tab->canRunScripts()) choices.push_back({icons::code, "Run its scripts", [this] { askScripts([] {}); }});
  if (tab->hasScripts()) choices.push_back({icons::code, "Show it without scripts", [this] { tab->reloadPlain(); }});
  if (isWeb) choices.push_back({icons::save, "Save page", [this] { saveAs(requestFor(tab->address()), web::fileNameFor(tab->address(), "", "text/html")); }});
  if (tab->layout()) choices.push_back({icons::info, "About this page", [this] { showInformation(); }});
  choices.push_back({icons::download, "Downloads", [this] { app().show<DownloadsPage>(); }});
  choices.push_back({icons::settings, "Settings", [this] { app().show<BrowserSettingsPage>(session); }});
  choices.push_back({icons::home, "Start page", [this] { back(); }});
  ui::dialogs::choose(tab->title().empty() ? "Page" : tab->title().substr(0, 60), std::move(choices));
}

void WebViewPage::showTextSizes() {
  std::vector<std::string> names;
  for (const TextSize& size : textSizes) names.emplace_back(size.name);
  ui::dialogs::pick("Text size", names, session.store.options.textSize, [this](int index) {
    session.store.options.textSize = index;
    session.changed();
    tab->applyOptions();
  });
}

void WebViewPage::showInformation() {
  const auto page = tab->page();
  const web::Url& url = tab->address();
  std::string text = url.text().substr(0, 300) + "\n\n";
  text += SearchProviders::isOwnPage(url) ? "Written by the browser from the results of Marginalia Search.\n"
          : url.isSecure()               ? "The connection is encrypted, and the website has proved its identity. The network can still see which website it is.\n"
                                          : "The connection is not encrypted. Anyone on the way can read and change this page.\n";
  if (tab->isFromCard()) text += "This is a copy from the card, because the website could not be reached.\n";
  text += "\n" + formatBytes(page->received) + " received, " + formatBytes(page->bytes() + tab->layout()->bytes()) + " in memory";
  size_t cookies = 0;
  for (const web::Cookie& cookie : session.loader.cookies().all()) cookies += url.host == cookie.domain || url.host.ends_with("." + cookie.domain);
  text += "\n" + counted(cookies, "cookie", "cookies") + " of this website";
  ui::dialogs::ChooseOptions options;
  options.text = text;
  ui::dialogs::choose(tab->title().empty() ? "About this page" : tab->title().substr(0, 80), {{icons::list, "What was loaded", [this] { app().show<PageReportPage>(reportText()); }}}, options);
}

std::string WebViewPage::reportText() const {
  std::string text;
  if (const auto page = tab->page()) {
    text = std::to_string(page->document.nodeCount()) + " elements and texts, " + formatBytes(page->bytes() + (tab->layout() ? tab->layout()->bytes() : 0));
    if (page->isTruncated) text += "\nThe end of the page is missing: it goes beyond the limits in the settings.";
    if (page->simplicity() > 0) text += "\nMemory was short, so the page is shown in a simpler form.";
    text += "\nFree memory: " + formatBytes(systeminfo::internalMemory().free) + " internal, " + formatBytes(systeminfo::largeMemory().free) + " PSRAM";
  }
  for (const std::string& line : session.loader.report.all()) text += (text.empty() ? "" : "\n\n") + line;
  return text;
}

void PageReportPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  ui::paragraph(list, text, fonts::caption);
}

}  // namespace cyborg
