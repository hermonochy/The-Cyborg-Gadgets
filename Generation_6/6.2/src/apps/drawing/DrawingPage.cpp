#include "DrawingPage.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../../AppKit.h"
#include "../../media/ImageDecoder.h"
#include "../../media/ImageScaler.h"
#include "../../media/PngWriter.h"
#include "../files/SaveAsPage.h"
#include "ColorPage.h"

namespace cyborg {

namespace {

constexpr float largestScale = 8;
constexpr const char* folderName = "Drawings";

struct ToolInfo {
  const char* name;
  const char* icon;
};
constexpr ToolInfo tools[] = {{"Brush", icons::brush},     {"Eraser", icons::eraser}, {"Line", icons::line},           {"Rectangle", icons::rectangle},
                              {"Ellipse", icons::circle}, {"Fill", icons::fill},     {"Pick a colour", icons::colorPicker}, {"Move the picture", icons::hand}};

}  // namespace

DrawingPage::DrawingPage(DrawingSettings& shared, int canvasWidth, int canvasHeight) : settings(shared) { canvas.create(canvasWidth, canvasHeight, settings.paper); }

DrawingPage::DrawingPage(DrawingSettings& shared, std::string pictureToOpen) : settings(shared), path(pictureToOpen), toLoad(std::move(pictureToOpen)) {}

std::unique_ptr<DrawingPage> DrawingPage::recover(DrawingSettings& shared, std::string draft, std::string originalPath) {
  auto page = std::make_unique<DrawingPage>(shared, std::move(draft));
  page->path = std::move(originalPath);
  page->isRecovered = true;
  return page;
}

DrawingPage::~DrawingPage() {
  if (picture) lv_obj_delete(picture);  // It points into the canvas.
  lv_image_cache_drop(&source);
}

void DrawingPage::build() {
  stage = ui::box(content());
  lv_obj_set_size(stage, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(stage, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(stage, LV_OPA_COVER, 0);
  lv_obj_add_flag(stage, LV_OBJ_FLAG_CLICKABLE);
  for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(stage, code, [this, code](lv_event_t*) { handleTouch(code); });
  }
  picture = lv_image_create(stage);
  lv_image_set_pivot(picture, 0, 0);
  lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);
  buildTools();
  if (!toLoad.empty()) {
    load(toLoad);
  } else if (canvas.pixels()) {
    acceptCanvas();
  } else {
    status = ui::emptyState(content(), icons::warning, "Not enough memory", "Close the drawing and try again.");
    lv_obj_center(status);
  }
}

// ---- Canvas and view ----

void DrawingPage::load(const std::string& from) {
  status = ui::busySpinner(content());
  lv_obj_center(status);
  struct Loaded {
    DecodedImage image;
    ImageError error = ImageError::None;
  };
  const auto loaded = std::make_shared<Loaded>();
  FileService& files = system().files;
  inBackground(
      system().workJobs,
      [&files, loaded, from] {
        const std::atomic<bool> cancelled{false};
        DecodedImage& image = loaded->image;
        loaded->error = decodeImage(files, from, image, cancelled, DrawingCanvas::largestPixels);
        if (loaded->error != ImageError::None || image.clockwiseDegrees == 0) return;
        const bool isSideways = image.clockwiseDegrees % 180 != 0;
        const int width = isSideways ? image.height : image.width, height = isSideways ? image.width : image.height;
        image.pixels = resizeImage(image.pixels.get(), image.width, image.height, image.clockwiseDegrees, width, height);
        image.width = width;
        image.height = height;
        if (!image.pixels) loaded->error = ImageError::NoMemory;
      },
      [this, loaded] {
        lv_obj_delete(status);
        status = nullptr;
        const bool fits = loaded->error == ImageError::None && canvas.adopt(std::move(loaded->image.pixels), loaded->image.width, loaded->image.height);
        if (!fits) {
          status = ui::emptyState(content(), icons::photo, "Cannot open this picture", loaded->error == ImageError::None ? "Not enough memory." : describe(loaded->error));
          lv_obj_center(status);
          return;
        }
        isReduced = loaded->image.isPreview || loaded->image.sourceWidth * loaded->image.sourceHeight != loaded->image.width * loaded->image.height;
        if (isRecovered) canvas.markModified();
        if (!path.empty()) lease = system().files.lease(path);
        if (isReduced) system().shell.toast("Opened at " + std::to_string(canvas.width()) + " × " + std::to_string(canvas.height()));
        acceptCanvas();
      });
}

void DrawingPage::acceptCanvas() {
  source.header.magic = LV_IMAGE_HEADER_MAGIC;
  source.header.cf = LV_COLOR_FORMAT_RGB565;
  source.header.w = static_cast<uint16_t>(canvas.width());
  source.header.h = static_cast<uint16_t>(canvas.height());
  source.header.stride = static_cast<uint16_t>(canvas.width() * 2);
  source.data_size = static_cast<uint32_t>(canvas.width()) * canvas.height() * 2;
  source.data = reinterpret_cast<const uint8_t*>(canvas.pixels());
  lv_image_set_src(picture, &source);
  lv_obj_set_size(picture, canvas.width(), canvas.height());
  lv_obj_remove_flag(picture, LV_OBJ_FLAG_HIDDEN);
  showWhole();
  updateTools();
}

// The whole drawing in the middle, never larger than twice its size.
void DrawingPage::showWhole() {
  if (!canvas.pixels()) return;
  scale = std::min({static_cast<float>(layout::width) / canvas.width(), static_cast<float>(layout::height) / canvas.height(), 2.0f});
  originX = (layout::width - canvas.width() * scale) / 2;
  originY = (layout::height - canvas.height() * scale) / 2;
  placeView();
}

void DrawingPage::placeView() {
  // The picture always covers the screen as far as it can, so it cannot be pushed out of sight.
  const auto limit = [this](float& origin, float length, float available) {
    origin = length <= available ? (available - length) / 2 : std::clamp(origin, available - length, 0.0f);
  };
  scale = std::round(scale * LV_SCALE_NONE) / LV_SCALE_NONE;
  limit(originX, canvas.width() * scale, static_cast<float>(layout::width));
  limit(originY, canvas.height() * scale, static_cast<float>(layout::height));
  originX = std::round(originX);
  originY = std::round(originY);
  lv_image_set_scale(picture, static_cast<uint32_t>(std::lround(scale * LV_SCALE_NONE)));
  lv_image_set_antialias(picture, scale < 1);
  lv_obj_set_pos(picture, static_cast<int32_t>(originX), static_cast<int32_t>(originY));
}

void DrawingPage::zoomBy(float factor) {
  const float middleX = layout::width / 2.0f, middleY = layout::height / 2.0f;
  const float wanted = std::clamp(scale * factor, std::min(1.0f, static_cast<float>(layout::width) / canvas.width() / 2), largestScale), change = wanted / scale;
  originX = middleX - (middleX - originX) * change;
  originY = middleY - (middleY - originY) * change;
  scale = wanted;
  placeView();
}

void DrawingPage::refresh(const PixelRect& area) {
  if (area.isEmpty()) return;
  const lv_area_t changed = {static_cast<int32_t>(std::floor(originX + area.left * scale)) - 1, static_cast<int32_t>(std::floor(originY + area.top * scale)) - 1,
                             static_cast<int32_t>(std::ceil(originX + area.right * scale)) + 1, static_cast<int32_t>(std::ceil(originY + area.bottom * scale)) + 1};
  lv_obj_invalidate_area(stage, &changed);
}

void DrawingPage::handleTouch(lv_event_code_t code) {
  if (!canvas.pixels() || lv_obj_has_flag(picture, LV_OBJ_FLAG_HIDDEN)) return;
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  const float x = (point.x - originX) / scale - 0.5f, y = (point.y - originY) / scale - 0.5f;
  const DrawingTool tool = settings.tool;
  if (code == LV_EVENT_PRESSED) {
    lastPoint = point;
    switch (tool) {
      case DrawingTool::Fill:
        refresh(canvas.fill(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)), settings.brush.color));
        updateTools();
        break;
      case DrawingTool::Picker:
        settings.brush.color = canvas.pixelAt(static_cast<int>(std::lround(x)), static_cast<int>(std::lround(y)));
        settings.tool = DrawingTool::Brush;
        updateTools();
        break;
      case DrawingTool::Move:
        break;
      default:
        refresh(canvas.begin(tool, settings.brush, x, y));
        break;
    }
    return;
  }
  if (code == LV_EVENT_PRESSING) {
    if (point.x == lastPoint.x && point.y == lastPoint.y) return;
    // The buttons get out of the way while a line passes under them.
    if (canvas.isDrawing()) setToolsVisible(false);
    if (tool == DrawingTool::Move) {
      originX += point.x - lastPoint.x;
      originY += point.y - lastPoint.y;
      placeView();
    } else {
      refresh(canvas.extend(x, y));
    }
    lastPoint = point;
    return;
  }
  if (!canvas.isDrawing()) return;
  refresh(canvas.finish());
  setToolsVisible(!toolsHidden);
  updateTools();
}

