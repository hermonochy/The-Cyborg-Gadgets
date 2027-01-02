#pragma once

#include <lvgl.h>

#include <functional>
#include <map>
#include <memory>
#include <string>

#include "../../media/ImageDecoder.h"
#include "../../web/PageTools.h"
#include "LoadedPage.h"
#include "PagePainter.h"
#include "WebLoader.h"

namespace cyborg {

// The pictures of one page. They are fetched when they come near the visible part, kept at the size they are shown at,
// and give up their memory again when they are far away.
class PagePictures {
 public:
  // whenSized runs when a picture turns out to need another size than the layout gave it, whenDrawn when one can be shown.
  PagePictures(System& owner, WebLoader& webLoader, const BrowserOptions& browserOptions, std::function<void()> whenSized, std::function<void()> whenDrawn)
      : system(owner), loader(webLoader), options(browserOptions), sized(std::move(whenSized)), drawn(std::move(whenDrawn)) {}
  ~PagePictures();
  PagePictures(const PagePictures&) = delete;
  PagePictures& operator=(const PagePictures&) = delete;

  void open(std::shared_ptr<LoadedPage> loadedPage);
  void show(std::shared_ptr<const web::PageLayout> newLayout, float pixelScale);  // After every layout.
  void look(int top, int height);                       // The visible part has moved.
  PageContent::Picture pictureOf(web::NodeId node) const;
  std::string addressOf(web::NodeId node) const;        // Empty when it has none.
  std::map<web::NodeId, web::ImageSize> sizes();
  void fetchAnyway(web::NodeId node);                   // Although pictures are switched off.
  bool isBusy() const { return active > 0; }
  void freeMemory();                                    // Lets go of everything that is not on the screen.

 private:
  static constexpr int mostAtOnce = 2;
  static constexpr size_t largestTotal = 1536 * 1024;   // Of decoded pictures.

  struct Entry {
    PageContent::PictureState state = PageContent::PictureState::Waiting;
    web::Url url;
    WebLoader::Ticket ticket;
    std::shared_ptr<const WebResource> held;  // While the page is laid out again.
    web::ImageSize natural;
    int width = 0, height = 0;  // As placed by the newest layout.
    bool needsLayout = false;   // The picture's shape came as news, so its place is about to change,
    bool isInLayout = false;    // with the first layout that is made after this.
    HeapArray<uint16_t> pixels;
    lv_image_dsc_t image{};
    int failures = 0;
    bool isForced = false;
  };

  void advance();
  void releaseFarther(int distance);
  void request(web::NodeId node, Entry& entry);
  void decode(web::NodeId node, const std::shared_ptr<const WebResource>& resource);
  void release(Entry& entry);
  void fail(web::NodeId node, const char* reason, bool wasReported = false);

  System& system;
  WebLoader& loader;
  const BrowserOptions& options;
  std::function<void()> sized, drawn;
  std::shared_ptr<LoadedPage> page;
  std::shared_ptr<const web::PageLayout> layout;
  std::map<web::NodeId, Entry> entries;
  float scale = 1.44f;
  int visibleTop = 0, visibleHeight = 502;
  int active = 0;
  size_t total = 0;
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);  // Of decoding under way.
};

}  // namespace cyborg
