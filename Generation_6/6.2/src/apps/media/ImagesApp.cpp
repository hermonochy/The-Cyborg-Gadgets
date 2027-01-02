#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "../../media/BlockScaler.h"
#include "../../media/ImageDecoder.h"
#include "../../media/ImageScaler.h"
#include "../../services/DirectoryListing.h"
#include "LibraryPage.h"

namespace cyborg {

namespace {

constexpr double largestZoom = 8;
constexpr double zoomStep = 1.6;
constexpr double largestInitialZoom = 2;  // Small icons are not blown up to the whole screen.
constexpr uint32_t doubleTapMs = 300;
constexpr int swipeDistance = 70;

// A picture ready to be shown by an LVGL image object.
struct Bitmap {
  HeapArray<uint16_t> pixels;
  lv_image_dsc_t source{};

  void set(HeapArray<uint16_t> data, int bitmapWidth, int bitmapHeight) {
    lv_image_cache_drop(&source);
    pixels = std::move(data);
    source.header.magic = LV_IMAGE_HEADER_MAGIC;
    source.header.cf = LV_COLOR_FORMAT_RGB565;
    source.header.w = static_cast<uint16_t>(bitmapWidth);
    source.header.h = static_cast<uint16_t>(bitmapHeight);
    source.header.stride = static_cast<uint16_t>(bitmapWidth * 2);
    source.data_size = static_cast<uint32_t>(bitmapWidth) * bitmapHeight * 2;
    source.data = reinterpret_cast<const uint8_t*>(pixels.get());
  }
};

class ImagePage : public Page {
 public:
  explicit ImagePage(std::string filePath) : path(std::move(filePath)) {}
  ~ImagePage() override {
    *cancelled = true;
    if (picture) lv_obj_delete(picture);  // It points into the bitmaps.
  }

  std::string title() const override { return paths::name(path); }
  bool isFullscreen() const override { return true; }
  const std::string& filePath() const { return path; }

  void build() override {
    lv_obj_t* stage = ui::box(content());
    lv_obj_set_size(stage, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(stage, LV_OBJ_FLAG_CLICKABLE);
    for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED}) {
      ui::on(stage, code, [this, code](lv_event_t*) { handleTouch(code); });
    }
    picture = lv_image_create(stage);
    lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);

