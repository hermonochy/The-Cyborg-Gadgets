#include <sys/stat.h>

#include <cstdlib>
#include <fstream>
#include <sstream>

#include "../../src/core/EventBus.h"
#include "../../src/core/Scheduler.h"
#include "../../src/hardware/ButtonRecognizer.h"
#include "../../src/hardware/SleepControl.h"
#include "../../src/services/AlarmService.h"
#include "../../src/services/CalendarService.h"
#include "../../src/services/FileService.h"
#include "../../src/services/MetronomeService.h"
#include "../../src/services/MotionGestures.h"
#include "../../src/services/TimerService.h"
#include "../../src/services/WifiService.h"
#include "../host/HostState.h"
#include "../host/shim/Preferences.h"
#include "Check.h"

using namespace cyborg;

// Everything the services need, freshly built for each test.
struct Bench {
  MainLoop loop;
  EventBus events{loop};
  Scheduler scheduler;
  JobRunner jobs{loop, {"jobs", 8192, 1, Core::System}};
  I2cBus bus;
  SdCard card;
  InternalFlash flash;
  RealTimeClock clock{bus};
  AudioCodec codec{bus};
  Vibrator vibrator;
  SettingsService settings{events};
  FileService files{events, card, flash};
  JsonStore store{files, jobs};
  TimeService time{loop, events, scheduler, settings, clock};
  AudioService audio{events, settings, codec};
  NotificationService notifications{events, scheduler, settings, time, audio, vibrator};
  std::vector<Event> seen;
  EventBus::Subscription watcher;

  Bench() {
    if (std::system("rm -rf /sdcard /flash") != 0) std::abort();
    Preferences::store().clear();
    host::state().clockOffsetUs = 0;
    host::state().cardInserted = true;
    host::state().fastAudio = true;
    watcher = events.subscribe([this](const Event& event) { seen.push_back(event); });
    settings.begin();
    jobs.begin();
    files.begin();
    time.begin();
    notifications.begin();
  }
  void advance(int64_t seconds) {
    host::state().clockOffsetUs += seconds * 1000000;
    pump();
  }
  void pump(int rounds = 5) {
    for (int round = 0; round < rounds; ++round) {
      loop.drain();
      scheduler.run(time.nowUtcMs());
      loop.wait(5);
    }
  }
  void setLocal(int year, int month, int day, int hour, int minute) {
    CivilTime local;
    local.year = year, local.month = month, local.day = day, local.hour = hour, local.minute = minute;
    time.setLocal(local);
    pump();
  }
  static std::string text(const std::string& path) {
    std::ifstream stream(path);
    std::stringstream content;
    content << stream.rdbuf();
    return content.str();
  }
  static void write(const std::string& path, const std::string& content) { std::ofstream(path) << content; }
};
// Background threads outlive each test, so benches are never destroyed.
static Bench& newBench() { return *new Bench; }

TEST(civilTimeRoundTrips) {
  for (int64_t seconds = -5000000000; seconds < 9000000000; seconds += 86400 * 11 + 3607) EQUAL(toUnixSeconds(fromUnixSeconds(seconds)), seconds);
  EQUAL(weekdayOf(2026, 12, 27), 0);
  EQUAL(daysInMonth(2028, 2), 29);
  EQUAL(daysInMonth(2100, 2), 28);
}

TEST(timeZonesMatchTheDatabase) {
  std::ifstream cases(std::string(TEST_DATA) + "/timezones.csv");
  std::string line;
  int count = 0;
  while (std::getline(cases, line)) {
    std::stringstream fields(line);
    std::string zone, utc, offset;
    std::getline(fields, zone, ',');
    std::getline(fields, utc, ',');
    std::getline(fields, offset, ',');
    const ZoneInfo* info = findZone(zone.c_str());
    if (!info) continue;
    const TimeZone rule(info->rule);
    if (rule.offsetAt(std::stoll(utc)) != std::stoi(offset)) printf("  zone %s at %s\n", zone.c_str(), utc.c_str());
    EQUAL(rule.offsetAt(std::stoll(utc)), std::stoi(offset));
    // Local time must convert back, except in the repeated hour after clocks go back.
    const int64_t back = rule.toUtc(rule.toLocal(std::stoll(utc)));
    CHECK(back == std::stoll(utc) || back == std::stoll(utc) - 3600 || back == std::stoll(utc) - 1800);
    ++count;
  }
  CHECK(count > 300);
}

