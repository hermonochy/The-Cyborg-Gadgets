#pragma once

#include "../framework/Game.h"

namespace cyborg {

// Steering for one finger or for the tilt sensor, shared by the racing games. The accelerator is pressed by itself.
struct DrivingControl {
  float steer = 0;  // -1 left to 1 right
  float brake = 0;  // 0 to 1

  // Dragging sideways turns the wheel and dragging down brakes. With tilt, a touch brakes.
  void update(const GameTouch& touch, const TiltControl& tilt, bool usesTilt, float dt, float reach) {
    float wheel = 0, pedal = 0;
    if (usesTilt) {
      wheel = tilt.steer();
      pedal = touch.isDown ? 1 : 0;
    } else if (touch.isDown) {
      if (!isHeld) base = touch.position;  // The finger may be down since before the race began.
      wheel = std::clamp((touch.position.x - base.x) / reach, -1.0f, 1.0f);
      pedal = std::clamp((touch.position.y - base.y - reach * 0.6f) / reach, 0.0f, 1.0f);
      if (std::fabs(touch.position.x - base.x) > reach) base.x = touch.position.x - std::copysign(reach, wheel);  // Turning back takes effect at once.
    }
    isHeld = touch.isDown;
    steer = mix(steer, wheel, easing(dt, 0.035f));
    brake = approach(brake, pedal, dt * 6);
  }

 private:
  bool isHeld = false;
  Vec2 base;
};

inline constexpr TiltProfile drivingTilt = {26, 0.3f};

inline GameOption drivingOption() { return {"control", "Steering", {"Drag", "Tilt"}}; }

}  // namespace cyborg
