#pragma once

#include <functional>
#include <string>

#include "../../core/App.h"
#include "../../ui/Widgets.h"

namespace cyborg {

// Asks for a folder and a name, for any application that writes files. Asks before replacing a file.
class SaveAsPage : public Page {
 public:
  SaveAsPage(std::string startFolder, std::string fileName, std::function<void(const std::string& path)> chosen)
      : folder(std::move(startFolder)), name(std::move(fileName)), whenChosen(std::move(chosen)) {}
  // Without a name, asks for a folder only.
  SaveAsPage(std::string startFolder, std::function<void(const std::string& folder)> chosen)
      : SaveAsPage(std::move(startFolder), "", std::move(chosen)) {}
  std::string title() const override { return name.empty() ? "Folder" : "Save as"; }
  void build() override;

 private:
  void submit();
  void finish(const std::string& path);
  void showFolders();
  void loadFolders();
  void createFolder();

  std::string folder;
  std::string name;
  std::function<void(const std::string&)> whenChosen;
  ui::ListRow nameRow;
  ui::ListRow folderRow;
  lv_obj_t* folders = nullptr;
};

}  // namespace cyborg
