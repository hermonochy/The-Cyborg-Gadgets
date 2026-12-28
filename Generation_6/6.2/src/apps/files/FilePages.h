#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "../../core/App.h"
#include "../../services/DirectoryListing.h"
#include "../../services/FileService.h"
#include "../../ui/Widgets.h"
#include "FileOperation.h"

namespace cyborg {

struct FileClipboard {
  std::vector<std::string> paths;
  bool isCut = false;
};

struct BrowserState {
  std::string folder;  // Empty for the list of volumes.
  SortOrder order = SortOrder::Name;
  bool descending = false;
  int scroll = 0;
  FileClipboard clipboard;
};

class BrowserPage : public Page {
 public:
  explicit BrowserPage(BrowserState& shared) : state(shared) {}
  ~BrowserPage() override;
  std::string title() const override;
  void build() override;
  void onShow() override;
  void onHide() override { rememberScroll(); }
  void onEvent(const Event& event) override;
  bool onBack() override;

  void openFolder(const std::string& path);

 private:
  std::string pathAt(size_t index) const { return paths::join(state.folder, listing->nameOf(index)); }
  void rememberScroll();
  void reload();
  void showListing(FileError error);
  void measureVolumes();
  void fillRow(const ui::ListRow& row, size_t index);
  void updateHeader();
  void tap(size_t index);
  void showContextMenu(size_t index);
  void showFolderMenu();
  void showSortMenu();
  void openPath(const std::string& path);

  void setSelecting(bool selecting);
  std::vector<std::string> selectedPaths() const;
  void putOnClipboard(std::vector<std::string> paths, bool isCut);
  void paste();
  void confirmDelete(std::vector<std::string> paths);
  void startOperation(FileAction action, std::vector<std::string> sources, const std::string& destination);
  void enterName(const std::string& caption, const std::string& initial, std::function<FileError(FileService&, const std::string&)> apply);

  BrowserState& state;
  std::shared_ptr<DirectoryListing> listing = std::make_shared<DirectoryListing>();
  std::shared_ptr<std::atomic<bool>> cancelled;
  std::map<std::string, int> scrollPositions;  // Where each folder on the way was left.
  std::map<std::string, VolumeSpace> spaces;   // By volume root.
  std::set<std::string> selected;              // Names in the current folder.
  bool isSelecting = false;
  std::unique_ptr<ui::VirtualList> list;
  std::unique_ptr<FileOperation> operation;
  lv_obj_t* pathLabel = nullptr;
  lv_obj_t* message = nullptr;
  std::vector<lv_obj_t*> normalActions;
  std::vector<lv_obj_t*> selectionActions;
};

class FileSearchPage : public Page {
 public:
  FileSearchPage(std::string startFolder, std::string searchText, std::function<void(const FileInfo&)> chosen)
      : folder(std::move(startFolder)), text(std::move(searchText)), whenChosen(std::move(chosen)) {}
  ~FileSearchPage() override { *cancelled = true; }
  std::string title() const override { return text; }
  void build() override;

 private:
  std::string folder;
  std::string text;
  std::function<void(const FileInfo&)> whenChosen;
  std::shared_ptr<std::vector<FileInfo>> results = std::make_shared<std::vector<FileInfo>>();
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  std::unique_ptr<ui::VirtualList> list;
};

class FilePropertiesPage : public Page {
 public:
  explicit FilePropertiesPage(std::string filePath) : path(std::move(filePath)) {}
  ~FilePropertiesPage() override { *cancelled = true; }
  std::string title() const override { return "Properties"; }
  void build() override;

 private:
  std::string path;
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
};

}  // namespace cyborg
