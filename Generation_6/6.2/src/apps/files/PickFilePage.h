#pragma once

#include <functional>
#include <memory>
#include <string>

#include "../../core/App.h"
#include "../../services/DirectoryListing.h"
#include "../../ui/Widgets.h"

namespace cyborg {

// Lets the user choose one file, for any application that needs one.
class PickFilePage : public Page {
 public:
  PickFilePage(std::string startFolder, std::function<void(const std::string& path)> chosen) : folder(std::move(startFolder)), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "Choose a file"; }
  void build() override;
  bool onBack() override;

 private:
  void load();
  void tap(size_t index);

  std::string folder;  // Empty for the list of volumes.
  std::function<void(const std::string&)> whenChosen;
  std::shared_ptr<DirectoryListing> listing;
  std::unique_ptr<ui::VirtualList> list;
  lv_obj_t* message = nullptr;
  bool isDone = false;
};

}  // namespace cyborg