// ---- Buttons ----

void DrawingPage::buildTools() {
  top = ui::row(content(), 6);
  lv_obj_set_width(top, 300);
  lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 12);
  ui::floatingBackButton(top, [this] { back(); });
  undoButton = ui::floatingButton(top, icons::undo, [this] {
    refresh(canvas.undo());
    updateTools();
  });
  redoButton = ui::floatingButton(top, icons::redo, [this] {
    refresh(canvas.redo());
    updateTools();
  });
  ui::floatingButton(top, icons::more, [this] { showMenu(); });

  bottom = ui::row(content(), 6);
  lv_obj_set_width(bottom, 268);
  lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, -12);
  toolButton = ui::floatingButton(bottom, icons::brush, [this] { chooseTool(); });
  colorButton = ui::floatingButton(bottom, icons::droplet, [this] {
    app().show<ColorPage>("Colour", settings.brush.color, [this](uint16_t chosen) {
      settings.brush.color = chosen;
      if (settings.tool == DrawingTool::Eraser || settings.tool == DrawingTool::Move) settings.tool = DrawingTool::Brush;
      updateTools();
    });
  });
  ui::floatingButton(bottom, icons::tune, [this] { chooseSize(); });
  ui::floatingButton(bottom, icons::eyeOff, [this] {
    toolsHidden = true;
    setToolsVisible(false);
  });

  zoomTools = ui::column(content(), 8);
  lv_obj_set_size(zoomTools, 60, LV_SIZE_CONTENT);
  lv_obj_align(zoomTools, LV_ALIGN_RIGHT_MID, -8, 0);
  ui::floatingButton(zoomTools, icons::zoomIn, [this] { zoomBy(1.5f); });
  ui::floatingButton(zoomTools, icons::zoomOut, [this] { zoomBy(1 / 1.5f); });

  showTools = ui::iconButton(content(), icons::eye, ui::ButtonLook::Secondary, [this] {
    toolsHidden = false;
    setToolsVisible(true);
  }, 44);
  lv_obj_set_style_opa(showTools, LV_OPA_50, 0);
  lv_obj_align(showTools, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_set_ext_click_area(showTools, 10);
  setToolsVisible(true);
}

