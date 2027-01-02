#include "AppManager.h"

#include <algorithm>

#include "../ui/Dialogs.h"
#include "../ui/Widgets.h"
#include "Log.h"
#include "System.h"

namespace cyborg {

namespace {

constexpr size_t maximumRecents = 6;
constexpr size_t deepestStack = 4;
constexpr const char* sessionStore = "session";

}  // namespace

void AppManager::begin() {
  subscription = system.events.subscribe([this](const Event& event) {
    if (event.type == EventType::ScreenChanged && !running.empty()) running.back().app->setVisible(event.value != 0);
    if (!running.empty()) running.back().app->dispatch(event);
  });
}

void AppManager::open(const std::string& id, const LaunchArguments& arguments) {
  system.loop.post([this, id, arguments] {
    const AppDescriptor* descriptor = AppRegistration::find(id);
    if (!descriptor) return;
    closeAll();
    launch(*descriptor, arguments);
  });
}

void AppManager::openOnTop(const std::string& id, const LaunchArguments& arguments) {
  system.loop.post([this, id, arguments] {
    const AppDescriptor* descriptor = AppRegistration::find(id);
    if (!descriptor) return;
    ui::dialogs::closeAll();
    if (running.size() >= deepestStack) {
      close(running.front());
      running.erase(running.begin());
    }
    if (!running.empty()) running.back().app->setVisible(false);
    launch(*descriptor, arguments);
  });
}

bool AppManager::openFile(const std::string& path) {
  const char* id = FileAssociations::instance().appFor(path);
  if (!id) return false;
  LaunchArguments arguments;
  arguments.path = path;
  openOnTop(id, arguments);
  return true;
}

void AppManager::launch(const AppDescriptor& descriptor, const LaunchArguments& arguments) {
  Running entry{&descriptor, descriptor.create(), lv_obj_create(nullptr)};
  lv_obj_remove_style_all(entry.screen);
  lv_obj_set_style_bg_color(entry.screen, color(colors::background), 0);
  lv_obj_set_style_bg_opa(entry.screen, LV_OPA_COVER, 0);
  lv_obj_remove_flag(entry.screen, LV_OBJ_FLAG_SCROLLABLE);
  App& app = *entry.app;
  app.screen = entry.screen;
  running.push_back(std::move(entry));

  recents.erase(std::remove(recents.begin(), recents.end(), &descriptor), recents.end());
  if (descriptor.order >= 0) recents.insert(recents.begin(), &descriptor);
  if (recents.size() > maximumRecents) recents.pop_back();

  // A file asked for by name matters more than whatever was open last time.
  const JsonObjectConst state = states[descriptor.id];
  if (!state.isNull() && arguments.path.empty()) app.restoreState(state);
  lv_screen_load(app.screen);
  app.isVisible = true;
  app.onOpen(arguments);
  if (Page* page = app.currentPage()) ui::slideIn(page->content(), 0, 40);
}

void AppManager::saveStateOf(const Running& entry) {
  states.remove(entry.descriptor->id);
  const JsonObject state = states[entry.descriptor->id].to<JsonObject>();
  entry.app->saveState(state);
  if (state.size() == 0) states.remove(entry.descriptor->id);
}

void AppManager::close(Running& entry) {
  ui::dialogs::closeAll();
  saveStateOf(entry);
  entry.app->setVisible(false);
  entry.app->onClose();
  entry.app->pages.clear();
  entry.app.reset();
  lv_obj_delete(entry.screen);
}

void AppManager::closeAll() {
  if (running.empty()) return;
  system.shell.showHome();  // The active screen must not be deleted.
  while (!running.empty()) {
    close(running.back());
    running.pop_back();
  }
  system.orientation.setPageLock(OrientationLock::None);
  system.shell.setStatusBarVisible(true);
}

void AppManager::closeTop() {
  if (running.empty()) return;
  if (running.size() == 1) {
    closeAll();
    return;
  }
  lv_screen_load(running[running.size() - 2].screen);
  close(running.back());
  running.pop_back();
  running.back().app->setVisible(true);
}

void AppManager::back() {
  if (App* app = current()) app->back();
}

void AppManager::home() {
  system.loop.post([this] {
    closeAll();
    system.shell.closeLauncher();
  });
}

void AppManager::saveSession() {
  for (const Running& entry : running) saveStateOf(entry);
  JsonDocument session(LargeJsonAllocator::instance());
  session["app"] = running.empty() ? "" : running.front().descriptor->id;
  session["states"] = states;
  system.store.saveNow(sessionStore, session);
}

void AppManager::restoreSession() {
  JsonDocument session(LargeJsonAllocator::instance());
  if (!system.store.load(sessionStore, session)) return;
  states.set(session["states"]);
  const std::string id = session["app"] | "";
  if (!id.empty()) open(id);
}

void AppManager::forgetStates() { states.clear(); }

void AppManager::forgetRecent() {
  recents.clear();
  forgetStates();
}

}  // namespace cyborg
