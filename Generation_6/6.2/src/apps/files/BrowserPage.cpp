#include <algorithm>

#include "../../AppKit.h"
#include "FilePages.h"

namespace cyborg {

namespace {

constexpr int pathHeight = 26;

}  // namespace

BrowserPage::~BrowserPage() {
  if (cancelled) *cancelled = true;
}

std::string BrowserPage::title() const {
  if (state.folder.empty()) return "Files";
  const StorageVolume* volume = System::instance().files.volumeOf(state.folder);
  return volume && volume->root == state.folder ? volume->name : paths::name(state.folder);
}

void BrowserPage::build() {
  normalActions = {addAction(icons::search,
                             [this] {
                               ui::dialogs::enterText("Search here", {}, [this](const std::string& text) {
                                 if (text.empty()) return;
                                 app().show<FileSearchPage>(state.folder, text, [this](const FileInfo& found) {
                                   openFolder(found.isFolder ? found.path : paths::parent(found.path));
                                   if (!found.isFolder) openPath(found.path);
                                 });
                               });
                             }),
                   addAction(icons::more, [this] { showFolderMenu(); })};
  selectionActions = {addAction(icons::selectAll,
                                [this] {
                                  const bool all = selected.size() == listing->size();
                                  selected.clear();
                                  for (size_t index = 0; !all && index < listing->size(); ++index) selected.insert(listing->nameOf(index));
                                  updateHeader();
                                  list->refresh();
                                }),
                      addAction(icons::more, [this] {
                        if (selected.empty()) return system().shell.toast("Nothing is selected");
                        ui::dialogs::choose(counted(selected.size(), "item", "items"),
                                            {{icons::copy, "Copy", [this] { putOnClipboard(selectedPaths(), false); }},
                                             {icons::cut, "Cut", [this] { putOnClipboard(selectedPaths(), true); }},
                                             {icons::trash, "Delete", [this] { confirmDelete(selectedPaths()); }, true}});
                      })};
  pathLabel = ui::label(content(), "", fonts::caption, colors::muted);
  lv_obj_set_pos(pathLabel, layout::margin + 6, 0);
  lv_obj_set_width(pathLabel, LV_PCT(89));
  lv_label_set_long_mode(pathLabel, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_height(pathLabel, lv_font_get_line_height(fonts::caption));
  lv_obj_t* body = ui::box(content());
  lv_obj_set_pos(body, 0, pathHeight);
  ui::fit(body, [body] { lv_obj_set_size(body, layout::width, layout::height - layout::contentTop - pathHeight); });
  list = std::make_unique<ui::VirtualList>(
      body, [this](const ui::ListRow& row, size_t index) { fillRow(row, index); }, [this](size_t index) { tap(index); },
      [this](size_t index) { showContextMenu(index); });
  updateHeader();
}

void BrowserPage::onShow() { reload(); }

void BrowserPage::onEvent(const Event& event) {
  if (event.type == EventType::FilesChanged && !operation) {
    rememberScroll();
    reload();
  }
  if (event.type == EventType::StorageChanged) {
    if (!state.folder.empty() && !system().files.isAvailable(state.folder)) {
      system().shell.toast("The card was removed");
      setSelecting(false);
      state.folder.clear();
    }
    reload();
  }
}

bool BrowserPage::onBack() {
  if (isSelecting) {
    setSelecting(false);
    return true;
  }
  if (state.folder.empty()) return false;
  const StorageVolume* volume = system().files.volumeOf(state.folder);
  openFolder(!volume || volume->root == state.folder ? "" : paths::parent(state.folder));
  return true;
}

// ---- Listing ----

void BrowserPage::rememberScroll() {
  state.scroll = list->scrollPosition();
  scrollPositions[state.folder] = state.scroll;
}

void BrowserPage::openFolder(const std::string& path) {
  rememberScroll();
  if (isSelecting) setSelecting(false);
  state.folder = path;
  const auto known = scrollPositions.find(path);
  state.scroll = known == scrollPositions.end() ? 0 : known->second;
  reload();
}

void BrowserPage::reload() {
  if (cancelled) *cancelled = true;
  cancelled = std::make_shared<std::atomic<bool>>(false);
  updateHeader();
  const auto loaded = std::make_shared<DirectoryListing>();
  if (state.folder.empty()) {
    for (const StorageVolume& volume : system().files.volumes()) loaded->add(volume.root.c_str(), true, 0, 0);
    listing = loaded;
    showListing(FileError::None);
    measureVolumes();
    return;
  }
  const auto error = std::make_shared<FileError>(FileError::None);
  FileService& files = system().files;
  inBackground(
      system().fileJobs,
      [&files, loaded, error, stop = cancelled, folder = state.folder, order = state.order, descending = state.descending] {
        *error = files.list(folder, *loaded, stop.get());
        if (*error == FileError::None) loaded->sort(order, descending);
      },
      [this, loaded, error, stop = cancelled] {
        if (*stop) return;  // Another folder has been opened since.
        listing = loaded;
        showListing(*error);
      });
}

void BrowserPage::measureVolumes() {
  // Slow on large cards, so the list appears first and the numbers follow.
  const auto measured = std::make_shared<std::map<std::string, VolumeSpace>>();
  for (const StorageVolume& volume : system().files.volumes()) (*measured)[volume.root] = {};
  FileService& files = system().files;
  inBackground(
      system().fileJobs,
      [&files, measured] {
        for (auto& [root, space] : *measured) space = files.spaceOf(root);
      },
      [this, measured] {
        spaces = std::move(*measured);
        list->refresh();
      });
}

void BrowserPage::showListing(FileError error) {
  if (message) lv_obj_delete(message);
  message = nullptr;
  if (error != FileError::None) {
    message = ui::emptyState(content(), icons::warning, "Cannot open this folder", describe(error));
  } else if (listing->size() == 0) {
    message = ui::emptyState(content(), icons::folder, "Empty folder", "Use the menu to add files or folders.");
  } else if (listing->isFull()) {
    system().shell.toast("Only the first " + std::to_string(DirectoryListing::maximumEntries) + " entries are shown");
  }
  list->setCount(listing->size());
  list->setScrollPosition(state.scroll);
  updateHeader();
}

void BrowserPage::fillRow(const ui::ListRow& row, size_t index) {
  const DirectoryListing::Entry& entry = (*listing)[index];
  const std::string name = listing->nameOf(index);
  if (state.folder.empty()) {
    const StorageVolume* volume = system().files.volumeOf(name);
    ui::setText(row.icon, volume && volume->isRemovable ? icons::sdCard : icons::database);
    ui::setText(row.title, volume ? volume->name : name);
    const auto space = spaces.find(name);
    ui::setDetail(row, space != spaces.end() && space->second.totalBytes > 0 ? describeSpace(space->second)
                       : volume && volume->isRemovable                       ? "Removable card"
                                                                             : "Built into the watch");
    ui::setText(row.trailing, icons::chevronRight);
    return;
  }
  const bool isSelected = selected.count(name) != 0;
  ui::setText(row.icon, isSelecting ? isSelected ? icons::checked : icons::unchecked : iconOf(entry.isFolder ? FileKind::Folder : kindOfFile(name)));
  ui::setText(row.title, name);
  const std::string date = entry.modifiedUtc > 0 ? system().time.formatDate(system().time.localAt(entry.modifiedUtc)) : "";
  ui::setDetail(row, entry.isFolder ? "Folder" + (date.empty() ? "" : ", " + date) : formatBytes(entry.size) + (date.empty() ? "" : ", " + date));
  ui::setText(row.trailing, entry.isFolder && !isSelecting ? icons::chevronRight : "");
  const bool isWaitingToMove = state.clipboard.isCut && std::count(state.clipboard.paths.begin(), state.clipboard.paths.end(), pathAt(index)) > 0;
  lv_obj_set_style_opa(row.root, isWaitingToMove ? LV_OPA_50 : LV_OPA_COVER, 0);
}

void BrowserPage::updateHeader() {
  setTitle(isSelecting ? std::to_string(selected.size()) + " selected" : title());
  const bool isVolumeList = state.folder.empty();
  for (lv_obj_t* action : normalActions) lv_obj_set_flag(action, LV_OBJ_FLAG_HIDDEN, isSelecting || isVolumeList);
  for (lv_obj_t* action : selectionActions) lv_obj_set_flag(action, LV_OBJ_FLAG_HIDDEN, !isSelecting);
  std::string where = isVolumeList ? "Choose a storage" : state.folder;
  if (!isVolumeList && listing->size() > 0) where += "  (" + std::to_string(listing->size()) + ")";
  ui::setText(pathLabel, where);
}

// ---- Opening ----

void BrowserPage::tap(size_t index) {
  if (index >= listing->size()) return;
  const std::string name = listing->nameOf(index);
  if (isSelecting) {
    if (selected.erase(name) == 0) selected.insert(name);
    updateHeader();
    list->refresh();
  } else if (state.folder.empty()) {
    openFolder(name);
  } else if ((*listing)[index].isFolder) {
    openFolder(pathAt(index));
  } else {
    openPath(pathAt(index));
  }
}

void BrowserPage::openPath(const std::string& path) {
  if (system().apps.openFile(path)) return;
  const std::string extension = paths::extension(path);
  ui::dialogs::choose("Cannot open this file",
                      {{icons::fileText, "Open as text", [this, path] {
                          LaunchArguments arguments;
                          arguments.path = path;
                          system().apps.openOnTop("notepad", arguments);
                        }},
                       {icons::info, "Properties", [this, path] { app().show<FilePropertiesPage>(path); }}},
                      {extension.empty() ? "It has no file type." : "No application opens ." + extension + " files."});
}

// ---- Menus ----

void BrowserPage::showContextMenu(size_t index) {
  if (index >= listing->size() || state.folder.empty() || isSelecting) return;
  const std::string name = listing->nameOf(index), path = pathAt(index);
  const bool isFolder = (*listing)[index].isFolder;
  std::vector<ui::dialogs::Choice> choices = {
      {icons::selectAll, "Select", [this, name] {
         setSelecting(true);
         selected.insert(name);
         updateHeader();
         list->refresh();
       }},
      {icons::copy, "Copy", [this, path] { putOnClipboard({path}, false); }},
      {icons::cut, "Cut", [this, path] { putOnClipboard({path}, true); }},
      {icons::edit, "Rename", [this, path, name] {
         enterName("New name", name, [path](FileService& files, const std::string& entered) { return files.rename(path, entered); });
       }},
      {icons::info, "Properties", [this, path] { app().show<FilePropertiesPage>(path); }}};
  if (const char* editor = isFolder ? nullptr : FileAssociations::instance().editorFor(path)) {
    choices.insert(choices.begin(), {icons::brush, "Edit", [this, path, editor] {
                                       LaunchArguments arguments;
                                       arguments.path = path;
                                       system().apps.openOnTop(editor, arguments);
                                     }});
  }
  if (!isFolder && system().mail.hasAccount()) {
    choices.push_back({icons::send, "Send by mail", [this, path] { system().apps.openOnTop("mail", {"", "attach:" + path}); }});
  }
  if (!isFolder && paths::extension(name) == "py") {
    choices.insert(choices.begin(), {icons::play, "Run", [this, path] {
                                       LaunchArguments arguments;
                                       arguments.path = path;
                                       arguments.text = "run";
                                       system().apps.openOnTop("scripts", arguments);
                                     }});
  }
  if (!isFolder && kindOfFile(name) != FileKind::Text) {
    choices.push_back({icons::fileText, "Open as text", [this, path] {
                         LaunchArguments arguments;
                         arguments.path = path;
                         system().apps.openOnTop("notepad", arguments);
                       }});
  }
  choices.push_back({icons::trash, "Delete", [this, path] { confirmDelete({path}); }, true});
  ui::dialogs::choose(name, std::move(choices));
}

void BrowserPage::showFolderMenu() {
  std::vector<ui::dialogs::Choice> choices;
  if (!state.clipboard.paths.empty()) {
    choices.push_back({icons::paste, (state.clipboard.isCut ? "Move here: " : "Paste: ") + counted(state.clipboard.paths.size(), "item", "items"), [this] { paste(); }});
  }
  const StorageVolume* volume = system().files.volumeOf(state.folder);
  if (volume && volume->root != state.folder) choices.push_back({icons::home, "Top folder", [this, root = volume->root] { openFolder(root); }});
  choices.push_back({icons::folderPlus, "New folder", [this] {
                       enterName("New folder", "", [folder = state.folder](FileService& files, const std::string& name) { return files.createFolder(folder, name); });
                     }});
  choices.push_back({icons::filePlus, "New text file", [this] {
                       enterName("New text file", "Note.txt", [folder = state.folder](FileService& files, const std::string& name) { return files.createFile(folder, name); });
                     }});
  choices.push_back({icons::selectAll, "Select several", [this] { setSelecting(true); }});
  choices.push_back({icons::sort, "Sort", [this] { showSortMenu(); }});
  choices.push_back({icons::refresh, "Refresh", [this] { reload(); }});
  choices.push_back({icons::info, "Properties", [this] { app().show<FilePropertiesPage>(state.folder); }});
  ui::dialogs::choose(title(), std::move(choices));
}

void BrowserPage::showSortMenu() {
  static const std::vector<std::string> names = {"Name, A to Z", "Name, Z to A", "Smallest first", "Largest first", "Type", "Type, reversed", "Oldest first", "Newest first"};
  ui::dialogs::pick("Sort by", names, static_cast<int>(state.order) * 2 + state.descending, [this](int index) {
    state.order = static_cast<SortOrder>(index / 2);
    state.descending = index % 2 == 1;
    list->setScrollPosition(0);
    state.scroll = 0;
    reload();
  });
}

// ---- Changing files ----

void BrowserPage::setSelecting(bool selecting) {
  isSelecting = selecting;
  selected.clear();
  updateHeader();
  list->refresh();
}

std::vector<std::string> BrowserPage::selectedPaths() const {
  std::vector<std::string> result;
  for (const std::string& name : selected) result.push_back(paths::join(state.folder, name));
  return result;
}

void BrowserPage::putOnClipboard(std::vector<std::string> paths, bool isCut) {
  system().shell.toast(counted(paths.size(), "item", "items") + (isCut ? " to move" : " copied") + ". Use Paste in the menu.");
  state.clipboard = {std::move(paths), isCut};
  setSelecting(false);
}

void BrowserPage::paste() {
  startOperation(state.clipboard.isCut ? FileAction::Move : FileAction::Copy, state.clipboard.paths, state.folder);
  if (state.clipboard.isCut) state.clipboard = {};
}

void BrowserPage::confirmDelete(std::vector<std::string> paths) {
  // Counts first, so that nobody deletes a full folder by mistake.
  const auto totals = std::make_shared<FolderTotals>();
  const auto target = std::make_shared<std::vector<std::string>>(std::move(paths));
  const auto holdsFolder = std::make_shared<bool>(false);
  FileService& files = system().files;
  inBackground(
      system().fileJobs,
      [&files, totals, target, holdsFolder] {
        for (const std::string& path : *target) {
          FileInfo info;
          files.totals(path, *totals);
          if (files.info(path, info) == FileError::None && info.isFolder) *holdsFolder = true;
        }
      },
      [this, totals, target, holdsFolder] {
        const std::string subject = target->size() == 1 ? paths::name(target->front()) : counted(target->size(), "item", "items");
        std::string text = "This cannot be undone.";
        if (*holdsFolder) text = "With everything inside: " + counted(totals->files, "file", "files") + ", " + formatBytes(totals->bytes) + ". " + text;
        ui::dialogs::confirm("Delete " + subject + "?", text, *holdsFolder ? "Delete everything" : "Delete", true,
                             [this, target] { startOperation(FileAction::Delete, *target, ""); });
      });
}

void BrowserPage::startOperation(FileAction action, std::vector<std::string> sources, const std::string& destination) {
  if (operation) return;
  setSelecting(false);
  operation = std::make_unique<FileOperation>(system(), action, std::move(sources), destination, [this](FileError error) {
    operation.reset();
    rememberScroll();
    if (error == FileError::Cancelled) {
      system().shell.toast("Cancelled");
    } else if (error != FileError::None) {
      ui::dialogs::message("Not everything worked", describe(error));
    }
    reload();
  });
}

void BrowserPage::enterName(const std::string& caption, const std::string& initial, std::function<FileError(FileService&, const std::string&)> apply) {
  ui::dialogs::TextOptions options;
  options.initial = initial;
  options.longest = 100;
  ui::dialogs::enterText(caption, options, [this, apply = std::move(apply)](const std::string& name) {
    const auto error = std::make_shared<FileError>(FileError::None);
    FileService& files = system().files;
    inBackground(system().fileJobs, [&files, apply, name, error] { *error = apply(files, name); }, [this, error] {
      if (*error != FileError::None) ui::dialogs::message("That did not work", describe(*error));
      reload();
    });
  });
}

}  // namespace cyborg
