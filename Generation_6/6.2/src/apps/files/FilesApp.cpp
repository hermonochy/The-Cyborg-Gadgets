#include "../../AppKit.h"
#include "FilePages.h"

namespace cyborg {

namespace {

constexpr size_t mostResults = 300;

class FilesApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!arguments.path.empty()) state.folder = arguments.path;
    if (!state.folder.empty() && !system().files.isAvailable(state.folder)) state.folder.clear();
    show<BrowserPage>(state);
  }

  void saveState(JsonObject saved) const override {
    saved["folder"] = state.folder;
    saved["order"] = static_cast<int>(state.order);
    saved["descending"] = state.descending;
    saved["scroll"] = state.scroll;
    saved["cut"] = state.clipboard.isCut;
    const JsonArray list = saved["clipboard"].to<JsonArray>();
    for (const std::string& path : state.clipboard.paths) list.add(path);
  }

  void restoreState(JsonObjectConst saved) override {
    state.folder = saved["folder"] | "";
    state.order = static_cast<SortOrder>(std::clamp(saved["order"] | 0, 0, 3));
    state.descending = saved["descending"] | false;
    state.scroll = saved["scroll"] | 0;
    state.clipboard.isCut = saved["cut"] | false;
    for (const JsonVariantConst path : saved["clipboard"].as<JsonArrayConst>()) state.clipboard.paths.push_back(path | "");
  }

 private:
  BrowserState state;
};

const AppRegistration registration({"files", "Files", icons::folder, 100, [] { return std::make_unique<FilesApp>(); }});

}  // namespace

void FileSearchPage::build() {
  lv_obj_t* busy = ui::busySpinner(content());
  lv_obj_align(busy, LV_ALIGN_CENTER, 0, -40);
  FileService& files = system().files;
  inBackground(
      system().fileJobs, [&files, found = results, stop = cancelled, folder = folder, text = text] { files.search(folder, text, *found, mostResults, stop.get()); },
      [this, busy] {
        lv_obj_delete(busy);
        if (results->empty()) {
          ui::emptyState(content(), icons::search, "Nothing found", "In " + folder);
          return;
        }
        list = std::make_unique<ui::VirtualList>(
            content(),
            [this](const ui::ListRow& row, size_t index) {
              const FileInfo& item = (*results)[index];
              ui::setText(row.icon, iconOf(item.isFolder ? FileKind::Folder : kindOfFile(item.path)));
              ui::setText(row.title, paths::name(item.path));
              ui::setDetail(row, paths::parent(item.path));
              ui::setText(row.trailing, "");
            },
            [this](size_t index) {
              // The browser below reacts once this page has gone.
              system().loop.post([chosen = whenChosen, item = (*results)[index]] { chosen(item); });
              back();
            });
        list->setCount(results->size());
        if (results->size() >= mostResults) system().shell.toast("Showing the first " + std::to_string(mostResults));
      });
}

void FilePropertiesPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  struct Details {
    FileInfo info;
    FileError error = FileError::None;
    FolderTotals totals;
    VolumeSpace space;
  };
  const auto details = std::make_shared<Details>();
  FileService& files = system().files;
  lv_obj_t* busy = ui::busySpinner(list);
  inBackground(
      system().fileJobs,
      [&files, details, stop = cancelled, path = path] {
        details->error = files.info(path, details->info);
        if (details->info.isFolder) files.totals(path, details->totals, stop.get());
        details->space = files.spaceOf(path);
      },
      [this, list, busy, details] {
        lv_obj_delete(busy);
        if (details->error != FileError::None) {
          ui::emptyState(list, icons::warning, "Not available", describe(details->error));
          return;
        }
        const FileInfo& info = details->info;
        const auto addText = [list](const char* caption, const std::string& value) {
          lv_obj_t* card = ui::card(list);
          ui::label(card, caption, fonts::caption, colors::muted);
          ui::paragraph(card, value, fonts::body, colors::text);
        };
        const std::string extension = paths::extension(path);
        addText("Name", paths::name(path));
        addText("In", paths::parent(path));
        addText("Type", info.isFolder ? "Folder" : extension.empty() ? "File without a type" : "." + extension + " file");
        if (info.isFolder) {
          const uint32_t inside = std::max<uint32_t>(details->totals.folders, 1) - 1;  // Without the folder itself.
          addText("Contents", counted(details->totals.files, "file", "files") + ", " + counted(inside, "folder", "folders") + ", " + formatBytes(details->totals.bytes));
        } else {
          addText("Size", formatBytes(info.size) + " (" + std::to_string(info.size) + " bytes)");
        }
        if (info.modifiedUtc > 0) {
          const CivilTime changed = system().time.localAt(info.modifiedUtc);
          addText("Changed", system().time.formatDate(changed) + " at " + system().time.formatTime(changed));
        }
        if (details->space.totalBytes > 0) {
          addText("Storage", describeSpace(details->space));
        }
      });
}

}  // namespace cyborg