void DrawingPage::setToolsVisible(bool visible) {
  for (lv_obj_t* group : {top, bottom}) lv_obj_set_flag(group, LV_OBJ_FLAG_HIDDEN, !visible);
  lv_obj_set_flag(zoomTools, LV_OBJ_FLAG_HIDDEN, !visible || settings.tool != DrawingTool::Move);
  lv_obj_set_flag(showTools, LV_OBJ_FLAG_HIDDEN, !toolsHidden || canvas.isDrawing());
}

void DrawingPage::updateTools() {
  ui::setEnabled(undoButton, canvas.canUndo());
  ui::setEnabled(redoButton, canvas.canRedo());
  ui::setButtonText(toolButton, "", tools[static_cast<int>(settings.tool)].icon);
  const uint16_t chosen = settings.brush.color;
  lv_obj_set_style_bg_color(colorButton, lv_color_make(static_cast<uint8_t>((chosen >> 11) * 255 / 31), static_cast<uint8_t>((chosen >> 5 & 63) * 255 / 63),
                                                       static_cast<uint8_t>((chosen & 31) * 255 / 31)), 0);
  lv_obj_set_style_bg_opa(colorButton, LV_OPA_COVER, 0);
  lv_obj_set_style_border_width(colorButton, 3, 0);
  lv_obj_set_style_border_color(colorButton, color(colors::text), 0);
  const bool isBright = (chosen >> 11) * 2 + (chosen >> 5 & 63) + (chosen & 31) * 2 > 100;
  lv_obj_set_style_text_color(colorButton, isBright ? lv_color_black() : lv_color_white(), 0);
  setToolsVisible(!toolsHidden);
}

