#pragma once

#include <atomic>
#include <memory>
#include <string>

#include "../core/JobRunner.h"
#include "../media/BlockScaler.h"
#include "../media/Movie.h"
#include "../media/StreamSource.h"
#include "AudioService.h"
#include "FileService.h"

namespace cyborg {

struct VideoFrame {
  const uint16_t* pixels = nullptr;  // RGB565
  int width = 0;
  int height = 0;
};

struct VideoStatistics {
  uint32_t shown = 0;
  uint32_t dropped = 0;
  uint32_t averageDecodeMs = 0;
};

struct VideoView {
  int width = 0;
  int height = 0;
  PictureFit fit = PictureFit::Fit;
};

enum class VideoState : uint8_t { Closed, Opening, Playing, Paused, Ended, Failed };

// Plays every video that openMovie() can read. One task reads the file and feeds sound to the mixer; another decodes
// pictures and shows each when the sound reaches it. Pictures that are late are not drawn, and when decoding falls far
// behind it goes on from the next picture that stands on its own, so the two never drift apart.
class VideoPlayer {
 public:
  VideoPlayer(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, FileService& fileService, AudioService& audioService)
      : loop(mainLoop), events(eventBus), jobs(jobRunner), files(fileService), audio(audioService) {}

  // whenFrameReady runs on the interface task; fetch the picture with currentFrame().
  void open(const std::string& path, const VideoView& view, std::function<void()> whenFrameReady);
  void close();

  void setView(const VideoView& view);  // Takes effect at once, also while paused, and does not disturb the sound.
  void pause();
  void resume();  // Starts again from the beginning after the end.
  void seek(uint32_t milliseconds);  // Continues playing from there after the end.
  bool canSeek() const;

  VideoState state() const { return current; }
  uint32_t positionMs() const;
  uint32_t durationMs() const;
  MovieInfo info() const;
  VideoStatistics statistics() const;
  const std::string& problem() const { return lastProblem; }

  // Hands over the newest picture. It stays valid until the next call or close().
  VideoFrame currentFrame();

 private:
  struct Session;

  bool start(const std::shared_ptr<Session>& opened);
  void startClock();
  void handleEnd(uint32_t sessionId);
  static bool prepare(FileService& files, Session& session);
  static void readFile(const std::shared_ptr<Session>& session);
  static void showPictures(const std::shared_ptr<Session>& session);

  MainLoop& loop;
  EventBus& events;
  JobRunner& jobs;
  FileService& files;
  AudioService& audio;
  FileService::Lease lease;
  std::shared_ptr<Session> session;
  std::string lastProblem;
  VideoState current = VideoState::Closed;
  uint32_t lastSessionId = 0;
};

}  // namespace cyborg
