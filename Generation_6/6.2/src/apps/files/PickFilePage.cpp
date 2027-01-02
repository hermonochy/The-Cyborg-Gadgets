#include "PickFilePage.h"

#include "../../AppKit.h"

namespace cyborg {

void PickFilePage::build() {
  list = std::make_unique<ui::VirtualList>(
      content(),
      [this](const ui::ListRow& row, size_t index) {
        const DirectoryListing::Entry& entry = (*listing)[index];
        const std::string name = listing->nameOf(index);
        ui::setText(row.icon, iconOf(entry.isFolder ? FileKind::Folder : kindOfFile(name)));
        ui::setText(row.title, name);
        ui::setDetail(row, entry.isFolder ? "" : formatBytes(entry.size));
        ui::setText(row.trailing, entry.isFolder ? icons::chevronRight : "");
      },
      [this](size_t index) { tap(index); });
  load();
}

void PickFilePage::load() {
  if (message) lv_obj_delete(message);
  message = nullptr;
  listing = std::make_shared<DirectoryListing>();
  list->setCount(0);
  if (folder.empty()) {
    setTitle("Choose a file");
    for (const StorageVolume& volume : system().files.volumes()) listing->add(volume.name, true, 0, 0);
    return list->setCount(listing->size());
  }
  setTitle(system().files.volumeOf(folder)->root == folder ? system().files.volumeOf(folder)->name : paths::name(folder));
  const auto loaded = std::make_shared<DirectoryListing>();
  inBackground(system().fileJobs, [&files = system().files, loaded, wanted = folder] {
    if (files.list(wanted, *loaded) == FileError::None) loaded->sort(SortOrder::Name, false);
  }, [this, loaded, wanted = folder] {
    if (wanted != folder) return;
    listing = loaded;
    list->setCount(listing->size());
    if (listing->size() == 0) message = ui::emptyState(content(), icons::folder, "Nothing here", "");
  });
}

void PickFilePage::tap(size_t index) {
  if (index >= listing->size()) return;
  const std::string name = listing->nameOf(index);
  if (folder.empty()) {
    for (const StorageVolume& volume : system().files.volumes()) {
      if (volume.name == name) folder = volume.root;
    }
    return load();
  }
  const std::string path = paths::join(folder, name);
  if ((*listing)[index].isFolder) {
    folder = path;
    return load();
  }
  isDone = true;
  back();
  system().loop.post([done = whenChosen, path] { done(path); });  // After this page has gone.
}

bool PickFilePage::onBack() {
  if (folder.empty() || isDone) return false;
  const StorageVolume* volume = system().files.volumeOf(folder);
  folder = !volume || volume->root == folder ? "" : paths::parent(folder);
  if (folder.empty() && system().files.volumes().size() < 2) return false;
  load();
  return true;
}

}  // namespace cyborg
