#include "LibraryPage.h"

#include <algorithm>

#include "../../AppKit.h"

namespace cyborg {

namespace {

constexpr size_t mostFiles = 500;

}  // namespace

void LibraryPage::build() {
  addAction(icons::folder, [this] { system().apps.openOnTop("files"); });
  addAction(icons::refresh, [this] { search(); });
  list = std::make_unique<ui::VirtualList>(
      content(),
      [this](const ui::ListRow& row, size_t index) {
        const FileInfo& item = (*found)[index];
        ui::setText(row.icon, iconOf(kind));
        ui::setText(row.title, paths::stem(item.path));
        ui::setDetail(row, paths::parent(item.path) + ", " + formatBytes(item.size));
        ui::setText(row.trailing, "");
      },
      [this](size_t index) { whenChosen((*found)[index].path); });
  search();
}

void LibraryPage::onEvent(const Event& event) {
  if (event.type == EventType::StorageChanged) search();
}

void LibraryPage::search() {
  *cancelled = true;
  cancelled = std::make_shared<std::atomic<bool>>(false);
  if (status) lv_obj_delete(status);
  status = ui::busySpinner(content());
  lv_obj_align(status, LV_ALIGN_CENTER, 0, -40);
  const auto results = std::make_shared<std::vector<FileInfo>>();
  std::vector<std::string> roots;
  for (const StorageVolume& volume : system().files.volumes()) roots.push_back(volume.root);
  FileService& files = system().files;
  inBackground(
      system().fileJobs,
      [&files, results, roots, stop = cancelled, extensions = extensions] {
        for (const std::string& root : roots) {
          for (const char* const* extension = extensions; *extension; ++extension) {
            files.search(root, "." + std::string(*extension), *results, mostFiles, stop.get());
          }
        }
        // The search looks anywhere in a name; only the ending counts here.
        results->erase(std::remove_if(results->begin(), results->end(), [extensions](const FileInfo& item) {
          const std::string ending = paths::extension(item.path);
          const char* const* extension = extensions;
          while (*extension && ending != *extension) ++extension;
          return item.isFolder || !*extension;
        }), results->end());
        std::sort(results->begin(), results->end(), [](const FileInfo& a, const FileInfo& b) { return a.path < b.path; });
      },
      [this, results, stop = cancelled] {
        if (*stop) return;
        lv_obj_delete(status);
        status = nullptr;
        found = results;
        list->setCount(found->size());
        if (!found->empty()) return;
        std::string formats;
        for (const char* const* extension = extensions; *extension; ++extension) formats += (formats.empty() ? "" : ", ") + std::string(*extension);
        status = ui::emptyState(content(), iconOf(kind), "Nothing here yet", "Copy files to the SD card. Supported: " + formats + ".");
      });
}

}  // namespace cyborg