void DrawingPage::chooseTool() {
  std::vector<ui::dialogs::Choice> choices;
  for (int index = 0; index < static_cast<int>(std::size(tools)); ++index) {
    choices.push_back({tools[index].icon, tools[index].name, [this, index] {
                         settings.tool = static_cast<DrawingTool>(index);
                         updateTools();
                       }});
  }
  ui::dialogs::choose("Tool", std::move(choices));
}

// Line width, with the line itself as preview.
class BrushPage : public Page {
 public:
  explicit BrushPage(Brush& edited) : brush(edited) {}
  std::string title() const override { return "Line"; }
  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    lv_obj_t* area = ui::box(list);
    lv_obj_set_size(area, LV_PCT(100), 110);
    sample = ui::box(area);
    lv_obj_set_style_bg_opa(sample, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(sample, color(colors::text), 0);
    lv_obj_set_style_radius(sample, LV_RADIUS_CIRCLE, 0);
    lv_obj_center(sample);
    ui::SliderOptions options;
    options.lowest = 1;
    options.highest = 80;
    options.value = static_cast<int>(brush.diameter);
    options.suffix = " px";
    ui::sliderRow(list, icons::brush, "Width", options, [this](int value) {
      brush.diameter = static_cast<float>(value);
      update();
    });
    ui::toggleRow(list, icons::fill, "Fill shapes", brush.fillsShapes, [this](bool on) { brush.fillsShapes = on; });
    update();
  }

 private:
  void update() {
    lv_obj_set_size(sample, 200, static_cast<int32_t>(brush.diameter));
    lv_obj_center(sample);
  }
  Brush& brush;
  lv_obj_t* sample = nullptr;
};

void DrawingPage::chooseSize() { app().show<BrushPage>(settings.brush); }

void DrawingPage::showMenu() {
  std::vector<ui::dialogs::Choice> choices = {
      {icons::save, "Save", [this] { save(); }},
      {icons::filePlus, "Save as", [this] { saveAs(nullptr); }},
      {icons::fill, "Background colour", [this] {
         app().show<ColorPage>("Background", canvas.background(), [this](uint16_t chosen) {
           canvas.setBackground(chosen);
           settings.paper = chosen;
           lv_obj_invalidate(stage);
           updateTools();
         });
       }},
      {icons::trash, "Clear everything", [this] {
         refresh(canvas.clear());
         updateTools();
       }},
      {icons::expand, "Show the whole picture", [this] { showWhole(); }},
      {icons::info, std::to_string(canvas.width()) + " × " + std::to_string(canvas.height()) + " pixels", [] {}}};
  ui::dialogs::choose(title(), std::move(choices));
}

// ---- Saving ----

