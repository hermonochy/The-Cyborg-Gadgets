#pragma once

#include "../../graphics/Painter.h"
#include "../../services/MotionService.h"

namespace cyborg {

enum class Swipe : uint8_t { None, Left, Right, Up, Down };

// The one finger that the touch controller of this watch reports. Positions count in the game's own pixels.
// pressed, released, tapped and swipe are set for exactly one simulation step.
struct GameTouch {
  bool isDown = false;
  bool pressed = false;
  bool released = false;
  bool tapped = false;    // A short touch that stayed in place; reported when the finger leaves.
  Swipe swipe = Swipe::None;  // As soon as the finger has moved far enough. A new direction can follow in the same touch.
  Vec2 position;
  Vec2 start;             // Where the finger came down.
  Vec2 moved;             // Since the last step.
  float heldFor = 0;      // Seconds

  bool pressedIn(const Box& area) const { return pressed && area.contains(position); }
  bool heldIn(const Box& area) const { return isDown && area.contains(start) && area.contains(position); }
};

// Collects touches from the interface and hands them to the simulation step by step.
class TouchTracker {
 public:
  void press(Vec2 position);
  void move(Vec2 position);
  void release();
  void reset() { *this = TouchTracker(); }
  GameTouch next(float dt, float unit);  // unit: how many of the game's pixels make a comfortable swipe.

 private:
  GameTouch state;
  Vec2 latest;
  Vec2 swipeStart;
  bool wantsPress = false;
  bool wantsRelease = false;
};

// A joystick that appears under the finger. With a single finger, it takes the whole touch.
class VirtualStick {
 public:
  explicit VirtualStick(float reachPixels = 48) : reach(reachPixels) {}
  void update(const GameTouch& touch, const Box& zone);
  Vec2 value() const { return deflection; }  // Length 0 to 1; y points down like the screen.
  bool isActive() const { return active; }
  void draw(Painter& painter, uint16_t color) const;

 private:
  float reach;
  bool active = false;
  Vec2 base;
  Vec2 deflection;
};

class VirtualButton {
 public:
  VirtualButton() = default;
  VirtualButton(Vec2 middle, float size, const char* buttonLabel) : center(middle), radius(size), label(buttonLabel) {}
  bool update(const GameTouch& touch);  // True in the step in which it is pressed.
  bool isDown() const { return down; }
  void setLabel(const char* text) { label = text; }
  void draw(Painter& painter, uint16_t color, const lv_font_t* font) const;

 private:
  Vec2 center;
  float radius = 0;
  const char* label = "";
  bool down = false;
};

// What suits a game: how far to tilt for everything it has, and how fine the middle is.
struct TiltProfile {
  float fullDegrees = 24;
  float fineness = 0.4f;   // 0 answers evenly; 1 is very gentle around the middle.
};

// What suits the player.
struct TiltSettings {
  float sensitivity = 1;
  float deadZone = 0.08f;  // Of the full tilt.
  float smoothness = 1;    // Less follows the hand more directly, more hides its trembling.
  bool invertsSteer = false;
  bool invertsPitch = false;
  TiltProfile profile;
};

// Turns the way the watch is held into two smooth control axes, measured from a neutral position. That is how it is held
// when the game starts, taken once the hand has come to rest. Going on after a pause keeps it unless the watch is held
// quite differently by then. Which edge is up does not matter.
class TiltControl {
 public:
  void begin(MotionService& service, ScreenOrientation orientation, const TiltSettings& chosen);
  void begin(ScreenOrientation orientation, const TiltSettings& chosen);  // Without a sensor; follow() then says how it is held.
  void stop() { stream.reset(); }
  bool isActive() const { return motion != nullptr; }
  void calibrate();                                        // Takes a new neutral position as soon as the hand rests.
  bool isCalibrating() const { return isWaiting; }

  void update(float dt);
  void follow(const Attitude& attitude, float dt);

  float steer() const { return axes.x; }                   // -1 to 1; positive with the right side lowered.
  float pull() const { return axes.y; }                    // -1 to 1; positive with the top edge raised.
  Vec2 lean() const { return Vec2{axes.x, axes.y}.limited(1); }  // The way a ball would roll on the screen; y points down.

 private:
  void startWaiting();
  float shaped(float angle) const;

  MotionService* motion = nullptr;
  MotionService::Stream stream;
  TiltSettings settings;
  Vec3 screenRight{0, 1, 0};
  bool isWaiting = true, hasNeutral = false;
  float waitedFor = 0, gatheredFor = 0;
  Vec3 gathered;
  Vec3 neutral{0, 0, -1}, neutralRight{0, 1, 0}, neutralUp{1, 0, 0};  // Three directions at right angles.
  Vec2 speed;                                              // Of the axes, to tell a movement from trembling.
  Vec2 axes;
};

}  // namespace cyborg
