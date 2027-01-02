#pragma once

#include <lvgl.h>

#include <cstdint>
#include <memory>

#include "PinPad.h"
#include "WatchFace.h"

namespace cyborg {

class System;

// Covers everything but ringing alarms while the watch is locked: the watch face, and the digits once it is tapped.
class LockScreen {
 public:
  explicit LockScreen(System& owner);
  ~LockScreen();
  LockScreen(const LockScreen&) = delete;
  LockScreen& operator=(const LockScreen&) = delete;

  void update();     // Several times a second.
  void showFace();   // Instead of the digits.
  void refreshNews();
  void refuse();     // The PIN was wrong.

 private:
  void clean();
  void askPin();
  void makeWait();
  void offerErasing();

  System& system;
  lv_obj_t* root;
  lv_obj_t* view = nullptr;
  lv_obj_t* news = nullptr;
  lv_obj_t* countdown = nullptr;
  std::unique_ptr<WatchFace> face;
  std::unique_ptr<ui::PinPad> pad;
  uint32_t openedAtMs = 0;
};

}  // namespace cyborg