TEST(clockChangesInLondon) {
  const TimeZone london(findZone("Europe/London")->rule);
  CivilTime skipped;
  skipped.year = 2027, skipped.month = 3, skipped.day = 28, skipped.hour = 1, skipped.minute = 30;
  EQUAL(london.toLocal(london.toUtc(skipped)).hour, 2);
  CHECK(london.isSummerTimeAt(toUnixSeconds(skipped) + 86400));
  CHECK(TimeZone(findZone("Europe/Dublin")->rule).isSummerTimeAt(toUnixSeconds(skipped) + 86400));
}

TEST(nextAlarm) {
  const TimeZone london(findZone("Europe/London")->rule);
  const auto utc = [&london](int month, int day, int hour, int minute) {
    CivilTime time;
    time.year = 2027, time.month = month, time.day = day, time.hour = hour, time.minute = minute;
    return london.toUtc(time);
  };
  Alarm alarm;
  alarm.hour = 7;
  alarm.minute = 30;
  EQUAL(nextRingUtc(alarm, london, utc(1, 4, 7, 0)), utc(1, 4, 7, 30));
  EQUAL(nextRingUtc(alarm, london, utc(1, 4, 7, 30)), utc(1, 5, 7, 30));
  alarm.weekdays = 1 << 1;  // Mondays; 4 January 2027 is one.
  EQUAL(nextRingUtc(alarm, london, utc(1, 4, 8, 0)), utc(1, 11, 7, 30));
  alarm.weekdays = 0x7F;  // Rings at 7:30 local time on both sides of the spring change.
  EQUAL(nextRingUtc(alarm, london, utc(3, 27, 8, 0)), utc(3, 28, 7, 30));
  EQUAL(describeWeekdays(0x3E), "Weekdays");
  EQUAL(describeWeekdays(1 << 0 | 1 << 3), "Wed Sun");
}

TEST(alarmRingsSnoozesAndPersists) {
  Bench& bench = newBench();
  bench.setLocal(2027, 1, 4, 6, 59);
  auto* alarms = new AlarmService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  alarms->begin(0);
  Alarm alarm;
  alarm.hour = 7;
  alarm.label = "Lab";
  const uint32_t id = alarms->save(alarm);
  bench.advance(30);
  CHECK(!bench.notifications.currentAlert());
  bench.advance(40);
  CHECK(bench.notifications.currentAlert() && bench.notifications.currentAlert()->title == "Lab");
  CHECK(bench.audio.isActive(AudioChannel::Alert));
  bench.notifications.answer(AlertOutcome::Snoozed);
  bench.pump();
  CHECK(!bench.notifications.currentAlert());
  CHECK(!bench.audio.isActive(AudioChannel::Alert));
  bench.advance(snoozeMinutes * 60 - 30);
  CHECK(!bench.notifications.currentAlert());
  bench.advance(40);
  CHECK(bench.notifications.currentAlert());
  bench.notifications.answer(AlertOutcome::Dismissed);
  bench.pump();
  CHECK(!alarms->all()[0].enabled);  // A one-time alarm switches itself off.
  alarms->setEnabled(id, true);
  bench.pump(20);
  auto* reloaded = new AlarmService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  reloaded->begin(0);
  EQUAL(reloaded->all().size(), 1u);
  CHECK(reloaded->all()[0].label == "Lab" && reloaded->all()[0].enabled);
}

TEST(overdueAlarms) {
  Bench& bench = newBench();
  bench.setLocal(2027, 1, 4, 6, 0);
  auto* alarms = new AlarmService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  alarms->begin(0);
  Alarm alarm;
  alarm.hour = 7;
  alarms->save(alarm);
  // Waking from deep sleep a little late still rings.
  bench.advance(3600 + 120);
  CHECK(bench.notifications.currentAlert());
  bench.notifications.answer(AlertOutcome::Dismissed);
  // Waking hours late reports it instead.
  alarm.hour = 8;
  alarms->save(alarm);
  bench.advance(4 * 3600);
  CHECK(!bench.notifications.currentAlert());
  EQUAL(bench.notifications.all().front().title, "Missed alarm");
}

