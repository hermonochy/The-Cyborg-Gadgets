#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../core/Rtos.h"
#include "../../services/FileService.h"
#include "../../services/PowerService.h"
#include "../../ui/Dialogs.h"

namespace cyborg {

class System;

// Copies, moves or deletes on the file task while a dialog shows progress, asks about conflicts and offers to cancel.
// Destroying it cancels what is still running.
class FileOperation {
 public:
  using Done = std::function<void(FileError)>;

  FileOperation(System& owner, FileAction action, std::vector<std::string> sources, std::string destination, Done whenDone);
  ~FileOperation();
  FileOperation(const FileOperation&) = delete;
  FileOperation& operator=(const FileOperation&) = delete;

 private:
  struct Shared;

  void update();
  static void askAboutConflict(const std::shared_ptr<Shared>& shared, const std::string& path);

  System& system;
  std::shared_ptr<Shared> shared;
  std::unique_ptr<ui::dialogs::Progress> dialog;
  lv_timer_t* timer;
  PowerService::KeepAwake awake;
};

}  // namespace cyborg
