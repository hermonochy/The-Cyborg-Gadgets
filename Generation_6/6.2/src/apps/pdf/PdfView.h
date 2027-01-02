#pragma once

#include <lvgl.h>

#include <functional>
#include <list>
#include <memory>
#include <vector>

#include "../../core/JobRunner.h"
#include "../../core/Memory.h"
#include "PdfDocument.h"

namespace cyborg {

// A place in a document that survives zooming and turning: which page is at the top of the view, how far into it, and how
// far from its left edge, as shares of the page.
struct ReadingPlace {
  int page = 0;
  float down = 0, across = 0;
};

// All pages of a PDF file below each other. Only what can be seen is drawn, in tiles on a background task, and only a few
// tiles are kept. While a new size is being drawn, the tiles of the old one are shown stretched.
class PdfView {
 public:
  enum class Fit : uint8_t { Width, Page };

  PdfView(JobRunner& jobRunner, lv_obj_t* parent);
  ~PdfView();

  void show(std::shared_ptr<PdfDocument> opened, const ReadingPlace& place, Fit fitting, float zoomed);
  void close();
  bool isShowing() const { return document != nullptr; }
  void setActive(bool active);          // Draws nothing new while the view is hidden.

  int pageCount() const { return static_cast<int>(pages.size()); }
  int currentPage() const;              // The one that takes most of the view.
  ReadingPlace place() const;
  Fit fit() const { return fitting; }
  float zoom() const { return zoomed; }
  void goTo(const ReadingPlace& place);
  void setFit(Fit wanted);
  void zoomBy(float factor);            // Around the middle.
  void resize();                        // The screen has turned.
  void tick();                          // For movement; every frame.

  const pdf::RenderReport& report() const { return problems; }

  std::function<void()> whenTapped;
  std::function<void()> whenMoved;      // Another place, page or size.
  std::function<void(const pdf::PageLink&)> whenLink;

 private:
  struct Page {
    float width = 0, height = 0;        // In points; not known before the page has been looked at.
    int top = 0;                        // Pixels from the top of the document, at the present size.
    int pixelWidth = 0, pixelHeight = 0;
    float scale = 1;
    bool hasLinks = false;              // Whether they have been looked for.
    std::vector<pdf::PageLink> links;
  };
  struct Tile {
    int page = 0;
    float scale = 1;
    int left = 0, top = 0, width = 0, height = 0;  // On its page.
    HeapArray<uint16_t> pixels;
    lv_image_dsc_t image = {};
    uint32_t usedAt = 0;
    bool hasFailed = false;
    ~Tile() { lv_image_cache_drop(&image); }
    size_t bytes() const { return static_cast<size_t>(width) * height * 2; }
  };
  using Tiles = std::list<std::shared_ptr<Tile>>;

  void layOut();
  void keepInside();
  void zoomTo(float wanted, int aroundX, int aroundY);
  int pageAt(int y) const;
  void draw(lv_event_t* event);
  void drawTile(lv_layer_t* layer, const Tile& tile, const Page& page, int left, int top) const;
  void requestNext();
  bool request(int page, int from, int to, int across, int over);
  void learnSizes();
  void makeRoom(size_t bytes);
  Tile* find(int page, float scale, int left, int top) const;
  void columnsOf(const Page& page, int& count, int& width) const;
  void moved();
  void handleTouch(lv_event_code_t code);
  void tapped();
  int documentHeight() const;

  JobRunner& jobs;
  lv_obj_t* stage = nullptr;
  std::shared_ptr<PdfDocument> document;
  std::vector<Page> pages;
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
  size_t knownSizes = 0;

  Fit fitting = Fit::Width;
  float zoomed = 1;
  int width = 0, height = 0;
  float x = 0, y = 0;                   // What is at the top left of the view.
  int widest = 0;

  Tiles tiles;
  size_t tileBytes = 0, mostTileBytes = 0;
  std::shared_ptr<Tile> drawing;        // What the background task is busy with.
  bool isBusy = false, isActive = true;
  uint32_t waitingSinceMs = 0;
  pdf::RenderReport problems;

  // The finger
  lv_point_t pressedAt = {0, 0}, lastPoint = {0, 0};
  uint32_t lastMoveMs = 0, tickedAtMs = 0, tappedAtMs = 0;
  float speedX = 0, speedY = 0;         // Pixels per millisecond.
  bool isPressed = false, isDragging = false, isUpright = false;
  bool isGliding = false;
  float glideTo = 0;
};

}  // namespace cyborg