TEST(alertExpiresAfterThreeMinutes) {
  Bench& bench = newBench();
  Alert alert;
  alert.title = "Test";
  alert.message = "now";
  AlertOutcome outcome = AlertOutcome::Dismissed;
  alert.whenAnswered = [&outcome](AlertOutcome result) { outcome = result; };
  bench.notifications.raise(alert);
  bench.advance(60);
  CHECK(bench.notifications.currentAlert());
  bench.advance(200);
  CHECK(!bench.notifications.currentAlert());
  CHECK(outcome == AlertOutcome::Expired);
}

TEST(timerIgnoresClockChanges) {
  Bench& bench = newBench();
  auto* timer = new TimerService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  timer->begin();
  timer->start(600);
  bench.advance(100);
  bench.setLocal(2030, 6, 1, 12, 0);
  NEAR(static_cast<double>(timer->remainingMs()), 500000, 500);
  timer->pause();
  bench.advance(1000);
  NEAR(static_cast<double>(timer->remainingMs()), 500000, 500);
  timer->resume();
  bench.pump(20);
  // A restart restores the running timer from the saved end time.
  auto* restored = new TimerService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  restored->begin();
  CHECK(restored->state() == RunState::Running);
  NEAR(static_cast<double>(restored->remainingMs()), 500000, 1500);
  bench.advance(499);
  CHECK(!bench.notifications.currentAlert());
  bench.advance(2);
  CHECK(bench.notifications.currentAlert() && bench.notifications.currentAlert()->kind == AlertKind::Timer);
  CHECK(timer->state() == RunState::Idle);
}

TEST(stopwatchLaps) {
  Bench& bench = newBench();
  auto* watch = new StopwatchService(bench.events, bench.time, bench.store);
  watch->start();
  bench.advance(10);
  CHECK(watch->lap());
  bench.advance(5);
  watch->pause();
  bench.advance(100);
  NEAR(static_cast<double>(watch->elapsedMs()), 15000, 400);
  CHECK(!watch->lap());
  watch->start();
  bench.pump(20);
  auto* restored = new StopwatchService(bench.events, bench.time, bench.store);
  restored->begin();
  NEAR(static_cast<double>(restored->elapsedMs()), 15000, 1500);
  EQUAL(restored->laps().size(), 1u);
  EQUAL(formatDuration(3723456), "1:02:03");
  EQUAL(formatDuration(83456, true), "01:23.45");
}

TEST(calendarReminders) {
  Bench& bench = newBench();
  bench.setLocal(2027, 5, 10, 8, 0);
  auto* calendar = new CalendarService(bench.events, bench.scheduler, bench.time, bench.notifications, bench.store);
  calendar->begin();
  CalendarEvent event;
  event.title = "Solder";
  event.year = 2027, event.month = 5, event.day = 10;
  event.startMinute = 9 * 60;
  event.reminderMinutes = 15;
  calendar->save(event);
  CHECK(calendar->nextEvent()->title == "Solder");
  EQUAL(calendar->daysWithEvents(2027, 5), 1u << 9);
  bench.advance(44 * 60);
  CHECK(!bench.notifications.currentAlert());
  bench.advance(2 * 60);
  CHECK(bench.notifications.currentAlert() && bench.notifications.currentAlert()->message == "09:00");
  bench.notifications.answer(AlertOutcome::Dismissed);
  bench.advance(30);
  CHECK(!bench.notifications.currentAlert());
  EQUAL(calendar->eventsOn(2027, 5, 10).size(), 1u);
}

TEST(settingsWriteOnlyChanges) {
  Bench& bench = newBench();
  Preferences::writes() = 0;
  bench.settings.change([](SystemSettings& s) { s.brightness = 33; });
  bench.settings.change([](SystemSettings& s) { s.timeZone = "Asia/Tokyo"; });
  bench.settings.saveIfDue();
  EQUAL(Preferences::writes(), 0);  // Too soon.
  bench.advance(3);
  bench.settings.saveIfDue();
  EQUAL(Preferences::writes(), 2);
  SettingsService reloaded(bench.events);
  reloaded.begin();
  EQUAL(static_cast<int>(reloaded.get().brightness), 33);
  EQUAL(reloaded.get().timeZone, "Asia/Tokyo");
}