bool DrawingPage::saveCopy(const std::string& target, std::function<void(FileError)> whenDone) {
  const size_t size = static_cast<size_t>(canvas.width()) * canvas.height();
  const std::shared_ptr<uint16_t[]> copy(allocateLarge<uint16_t>(size).release(), HeapDeleter());
  if (!copy) return false;
  std::copy_n(canvas.pixels(), size, copy.get());
  const auto error = std::make_shared<FileError>(FileError::None);
  FileService& files = system().files;
  system().fileJobs.submit(
      [&files, copy, target, error, width = canvas.width(), height = canvas.height()] {
        const std::string folder = paths::parent(target);
        if (!files.exists(folder)) files.createFolder(paths::parent(folder), paths::name(folder));
        *error = files.replaceContent(target, [&](OpenFile& file) { return writePng(file, copy.get(), width, height); });
      },
      [error, whenDone = std::move(whenDone)] {
        if (whenDone) whenDone(*error);
      });
  return true;
}

void DrawingPage::save(std::function<void()> whenSaved) {
  // Only PNG can be written, and a reduced copy must not replace the original without a question.
  if (path.empty() || paths::extension(path) != "png" || isReduced) return saveAs(std::move(whenSaved));
  if (isSaving || !canvas.pixels()) return;
  isSaving = true;
  canvas.markSaved();  // Whatever is drawn while the file is being written counts as unsaved again.
  const std::function<void()> guardedFailure = whileAlive([this] { canvas.markModified(); });
  const std::function<void()> guardedSuccess = whileAlive([this, whenSaved = std::move(whenSaved)] {
    isRecovered = false;
    system().shell.toast("Saved");
    if (whenSaved) whenSaved();
  });
  const std::function<void()> guardedEnd = whileAlive([this] { isSaving = false; });
  const bool started = saveCopy(path, [&system = system(), guardedFailure, guardedSuccess, guardedEnd](FileError error) {
    guardedEnd();
    if (error != FileError::None) {
      guardedFailure();
      ui::dialogs::message("Not saved", describe(error));
      return;
    }
    system.events.post({EventType::FilesChanged});
    guardedSuccess();
  });
  if (started) return;
  isSaving = false;
  canvas.markModified();
  ui::dialogs::message("Not saved", "There is not enough memory at the moment. Close other applications first.");
}

void DrawingPage::saveAs(std::function<void()> whenSaved) {
  std::string folder = path.empty() ? settings.folder : paths::parent(path), name;
  if (folder.empty() || !system().files.isAvailable(folder)) {
    folder = paths::join(system().files.defaultFolder(), folderName);
    if (!system().files.exists(folder)) system().files.createFolder(system().files.defaultFolder(), folderName);
  }
  if (path.empty()) {
    const CivilTime now = system().time.now();
    char text[48];
    snprintf(text, sizeof(text), "Drawing %04d-%02d-%02d %02d.%02d.png", now.year, now.month, now.day, now.hour, now.minute);
    name = text;
  } else {
    name = paths::stem(path) + (paths::extension(path) == "png" && !isReduced ? ".png" : " edited.png");
  }
  app().show<SaveAsPage>(folder, name, [this, whenSaved = std::move(whenSaved)](const std::string& chosen) {
    path = paths::extension(chosen) == "png" ? chosen : chosen + ".png";
    lease = system().files.lease(path);
    settings.folder = paths::parent(path);
    isReduced = false;
    save(whenSaved);
  });
}

void DrawingPage::askToLeave(std::function<void()> leave) {
  ui::dialogs::ChooseOptions options;
  options.text = title() + " has changes that are not saved.";
  ui::dialogs::choose("Save the drawing?", {{icons::save, "Save", [this, leave] { save(leave); }}, {icons::trash, "Discard changes", leave, true}}, options);
}

bool DrawingPage::onBack() {
  if (!canvas.isModified()) return false;
  askToLeave([this] {
    canvas.markSaved();
    back();
  });
  return true;
}

}  // namespace cyborg
