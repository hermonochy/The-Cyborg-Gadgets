#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../../AppKit.h"
#include "../../scripting/ScriptService.h"
#include "ConsoleView.h"

namespace cyborg {

// Runs a script and shows what it draws and prints.
class RunPage : public Page, private ScriptStage {
 public:
  // Without a press on "Run" before, it asks first unless this very version of the script has been run already.
  explicit RunPage(std::string scriptPath, bool wasAsked = true) : path(std::move(scriptPath)), isApproved(wasAsked) {}
  ~RunPage() override;
  std::string title() const override { return "Script"; }
  bool isFullscreen() const override { return true; }  // Has a header of its own, which a script can do without.
  void build() override;
  void onShow() override;
  void onTurn() override;
  void onEvent(const Event& event) override;

 private:
  void run();
  void launch(std::string source);
  void began(ScriptSession* started);
  void update();
  void arrange();
  void showConsole(bool isWanted);
  void showMenu();
  void editScript(int line);

  // ScriptStage
  lv_obj_t* panel() override;
  void showPicture(const lv_image_dsc_t* image) override;
  void refreshPicture() override;
  void setTitle(const std::string& text) override;
  void setFullscreen(bool isFull) override;
  void setOrientation(OrientationLock lock) override;
  int width() const override;
  int height() const override;
  void leave() override;

  std::string path;
  bool isApproved;
  ScriptSession* session = nullptr;  // The one this page has started, while the service still has it.
  std::unique_ptr<ConsoleView> console;
  lv_obj_t *header = nullptr, *caption = nullptr, *consoleButton = nullptr, *runButton = nullptr;
  lv_obj_t *stageBox = nullptr, *picture = nullptr, *widgets = nullptr, *resultBar = nullptr, *resultText = nullptr;
  bool isFull = false;
  bool showsConsole = true, hasChosenView = false;
  bool isStarting = false, isOver = false;
  uint32_t runs = 0;
};

// Python, one line at a time.
class ShellPage : public Page {
 public:
  ~ShellPage() override;
  std::string title() const override { return "Python"; }
  void build() override;
  void onTurn() override { arrange(); }
  void onEvent(const Event& event) override;

 private:
  void startShell();
  void submit();
  void update();
  void arrange();
  void recall(int step);
  void showMenu();

  ScriptSession* session = nullptr;
  std::unique_ptr<ConsoleView> console;
  lv_obj_t *field = nullptr, *prompt = nullptr, *keys = nullptr, *entry = nullptr, *stopButton = nullptr;
  std::string pending;                // Lines of a block that is not complete yet.
  size_t historyPlace = 0;
};

}  // namespace cyborg
