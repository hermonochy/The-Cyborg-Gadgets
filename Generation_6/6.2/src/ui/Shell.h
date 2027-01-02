#pragma once

#include <lvgl.h>

#include <memory>
#include <string>

#include "../core/EventBus.h"
#include "LockScreen.h"
#include "WatchFace.h"

namespace cyborg {

class System;

// Everything on screen that is not an application: watch face, launcher, status bar, quick panel, toasts and alerts.
//
// Gestures: swipe up on the watch face for the launcher, down from the status bar (or tap it) for the quick panel.
// Both can also be reached with the side buttons. Applications receive every gesture below the status bar themselves.
class Shell {
 public:
  explicit Shell(System& owner) : system(owner) {}

  void begin();

  void showHome();
  void openLauncher();
  void closeLauncher();
  void toggleRecents();
  void toggleQuickPanel();
  void setStatusBarVisible(bool visible);
  void toast(const std::string& text);

  bool closeOverlay();  // The top dialog, panel or the launcher. False when only an application or the watch face shows.
  void closeAllOverlays();
  void refusePin();
  void drawLockNow();  // While the screen is still dark, so that nothing else is seen for a moment.
  bool isAnythingOnTop() const;  // Dialogs, messages, alerts or the recording indicator.

 private:
  void buildHome();
  void buildStatusBar();
  void applyWatchFace();
  void updateStatusBar();
  void updateRecordingIndicator();
  void updateSecond();
  void updateLock();
  void openPanel(bool recentsOnly);
  void closePanel();
  void fillQuickPanel(lv_obj_t* list);
  void fillRecents(lv_obj_t* list);
  void showAlert();
  void showToastFor(uint32_t notificationId);
  void handleEvent(const Event& event);

  System& system;
  EventBus::Subscription subscription;
  lv_obj_t* homeScreen = nullptr;
  lv_obj_t* faceHolder = nullptr;
  lv_obj_t* launcher = nullptr;
  lv_obj_t* statusBar = nullptr;
  lv_obj_t* statusTime = nullptr;
  lv_obj_t* statusIcons = nullptr;
  lv_obj_t* batteryIcon = nullptr;
  lv_obj_t* recordingPill = nullptr;
  lv_obj_t* panel = nullptr;
  bool panelShowsRecents = false;
  lv_obj_t* toastBox = nullptr;
  lv_obj_t* alertBox = nullptr;
  std::unique_ptr<LockScreen> lockScreen;
  std::unique_ptr<WatchFace> face;
  int faceIndex = -1;
};

}  // namespace cyborg