    controls = ui::box(content());
    lv_obj_set_size(controls, LV_PCT(100), LV_PCT(100));
    lv_obj_t* top = ui::row(controls, 8);
    lv_obj_set_width(top, 310);
    lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 14);
    ui::floatingBackButton(top, [this] { back(); });
    name = ui::label(top, title(), fonts::caption);
    ui::grow(name);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts::caption));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    ui::floatingButton(top, icons::brush, [this] {
      LaunchArguments arguments;
      arguments.path = path;
      if (const char* editor = FileAssociations::instance().editorFor(path)) system().apps.openOnTop(editor, arguments);
    });
    ui::floatingButton(top, icons::info, [this] { showInfo(); });
    lv_obj_t* bottom = ui::row(controls, 4);
    lv_obj_set_width(bottom, 320);
    lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, -14);
    ui::floatingButton(bottom, icons::previous, [this] { step(-1); });
    ui::floatingButton(bottom, icons::zoomOut, [this] { zoomBy(1 / zoomStep, width / 2, height / 2); });
    ui::floatingButton(bottom, icons::rotate, [this] { turn(); });
    ui::floatingButton(bottom, icons::zoomIn, [this] { zoomBy(zoomStep, width / 2, height / 2); });
    ui::floatingButton(bottom, icons::next, [this] { step(1); });
    load();
    findNeighbours();
  }

  void onEvent(const Event& event) override {
    if (event.type == EventType::FilesChanged) load();  // It may have been edited.
  }

  void onShow() override {
    if (!isShown && animation) prepareFrame();
    isShown = true;
  }
  void onHide() override { isShown = false; }

  void onTurn() override {
    width = layout::width;
    height = layout::height;
    if (full.pixels) refit();
  }

 private:
  // ---- Loading ----

  void load() {
    *cancelled = true;
    cancelled = std::make_shared<std::atomic<bool>>(false);
    ui::setText(name, title());
    if (status) lv_obj_delete(status);
    status = ui::busySpinner(content());
    lv_obj_center(status);
    // The full picture can take several megabytes, so it goes before the next one is decoded.
    showFitted();
    full.set(nullptr, 0, 0);
    details = {};
    animation = nullptr;

    struct Loaded {
      DecodedImage image;
      HeapArray<uint16_t> fitted;
      FittedSize size{};
      ImageError error = ImageError::None;
    };
    const auto loaded = std::make_shared<Loaded>();
    FileService& files = system().files;
    inBackground(
        system().workJobs,
        [&files, loaded, path = path, bounds = FittedSize{width, height}, stop = cancelled] {
          loaded->error = decodeImage(files, path, loaded->image, *stop);
          if (loaded->error == ImageError::None) loaded->fitted = fitted(loaded->image, loaded->image.clockwiseDegrees, bounds, loaded->size);
          if (loaded->error == ImageError::None && !loaded->fitted) loaded->error = ImageError::NoMemory;
        },
        [this, loaded, stop = cancelled] {
          if (*stop) return;
          lv_obj_delete(status);
          status = nullptr;
          if (loaded->error != ImageError::None) {
            lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);
            status = ui::emptyState(content(), icons::photo, "Cannot show this picture", describe(loaded->error));
            lv_obj_center(status);
            setControlsVisible(true);
            return;
          }
          rotation = loaded->image.clockwiseDegrees;
          full.set(std::move(loaded->image.pixels), loaded->image.width, loaded->image.height);
          details = std::move(loaded->image);
          acceptFitted(std::move(loaded->fitted), loaded->size);
          if (details.isAnimated) startAnimation();
          if (details.isPreview) system().shell.toast("Progressive JPEG: only a preview can be shown");
        });
  }

  static HeapArray<uint16_t> fitted(const DecodedImage& image, int degrees, FittedSize bounds, FittedSize& size) {
    const bool isSideways = degrees % 180 != 0;
    const int turnedWidth = isSideways ? image.height : image.width, turnedHeight = isSideways ? image.width : image.height;
    const double enlarged = image.isPreview ? largestZoom : largestInitialZoom;
    size = fitInside(turnedWidth, turnedHeight, std::min<int>(bounds.width, std::lround(turnedWidth * enlarged)),
                     std::min<int>(bounds.height, std::lround(turnedHeight * enlarged)));
    return resizeImage(image.pixels.get(), image.width, image.height, degrees, size.width, size.height);
  }

  void acceptFitted(HeapArray<uint16_t> pixels, FittedSize size) {
    small.set(std::move(pixels), size.width, size.height);
    showFitted();
  }

  // ---- Moving pictures ----

  struct Animation {
    std::unique_ptr<FileSource> file;
    std::unique_ptr<AnimatedImage> frames;
    HeapArray<uint16_t> fitted;
    FittedSize size{};
    uint32_t milliseconds = 0;
  };

  void startAnimation() {
    animation = std::make_shared<Animation>();
    prepareFrame();
  }

  // Each frame is decoded in the background while the one before it is on the screen.
  void prepareFrame() {
    FileService& files = system().files;
    const uint32_t startedAtMs = lv_tick_get();
    inBackground(
        system().workJobs,
        [&files, moving = animation, path = path, bounds = FittedSize{width, height}, stop = cancelled, degrees = rotation] {
          if (*stop) return;
          if (!moving->frames) {
            moving->file = std::make_unique<FileSource>(files.open(path));
            if (*moving->file) moving->frames = openAnimation(*moving->file);
            // The first frame is already being shown.
            if (moving->frames && !moving->frames->next(moving->milliseconds)) moving->frames.reset();
          }
          moving->fitted.reset();
          if (!moving->frames || !moving->frames->next(moving->milliseconds)) return;
          const bool isSideways = degrees % 180 != 0;
          const int across = isSideways ? moving->frames->height() : moving->frames->width(), down = isSideways ? moving->frames->width() : moving->frames->height();
          moving->size = fitInside(across, down, std::min<int>(bounds.width, std::lround(across * largestInitialZoom)),
                                   std::min<int>(bounds.height, std::lround(down * largestInitialZoom)));
          moving->fitted = resizeImage(moving->frames->pixels(), moving->frames->width(), moving->frames->height(), degrees, moving->size.width, moving->size.height);
        },
        [this, moving = animation, stop = cancelled, startedAtMs] {
          if (*stop || moving != animation || !moving->fitted) return;
          const uint32_t taken = lv_tick_elaps(startedAtMs), pause = shownForMs > taken ? shownForMs - taken : 1;
          shownForMs = moving->milliseconds;
          lv_timer_t* timer = lv_timer_create(
              [](lv_timer_t* due) {
                auto* action = static_cast<std::function<void()>*>(lv_timer_get_user_data(due));
                (*action)();
                delete action;
              },
              pause, new std::function<void()>(whileAlive([this, moving, stop] {
                if (*stop || moving != animation) return;
                if (!isZoomed()) acceptFitted(std::move(moving->fitted), moving->size);
                if (isShown) prepareFrame();
              })));
          lv_timer_set_repeat_count(timer, 1);
        });
  }

  void findNeighbours() {
    const auto listing = std::make_shared<DirectoryListing>();
    FileService& files = system().files;
    inBackground(
        system().fileJobs,
        [&files, listing, folder = paths::parent(path)] {
          files.list(folder, *listing);
          listing->sort(SortOrder::Name, false);
        },
        [this, listing, folder = paths::parent(path)] {
          for (size_t index = 0; index < listing->size(); ++index) {
            if (!(*listing)[index].isFolder && kindOfFile(listing->nameOf(index)) == FileKind::Image) neighbours.push_back(paths::join(folder, listing->nameOf(index)));
          }
        });
  }

  void step(int direction) {
    if (neighbours.size() < 2) return system().shell.toast("No other pictures in this folder");
    const auto here = std::find(neighbours.begin(), neighbours.end(), path);
    const size_t index = here == neighbours.end() ? 0 : static_cast<size_t>(here - neighbours.begin());
    path = neighbours[(index + neighbours.size() + static_cast<size_t>(direction + 1) - 1) % neighbours.size()];
    load();
  }

  // ---- View ----

  bool isZoomed() const { return zoom > 1.001; }

  void showFitted() {
    zoom = 1;
    offsetX = offsetY = 0;
    apply();
  }

  // Zoom 1 is the fitted copy; anything larger is drawn from the full picture.
  void apply() {
    if (!small.pixels) return;
    const bool usesFull = isZoomed() && full.pixels;
    const Bitmap& shown = usesFull ? full : small;
    const int shownWidth = shown.source.header.w, shownHeight = shown.source.header.h;
    lv_image_set_src(picture, &shown.source);
    if (usesFull) {
      const bool isSideways = rotation % 180 != 0;
      const double scale = zoom * small.source.header.w / (isSideways ? shownHeight : shownWidth);
      const double limitX = std::max(0.0, (small.source.header.w * zoom - width) / 2), limitY = std::max(0.0, (small.source.header.h * zoom - height) / 2);
      offsetX = std::clamp(offsetX, -limitX, limitX);
      offsetY = std::clamp(offsetY, -limitY, limitY);
      lv_image_set_pivot(picture, shownWidth / 2, shownHeight / 2);
      lv_image_set_scale(picture, static_cast<uint32_t>(std::lround(scale * LV_SCALE_NONE)));
      lv_image_set_rotation(picture, rotation * 10);
    } else {
      lv_image_set_scale(picture, LV_SCALE_NONE);
      lv_image_set_rotation(picture, 0);
    }
    lv_obj_set_size(picture, shownWidth, shownHeight);
    lv_obj_set_pos(picture, width / 2 - shownWidth / 2 + static_cast<int>(offsetX), height / 2 - shownHeight / 2 + static_cast<int>(offsetY));
    lv_obj_remove_flag(picture, LV_OBJ_FLAG_HIDDEN);
  }

  void zoomBy(double factor, int aroundX, int aroundY) {
    if (!full.pixels) return;
    const double wanted = std::clamp(zoom * factor, 1.0, largestZoom), change = wanted / zoom;
    // Keeps the point under the finger in place.
    offsetX = (offsetX - (aroundX - width / 2)) * change + (aroundX - width / 2);
    offsetY = (offsetY - (aroundY - height / 2)) * change + (aroundY - height / 2);
    zoom = wanted;
    if (!isZoomed()) offsetX = offsetY = 0;
    apply();
  }

  void turn() {
    if (!full.pixels) return;
    rotation = (rotation + 270) % 360;
    refit();
  }

  void refit() {
    details.pixels = std::move(full.pixels);
    FittedSize size{};
    HeapArray<uint16_t> pixels = fitted(details, rotation, {width, height}, size);
    full.pixels = std::move(details.pixels);
    if (pixels) acceptFitted(std::move(pixels), size);
  }

  void setControlsVisible(bool visible) { lv_obj_set_flag(controls, LV_OBJ_FLAG_HIDDEN, !visible); }

  void showInfo() {
    if (!full.pixels) return;
    std::string text = std::to_string(details.sourceWidth) + " × " + std::to_string(details.sourceHeight) + " pixels";
    if (details.width != details.sourceWidth) text += "\nLoaded at " + std::to_string(details.width) + " × " + std::to_string(details.height);
    if (neighbours.size() > 1) {
      const auto here = std::find(neighbours.begin(), neighbours.end(), path);
      text += "\nPicture " + std::to_string(here - neighbours.begin() + 1) + " of " + std::to_string(neighbours.size());
    }
    ui::dialogs::message(title(), text);
  }

  // ---- Touch ----

  void handleTouch(lv_event_code_t code) {
    lv_point_t point;
    lv_indev_get_point(lv_indev_active(), &point);
    if (code == LV_EVENT_PRESSED) {
      pressedAt = lastPoint = point;
      hasMoved = false;
      return;
    }
    if (code == LV_EVENT_PRESSING) {
      const int dx = point.x - lastPoint.x, dy = point.y - lastPoint.y;
      if (!hasMoved && std::abs(point.x - pressedAt.x) + std::abs(point.y - pressedAt.y) < 10) return;
      hasMoved = true;
      lastPoint = point;
      if (!isZoomed() || (dx == 0 && dy == 0)) return;
      lv_image_set_antialias(picture, false);  // Faster while it moves.
      offsetX += dx;
      offsetY += dy;
      apply();
      return;
    }
    lv_image_set_antialias(picture, true);
    if (hasMoved) {
      const int distance = point.x - pressedAt.x;
      if (!isZoomed() && std::abs(distance) > swipeDistance) step(distance < 0 ? 1 : -1);
      return;
    }
    if (lv_tick_elaps(lastTapMs) < doubleTapMs) {
      lastTapMs = 0;
      isZoomed() ? showFitted() : zoomBy(3, point.x, point.y);
    } else {
      lastTapMs = lv_tick_get();
    }
    setControlsVisible(lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN));
  }

  std::string path;
  int width = layout::width;
  int height = layout::height;
  std::vector<std::string> neighbours;
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  Bitmap full;
  Bitmap small;    // Fitted to the screen.
  DecodedImage details;  // Without its pixels, which are in "full".
  std::shared_ptr<Animation> animation;
  uint32_t shownForMs = 0;
  bool isShown = false;
  int rotation = 0;
  double zoom = 1;
  double offsetX = 0;
  double offsetY = 0;
  lv_obj_t *picture = nullptr, *controls = nullptr, *name = nullptr, *status = nullptr;
  lv_point_t pressedAt{}, lastPoint{};
  bool hasMoved = false;
  uint32_t lastTapMs = 0;
};

class ImagesApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!arguments.path.empty()) {
      show<ImagePage>(arguments.path);
      return;
    }
    show<LibraryPage>("Pictures", FileKind::Image, supportedImageExtensions, [this](const std::string& path) { show<ImagePage>(path); });
  }
};

const AppRegistration registration({"images", "Pictures", icons::photo, 120, [] { return std::make_unique<ImagesApp>(); },
                                    fileTypes(supportedImageExtensions, FileKind::Image)});

}  // namespace

}  // namespace cyborg
