#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "../../core/App.h"
#include "../../services/FileTypes.h"
#include "../../ui/Widgets.h"

namespace cyborg {

// Lists every file of one kind, wherever it is stored. Shown when a player is opened without a file.
class LibraryPage : public Page {
 public:
  LibraryPage(const char* pageTitle, FileKind wantedKind, const char* const* fileExtensions, std::function<void(const std::string&)> chosen)
      : name(pageTitle), kind(wantedKind), extensions(fileExtensions), whenChosen(std::move(chosen)) {}
  ~LibraryPage() override { *cancelled = true; }
  std::string title() const override { return name; }
  void build() override;
  void onEvent(const Event& event) override;

 private:
  void search();

  const char* name;
  FileKind kind;
  const char* const* extensions;  // Ends with nullptr.
  std::function<void(const std::string&)> whenChosen;
  std::shared_ptr<std::vector<FileInfo>> found = std::make_shared<std::vector<FileInfo>>();
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  std::unique_ptr<ui::VirtualList> list;
  lv_obj_t* status = nullptr;
};

}  // namespace cyborg