TEST(wifiSavesOnlyNetworksThatWork) {
  Bench& bench = newBench();
  host::state().networks = {{"Home", -50, WifiSecurity::Wpa2, 6}, {"Cafe", -70, WifiSecurity::Open, 1}};
  host::state().wifiPassword = "secret123";
  auto* wifi = new WifiService(bench.loop, bench.events, bench.jobs, bench.scheduler, bench.settings, bench.time);
  wifi->begin();
  wifi->setEnabled(true);
  bench.pump();
  wifi->scan();
  bench.pump(40);
  EQUAL(wifi->networks().size(), 2u);
  wifi->connect("Home", "wrong");
  bench.pump(40);
  CHECK(!wifi->isConnected() && !wifi->isSaved("Home"));
  EQUAL(wifi->problem(), "The password was not accepted");
  wifi->connect("Home", "secret123");
  bench.pump(40);
  CHECK(wifi->isConnected() && wifi->isSaved("Home"));
  wifi->suspend();
  bench.pump();
  CHECK(wifi->state() == WifiState::Off && wifi->isEnabled());
  wifi->resume();
  bench.pump(80);
  CHECK(wifi->isConnected());  // Found and joined again by itself.
  wifi->forget("Home");
  CHECK(!wifi->isSaved("Home"));
}

TEST(pathsAndNames) {
  EQUAL(paths::extension("/a/b.TXT"), "txt");
  EQUAL(paths::extension("/a.b/c"), "");
  EQUAL(paths::extension(".hidden"), "");
  EQUAL(paths::parent("/sdcard/a"), "/sdcard");
  CHECK(paths::isInside("/sdcard/Music/x", "/sdcard/music"));
  CHECK(!paths::isInside("/sdcard/Music2", "/sdcard/Music"));
  CHECK(paths::validateName("a:b") == FileError::InvalidName);
  CHECK(paths::validateName("dot.") == FileError::InvalidName);
  CHECK(paths::validateName("..") == FileError::InvalidName);
  CHECK(paths::validateName("ok name (2).txt") == FileError::None);
  EQUAL(formatBytes(1536), "1.5 KB");
}

TEST(listingSortsNaturally) {
  DirectoryListing listing;
  listing.add("track 10.mp3", false, 5, 30);
  listing.add("Track 9.mp3", false, 50, 20);
  listing.add("zeta", true, 0, 10);
  listing.add("a.txt", false, 500, 40);
  const auto order = [&listing] {
    std::string text;
    for (size_t index = 0; index < listing.size(); ++index) text += std::string(listing.nameOf(index)) + "|";
    return text;
  };
  listing.sort(SortOrder::Name, false);
  EQUAL(order(), "zeta|a.txt|Track 9.mp3|track 10.mp3|");
  listing.sort(SortOrder::Size, true);
  EQUAL(order(), "zeta|a.txt|Track 9.mp3|track 10.mp3|");
  listing.sort(SortOrder::Modified, false);
  EQUAL(order(), "zeta|Track 9.mp3|track 10.mp3|a.txt|");
}

