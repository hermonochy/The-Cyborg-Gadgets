#pragma once

#include <string>

#include "../media/WavRecorder.h"
#include "JsonStore.h"
#include "MediaPlayer.h"
#include "NotificationService.h"
#include "PowerService.h"
#include "TimeService.h"

namespace cyborg {

enum class RecorderState : uint8_t { Idle, Recording, Paused };

// Sound recording that continues whichever application is open and with the screen off. The shell shows an indicator
// the whole time.
class RecorderService {
 public:
  RecorderService(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, FileService& fileService, AudioService& audioService,
                  MediaPlayer& mediaPlayer, NotificationService& notificationService, PowerService& powerService, TimeService& timeService,
                  JsonStore& jsonStore)
      : loop(mainLoop), events(eventBus), jobs(jobRunner), files(fileService), media(mediaPlayer), notifications(notificationService),
        power(powerService), time(timeService), store(jsonStore), recorder(fileService, audioService) {}

  void begin();

  bool start();  // False with problem() set when it cannot record.
  void pause();
  void resume();
  void stop();
  void finishNow();  // Stops and waits, for use just before the watch switches off.

  RecorderState state() const { return current; }
  uint32_t elapsedMs() const { return recorder.recordedMs(); }
  int level() const { return current == RecorderState::Recording ? recorder.level() : 0; }
  std::vector<uint8_t> recentPeaks(size_t count) const { return recorder.recentPeaks(count); }
  const std::string& path() const { return currentPath; }  // Also of the last recording.
  const std::string& problem() const { return lastProblem; }

  RecordingQuality quality() const { return chosenQuality; }
  void setQuality(RecordingQuality quality);
  std::string folder() const;
  void setFolder(const std::string& folder);

  void measureSpace();              // Asks the storage in the background; RecorderChanged follows.
  int64_t secondsLeft() const;      // At the chosen quality. Negative while unknown.

 private:
  void save();
  void handleEnd(const std::string& problem);

  MainLoop& loop;
  EventBus& events;
  JobRunner& jobs;
  FileService& files;
  MediaPlayer& media;
  NotificationService& notifications;
  PowerService& power;
  TimeService& time;
  JsonStore& store;
  WavRecorder recorder;
  PowerService::KeepAwake awake;
  RecorderState current = RecorderState::Idle;
  RecordingQuality chosenQuality = RecordingQuality::Standard;
  std::string chosenFolder;
  std::string currentPath;
  std::string lastProblem;
  uint64_t freeBytes = 0;
  bool isSpaceKnown = false;
};

}  // namespace cyborg
