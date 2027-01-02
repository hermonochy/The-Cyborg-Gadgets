#pragma once

#include <ArduinoJson.h>
#include <lvgl.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../services/FileAssociations.h"
#include "../services/OrientationService.h"
#include "EventBus.h"
#include "JobRunner.h"

namespace cyborg {

class App;
class System;

// One view of an application. The framework draws its header and back button and calls build() once.
class Page {
 public:
  virtual ~Page();
  Page() = default;
  Page(const Page&) = delete;
  Page& operator=(const Page&) = delete;

  virtual std::string title() const = 0;
  virtual void build() = 0;                 // Creates widgets inside content().
  virtual void onShow() {}                  // After build(), and each time the page becomes visible again.
  virtual void onHide() {}
  virtual void onEvent(const Event&) {}     // System events while the page is visible.
  virtual bool onBack() { return false; }   // Return true to handle the back action yourself.
  virtual bool isFullscreen() const { return false; }  // No header or status bar.
  virtual void onTurn() {}                  // The screen turned; layout::width and height have changed.

 protected:
  lv_obj_t* content() const { return body; }
  App& app() const { return *owner; }
  System& system() const;

  void setTitle(const std::string& text);
  lv_obj_t* addAction(const char* icon, std::function<void()> action);  // A button at the right of the header.
  void back();
  // Holds the screen in an orientation while this page is in front. May be called before the page is shown.
  void lockOrientation(OrientationLock lock);

  // Runs repeatedly while the page is visible and the screen is on.
  void every(uint32_t milliseconds, std::function<void()> action);
  // Runs work on a background task, then whenDone on this one, unless the page has gone by then.
  // work must not touch the page: capture copies or shared pointers.
  void inBackground(JobRunner& jobs, std::function<void()> work, std::function<void()> whenDone);
  // Wraps a callback so that it does nothing once the page has gone.
  std::function<void()> whileAlive(std::function<void()> action) const;

 private:
  friend class App;
  friend class AppManager;
  void attach(App& application, lv_obj_t* screen);
  void setVisible(bool visible);

  App* owner = nullptr;
  lv_obj_t* root = nullptr;
  lv_obj_t* body = nullptr;
  lv_obj_t* titleLabel = nullptr;
  lv_obj_t* actions = nullptr;
  OrientationLock orientationLock = OrientationLock::None;
  bool isBuilt = false;
  std::vector<lv_timer_t*> timers;
  std::shared_ptr<bool> alive = std::make_shared<bool>(true);
};

struct LaunchArguments {
  std::string path;   // The file to open, for applications registered with file types.
  std::string text;   // Free for applications that open each other.
};

// Base class of every application. Only onOpen() is required, and it normally just shows a page.
class App {
 public:
  virtual ~App() = default;

  virtual void onOpen(const LaunchArguments& arguments) = 0;
  virtual void onClose() {}
  virtual void onSuspend() {}               // Another application opened on top, or the screen went off.
  virtual void onResume() {}
  virtual void onEvent(const Event&) {}
  // State lives in memory while the watch is awake and on flash through deep sleep.
  virtual void saveState(JsonObject) const {}
  virtual void restoreState(JsonObjectConst) {}  // Before onOpen(), when there is something to restore.

  template <typename PageType, typename... Arguments>
  PageType& show(Arguments&&... arguments) {
    auto page = std::make_unique<PageType>(std::forward<Arguments>(arguments)...);
    PageType& reference = *page;
    push(std::move(page));
    return reference;
  }
  void showPage(std::unique_ptr<Page> page) { push(std::move(page)); }
  bool isAmongPages(const Page* page) const;
  void back();   // Leaves the current page, or the application from its first page.
  Page* currentPage() const { return pages.empty() ? nullptr : pages.back().get(); }
  System& system() const;

 private:
  friend class AppManager;
  friend class Page;

  void push(std::unique_ptr<Page> page);
  bool pop();  // False when the first page is the only one left.
  void dispatch(const Event& event);
  void setVisible(bool visible);

  lv_obj_t* screen = nullptr;
  std::vector<std::unique_ptr<Page>> pages;
  bool isVisible = false;
};

struct FileType {
  const char* extension;
  FileKind kind;
};

// One entry per extension of a list that ends with nullptr, such as supportedAudioExtensions.
std::vector<FileType> fileTypes(const char* const* extensions, FileKind kind);

struct AppDescriptor {
  const char* id;
  const char* name;
  const char* icon;
  int order;                                     // Position in the launcher; negative keeps it out.
  std::function<std::unique_ptr<App>()> create;
  std::vector<FileType> fileTypes = {};          // Files it opens; the path arrives in LaunchArguments.
  std::vector<const char*> editedTypes = {};     // Files it can change although another application shows them.
  std::function<void(System&)> eraseTraces = {}; // Forgets what was looked at. Runs while the application is closed.
};

// A namespace-scope constant of this type in the application's own source file is all the registration there is:
//   const AppRegistration registration({"dice", "Dice", icons::dice, 200, [] { return std::make_unique<DiceApp>(); }});
class AppRegistration {
 public:
  explicit AppRegistration(AppDescriptor descriptor);
  static const std::vector<AppDescriptor>& all();
  static const AppDescriptor* find(const std::string& id);
};

}  // namespace cyborg
