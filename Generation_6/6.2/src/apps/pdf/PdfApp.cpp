#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "../../services/PowerService.h"
#include "../media/LibraryPage.h"
#include "PdfView.h"

namespace cyborg {

namespace {

constexpr const char* const pdfExtensions[] = {"pdf", nullptr};
constexpr const char* placesName = "reading";
constexpr size_t mostPlaces = 50;
constexpr uint32_t readingMs = 150000;      // The screen stays on for this long after the last touch.
constexpr uint32_t pageNumberMs = 1300;
constexpr float zoomStep = 1.4f;

// ---- Where the reader was ----

struct Remembered {
  ReadingPlace place;
  PdfView::Fit fit = PdfView::Fit::Width;
  float zoom = 1;
};

Remembered recall(System& system, const std::string& path) {
  JsonDocument document(LargeJsonAllocator::instance());
  Remembered found;
  if (!system.store.load(placesName, document)) return found;
  for (const JsonObjectConst item : document.as<JsonArrayConst>()) {
    if (item["path"] != path) continue;
    found.place = {item["page"] | 0, item["down"] | 0.0f, item["across"] | 0.0f};
    found.fit = (item["fit"] | 0) == 1 ? PdfView::Fit::Page : PdfView::Fit::Width;
    found.zoom = item["zoom"] | 1.0f;
  }
  return found;
}

void remember(System& system, const std::string& path, const Remembered& now) {
  JsonDocument document(LargeJsonAllocator::instance());
  system.store.load(placesName, document);
  if (!document.is<JsonArray>()) document.to<JsonArray>();
  JsonArray places = document.as<JsonArray>();
  for (size_t index = places.size(); index-- > 0;) {
    if (places[index]["path"] == path) places.remove(index);
  }
  while (places.size() >= mostPlaces) places.remove(0);
  JsonObject item = places.add<JsonObject>();
  item["path"] = path;
  item["page"] = now.place.page;
  item["down"] = now.place.down;
  item["across"] = now.place.across;
  item["fit"] = now.fit == PdfView::Fit::Page ? 1 : 0;
  item["zoom"] = now.zoom;
  system.store.save(placesName, document);
}

// ---- Contents ----

class ContentsPage : public Page {
 public:
  ContentsPage(std::shared_ptr<const std::vector<pdf::OutlineEntry>> outline, std::function<void(int)> chosen) : entries(std::move(outline)), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "Contents"; }

  void build() override {
    list = std::make_unique<ui::VirtualList>(
        content(),
        [this](const ui::ListRow& row, size_t index) {
          const pdf::OutlineEntry& entry = (*entries)[index];
          ui::setText(row.icon, entry.level == 0 ? icons::bookmark : "");
          ui::setText(row.title, std::string(static_cast<size_t>(std::min(entry.level, 5)) * 2, ' ') + entry.title);
          ui::setDetail(row, entry.page >= 0 ? "Page " + std::to_string(entry.page + 1) : "");
          ui::setText(row.trailing, "");
        },
        [this](size_t index) {
          const int page = (*entries)[index].page;
          if (page < 0) return;
          const auto chosen = whenChosen;
          back();
          chosen(page);
        });
    list->setCount(entries->size());
  }

 private:
  std::shared_ptr<const std::vector<pdf::OutlineEntry>> entries;
  std::function<void(int)> whenChosen;
  std::unique_ptr<ui::VirtualList> list;
};

// ---- Reading ----

class PdfPage : public Page {
 public:
  explicit PdfPage(std::string filePath) : path(std::move(filePath)) {}
  ~PdfPage() override {
    if (opening) opening->file.cancelled = true;
    view = nullptr;
  }

  std::string title() const override { return paths::name(path); }
  bool isFullscreen() const override { return true; }

  void build() override {
    view = std::make_unique<PdfView>(system().deepJobs, content());
    view->whenTapped = [this] { setControlsVisible(lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN)); };
    view->whenMoved = [this] { showPlace(); };
    view->whenLink = [this](const pdf::PageLink& link) { follow(link); };

    number = ui::label(content(), "", fonts::caption);
    lv_obj_set_style_bg_color(number, color(colors::background), 0);
    lv_obj_set_style_bg_opa(number, LV_OPA_70, 0);
    lv_obj_set_style_radius(number, 14, 0);
    lv_obj_set_style_pad_hor(number, 12, 0);
    lv_obj_set_style_pad_ver(number, 4, 0);
    lv_obj_align(number, LV_ALIGN_TOP_MID, 0, 10);
    lv_obj_add_flag(number, LV_OBJ_FLAG_HIDDEN);

