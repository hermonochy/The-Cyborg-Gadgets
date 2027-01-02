#pragma once

#include <atomic>

#include "../core/EventBus.h"
#include "../hardware/Imu.h"
#include "AttitudeFilter.h"
#include "MotionGestures.h"
#include "OrientationFilter.h"
#include "SettingsService.h"

namespace cyborg {

struct MotionSample {
  Vector3 acceleration;  // g, corrected by the calibration
  Vector3 rotation;      // degrees per second, corrected by the calibration
};

// How the watch is held, worked out from both halves of the sensor a hundred times a second.
struct Attitude {
  Vec3 up;                 // Which way is up, in the sensor's axes.
  bool isKnown = false;
  bool isSteady = false;   // The watch is not being moved right now.
  bool isSettled = false;  // The estimate has become reliable since the sensor was switched on.
};

// The IMU stays off unless an application streams it or motion may wake the screen.
class MotionService {
 public:
  // Keeps the IMU sampling while it exists.
  class Stream {
   public:
    Stream() = default;
    explicit Stream(MotionService* owner) : service(owner) {}
    Stream(Stream&& other) noexcept : service(other.service) { other.service = nullptr; }
    Stream& operator=(Stream&& other) noexcept;
    ~Stream() { reset(); }
    void reset();

   private:
    MotionService* service = nullptr;
  };

  MotionService(EventBus& eventBus, SettingsService& settingsService, Imu& motionSensor)
      : events(eventBus), settings(settingsService), imu(motionSensor) {}

  void begin();
  bool isAvailable() const { return imu.isAvailable(); }

  [[nodiscard]] Stream stream();
  MotionSample latest() const;
  Attitude attitude() const;

  // While watched, EventType::OrientationSensed tells which edge is up. Uses the accelerometer alone, ten times a second.
  void watchOrientation(bool watched);

  // While armed, movement produces EventType::MotionGesture with WristRaise as chosen in the settings.
  void armWake(bool armed);
  bool isWakeArmed() const { return wakeArmed; }
  void examineWake();  // Treats a wake-up from sleep like a motion interrupt.
  void prepareForSleep(bool wakeOnMotion);

  // Takes about a second with the watch lying still, face up. Returns false if it was moved.
  bool calibrate();
  void clearCalibration();

 private:
  void run();
  void applyMode();
  bool confirmWristRaise();
  bool readCorrected(MotionSample& sample);
  void noteOrientation(const Vector3& acceleration);

  EventBus& events;
  SettingsService& settings;
  Imu& imu;
  Signal work;
  mutable Mutex sampleMutex;
  MotionSample current;
  Attitude currentAttitude;
  AttitudeFilter attitudeFilter;
  Vector3 accelerationOffset;
  Vector3 rotationOffset;
  GestureDetector detector;
  OrientationFilter orientation;
  std::atomic<bool> watchesOrientation{false};
  std::atomic<int> streams{0};
  std::atomic<bool> wakeArmed{false};
  std::atomic<bool> motionPending{false};
};

}  // namespace cyborg