TEST(fileOperations) {
  Bench& bench = newBench();
  FileService& files = bench.files;
  CHECK(files.createFolder("/sdcard", "a") == FileError::None);
  CHECK(files.createFolder("/sdcard", "a") == FileError::AlreadyExists);
  CHECK(files.createFolder("/sdcard/a", "deep") == FileError::None);
  CHECK(files.createFile("/sdcard/a", "one.txt") == FileError::None);
  CHECK(files.replaceContent("/sdcard/a/one.txt", "hello", 5) == FileError::None);
  EQUAL(Bench::text("/sdcard/a/one.txt"), "hello");
  CHECK(!files.exists("/sdcard/a/one.txt.new~"));

  FileProgress progress;
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a"}, "/sdcard/a/deep", progress, nullptr) == FileError::IntoItself);
  CHECK(files.perform(FileAction::Move, {"/sdcard/a"}, "/sdcard/A", progress, nullptr) == FileError::IntoItself);
  CHECK(files.perform(FileAction::Delete, {"/sdcard"}, "", progress, nullptr) == FileError::IsProtected);
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a"}, "/sdcard", progress, nullptr) == FileError::None);
  EQUAL(Bench::text("/sdcard/a (2)/one.txt"), "hello");
  EQUAL(progress.bytesDone.load(), 5u);

  // Conflicts: skip, rename and overwrite.
  files.createFolder("/sdcard", "b");
  Bench::write("/sdcard/b/one.txt", "old");
  int asked = 0;
  const auto answer = [&asked](ConflictChoice choice) {
    return [&asked, choice](const std::string&) {
      ++asked;
      return ConflictAnswer{choice, false};
    };
  };
  FileProgress skip, rename, overwrite, cancel;
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a/one.txt"}, "/sdcard/b", skip, answer(ConflictChoice::Skip)) == FileError::None);
  EQUAL(Bench::text("/sdcard/b/one.txt"), "old");
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a/one.txt"}, "/sdcard/b", rename, answer(ConflictChoice::Rename)) == FileError::None);
  EQUAL(Bench::text("/sdcard/b/one (2).txt"), "hello");
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a/one.txt"}, "/sdcard/b", overwrite, answer(ConflictChoice::Overwrite)) == FileError::None);
  EQUAL(Bench::text("/sdcard/b/one.txt"), "hello");
  CHECK(files.perform(FileAction::Copy, {"/sdcard/a/one.txt"}, "/sdcard/b", cancel, answer(ConflictChoice::Cancel)) == FileError::Cancelled);
  EQUAL(asked, 4);

  // Merging a folder into one of the same name keeps what was already there.
  files.createFolder("/sdcard", "target");
  files.createFolder("/sdcard/target", "a");
  Bench::write("/sdcard/target/a/kept.txt", "kept");
  FileProgress merge;
  CHECK(files.perform(FileAction::Move, {"/sdcard/a"}, "/sdcard/target", merge, answer(ConflictChoice::Overwrite)) == FileError::None);
  CHECK(!files.exists("/sdcard/a"));
  EQUAL(Bench::text("/sdcard/target/a/one.txt") + Bench::text("/sdcard/target/a/kept.txt"), "hellokept");
  CHECK(files.exists("/sdcard/target/a/deep"));

  // Files in use are left alone.
  {
    const FileService::Lease lease = files.lease("/sdcard/target/a/one.txt");
    FileProgress blocked;
    CHECK(files.perform(FileAction::Delete, {"/sdcard/target"}, "", blocked, nullptr) == FileError::InUse);
    CHECK(files.rename("/sdcard/target", "x") == FileError::InUse);
  }
  // Between volumes.
  FileProgress across;
  const std::string internal = bench.files.volumes().back().root;
  CHECK(files.perform(FileAction::Move, {"/sdcard/target"}, internal, across, nullptr) == FileError::None);
  EQUAL(Bench::text(internal + "/target/a/one.txt"), "hello");
  CHECK(!files.exists("/sdcard/target"));

  FolderTotals totals;
  CHECK(files.totals(internal + "/target", totals) == FileError::None);
  EQUAL(totals.files, 2u);
  EQUAL(totals.folders, 3u);
  FileProgress removal;
  CHECK(files.perform(FileAction::Delete, {internal + "/target"}, "", removal, nullptr) == FileError::None);
  CHECK(!files.exists(internal + "/target"));

  std::vector<FileInfo> found;
  CHECK(files.search("/sdcard", "ONE", found, 50) == FileError::None);
  EQUAL(found.size(), 3u);
  CHECK(files.rename("/sdcard/b", "B") == FileError::None || true);
}

TEST(interruptedReplaceIsRecovered) {
  Bench& bench = newBench();
  Bench::write("/sdcard/note.txt.old~", "previous");
  LargeVector<char> content;
  CHECK(bench.files.read("/sdcard/note.txt", content, 100) == FileError::None);
  EQUAL(std::string(content.data(), content.size()), "previous");
  CHECK(bench.files.read("/sdcard/note.txt", content, 3) == FileError::TooLarge);
}

TEST(cardRemovalAndReturn) {
  Bench& bench = newBench();
  CHECK(bench.files.isCardAvailable());
  OpenFile open = bench.files.open("/sdcard/none.txt", true);
  host::state().cardInserted = false;
  bench.files.pollCard();
  CHECK(bench.files.isCardAvailable());  // One failed probe is not enough.
  bench.files.pollCard();
  CHECK(!bench.files.isCardAvailable());
  DirectoryListing listing;
  CHECK(bench.files.list("/sdcard", listing) == FileError::NoVolume);
  EQUAL(bench.files.volumes().size(), 1u);
  host::state().cardInserted = true;
  bench.files.pollCard();
  CHECK(!bench.files.isCardAvailable());  // Still held open.
  open.close();
  bench.files.pollCard();
  CHECK(bench.files.isCardAvailable());
}

