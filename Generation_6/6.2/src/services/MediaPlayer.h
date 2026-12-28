#pragma once

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "../core/JobRunner.h"
#include "../media/AudioDecoder.h"
#include "../media/StreamSource.h"
#include "AudioService.h"
#include "FileService.h"
#include "PowerService.h"

namespace cyborg {

enum class PlaybackState : uint8_t { Stopped, Loading, Playing, Paused };
enum class RepeatMode : uint8_t { Off, All, One };

// Plays the audio files of a folder in the background, whichever application is open.
class MediaPlayer {
 public:
  MediaPlayer(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, FileService& fileService, AudioService& audioService,
              PowerService& powerService);

  void begin();

  void play(const std::string& path);  // The folder's other audio files become the playlist.
  void togglePause();
  void pause();
  void resume();
  void stop();
  void next();
  void previous();  // Restarts the track first if it has been playing for a few seconds.
  void seek(uint32_t milliseconds);
  void setRepeat(RepeatMode mode) { repeatMode = mode; }

  PlaybackState state() const { return current; }
  RepeatMode repeat() const { return repeatMode; }
  const std::string& path() const { return trackPath; }
  const AudioInfo& track() const { return trackInfo; }
  uint32_t positionMs() const;
  size_t trackNumber() const { return playlistIndex + 1; }
  size_t trackCount() const { return playlist.size(); }
  const std::string& problem() const { return lastProblem; }

 private:
  struct Session;

  void startTrack(const std::string& path);
  void endSession();
  void handleTrackEnd(uint32_t sessionId);
  bool step(int direction, bool automatic);
  static void decode(const std::shared_ptr<Session>& session);

  MainLoop& loop;
  EventBus& events;
  JobRunner& jobs;
  FileService& files;
  AudioService& audio;
  PowerService& power;
  EventBus::Subscription subscription;
  std::shared_ptr<Session> session;
  PowerService::KeepAwake awake;
  FileService::Lease lease;
  std::vector<std::string> playlist;
  std::string playlistFolder;
  size_t playlistIndex = 0;
  std::string trackPath;
  AudioInfo trackInfo;
  std::string lastProblem;
  PlaybackState current = PlaybackState::Stopped;
  RepeatMode repeatMode = RepeatMode::Off;
  uint32_t lastSessionId = 0;
  int consecutiveFailures = 0;
};

}  // namespace cyborg
