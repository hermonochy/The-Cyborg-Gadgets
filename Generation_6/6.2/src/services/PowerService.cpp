#include "PowerService.h"

#include <algorithm>
#include <utility>

#include "../config/Icons.h"
#include "../core/Log.h"
#include "../hardware/RealTimeClock.h"
#include "../hardware/SystemInfo.h"
#include "AlarmService.h"
#include "AudioService.h"
#include "BluetoothService.h"
#include "FileService.h"
#include "MotionService.h"
#include "NotificationService.h"
#include "SettingsService.h"
#include "TimeService.h"
#include "WifiService.h"

namespace cyborg {

namespace {

constexpr uint32_t dimBeforeOffMs = 5000;
constexpr uint32_t settleBeforeSleepMs = 4000;
constexpr uint32_t radioGraceMs = 30000;
constexpr uint32_t batteryIntervalOnMs = 20000;
constexpr uint32_t batteryIntervalOffMs = 300000;
constexpr int64_t longestNapMs = 1800000;
constexpr int64_t wakeToleranceMs = 1500;
constexpr uint32_t jobWaitMs = 5000;
constexpr uint8_t batteryWarnings[] = {15, 5};
constexpr uint32_t fullSpeed = 240;
constexpr uint32_t savingSpeed = 160;
constexpr uint32_t idleSpeed = 80;

bool hasPassed(uint32_t momentMs) { return static_cast<int32_t>(uptimeMs() - momentMs) >= 0; }

}  // namespace

PowerService::KeepAwake& PowerService::KeepAwake::operator=(KeepAwake&& other) noexcept {
  if (this != &other) {
    release();
    service = std::exchange(other.service, nullptr);
    kind = other.kind;
  }
  return *this;
}

void PowerService::KeepAwake::release() {
  if (!service) return;
  --(kind == AwakeLock::Screen ? service->screenLocks : service->systemLocks);
  if (kind == AwakeLock::Screen) service->noteActivity();
  service = nullptr;
}

PowerService::KeepAwake PowerService::keepAwake(AwakeLock kind) {
  ++(kind == AwakeLock::Screen ? screenLocks : systemLocks);
  return KeepAwake(this, kind);
}

void PowerService::resumeDeepSleepIfEarly(RealTimeClock& clock) {
  if (sleepcontrol::startupCause() != WakeCause::Timer) return;
  const sleepcontrol::RetainedState& state = sleepcontrol::retained();
  int64_t utc = 0;
  if (state.magic != sleepcontrol::retainedMagic || !clock.read(utc)) return;
  const int64_t remaining = state.nextWakeUtcMs - utc * 1000;
  if (remaining <= wakeToleranceMs) return;
  WakeSources sources;
  sources.motion = state.wakeOnMotion;
  sources.timerMs = sleepcontrol::sleepSliceMs(remaining);
  sleepcontrol::deepSleep(sources);
}

void PowerService::begin() {
  if (sleepcontrol::startupCause() != WakeCause::PowerOn && sleepcontrol::retained().magic == sleepcontrol::retainedMagic) {
    startState = sleepcontrol::retained();
  }
  sleepcontrol::retained().magic = 0;
  lastActivityMs = uptimeMs();
  updateBattery();
  applyCpuSpeed();
  applyBrightness(false);
  subscription = parts.events.subscribe([this](const Event& event) {
    switch (event.type) {
      case EventType::SettingsChanged:
        if (screenOn) applyBrightness(dimmed);
        applyCpuSpeed();
        break;
      case EventType::AlertChanged:
        if (parts.notifications.currentAlert()) turnScreenOn();
        break;
      case EventType::AudioChanged:
        applyCpuSpeed();
        break;
      case EventType::MotionGesture:
        if (!screenOn && event.value == static_cast<int>(MotionGesture::WristRaise)) turnScreenOn();
        break;
      default:
        break;
    }
  });
}

void PowerService::applyBrightness(bool isDimmed) {
  const uint8_t chosen = parts.settings.get().brightness;
  const uint8_t limited = parts.settings.get().powerSaving ? std::min<uint8_t>(chosen, 40) : chosen;
  parts.display.setBrightness(isDimmed ? std::max(1, limited / 4) : limited);
}

void PowerService::applyCpuSpeed() const {
  if (screenOn) {
    systeminfo::setCpuMegahertz(parts.settings.get().powerSaving ? savingSpeed : fullSpeed);
  } else {
    systeminfo::setCpuMegahertz(parts.audio.isActive(AudioChannel::Media) ? savingSpeed : idleSpeed);
  }
}

void PowerService::updateBattery() {
  batteryReadAtMs = uptimeMs();
  const BatteryReading previous = reading;
  reading = parts.chip.read();
  if (previous.percent != reading.percent || previous.charging != reading.charging || previous.usbPower != reading.usbPower ||
      previous.present != reading.present || previous.phase != reading.phase) {
    parts.events.post({EventType::BatteryChanged});
  }
  if (reading.usbPower || !reading.present) {
    warnedPercent = 100;
    return;
  }
  for (const uint8_t level : batteryWarnings) {
    if (reading.percent <= level && warnedPercent > level) {
      warnedPercent = level;
      parts.notifications.post(icons::battery1, "Battery low", std::to_string(reading.percent) + "% left");
    }
  }
}

void PowerService::noteActivity() {
  lastActivityMs = uptimeMs();
  if (dimmed) {
    dimmed = false;
    applyBrightness(false);
  }
}

void PowerService::turnScreenOn() {
  noteActivity();
  if (screenOn) return;
  screenOn = true;
  lightSleepRequested = false;
  applyCpuSpeed();
  parts.motion.armWake(false);
  parts.touch.setLowPower(false);
  applyBrightness(false);
  parts.display.wake(beforeScreenOn);
  if (std::exchange(radiosSuspended, false)) {
    parts.wifi.resume();
  }
  updateBattery();
  parts.events.post({EventType::ScreenChanged, 1});
}

void PowerService::turnScreenOff() {
  if (!screenOn) return;
  screenOn = false;
  dimmed = false;
  parts.display.sleep();
  if (afterScreenOff) afterScreenOff();
  parts.touch.setLowPower(true);
  parts.motion.armWake(true);
  screenOffAtMs = uptimeMs();
  awakeUntilMs = screenOffAtMs + settleBeforeSleepMs;
  applyCpuSpeed();
  parts.settings.saveNow();
  parts.events.post({EventType::ScreenChanged, 0});
}

void PowerService::run() {
  const SystemSettings& settings = parts.settings.get();
  if (uptimeMs() - batteryReadAtMs > (screenOn ? batteryIntervalOnMs : batteryIntervalOffMs)) updateBattery();

  if (screenOn) {
    if (screenLocks > 0 || parts.notifications.currentAlert()) {
      noteActivity();
      return;
    }
    const uint32_t timeoutMs = (settings.powerSaving ? std::min<uint32_t>(settings.screenTimeoutSeconds, 10) : settings.screenTimeoutSeconds) * 1000;
    const uint32_t idleMs = uptimeMs() - lastActivityMs;
    if (idleMs >= timeoutMs) {
      turnScreenOff();
    } else if (!dimmed && timeoutMs > 2 * dimBeforeOffMs && idleMs >= timeoutMs - dimBeforeOffMs) {
      dimmed = true;
      applyBrightness(true);
    }
    return;
  }

  const bool mayStopWifi = lightSleepRequested || (settings.wifiOffWithScreen && uptimeMs() - screenOffAtMs > radioGraceMs);
  if (!radiosSuspended && mayStopWifi && systemLocks == 0) {
    radiosSuspended = true;
    parts.wifi.suspend();
  }
  if (!hasPassed(awakeUntilMs)) return;
  const char* obstacle = sleepObstacle();
  if (obstacle && !(lightSleepRequested && obstacle == usbObstacle)) return;
  const bool deepSleepDue = settings.deepSleepMinutes > 0 && uptimeMs() - screenOffAtMs >= settings.deepSleepMinutes * 60000u;
  if (deepSleepDue && enterDeepSleep()) return;
  if (settings.lightSleepEnabled || lightSleepRequested) sleepLightly();
}

void PowerService::enterLightSleep() {
  turnScreenOff();
  lightSleepRequested = true;
}

const char* PowerService::sleepObstacle() const {
  if (parts.notifications.currentAlert()) return "An alert is ringing";
  if (parts.audio.isAnythingActive()) return "Sound is playing";
  if (parts.audio.isCapturing()) return "The microphone is in use";
  if (parts.fileJobs.isBusy()) return "Files are being copied or saved";
  if (parts.workJobs.isBusy() || parts.radioJobs.isBusy()) return "Work is in progress";
  if (systemLocks > 0) return "An application is busy";
  if (parts.wifi.state() != WifiState::Off) return "Wi-Fi is on";
  if (parts.bluetooth.isEnabled()) return "Bluetooth is on";
  if (reading.usbPower && parts.settings.get().stayAwakeOnUsb) return usbObstacle;
  return nullptr;
}

uint64_t PowerService::sleepTimerMs(bool isDeepSleep) const {
  const int64_t now = parts.time.nowUtcMs();
  const int64_t next = parts.scheduler.nextWake(now, isDeepSleep);
  return next == noDeadline ? 0 : sleepcontrol::sleepSliceMs(next - now);
}

void PowerService::sleepLightly() {
  const SystemSettings& settings = parts.settings.get();
  WakeSources sources;
  sources.touch = settings.touchToWake;
  sources.motion = parts.motion.isWakeArmed();
  // Waking now and then keeps the battery reading and low-battery warnings current.
  const uint64_t next = sleepTimerMs(false);
  sources.timerMs = next == 0 ? longestNapMs : std::min<uint64_t>(next, longestNapMs);
  const WakeCause cause = sleepcontrol::lightSleep(sources);
  parts.time.readHardwareClock();
  handleWake(cause);
}

void PowerService::handleWake(WakeCause cause) {
  switch (cause) {
    case WakeCause::BootButton:
    case WakeCause::PowerButton:
      parts.buttons.swallowCurrentPress();
      turnScreenOn();
      break;
    case WakeCause::Touch:
      turnScreenOn();
      break;
    case WakeCause::Motion:
      // Give the motion task time to judge whether this was a raised wrist.
      parts.motion.examineWake();
      awakeUntilMs = uptimeMs() + 1500;
      break;
    case WakeCause::Timer:
      if (uptimeMs() - batteryReadAtMs > batteryIntervalOffMs) updateBattery();
      break;
    default:
      awakeUntilMs = uptimeMs() + settleBeforeSleepMs;
      break;
  }
}

void PowerService::prepareToStop() {
  for (const auto& action : shutdownActions) action();
  parts.settings.saveNow();
  parts.wifi.shutDown();
  parts.bluetooth.suspend();
  const uint32_t startedAt = uptimeMs();
  while ((parts.fileJobs.isWorking() || parts.workJobs.isWorking() || parts.radioJobs.isWorking()) && uptimeMs() - startedAt < jobWaitMs) sleepMs(10);
  parts.files.unmountCard();
}

bool PowerService::enterDeepSleep() {
  if (parts.notifications.currentAlert() || parts.audio.isAnythingActive() || parts.fileJobs.isBusy() || systemLocks > 0) return false;
  prepareToStop();
  parts.display.sleep();
  parts.touch.hibernate();

  WakeSources sources;
  sources.motion = parts.settings.get().motionWake == MotionWake::AnyMotion && parts.motion.isAvailable();
  parts.motion.prepareForSleep(sources.motion);
  sources.timerMs = sleepTimerMs(true);

  const int64_t next = parts.scheduler.nextWake(parts.time.nowUtcMs(), true);
  sleepcontrol::retained() = {sleepcontrol::retainedMagic, next, parts.alarms.handledUntil(), sources.motion};
  if (sleepcontrol::deepSleep(sources)) return true;

  logWarning("power", "deep sleep refused: a button is held down");
  sleepcontrol::retained().magic = 0;
  systeminfo::restart();
}

void PowerService::powerOff() {
  prepareToStop();
  parts.display.sleep();
  parts.chip.powerOff();
  // Still here: the power chip did not answer or USB keeps the supply up. Deep sleep is the closest state.
  sleepMs(500);
  sleepcontrol::deepSleep({});
  systeminfo::restart();
}

void PowerService::restart() {
  prepareToStop();
  parts.display.sleep();
  systeminfo::restart();
}

}  // namespace cyborg
