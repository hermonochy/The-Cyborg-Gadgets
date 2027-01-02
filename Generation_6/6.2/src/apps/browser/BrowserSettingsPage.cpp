#include <algorithm>

#include "../files/SaveAsPage.h"
#include "BrowserPages.h"

namespace cyborg {

void BrowserSettingsPage::build() {
  list = ui::scrollColumn(content());
  rebuild();
}

void BrowserSettingsPage::rebuild() {
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  BrowserOptions& options = session.store.options;
  const auto toggle = [&](const char* icon, const std::string& title, bool& value) {
    ui::toggleRow(list, icon, title, value, [this, &value](bool isOn) {
      value = isOn;
      session.changed();
    });
  };
  // A row may replace the whole list, so that has to wait until the touch is over.
  const auto later = [this](std::function<void()> action) { return [this, action = std::move(action)] { system().loop.post(whileAlive(action)); }; };

  ui::sectionLabel(list, "Search");
  ui::listRow(list, icons::search, SearchProviders::nameOf(options.provider), SearchProviders::describe(options.provider), later([this] { chooseProvider(); }));
  if (options.provider == SearchProvider::Marginalia) {
    ui::listRow(list, icons::key, "Key for Marginalia", options.marginaliaKey == "public" ? "Shared by everyone, often busy" : "Your own", later([this] {
                  ui::dialogs::TextOptions text;
                  text.initial = session.store.options.marginaliaKey;
                  ui::dialogs::enterText("Key", text, [this](const std::string& key) {
                    session.store.options.marginaliaKey = key.empty() ? "public" : key;
                    session.changed();
                    rebuild();
                  });
                }));
  }
  ui::paragraph(list, "No search engine makes you anonymous. The one you choose, every website you open and your network provider still see your internet address.", fonts::caption);

  ui::sectionLabel(list, "Pages");
  ui::listRow(list, icons::textSize, "Text size", textSizes[options.textSize].name, later([this] {
                std::vector<std::string> names;
                for (const TextSize& size : textSizes) names.emplace_back(size.name);
                ui::dialogs::pick("Text size", names, session.store.options.textSize, [this](int index) {
                  session.store.options.textSize = index;
                  session.changed();
                  rebuild();
                });
              }));
  toggle(icons::moon, "Dark pages", options.darkPages);
  toggle(icons::photo, "Pictures", options.showsImages);
  toggle(icons::palette, "Styles of the page", options.usesPageStyles);
  toggle(icons::reader, "Reader view first", options.startsInReader);
  static constexpr const char* scriptNames[] = {"Never", "When a page needs them", "Always"};
  ui::listRow(list, icons::code, "Scripts of the page", scriptNames[static_cast<int>(options.scripts)], later([this] {
                ui::dialogs::pick("Scripts of the page", {"Never", "When a page needs them", "Always"}, static_cast<int>(session.store.options.scripts), [this](int index) {
                  session.store.options.scripts = static_cast<ScriptRule>(index);
                  session.changed();
                  rebuild();
                });
              }));

  ui::sectionLabel(list, "Privacy");
  toggle(icons::ban, "Block trackers", options.blocksTrackers);
  static constexpr const char* cookieNames[] = {"Never", "Until the browser closes", "Until they run out"};
  ui::listRow(list, icons::cookie, "Cookies", cookieNames[static_cast<int>(options.cookies)], later([this] { chooseCookies(); }));
  toggle(icons::puzzle, "Third-party cookies", options.thirdPartyCookies);
  ui::toggleRow(list, icons::history, "Keep history", options.keepsHistory, [this](bool isOn) {
    session.store.options.keepsHistory = isOn;
    if (!isOn) session.store.clearHistory();
    session.changed();
  });
  ui::toggleRow(list, icons::search, "Keep searches", options.keepsSearches, [this](bool isOn) {
    session.store.options.keepsSearches = isOn;
    if (!isOn) session.store.clearSearches();
    session.changed();
  });
  ui::listRow(list, icons::trash, "Clear browsing data", "History, searches, cookies, saved pages", later([this] { clearData(); }));

  ui::sectionLabel(list, "Storage");
  toggle(icons::sdCard, "Keep pages on the card", options.cachesOnCard);
  ui::listRow(list, icons::folder, "Download folder", session.downloadFolder(), later([this] {
                app().show<SaveAsPage>(session.system.files.defaultFolder(), [this](const std::string& folder) {
                  session.store.options.downloadFolder = folder;
                  session.changed();
                  rebuild();
                });
              }));
  ui::listRow(list, icons::gauge, "Limits", "Sizes, times and connections", later([this] { showLimits(); }));
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

void BrowserSettingsPage::chooseProvider() {
  std::vector<ui::dialogs::Choice> choices;
  for (const SearchProvider provider : {SearchProvider::DuckDuckGo, SearchProvider::Marginalia, SearchProvider::Own}) {
    choices.push_back({provider == SearchProvider::Own ? icons::edit : icons::search, SearchProviders::nameOf(provider), [this, provider] {
                         if (provider == SearchProvider::Own) return askOwnAddress();
                         session.store.options.provider = provider;
                         session.changed();
                         rebuild();
                       }});
  }
  ui::dialogs::ChooseOptions options;
  options.text = "DuckDuckGo finds pages all over the web. Marginalia prefers small websites with much to read. An address of your own can be any search page, for example a SearXNG server.";
  ui::dialogs::choose("Search engine", std::move(choices), options);
}

void BrowserSettingsPage::askOwnAddress() {
  ui::dialogs::TextOptions text;
  text.initial = session.store.options.ownSearch.empty() ? "https://" : session.store.options.ownSearch;
  text.placeholder = "https://example.org/search?q=%s";
  text.longest = 300;
  ui::dialogs::enterText("Address, %s for the words", text, [this](const std::string& address) {
    web::Url url;
    if (address.find("%s") == std::string::npos || !web::parseUrl(address, url) || !url.isWeb()) return ui::dialogs::message("Not usable", "The address has to start with https:// and contain %s where the words belong.");
    session.store.options.ownSearch = address;
    session.store.options.provider = SearchProvider::Own;
    session.changed();
    rebuild();
  });
}

void BrowserSettingsPage::chooseCookies() {
  ui::dialogs::pick("Cookies", {"Never", "Until the browser closes", "Until they run out"}, static_cast<int>(session.store.options.cookies), [this](int index) {
    session.store.options.cookies = static_cast<CookieRule>(index);
    session.changed();
    session.store.saveCookies(session.loader.cookies());
    rebuild();
  });
}

void BrowserSettingsPage::clearData() {
  const auto clear = [this](bool history, bool cookies, bool cache) {
    if (history) {
      session.store.clearHistory();
      session.store.clearSearches();
    }
    if (cookies) {
      session.loader.cookies().clear();
      session.store.saveCookies(session.loader.cookies());
    }
    if (cache) session.loader.clearCaches();
    system().shell.toast("Cleared");
  };
  ui::dialogs::ChooseOptions options;
  options.text = "Bookmarks and downloaded files stay.";
  ui::dialogs::choose("Clear", {{icons::trash, "Everything", [clear] { clear(true, true, true); }, true},
                                {icons::history, "History and searches", [clear] { clear(true, false, false); }},
                                {icons::cookie, "Cookies", [clear] { clear(false, true, false); }},
                                {icons::file, "Saved pages", [clear] { clear(false, false, true); }}},
                      options);
}

void BrowserSettingsPage::showLimits() {
  struct Limit {
    const char* name;
    int BrowserOptions::*value;
    int lowest, highest;
    const char* unit;
  };
  static constexpr Limit limits[] = {{"Longest page", &BrowserOptions::largestPageKb, 64, 3072, "KB"},
                                     {"Largest picture or style file", &BrowserOptions::largestFileKb, 64, 4096, "KB"},
                                     {"Widest picture", &BrowserOptions::widestPicture, 500, 12000, "pixels"},
                                     {"Redirections in a row", &BrowserOptions::mostRedirects, 1, 20, ""},
                                     {"Elements inside each other", &BrowserOptions::deepest, 20, 90, ""},
                                     {"Pages kept in memory", &BrowserOptions::cacheKb, 0, 2048, "KB"},
                                     {"Scripts of a page", &BrowserOptions::scriptsKb, 64, 2048, "KB"},
                                     {"Longest wait", &BrowserOptions::longestSeconds, 10, 300, "s"},
                                     {"Requests at the same time", &BrowserOptions::parallelRequests, 1, WebService::mostParallel, ""},
                                     {"Downloads at the same time", &BrowserOptions::parallelDownloads, 1, WebService::mostDownloads, ""}};
  std::vector<ui::dialogs::Choice> choices;
  for (const Limit& limit : limits) {
    const int value = session.store.options.*limit.value;
    choices.push_back({nullptr, std::string(limit.name) + ": " + std::to_string(value) + (*limit.unit ? " " : "") + limit.unit, [this, limit, value] {
                         ui::dialogs::NumberOptions number;
                         number.initial = value;
                         number.lowest = limit.lowest;
                         number.highest = limit.highest;
                         number.unit = limit.unit;
                         ui::dialogs::enterNumber(limit.name, number, [this, limit](double entered) {
                           session.store.options.*limit.value = static_cast<int>(entered);
                           session.changed();
                           showLimits();
                         });
                       }});
  }
  ui::dialogs::ChooseOptions options;
  options.text = "They keep large or faulty pages from using up the memory of the watch.";
  ui::dialogs::choose("Limits", std::move(choices), options);
}

}  // namespace cyborg
