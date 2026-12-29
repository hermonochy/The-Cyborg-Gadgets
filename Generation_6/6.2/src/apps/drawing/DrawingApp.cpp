#include "../../AppKit.h"
#include "../../media/ImageDecoder.h"
#include "../media/LibraryPage.h"
#include "DrawingPage.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "drawing";
constexpr const char* draftPath = "/flash/system/drawing.png";

class DrawingMenuPage : public Page {
 public:
  DrawingMenuPage(DrawingSettings& shared, std::function<void(std::unique_ptr<DrawingPage>)> chosen) : settings(shared), open(std::move(chosen)) {}
  std::string title() const override { return "Drawing"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    const auto add = [&](const char* icon, const char* name, const std::string& detail, int width, int height) {
      ui::listRow(list, icon, name, detail, [this, width, height] { open(std::make_unique<DrawingPage>(settings, width, height)); });
    };
    const int shorter = board::screenWidth, longer = board::screenHeight;
    add(icons::filePlus, "New, upright", "410 × 502, fills the screen", shorter, longer);
    add(icons::filePlus, "New, wide", "502 × 410, for the watch on its side", longer, shorter);
    add(icons::filePlus, "New, large", "800 × 800, move and zoom to reach everything", 800, 800);
    ui::listRow(list, icons::photo, "Open a picture", "Edit a drawing or a photo", [this] {
      app().show<LibraryPage>("Pictures", FileKind::Image, supportedImageExtensions,
                              [this](const std::string& path) { open(std::make_unique<DrawingPage>(settings, path)); });
    });
  }

 private:
  DrawingSettings& settings;
  std::function<void(std::unique_ptr<DrawingPage>)> open;
};

class DrawingApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    load();
    if (!arguments.path.empty()) {
      open(std::make_unique<DrawingPage>(settings, arguments.path));
      return;
    }
    show<DrawingMenuPage>(settings, [this](std::unique_ptr<DrawingPage> page) { open(std::move(page)); });
    if (!hasDraft) return;
    hasDraft = false;
    open(DrawingPage::recover(settings, draftPath, draftOf));
    system().shell.toast("Unsaved drawing recovered");
    save();
  }

  // Called when the application closes or the watch is about to switch off. Unsaved work goes to a draft.
  void saveState(JsonObject) const override {
    const bool keepsDraft = drawing && isOpen() && drawing->hasUnsavedChanges();
    if (keepsDraft) drawing->saveCopy(draftPath, nullptr);
    save(keepsDraft, keepsDraft ? drawing->filePath() : "");
  }

 private:
  bool isOpen() const {
    // The page may have been closed since; only its own list of pages knows.
    return isAmongPages(drawing);
  }

  void open(std::unique_ptr<DrawingPage> page) {
    drawing = page.get();
    showPage(std::move(page));
  }

  void load() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().store.load(storeName, document)) return;
    settings.brush.color = document["color"] | settings.brush.color;
    settings.brush.diameter = document["width"] | settings.brush.diameter;
    settings.brush.fillsShapes = document["fills"] | false;
    settings.paper = document["paper"] | settings.paper;
    settings.folder = document["folder"] | "";
    hasDraft = document["draft"] | false;
    draftOf = document["draftOf"] | "";
  }

  void save(bool keepsDraft = false, const std::string& path = "") const {
    JsonDocument document(LargeJsonAllocator::instance());
    document["color"] = settings.brush.color;
    document["width"] = settings.brush.diameter;
    document["fills"] = settings.brush.fillsShapes;
    document["paper"] = settings.paper;
    document["folder"] = settings.folder;
    document["draft"] = keepsDraft;
    document["draftOf"] = path;
    system().store.save(storeName, document);
  }

  DrawingSettings settings;
  DrawingPage* drawing = nullptr;
  bool hasDraft = false;
  std::string draftOf;
};

const AppRegistration registration({"drawing", "Drawing", icons::brush, 115, [] { return std::make_unique<DrawingApp>(); }, {}, {"png", "jpg", "jpeg", "bmp"}});

}  // namespace

}  // namespace cyborg
