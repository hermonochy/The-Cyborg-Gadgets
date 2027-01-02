#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../../core/Rtos.h"
#include "../../web/HtmlParser.h"
#include "../../web/PageTools.h"
#include "../../web/Reader.h"
#include "../../web/TextDecoder.h"
#include "BrowserStore.h"
#include "WebLoader.h"

namespace cyborg {

// How a page is to be shown.
struct PageLook {
  int width = 410, height = 502;
  int textSize = 1;
  bool usesPageStyles = true;
  bool showsImages = true;
  bool isDark = true;
  bool isReader = false;
  bool operator==(const PageLook&) const = default;
};

struct PageInput {
  PageLook look;
  std::map<web::NodeId, web::ImageSize> pictures;  // Those that have arrived.
  std::set<web::NodeId> toggled;                   // Details elements that are not as the page left them.
};

struct PageSheet {
  web::NodeId node = web::noNode;                  // The link element that asks for it.
  web::Url url;
  std::string media;
  std::shared_ptr<const WebResource> resource;     // Null until it is here.
};

// What the reader or a script has entered into a page's forms, where it differs from what the page says.
class FormState {
 public:
  explicit FormState(const web::Document& page) : document(page) {}
  std::string valueOf(web::NodeId control) const;
  bool isChecked(web::NodeId control) const;
  void setValue(web::NodeId control, const std::string& value) { values[control] = value; }
  void setChecked(web::NodeId control, bool isOn);  // Also lets go of the other choices of a group.
  void reset(web::NodeId form);

 private:
  const web::Document& document;
  std::map<web::NodeId, std::string> values;
  std::map<web::NodeId, bool> checks;
};

// A page while it is read and after. Its methods run one after the other on the deep task; the interface only reads
// document, and holds the lock while it does.
class LoadedPage {
 public:
  explicit LoadedPage(const BrowserOptions& options);

  void begin(const std::string& contentType, const web::Url& address);
  void feed(std::string_view bytes);
  void finish(const web::Url& address);
  std::shared_ptr<web::PageLayout> build(const PageInput& input);
  void setSheets(std::vector<PageSheet> found) { external = std::move(found), engine.reset(); }
  void addSheet(PageSheet sheet) { external.push_back(std::move(sheet)), engine.reset(); }
  void forgetStyles() { engine.reset(); }  // A script has changed the page's own style sheets.
  // For when a build ran out of memory: leaves out the page's own styles, then everything beyond the beginning. False
  // when there is nothing left to leave out.
  bool simplify();
  int simplicity() const { return simplified; }

  Mutex lock;
  web::Document document;
  FormState forms{document};          // Also only under the lock.
  std::atomic<bool> cancelled{false};
  std::atomic<size_t> waiting{0};     // Bytes that have arrived and not been read yet.
  std::atomic<size_t> received{0};
  std::atomic<int64_t> expected{-1};

  web::Url base;                      // Settled before the first build.

  // Known once finish() has run.
  std::string title;
  std::vector<PageSheet> wantedSheets;
  web::ScriptDependence scripts;
  std::string refresh;
  int refreshSeconds = 0;
  bool isTruncated = false;
  bool isCut = false;                 // Longer than the reader allows; set by whoever feeds it.
  bool isUnreadable = false;          // In an encoding the fonts have no letters for.
  bool isFinished = false;

  // For scripts, on the deep task: what the last build made of an element, in the words of CSS.
  std::string styleText(web::NodeId element, std::string_view property) const;
  bool pictureSize(web::NodeId image, web::ImageSize& size) const;

  bool hasArticle() const { return static_cast<bool>(article); }  // Known after a build for reader mode.
  size_t bytes() const { return document.bytes() + (engine ? engine->bytes() : 0); }

 private:
  void findBase();
  void prepareArticle();

  web::HtmlParser parser;
  web::TextDecoder decoder;
  std::atomic<int> simplified{0};
  bool isPlainText = false;
  bool knowsBase = false;
  bool searchedArticle = false;
  std::vector<PageSheet> external;
  std::unique_ptr<web::StyleEngine> engine;
  bool isStyledAsPage = true;
  uint32_t styledNodes = 0;               // How many there were at that time.
  std::map<web::NodeId, web::ImageSize> knownPictures;
  web::Article article;
  web::NodeId readerTitle = web::noNode;  // An element of our own with the headline, which only reader mode shows.
  LargeVector<uint8_t> ownParts;          // Leaves it out of the ordinary view.
};

}  // namespace cyborg
