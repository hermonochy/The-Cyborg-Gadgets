#include "SaveAsPage.h"

#include "../../AppKit.h"
#include "../../services/DirectoryListing.h"

namespace cyborg {

void SaveAsPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  const bool wantsName = !name.empty();
  if (wantsName) nameRow = ui::listRow(list, icons::edit, "Name", name, [this] {
    ui::dialogs::TextOptions options;
    options.initial = name;
    options.longest = 100;
    ui::dialogs::enterText("Name", options, [this](const std::string& entered) {
      if (entered.empty()) return;
      name = entered;
      ui::setDetail(nameRow, name);
    });
  });
  lv_obj_set_width(ui::button(list, wantsName ? "Save here" : "Use this folder", ui::ButtonLook::Primary, [this] { submit(); }, wantsName ? icons::save : icons::check), LV_PCT(100));
  addAction(icons::folderPlus, [this] { createFolder(); });
  folderRow = ui::listRow(list, icons::folderUp, "Folder", folder, [this] {
    const StorageVolume* volume = system().files.volumeOf(folder);
    folder = !volume || volume->root == folder ? "" : paths::parent(folder);
    showFolders();
  });
  folders = ui::column(list);
  showFolders();
}

void SaveAsPage::showFolders() {
  ui::setDetail(folderRow, folder.empty() ? "Choose a storage" : folder);
  lv_obj_clean(folders);
  if (folder.empty()) {
    for (const StorageVolume& volume : system().files.volumes()) {
      ui::listRow(folders, volume.isRemovable ? icons::sdCard : icons::database, volume.name, "", [this, root = volume.root] {
        folder = root;
        system().loop.post(whileAlive([this] { showFolders(); }));
      });
    }
    return;
  }
  loadFolders();
}

void SaveAsPage::loadFolders() {
  const auto listing = std::make_shared<DirectoryListing>();
  FileService& files = system().files;
  inBackground(
      system().fileJobs,
      [&files, listing, folder = folder] {
        files.list(folder, *listing);
        listing->sort(SortOrder::Name, false);
      },
      [this, listing, shownFolder = folder] {
        if (shownFolder != folder) return;
        for (size_t index = 0; index < listing->size() && (*listing)[index].isFolder && index < 60; ++index) {
          ui::listRow(folders, icons::folder, listing->nameOf(index), "", [this, path = paths::join(folder, listing->nameOf(index))] {
            folder = path;
            system().loop.post(whileAlive([this] { showFolders(); }));
          });
        }
      });
}

void SaveAsPage::createFolder() {
  if (folder.empty()) return;
  ui::dialogs::TextOptions options;
  options.longest = 60;
  ui::dialogs::enterText("New folder", options, [this](const std::string& entered) {
    if (entered.empty()) return;
    const FileError error = system().files.createFolder(folder, entered);
    if (error != FileError::None) return ui::dialogs::message("Not created", describe(error));
    folder = paths::join(folder, entered);
    showFolders();
  });
}

void SaveAsPage::submit() {
  const FileError invalid = name.empty() ? FileError::None : paths::validateName(name);
  if (folder.empty() || invalid != FileError::None) {
    ui::dialogs::message("Not yet", folder.empty() ? "Choose a storage first." : describe(invalid));
    return;
  }
  if (name.empty()) return finish(folder);
  const std::string target = paths::join(folder, name);
  if (!system().files.exists(target)) return finish(target);
  ui::dialogs::confirm("Replace it?", name + " already exists in this folder.", "Replace", true, [this, target] { finish(target); });
}

void SaveAsPage::finish(const std::string& path) {
  // The page below continues once this one has gone.
  system().loop.post([chosen = whenChosen, path] { chosen(path); });
  back();
}

}  // namespace cyborg
