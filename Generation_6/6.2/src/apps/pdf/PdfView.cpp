#include "PdfView.h"

#include <algorithm>
#include <cmath>

#include "../../hardware/SystemInfo.h"
#include "../../ui/Theme.h"
#include "../../ui/Widgets.h"

namespace cyborg {

namespace {

constexpr int gap = 12, edge = 72;           // Between pages, and room for the controls above the first and below the last one.
constexpr int tileHeight = 320, shortestTile = 96;
constexpr float largestScale = 7;            // Pixels for each point.
constexpr float doubleTapZoom = 2.2f, largestZoom = 10;
constexpr uint32_t doubleTapMs = 280, stillWaitingMs = 500;
constexpr int slack = 10;                    // Before a touch counts as a movement.
constexpr size_t leastCache = 1200 * 1024, largestCache = 3 * 1024 * 1024;
constexpr float unknownWidth = 612, unknownHeight = 792;

float settling(float milliseconds, float constant) { return 1 - std::exp(-milliseconds / constant); }

}  // namespace

PdfView::PdfView(JobRunner& jobRunner, lv_obj_t* parent) : jobs(jobRunner) {
  stage = ui::box(parent);
  lv_obj_set_size(stage, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(stage, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(stage, LV_OPA_COVER, 0);
  lv_obj_add_flag(stage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(stage, LV_OBJ_FLAG_GESTURE_BUBBLE);
  ui::on(stage, LV_EVENT_DRAW_MAIN_END, [this](lv_event_t* event) { draw(event); });
  for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(stage, code, [this, code](lv_event_t*) { handleTouch(code); });
  }
  width = layout::width;
  height = layout::height;
}

PdfView::~PdfView() {
  *alive = false;
  close();
  lv_obj_delete(stage);
}

void PdfView::show(std::shared_ptr<PdfDocument> opened, const ReadingPlace& place, Fit wantedFit, float wantedZoom) {
  close();
  document = std::move(opened);
  pages.assign(static_cast<size_t>(document->file.pageCount()), {});
  knownSizes = 0;
  problems = {};
  fitting = wantedFit;
  zoomed = std::clamp(wantedZoom, 0.2f, largestZoom);
  mostTileBytes = std::clamp(systeminfo::largeMemory().free / 3, leastCache, largestCache);
  layOut();
  goTo(place);
}

void PdfView::close() {
  if (document) document->file.cancelled = true;
  document = nullptr;
  tiles.clear();
  tileBytes = 0;
  drawing = nullptr;
  isBusy = false;  // The answer of a job that is still running is ignored, as it belongs to another document.
  pages.clear();
}

void PdfView::setActive(bool active) {
  isActive = active;
  if (active) requestNext();
}

// ---- Places and sizes ----

void PdfView::layOut() {
  int top = edge;
  widest = width;
  for (Page& page : pages) {
    const float across = page.width > 0 ? page.width : pages[0].width > 0 ? pages[0].width : unknownWidth;
    const float down = page.width > 0 ? page.height : pages[0].width > 0 ? pages[0].height : unknownHeight;
    const float byWidth = static_cast<float>(width) / across, byHeight = static_cast<float>(height) / down;
    page.scale = std::clamp((fitting == Fit::Width ? byWidth : std::min(byWidth, byHeight)) * zoomed, 0.05f, std::max(largestScale, byWidth));
    page.pixelWidth = std::max(1, static_cast<int>(std::lround(across * page.scale)));
    page.pixelHeight = std::max(1, static_cast<int>(std::lround(down * page.scale)));
    page.top = top;
    top += page.pixelHeight + gap;
    widest = std::max(widest, page.pixelWidth);
  }
  lv_obj_invalidate(stage);
}

int PdfView::documentHeight() const { return pages.empty() ? 0 : pages.back().top + pages.back().pixelHeight + edge; }

void PdfView::keepInside() {
  x = std::clamp(x, 0.0f, static_cast<float>(widest - width));
  const float lowest = static_cast<float>(documentHeight() - height);
  y = lowest < 0 ? lowest / 2 : std::clamp(y, 0.0f, lowest);
}

int PdfView::pageAt(int position) const {
  const auto after = std::upper_bound(pages.begin(), pages.end(), position, [](int value, const Page& page) { return value < page.top; });
  return std::max(0, static_cast<int>(after - pages.begin()) - 1);
}

int PdfView::currentPage() const {
  if (pages.empty()) return 0;
  const int first = pageAt(static_cast<int>(y));
  int best = first, most = -1;
  for (int index = first; index < pageCount() && pages[index].top < y + height; ++index) {
    const int shown = std::min<int>(pages[index].top + pages[index].pixelHeight, y + height) - std::max<int>(pages[index].top, y);
    if (shown > most) most = shown, best = index;
  }
  return best;
}

ReadingPlace PdfView::place() const {
  if (pages.empty()) return {};
  const int index = pageAt(static_cast<int>(y));
  const Page& page = pages[index];
  return {index, (y - page.top) / page.pixelHeight, x / widest};
}

void PdfView::goTo(const ReadingPlace& place) {
  if (pages.empty()) return;
  isGliding = false;
  speedX = speedY = 0;
  const Page& page = pages[std::clamp(place.page, 0, pageCount() - 1)];
  y = page.top + place.down * page.pixelHeight;
  if (place.down == 0) y -= fitting == Fit::Page && zoomed == 1 ? (height - page.pixelHeight) / 2.0f : static_cast<float>(edge);  // Clear of the controls.
  x = place.across * widest;
  moved();
}

void PdfView::setFit(Fit wanted) {
  const ReadingPlace here = place();
  const int page = currentPage();
  fitting = wanted;
  zoomed = 1;
  layOut();
  goTo(wanted == Fit::Page ? ReadingPlace{page, 0, 0} : here);
}

void PdfView::zoomBy(float factor) { zoomTo(zoomed * factor, width / 2, height / 2); }

void PdfView::zoomTo(float wanted, int aroundX, int aroundY) {
  if (pages.empty()) return;
  const int index = pageAt(static_cast<int>(y) + aroundY);
  const Page before = pages[index];
  const float across = (x + aroundX - (widest - before.pixelWidth) / 2.0f) / before.pixelWidth, down = (y + aroundY - before.top) / before.pixelHeight;
  zoomed = std::clamp(wanted, 0.35f, largestZoom);
  if (std::fabs(zoomed - 1) < 0.04f) zoomed = 1;
  layOut();
  const Page& page = pages[index];
  x = (widest - page.pixelWidth) / 2.0f + across * page.pixelWidth - aroundX;
  y = page.top + down * page.pixelHeight - aroundY;
  isGliding = false;
  speedX = speedY = 0;
  moved();
}

void PdfView::resize() {
  const ReadingPlace here = place();
  width = layout::width;
  height = layout::height;
  if (pages.empty()) return;
  layOut();
  goTo(here);
}

void PdfView::moved() {
  keepInside();
  lv_obj_invalidate(stage);
  // What is being drawn may have been scrolled away.
  if (drawing) {
    const Page& page = pages[drawing->page];
    const int top = page.top + drawing->top - static_cast<int>(y);
    if (drawing->scale != page.scale || top > height * 2 || top + drawing->height < -height) document->file.cancelled = true;
  }
  requestNext();
  if (whenMoved) whenMoved();
}

// ---- Showing ----

void PdfView::columnsOf(const Page& page, int& count, int& columnWidth) const {
  count = page.pixelWidth <= width * 5 / 4 ? 1 : (page.pixelWidth + width - 1) / width;
  columnWidth = (page.pixelWidth + count - 1) / count;
}

PdfView::Tile* PdfView::find(int page, float scale, int left, int top) const {
  for (const auto& tile : tiles) {
    if (tile->page == page && tile->scale == scale && tile->left == left && tile->top == top) return tile.get();
  }
  return nullptr;
}

void PdfView::draw(lv_event_t* event) {
  if (pages.empty()) return;
  lv_layer_t* layer = lv_event_get_layer(event);
  lv_draw_rect_dsc_t paper;
  lv_draw_rect_dsc_init(&paper);
  paper.bg_color = lv_color_white();
  const int offsetY = static_cast<int>(std::lround(y)), offsetX = static_cast<int>(std::lround(x));
  for (int index = pageAt(offsetY); index < pageCount() && pages[index].top < offsetY + height; ++index) {
    const Page& page = pages[index];
    const int left = (widest - page.pixelWidth) / 2 - offsetX, top = page.top - offsetY;
    const lv_area_t area = {left, top, left + page.pixelWidth - 1, top + page.pixelHeight - 1};
    lv_draw_rect(layer, &paper, &area);
    bool isComplete = true;
    int columns, columnWidth;
    columnsOf(page, columns, columnWidth);
    for (int row = std::max(0, -top / tileHeight); row * tileHeight < page.pixelHeight && top + row * tileHeight < height; ++row) {
      for (int column = 0; column < columns; ++column) {
        const int tileLeft = column * columnWidth;
        if (left + tileLeft >= width || left + tileLeft + columnWidth <= 0) continue;
        const Tile* tile = find(index, page.scale, tileLeft, row * tileHeight);
        if (!tile || !tile->pixels) isComplete = false;
        if (tile || lv_tick_elaps(waitingSinceMs) < stillWaitingMs) continue;
        lv_draw_label_dsc_t text;
        lv_draw_label_dsc_init(&text);
        text.font = fonts::caption;
        text.color = lv_color_hex(0x8A8F94);
        text.align = LV_TEXT_ALIGN_CENTER;
        text.text = "Drawing ...";
        const int from = std::max(0, top + row * tileHeight), to = std::min({height, top + (row + 1) * tileHeight, top + page.pixelHeight});
        const lv_area_t place = {std::max(0, left + tileLeft), (from + to) / 2 - 12, std::min(width, left + tileLeft + columnWidth) - 1, (from + to) / 2 + 12};
        if (to - from > 40) lv_draw_label(layer, &text, &place);
      }
    }
    for (const auto& tile : tiles) {
      if (tile->page == index && tile->scale != page.scale && !isComplete) drawTile(layer, *tile, page, left, top);
    }
    for (const auto& tile : tiles) {
      if (tile->page == index && tile->scale == page.scale) drawTile(layer, *tile, page, left, top);
    }
  }
}

void PdfView::drawTile(lv_layer_t* layer, const Tile& tile, const Page& page, int left, int top) const {
  if (!tile.pixels) return;
  const float stretch = page.scale / tile.scale;
  lv_area_t area;
  area.x1 = left + static_cast<int>(std::lround(static_cast<float>(tile.left) * stretch));
  area.y1 = top + static_cast<int>(std::lround(static_cast<float>(tile.top) * stretch));
  if (area.x1 >= width || area.y1 >= height || area.x1 + tile.width * stretch < 0 || area.y1 + tile.height * stretch < 0) return;
  area.x2 = area.x1 + tile.width - 1;
  area.y2 = area.y1 + tile.height - 1;
  lv_draw_image_dsc_t image;
  lv_draw_image_dsc_init(&image);
  image.src = &tile.image;
  if (tile.scale != page.scale) {
    image.scale_x = image.scale_y = static_cast<int32_t>(std::lround(stretch * LV_SCALE_NONE));
    image.antialias = 0;
  }
  lv_draw_image(layer, &image, &area);
}

// ---- Drawing in the background ----

void PdfView::makeRoom(size_t bytes) {
  while (!tiles.empty() && tileBytes + bytes > mostTileBytes) {
    // Tiles of another size go first, then those that were seen least recently.
    auto worst = tiles.begin();
    const auto isStale = [this](const Tile& tile) { return tile.scale != pages[tile.page].scale; };
    for (auto item = tiles.begin(); item != tiles.end(); ++item) {
      const bool stale = isStale(**item), worstStale = isStale(**worst);
      if (stale != worstStale ? stale : static_cast<int32_t>((*item)->usedAt - (*worst)->usedAt) < 0) worst = item;
    }
    tileBytes -= (*worst)->pixels ? (*worst)->bytes() : 0;
    tiles.erase(worst);
  }
}

// Asks for a tile of this page that is missing between two heights of the view. False when there is none.
bool PdfView::request(int index, int from, int to, int across, int over) {
  const Page& page = pages[index];
  int columns, columnWidth;
  columnsOf(page, columns, columnWidth);
  const int left = (widest - page.pixelWidth) / 2;
  for (int row = 0; row * tileHeight < page.pixelHeight; ++row) {
    const int top = row * tileHeight, end = std::min(top + tileHeight, page.pixelHeight);
    if (page.top + end <= from || page.top + top >= to) continue;
    for (int column = 0; column < columns; ++column) {
      const int tileLeft = column * columnWidth;
      if (left + tileLeft >= over || left + tileLeft + columnWidth <= across) continue;
      if (Tile* known = find(index, page.scale, tileLeft, top)) {
        known->usedAt = lv_tick_get();
        continue;
      }
      drawing = std::make_shared<Tile>();
      drawing->page = index;
      drawing->scale = page.scale;
      drawing->left = tileLeft;
      drawing->top = top;
      drawing->width = std::min(columnWidth, page.pixelWidth - tileLeft);
      drawing->height = end - top;
      return true;
    }
  }
  return false;
}

void PdfView::requestNext() {
  if (isBusy || !isActive || !document) return;
  const int from = static_cast<int>(y), across = static_cast<int>(x);
  bool isNeeded = false;
  drawing = nullptr;
  for (int index = pageAt(from); index < pageCount() && pages[index].top < from + height && !drawing; ++index) isNeeded |= request(index, from, from + height, across, across + width);
  // Sizes come before what cannot be seen yet, as they decide where it will be.
  if (!drawing && knownSizes < pages.size()) return learnSizes();
  const size_t visible = static_cast<size_t>(width) * height * 2;
  const int ahead = tileBytes + visible < mostTileBytes ? height : height / 2;
  for (const auto& [start, end] : {std::pair{from + height, from + height + ahead}, std::pair{from - height / 3, from}}) {
    for (int index = pageAt(start); index < pageCount() && pages[index].top < end && !drawing; ++index) request(index, start, end, across, across + width);
  }
  if (!drawing) return;
  if (isNeeded) waitingSinceMs = lv_tick_get();
  makeRoom(drawing->bytes());

  struct Work {
    std::shared_ptr<Tile> tile;
    std::shared_ptr<PdfDocument> document;
    pdf::PageInfo info;
    pdf::RenderReport report;
    bool isDone = false;
    float width = 0, height = 0;
    bool wantsLinks = false;
    std::vector<pdf::PageLink> links;
  };
  const auto work = std::make_shared<Work>();
  work->tile = drawing;
  work->document = document;
  work->wantsLinks = !pages[drawing->page].hasLinks;
  document->file.cancelled = false;
  isBusy = true;
  jobs.submit(
      [work] {
        Tile& tile = *work->tile;
        work->document->file.page(tile.page, work->info);
        work->width = work->info.width();
        work->height = work->info.height();
        tile.pixels = allocateLarge<uint16_t>(tile.bytes() / 2);
        if (!tile.pixels) {
          work->document->renderer.freeMemory();
          tile.pixels = allocateLarge<uint16_t>(tile.bytes() / 2);
        }
        if (!tile.pixels) {
          work->report.ranOutOfMemory = true;
          return;
        }
        work->isDone = work->document->renderer.draw(tile.page, tile.scale, {tile.pixels.get(), tile.left, tile.top, tile.width, tile.height}, work->report);
        if (work->wantsLinks && work->isDone) work->links = pdf::linksOf(work->document->file, work->info);
      },
      [this, work, isAlive = alive] {
        if (!*isAlive || work->document != document) return;
        isBusy = false;
        drawing = nullptr;
        // A page whose size was not known has been laid out wrongly so far.
        Page& page = pages[work->tile->page];
        if (work->width > 0 && (std::fabs(page.width - work->width) > 0.01f || std::fabs(page.height - work->height) > 0.01f)) {
          const ReadingPlace here = place();
          const float before = page.scale;
          const int pixels = page.pixelHeight;
          page.width = work->width;
          page.height = work->height;
          layOut();
          goTo(here);
          if (page.scale != before || page.pixelHeight != pixels) return requestNext();
        }
        if (work->wantsLinks && work->isDone) {
          page.hasLinks = true;
          page.links = std::move(work->links);
        }
        const std::shared_ptr<Tile>& tile = work->tile;
        problems.hasOtherFonts |= work->report.hasOtherFonts;
        problems.hasMissingLetters |= work->report.hasMissingLetters;
        problems.hasUnknownPictures |= work->report.hasUnknownPictures;
        problems.hasDamage |= work->report.hasDamage;
        problems.ranOutOfMemory |= work->report.ranOutOfMemory;
        problems.wasStopped |= work->report.wasStopped;
        if (work->isDone || !tile->pixels) {
          tile->image.header.magic = LV_IMAGE_HEADER_MAGIC;
          tile->image.header.cf = LV_COLOR_FORMAT_RGB565;
          tile->image.header.w = static_cast<uint16_t>(tile->width);
          tile->image.header.h = static_cast<uint16_t>(tile->height);
          tile->image.header.stride = static_cast<uint16_t>(tile->width * 2);
          tile->image.data_size = static_cast<uint32_t>(tile->bytes());
          tile->image.data = reinterpret_cast<const uint8_t*>(tile->pixels.get());
          tile->usedAt = lv_tick_get();
          if (tile->pixels) tileBytes += tile->bytes();
          tiles.push_back(tile);
          lv_obj_invalidate(stage);
        }
        requestNext();
      });
}

// The sizes of a few pages more. With all of them, places in the document are exact.
void PdfView::learnSizes() {
  struct Work {
    std::shared_ptr<PdfDocument> document;
    size_t first = 0;
    std::vector<std::pair<float, float>> sizes;
  };
  const auto work = std::make_shared<Work>();
  work->document = document;
  work->first = knownSizes;
  document->file.cancelled = false;
  isBusy = true;
  jobs.submit(
      [work, count = std::min<size_t>(pages.size() - knownSizes, 24)] {
        for (size_t index = 0; index < count && !work->document->file.cancelled; ++index) {
          pdf::PageInfo info;
          const bool isKnown = work->document->file.page(static_cast<int>(work->first + index), info) && info.width() > 0 && info.height() > 0;
          work->sizes.push_back(isKnown ? std::pair{info.width(), info.height()} : std::pair{unknownWidth, unknownHeight});
        }
      },
      [this, work, isAlive = alive] {
        if (!*isAlive || work->document != document) return;
        isBusy = false;
        const float commonWidth = pages[0].width > 0 ? pages[0].width : unknownWidth, commonHeight = pages[0].width > 0 ? pages[0].height : unknownHeight;
        bool hasNewSizes = false;
        for (size_t index = 0; index < work->sizes.size(); ++index) {
          Page& page = pages[work->first + index];
          const auto [across, down] = work->sizes[index];
          hasNewSizes |= std::fabs((page.width > 0 ? page.width : commonWidth) - across) > 0.01f || std::fabs((page.width > 0 ? page.height : commonHeight) - down) > 0.01f;
          page.width = across;
          page.height = down;
        }
        knownSizes += work->sizes.size();
        if (!hasNewSizes) return requestNext();
        const ReadingPlace here = place();
        const bool wasDragging = isDragging;
        const float before = y;
        layOut();
        goTo(here);
        isDragging = wasDragging;
        glideTo += y - before;
      });
}

// ---- The finger ----

void PdfView::handleTouch(lv_event_code_t code) {
  if (pages.empty()) return;
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  const uint32_t now = lv_tick_get();
  switch (code) {
    case LV_EVENT_PRESSED:
      pressedAt = lastPoint = point;
      lastMoveMs = now;
      isPressed = true;
      isDragging = isGliding = false;
      // A finger that stops a movement is not a tap.
      isUpright = std::fabs(speedX) + std::fabs(speedY) > 0.05f;
      if (isUpright) isDragging = true;
      speedX = speedY = 0;
      break;
    case LV_EVENT_PRESSING: {
      const int dx = point.x - lastPoint.x, dy = point.y - lastPoint.y;
      if (!isDragging) {
        const int across = std::abs(point.x - pressedAt.x), down = std::abs(point.y - pressedAt.y);
        if (across + down < slack) return;
        isDragging = true;
        isUpright = down > across * 2;  // Reading downwards does not sway from side to side.
      }
      lastPoint = point;
      const float elapsed = std::max<float>(1, static_cast<float>(now - lastMoveMs));
      lastMoveMs = now;
      const float share = settling(elapsed, 35);
      speedX += ((isUpright ? 0 : -dx / elapsed) - speedX) * share;
      speedY += (-dy / elapsed - speedY) * share;
      if (dx == 0 && dy == 0) return;
      if (!isUpright) x -= static_cast<float>(dx);
      y -= static_cast<float>(dy);
      moved();
      break;
    }
    default:
      isPressed = false;
      if (isDragging) {
        isDragging = false;
        if (lv_tick_elaps(lastMoveMs) > 80) speedX = speedY = 0;
        // Whole pages are turned one by one.
        if (fitting == Fit::Page && zoomed == 1 && std::abs(point.y - pressedAt.y) > slack) {
          const int from = pageAt(static_cast<int>(y) + height / 2);
          const int target = std::clamp(currentPage() + (from == currentPage() && std::fabs(speedY) > 0.25f ? (speedY > 0 ? 1 : -1) : 0), 0, pageCount() - 1);
          glideTo = static_cast<float>(pages[target].top) - static_cast<float>(height - pages[target].pixelHeight) / 2;
          isGliding = true;
          speedX = speedY = 0;
        }
        return;
      }
      if (code == LV_EVENT_PRESS_LOST) return;
      if (tappedAtMs != 0 && lv_tick_elaps(tappedAtMs) < doubleTapMs) {
        tappedAtMs = 0;
        zoomTo(zoomed > 1.05f ? 1 : doubleTapZoom, point.x, point.y);
      } else {
        tappedAtMs = std::max<uint32_t>(1, now);
      }
  }
}

void PdfView::tapped() {
  const int index = pageAt(static_cast<int>(y) + pressedAt.y);
  const Page& page = pages[index];
  const float across = (x + pressedAt.x - (widest - page.pixelWidth) / 2.0f) / page.scale, down = (y + pressedAt.y - page.top) / page.scale;
  const float reach = 9 / page.scale;  // Links are lines of text; fingers are thicker.
  for (const pdf::PageLink& link : page.links) {
    if (across < link.area.left - reach || across > link.area.right + reach || down < link.area.top - reach || down > link.area.bottom + reach) continue;
    if (whenLink) whenLink(pdf::PageLink(link));
    return;
  }
  if (whenTapped) whenTapped();
}

void PdfView::tick() {
  const uint32_t now = lv_tick_get();
  const float elapsed = std::min<float>(50, static_cast<float>(now - tickedAtMs));
  tickedAtMs = now;
  if (tappedAtMs != 0 && lv_tick_elaps(tappedAtMs) >= doubleTapMs) {
    tappedAtMs = 0;
    tapped();
  }
  if (isBusy && drawing && lv_tick_elaps(waitingSinceMs) >= stillWaitingMs && lv_tick_elaps(waitingSinceMs) < stillWaitingMs + 60) lv_obj_invalidate(stage);
  if (isPressed || pages.empty()) return;
  if (isGliding) {
    y += (glideTo - y) * settling(elapsed, 70);
    if (std::fabs(glideTo - y) < 0.6f) y = glideTo, isGliding = false;
    moved();
    return;
  }
  if (std::fabs(speedX) + std::fabs(speedY) < 0.02f) {
    speedX = speedY = 0;
    return;
  }
  x += speedX * elapsed;
  y += speedY * elapsed;
  const float fade = std::exp(-elapsed / 420);
  speedX *= fade;
  speedY *= fade;
  const float wantedX = x, wantedY = y;
  moved();
  if (x != wantedX) speedX = 0;
  if (y != wantedY) speedY = 0;
}

}  // namespace cyborg