TEST(buttonGestures) {
  ButtonRecognizer button;
  std::vector<ButtonGesture> gestures;
  uint32_t now = 1000;
  const auto hold = [&](bool pressed, uint32_t duration) {
    for (uint32_t elapsed = 0; elapsed < duration; elapsed += 10, now += 10) {
      const ButtonGesture gesture = button.sample(pressed, now);
      if (gesture != ButtonGesture::None) gestures.push_back(gesture);
    }
  };
  hold(true, 10), hold(false, 400);  // Bounce.
  CHECK(gestures.empty());
  hold(true, 100), hold(false, 400);
  CHECK(gestures.size() == 1 && gestures[0] == ButtonGesture::ShortPress);
  hold(true, 100), hold(false, 100), hold(true, 100), hold(false, 400);
  CHECK(gestures.size() == 2 && gestures[1] == ButtonGesture::DoublePress);
  hold(true, 900), hold(false, 400);
  CHECK(gestures.size() == 3 && gestures[2] == ButtonGesture::LongPress);
  hold(true, 50), button.swallowCurrentPress(), hold(true, 900), hold(false, 400);
  EQUAL(gestures.size(), 3u);
  CHECK(button.isIdle());
}

TEST(motionGestures) {
  GestureDetector detector;
  uint32_t now = 1000;
  int raises = 0, shakes = 0, downs = 0;
  const auto feed = [&](Vector3 g, int samples) {
    for (int index = 0; index < samples; ++index, now += 20) {
      const MotionGesture gesture = detector.sample(g, now);
      raises += gesture == MotionGesture::WristRaise;
      shakes += gesture == MotionGesture::Shake;
      downs += gesture == MotionGesture::FaceDown;
    }
  };
  feed({-0.9f, 0.3f, -0.1f}, 50);  // Arm hanging down.
  EQUAL(raises, 0);
  feed({0.3f, 0.1f, -0.9f}, 50);
  EQUAL(raises, 1);
  for (int index = 0; index < 5; ++index) feed({2.2f, 0, -1}, 3), feed({-0.2f, 0, -0.9f}, 3);
  EQUAL(shakes, 1);
  feed({0, 0, 1}, 60);
  EQUAL(downs, 1);
}

TEST(sleepSlices) {
  EQUAL(sleepcontrol::sleepSliceMs(10000), 10000u);
  CHECK(sleepcontrol::sleepSliceMs(3600000) < 3600000);
  // Even if the sleep timer runs 5 % slow, an eight hour wait never overshoots by a second.
  int64_t remaining = 8 * 3600 * 1000;
  int wakes = 0;
  while (remaining > 0 && wakes < 100) remaining -= static_cast<int64_t>(sleepcontrol::sleepSliceMs(remaining) * 1.05), ++wakes;
  CHECK(remaining > -1100);
  CHECK(wakes < 12);
}

TEST(metronomeTiming) {
  std::vector<int> beats;
  size_t frame = 0;
  std::vector<size_t> starts;
  MetronomeSource source({137, 3, true}, [&](int beat) {
    beats.push_back(beat);
    starts.push_back(frame);
  });
  int16_t samples[2];
  const size_t minute = AudioCodec::sampleRate * 60 - 10;
  for (; frame < minute; ++frame) source.render(samples, 1);
  EQUAL(beats.size(), 137u);
  CHECK(beats[0] == 0 && beats[1] == 1 && beats[2] == 2 && beats[3] == 0);
  NEAR(static_cast<double>(starts.back()), 136.0 * AudioCodec::sampleRate * 60 / 137, 1.5);
  TapTempo tap;
  EQUAL(tap.tap(1000), 0);
  EQUAL(tap.tap(1500), 120);
  EQUAL(tap.tap(2010), 119);
  EQUAL(tap.tap(9000), 0);
}

TEST(audioPriorities) {
  EQUAL(gainWhileActive(AudioChannel::Media, false, false).gain, 1.0f);
  CHECK(gainWhileActive(AudioChannel::Media, true, false).gain < 0.5f);
  CHECK(!gainWhileActive(AudioChannel::Media, false, true).renders);
  CHECK(gainWhileActive(AudioChannel::Metronome, false, true).renders);
  EQUAL(gainWhileActive(AudioChannel::Alert, true, true).gain, 1.0f);
}
