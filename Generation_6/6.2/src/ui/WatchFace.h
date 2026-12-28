#pragma once

#include <lvgl.h>

#include <memory>

namespace cyborg {

class System;

// A design for the home screen. To add one, derive from this and list it in WatchFace.cpp.
class WatchFace {
 public:
  virtual ~WatchFace() = default;
  virtual void build(lv_obj_t* parent, System& system) = 0;
  virtual void update(System& system) = 0;  // Once a second while visible.
};

struct WatchFaceInfo {
  const char* name;
  std::unique_ptr<WatchFace> (*create)();
};
extern const WatchFaceInfo watchFaces[];
extern const int watchFaceCount;

// The dial with ticks and hands, also used by the Clock application.
class AnalogueDial {
 public:
  AnalogueDial(lv_obj_t* parent, int size);
  void setTime(int hour, int minute, int second);
  lv_obj_t* root() const { return dial; }

 private:
  void draw(lv_event_t* event) const;

  lv_obj_t* dial;
  int seconds = 0;  // Since the last twelve o'clock.
};

}  // namespace cyborg
