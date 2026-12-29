#include "MotionService.h"

#include <Preferences.h>

#include <cmath>

namespace cyborg {

namespace {

constexpr TaskConfig motionTask{"motion", 4096, 3, Core::System};
constexpr uint32_t samplePeriodMs = 20;
constexpr uint32_t orientationPeriodMs = 100;
constexpr uint32_t confirmForMs = 900;
constexpr int calibrationSamples = 50;
constexpr float stillnessG = 0.05f;
constexpr const char* storageNamespace = "motion";

}  // namespace

MotionService::Stream& MotionService::Stream::operator=(Stream&& other) noexcept {
  if (this != &other) {
    reset();
    service = other.service;
    other.service = nullptr;
  }
  return *this;
}

void MotionService::Stream::reset() {
  if (!service) return;
  --service->streams;
  service->work.give();
  service = nullptr;
}

void MotionService::begin() {
  const bool available = imu.begin([this] {
    motionPending = true;
    work.giveFromInterrupt();
  });
  if (!available) return;
  Preferences preferences;
  if (preferences.begin(storageNamespace, true)) {
    if (preferences.getBytesLength("accel") == sizeof(Vector3)) preferences.getBytes("accel", &accelerationOffset, sizeof(Vector3));
    if (preferences.getBytesLength("gyro") == sizeof(Vector3)) preferences.getBytes("gyro", &rotationOffset, sizeof(Vector3));
    preferences.end();
  }
  startTask(motionTask, [this] { run(); });
}

MotionService::Stream MotionService::stream() {
  ++streams;
  work.give();
  return Stream(this);
}

MotionSample MotionService::latest() const {
  LockGuard guard(sampleMutex);
  return current;
}

void MotionService::armWake(bool armed) {
  wakeArmed = armed && isAvailable() && settings.get().motionWake != MotionWake::Off;
  work.give();
}

void MotionService::watchOrientation(bool watched) {
  if (watchesOrientation.exchange(watched && isAvailable()) != watched) work.give();
}

void MotionService::examineWake() {
  motionPending = true;
  work.give();
}

void MotionService::applyMode() {
  if (streams > 0) {
    imu.setMode(Imu::Mode::Full);
  } else if (watchesOrientation) {
    imu.setMode(Imu::Mode::AccelerometerOnly);
  } else if (wakeArmed) {
    imu.setMode(Imu::Mode::WakeOnMotion, settings.get().motionThresholdMg);
  } else {
    imu.setMode(Imu::Mode::Off);
  }
}

bool MotionService::readCorrected(MotionSample& sample) {
  if (!imu.read(sample.acceleration, sample.rotation)) return false;
  sample.acceleration.x -= accelerationOffset.x;
  sample.acceleration.y -= accelerationOffset.y;
  sample.acceleration.z -= accelerationOffset.z;
  sample.rotation.x -= rotationOffset.x;
  sample.rotation.y -= rotationOffset.y;
  sample.rotation.z -= rotationOffset.z;
  return true;
}

void MotionService::noteOrientation(const Vector3& acceleration) {
  if (watchesOrientation && orientation.sample(acceleration, uptimeMs())) {
    events.post({EventType::OrientationSensed, static_cast<int>(orientation.current())});
  }
}

void MotionService::run() {
  for (;;) {
    applyMode();
    if (streams == 0 && watchesOrientation) {
      MotionSample sample;
      if (readCorrected(sample)) noteOrientation(sample.acceleration);
      work.take(orientationPeriodMs);
      if (!watchesOrientation) orientation.reset();
      continue;
    }
    if (streams == 0) {
      work.take();
      if (motionPending.exchange(false) && wakeArmed && streams == 0) {
        imu.clearInterrupt();
        if (settings.get().motionWake == MotionWake::AnyMotion || confirmWristRaise()) {
          events.post({EventType::MotionGesture, static_cast<int>(MotionGesture::WristRaise)});
        }
      }
      continue;
    }
    detector.reset();
    while (streams > 0) {
      MotionSample sample;
      if (readCorrected(sample)) {
        {
          LockGuard guard(sampleMutex);
          current = sample;
        }
        noteOrientation(sample.acceleration);
        const MotionGesture gesture = detector.sample(sample.acceleration, uptimeMs());
        if (gesture != MotionGesture::None) events.post({EventType::MotionGesture, static_cast<int>(gesture)});
      }
      sleepMs(samplePeriodMs);
    }
  }
}

bool MotionService::confirmWristRaise() {
  imu.setMode(Imu::Mode::AccelerometerOnly);
  const uint32_t startedAt = uptimeMs();
  int viewing = 0;
  while (uptimeMs() - startedAt < confirmForMs && viewing < 5) {
    sleepMs(samplePeriodMs);
    MotionSample sample;
    if (readCorrected(sample)) viewing = isViewingPosture(sample.acceleration) ? viewing + 1 : 0;
  }
  return viewing >= 5;
}

void MotionService::prepareForSleep(bool wakeOnMotion) {
  imu.setMode(wakeOnMotion ? Imu::Mode::WakeOnMotion : Imu::Mode::Off, settings.get().motionThresholdMg);
}

bool MotionService::calibrate() {
  Vector3 sum, rotationSum;
  Vector3 lowest{9, 9, 9}, highest{-9, -9, -9};
  for (int index = 0; index < calibrationSamples; ++index) {
    Vector3 g, rotation;
    if (!imu.read(g, rotation)) return false;
    sum.x += g.x, sum.y += g.y, sum.z += g.z;
    rotationSum.x += rotation.x, rotationSum.y += rotation.y, rotationSum.z += rotation.z;
    lowest = {std::fmin(lowest.x, g.x), std::fmin(lowest.y, g.y), std::fmin(lowest.z, g.z)};
    highest = {std::fmax(highest.x, g.x), std::fmax(highest.y, g.y), std::fmax(highest.z, g.z)};
    sleepMs(samplePeriodMs);
  }
  if (highest.x - lowest.x > stillnessG || highest.y - lowest.y > stillnessG || highest.z - lowest.z > stillnessG) return false;
  accelerationOffset = {sum.x / calibrationSamples, sum.y / calibrationSamples, sum.z / calibrationSamples + 1.0f};
  rotationOffset = {rotationSum.x / calibrationSamples, rotationSum.y / calibrationSamples, rotationSum.z / calibrationSamples};
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) {
    preferences.putBytes("accel", &accelerationOffset, sizeof(Vector3));
    preferences.putBytes("gyro", &rotationOffset, sizeof(Vector3));
    preferences.end();
  }
  return true;
}

void MotionService::clearCalibration() {
  accelerationOffset = rotationOffset = {};
  Preferences preferences;
  if (preferences.begin(storageNamespace, false)) {
    preferences.clear();
    preferences.end();
  }
}

}  // namespace cyborg