    controls = ui::box(content());
    lv_obj_set_size(controls, LV_PCT(100), LV_PCT(100));
    lv_obj_t* top = ui::row(controls, 8);
    lv_obj_set_width(top, 310);
    lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 14);
    ui::floatingBackButton(top, [this] { back(); });
    name = ui::label(top, title(), fonts::caption);
    ui::grow(name);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts::caption) + 8);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(name, color(colors::background), 0);
    lv_obj_set_style_bg_opa(name, LV_OPA_70, 0);
    lv_obj_set_style_radius(name, 14, 0);
    lv_obj_set_style_pad_all(name, 4, 0);
    ui::floatingButton(top, icons::more, [this] { showMenu(); });
    lv_obj_t* bottom = ui::row(controls, 6);
    lv_obj_set_width(bottom, 300);
    lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, -14);
    ui::floatingButton(bottom, icons::zoomOut, [this] { view->zoomBy(1 / zoomStep); });
    jump = ui::button(bottom, "", ui::ButtonLook::Secondary, [this] { askForPage(); });
    ui::grow(jump);
    ui::floatingButton(bottom, icons::zoomIn, [this] { view->zoomBy(zoomStep); });
    load();
    every(16, [this] { tick(); });
  }

  void onShow() override {
    touchedAtMs = lv_tick_get();
    awake = system().power.keepAwake(AwakeLock::Screen);
    view->setActive(true);
  }
  void onHide() override {
    awake.release();
    view->setActive(false);
    keepPlace();
  }
  void onTurn() override { view->resize(); }

 private:
  void load() {
    status = ui::busySpinner(content());
    lv_obj_center(status);
    struct Opened {
      std::shared_ptr<PdfDocument> document;
      pdf::File::Problem problem = pdf::File::Problem::None;
      FileError error = FileError::None;
      std::string title;
      std::shared_ptr<std::vector<pdf::OutlineEntry>> outline;
    };
    const auto opened = std::make_shared<Opened>();
    FileService& files = system().files;
    auto source = std::make_unique<FileSource>(OpenFile());
    FileSource* place = source.get();
    opening = opened->document = std::make_shared<PdfDocument>(std::move(source));
    inBackground(
        system().deepJobs,
        [&files, opened, place, path = path] {
          *place = FileSource(files.open(path));
          if (!*place) {
            opened->error = files.exists(path) ? FileError::Failed : FileError::NotFound;
            return;
          }
          opened->problem = opened->document->file.open();
          if (opened->problem != pdf::File::Problem::None) return;
          opened->title = opened->document->file.title();
          opened->outline = std::make_shared<std::vector<pdf::OutlineEntry>>(pdf::outlineOf(opened->document->file));
        },
        [this, opened] {
          opening = nullptr;
          lv_obj_delete(status);
          status = nullptr;
          if (opened->error != FileError::None || opened->problem != pdf::File::Problem::None) {
            status = ui::emptyState(content(), icons::filePdf, "Cannot open this document", opened->error != FileError::None ? describe(opened->error) : pdf::describe(opened->problem));
            lv_obj_center(status);
            lv_obj_add_flag(lv_obj_get_parent(jump), LV_OBJ_FLAG_HIDDEN);
            return;
          }
          documentTitle = opened->title;
          if (opened->outline && !opened->outline->empty()) outline = opened->outline;
          const Remembered last = recall(system(), path);
          view->show(opened->document, last.place, last.fit, last.zoom);
          hasOpened = true;
          showPlace();
        });
  }

  void keepPlace() {
    if (hasOpened) remember(system(), path, {view->place(), view->fit(), view->zoom()});
  }

  // ---- Controls ----

  void showPlace() {
    if (!hasOpened) return;
    touchedAtMs = movedAtMs = lv_tick_get();
    const int page = view->currentPage();
    if (page == shownPage) {
      if (lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(number, LV_OBJ_FLAG_HIDDEN);
      return;
    }
    shownPage = page;
    const std::string text = std::to_string(page + 1) + " / " + std::to_string(view->pageCount());
    ui::setText(number, text);
    ui::setText(lv_obj_get_child(jump, 0), text);
    if (lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN)) lv_obj_remove_flag(number, LV_OBJ_FLAG_HIDDEN);
  }

  void setControlsVisible(bool visible) {
    touchedAtMs = lv_tick_get();
    lv_obj_set_flag(controls, LV_OBJ_FLAG_HIDDEN, !visible);
    if (visible) lv_obj_add_flag(number, LV_OBJ_FLAG_HIDDEN);
  }

  void tick() {
    view->tick();
    if (!lv_obj_has_flag(number, LV_OBJ_FLAG_HIDDEN) && lv_tick_elaps(movedAtMs) > pageNumberMs) lv_obj_add_flag(number, LV_OBJ_FLAG_HIDDEN);
    if (lv_tick_elaps(touchedAtMs) > readingMs) awake.release();
  }

  void follow(const pdf::PageLink& link) {
    if (link.page >= 0) return view->goTo({link.page, 0, 0});
    if (!link.address.starts_with("http://") && !link.address.starts_with("https://")) return;
    ui::dialogs::confirm("Open in the browser?", link.address, "Open", false, [this, address = link.address] {
      LaunchArguments arguments;
      arguments.text = address;
      system().apps.openOnTop("browser", arguments);
    });
  }

  void askForPage() {
    if (!hasOpened) return;
    ui::dialogs::NumberOptions options;
    options.initial = view->currentPage() + 1;
    options.lowest = 1;
    options.highest = view->pageCount();
    ui::dialogs::enterNumber("Go to page", options, [this](double chosen) { view->goTo({static_cast<int>(std::lround(chosen)) - 1, 0, 0}); });
  }

  void showMenu() {
    if (!hasOpened) return back();
    std::vector<ui::dialogs::Choice> choices;
    if (outline) {
      choices.push_back({icons::bookmarks, "Contents", [this] { app().show<ContentsPage>(outline, [this](int page) { view->goTo({page, 0, 0}); }); }});
    }
    choices.push_back({icons::search, "Go to page", [this] { askForPage(); }});
    choices.push_back({icons::arrowRight, "Fit the width", [this] { view->setFit(PdfView::Fit::Width); }});
    choices.push_back({icons::fileText, "Fit the page", [this] { view->setFit(PdfView::Fit::Page); }});
    choices.push_back({icons::photo, "Only the document", [this] { setControlsVisible(false); }});
    choices.push_back({icons::info, "About this document", [this] { showInfo(); }});
    ui::dialogs::choose(title(), std::move(choices));
  }

  void showInfo() {
    const pdf::RenderReport& report = view->report();
    std::string text = (documentTitle.empty() ? "" : documentTitle + "\n") + counted(static_cast<size_t>(view->pageCount()), "page", "pages");
    if (report.hasUnknownPictures) text += "\n\nSome pictures use a format that cannot be shown.";
    if (report.hasOtherFonts) text += "\n\nThe file does not contain all of its fonts. Similar ones are used.";
    if (report.hasMissingLetters) text += "\n\nSome characters are missing in the fonts.";
    if (report.hasDamage) text += "\n\nParts of the file are damaged.";
    if (report.ranOutOfMemory) text += "\n\nThe memory was not enough for parts of a page.";
    if (report.wasStopped) text += "\n\nA page was too elaborate to be drawn completely.";
    ui::dialogs::message(title(), text);
  }

  std::string path, documentTitle;
  std::unique_ptr<PdfView> view;
  std::shared_ptr<PdfDocument> opening;
  std::shared_ptr<const std::vector<pdf::OutlineEntry>> outline;
  PowerService::KeepAwake awake;
  bool hasOpened = false;
  int shownPage = -1;
  uint32_t movedAtMs = 0, touchedAtMs = 0;
  lv_obj_t *controls = nullptr, *name = nullptr, *jump = nullptr, *number = nullptr, *status = nullptr;
};

class PdfApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!arguments.path.empty()) {
      show<PdfPage>(arguments.path);
      return;
    }
    show<LibraryPage>("Documents", FileKind::Document, pdfExtensions, [this](const std::string& path) { show<PdfPage>(path); });
  }
};

const AppRegistration registration({"pdf", "PDF Viewer", icons::filePdf, 116, [] { return std::make_unique<PdfApp>(); }, fileTypes(pdfExtensions, FileKind::Document), {},
                                    [](System& system) { system.store.erase(placesName); }});

}  // namespace

}  // namespace cyborg
