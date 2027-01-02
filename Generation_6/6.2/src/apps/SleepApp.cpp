#include "../AppKit.h"

namespace cyborg {

namespace {

class SleepPage : public Page {
 public:
  std::string title() const override { return "Sleep"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    ui::listRow(list, icons::eyeOff, "Screen off", "Music and timers carry on", [this] {
      leaveThen([](System& os) { os.power.turnScreenOff(); });
    });
    ui::listRow(list, icons::moon, "Light sleep", "Wakes at once, stays open", [this] {
      leaveThen([](System& os) { os.power.enterLightSleep(); });
    });
    ui::listRow(list, icons::sleep, "Deep sleep", "Lowest power, slower to wake", [this] { confirmDeepSleep(); });
    ui::listRow(list, icons::power, "Switch off", "Alarms do not ring", [this] {
      const bool hasAlarm = system().alarms.nextRing() != noDeadline;
      ui::dialogs::confirm("Switch off?", hasAlarm ? "Your alarms will not ring until the watch is on again. Press PWR to start it." : "Press PWR to start it again.",
                           "Switch off", true, [this] { system().power.powerOff(); });
    });
    ui::listRow(list, icons::restart, "Restart", "", [this] { system().power.restart(); });
    ui::sectionLabel(list, "What will wake it");
    wake = ui::paragraph(list, "", fonts::caption);
    ui::sectionLabel(list, "Next event");
    next = ui::paragraph(list, "", fonts::caption);
    obstacle = ui::paragraph(list, "", fonts::caption, colors::warning);
    every(1000, [this] { update(); });
  }

  void onShow() override { update(); }

 private:
  // The watch should wake on the page it was on before this menu, not on the menu.
  void leaveThen(std::function<void(System&)> action) {
    back();
    system().loop.post([&os = system(), action = std::move(action)] { os.loop.post([&os, action] { action(os); }); });
  }

  void confirmDeepSleep() {
    const TimerService& timer = system().timer;
    std::string text = "Press a button to wake it.";
    if (system().alarms.nextRing() != noDeadline || timer.state() == RunState::Running) text += " Alarms, timers and reminders still ring.";
    if (system().metronome.isRunning() || system().media.state() == PlaybackState::Playing) text += " Sound that is playing will stop.";
    ui::dialogs::confirm("Deep sleep?", text, "Sleep", false, [this] {
      leaveThen([](System& os) {
        os.media.stop();
        os.metronome.stop();
        if (!os.power.enterDeepSleep()) os.shell.toast(os.power.sleepObstacle() ? os.power.sleepObstacle() : "Something is still running");
      });
    });
  }

  void update() {
    const SystemSettings& s = system().settings.get();
    std::string text = "Light sleep: either button";
    if (s.touchToWake) text += ", a touch";
    if (s.motionWake != MotionWake::Off) text += s.motionWake == MotionWake::WristRaise ? ", a raised wrist" : ", movement";
    text += ".\nDeep sleep: either button";
    if (s.motionWake == MotionWake::AnyMotion) text += ", movement";
    ui::setText(wake, text + ".\nBoth also wake in time for alarms, timers and reminders.");

    const int64_t now = system().time.nowUtcMs(), due = system().scheduler.nextWake(now, true);
    ui::setText(next, due == noDeadline ? "Nothing is planned." : "In " + formatDuration(due - now) + ", at " + system().time.formatTime(system().time.localAt(due / 1000)));
    const char* reason = system().power.sleepObstacle();
    ui::setText(obstacle, reason ? "Light sleep is waiting: " + std::string(reason) + "." : "");
  }

  lv_obj_t *wake = nullptr, *next = nullptr, *obstacle = nullptr;
};

class SleepApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<SleepPage>(); }
};

const AppRegistration registration({"sleep", "Sleep", icons::moon, 180, [] { return std::make_unique<SleepApp>(); }});

}  // namespace

}  // namespace cyborg
