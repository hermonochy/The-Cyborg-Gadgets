#pragma once

#include <memory>
#include <string>
#include <vector>

#include "../services/JsonStore.h"
#include "App.h"

namespace cyborg {

// Opens, stacks and closes applications. An application opened from another one returns to it when closed;
// going home closes everything after saving its state.
class AppManager {
 public:
  explicit AppManager(System& owner) : system(owner) {}

  void begin();

  void open(const std::string& id, const LaunchArguments& arguments = {});       // From the launcher.
  void openOnTop(const std::string& id, const LaunchArguments& arguments = {});  // Returns to the current application.
  bool openFile(const std::string& path);  // With the associated application. False when there is none.
  void back();
  void home();
  void closeTop();

  bool isHome() const { return running.empty(); }
  App* current() const { return running.empty() ? nullptr : running.back().app.get(); }
  const char* currentId() const { return running.empty() ? "" : running.back().descriptor->id; }
  const std::vector<const AppDescriptor*>& recent() const { return recents; }  // Latest first.

  void saveSession();     // Before deep sleep and restarts.
  void restoreSession();  // Reopens what was in use.
  void forgetStates();
  void forgetRecent();    // States as well.

 private:
  struct Running {
    const AppDescriptor* descriptor;
    std::unique_ptr<App> app;
    lv_obj_t* screen;
  };

  void launch(const AppDescriptor& descriptor, const LaunchArguments& arguments);
  void close(Running& entry);
  void closeAll();
  void saveStateOf(const Running& entry);

  System& system;
  EventBus::Subscription subscription;
  std::vector<Running> running;
  std::vector<const AppDescriptor*> recents;
  JsonDocument states{LargeJsonAllocator::instance()};
};

}  // namespace cyborg
