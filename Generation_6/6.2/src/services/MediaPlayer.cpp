#include "MediaPlayer.h"

#include <algorithm>

#include "../core/Log.h"
#include "FileAssociations.h"

namespace cyborg {

namespace {

constexpr TaskConfig decoderTask{"music", 20480, 4, Core::System, true};
constexpr size_t bufferFrames = 65536;  // About 1.5 seconds; rides out slow SD card moments.
constexpr uint32_t restartInsteadAfterMs = 4000;
constexpr uint32_t noSeek = UINT32_MAX;

}  // namespace

// One playing track. Shared with the decoding task, which may outlive the player's interest in it.
struct MediaPlayer::Session {
  uint32_t id = 0;
  std::unique_ptr<AudioDecoder> decoder;
  std::shared_ptr<StreamSource> stream = std::make_shared<StreamSource>();
  std::atomic<bool> cancelled{false};
  std::atomic<uint32_t> seekTarget{noSeek};
  std::function<void()> whenFinished;
};

MediaPlayer::MediaPlayer(MainLoop& mainLoop, EventBus& eventBus, JobRunner& jobRunner, FileService& fileService, AudioService& audioService,
                         PowerService& powerService)
    : loop(mainLoop), events(eventBus), jobs(jobRunner), files(fileService), audio(audioService), power(powerService) {}

void MediaPlayer::begin() {
  subscription = events.subscribe([this](const Event& event) {
    if (event.type == EventType::StorageChanged && session && !files.isAvailable(trackPath)) {
      stop();
      lastProblem = "The SD card was removed";
      events.post({EventType::MediaChanged});
    }
  });
}

void MediaPlayer::decode(const std::shared_ptr<Session>& session) {
  AudioDecoder& decoder = *session->decoder;
  StreamSource& stream = *session->stream;
  const HeapArray<int16_t> samples = allocateLarge<int16_t>(AudioDecoder::maximumBlockFrames * 2);
  while (samples && !session->cancelled) {
    const uint32_t target = session->seekTarget.exchange(noSeek);
    if (target != noSeek) {
      stream.flush(target);
      if (!decoder.seek(target)) break;
      stream.configure(decoder.info().sampleRate, decoder.info().channels);
    }
    const size_t frames = decoder.decode(samples.get());
    if (frames == 0) {
      stream.finish();
      // Stay until the last sound has played, because the listener may still seek back.
      while (!session->cancelled && session->seekTarget == noSeek && !stream.isDrained()) sleepMs(20);
      if (session->seekTarget == noSeek) break;
      continue;
    }
    if (!stream.push(samples.get(), frames)) break;
  }
  if (!session->cancelled) session->whenFinished();
}

void MediaPlayer::play(const std::string& path) {
  const std::string folder = paths::parent(path);
  consecutiveFailures = 0;
  if (folder == playlistFolder && !playlist.empty()) {
    const auto position = std::find(playlist.begin(), playlist.end(), path);
    if (position != playlist.end()) {
      playlistIndex = static_cast<size_t>(position - playlist.begin());
      startTrack(path);
      return;
    }
  }
  playlistFolder = folder;
  playlist = {path};
  playlistIndex = 0;
  startTrack(path);
  auto listing = std::make_shared<DirectoryListing>();
  jobs.submit(
      [this, listing, folder] {
        files.list(folder, *listing);
        listing->sort(SortOrder::Name, false);
      },
      [this, listing, folder] {
        if (folder != playlistFolder) return;
        std::vector<std::string> tracks;
        for (size_t index = 0; index < listing->size(); ++index) {
          if (!(*listing)[index].isFolder && kindOfFile(listing->nameOf(index)) == FileKind::Audio) {
            tracks.push_back(paths::join(folder, listing->nameOf(index)));
          }
        }
        const auto position = std::find(tracks.begin(), tracks.end(), trackPath);
        if (position == tracks.end()) return;
        playlistIndex = static_cast<size_t>(position - tracks.begin());
        playlist = std::move(tracks);
        events.post({EventType::MediaChanged});
      });
}

void MediaPlayer::startTrack(const std::string& path) {
  endSession();
  trackPath = path;
  trackInfo = {};
  lastProblem.clear();
  current = PlaybackState::Loading;
  awake = power.keepAwake(AwakeLock::System);
  lease = files.lease(path);

  session = std::make_shared<Session>();
  session->id = ++lastSessionId;
  jobs.submit([this, opened = session] { opened->decoder = openAudio(files, trackPath); },
              [this, opened = session] {
                if (opened != session) return;  // Another track was chosen meanwhile.
                bool isStarted = false;
                if (opened->decoder && opened->stream->allocate(bufferFrames)) {
                  trackInfo = opened->decoder->info();
                  opened->stream->configure(trackInfo.sampleRate, trackInfo.channels);
                  opened->whenFinished = [this, id = opened->id] { loop.post([this, id] { handleTrackEnd(id); }); };
                  isStarted = startTask(decoderTask, [opened] { decode(opened); });
                }
                if (!isStarted) {
                  lastProblem = opened->decoder ? "Not enough memory" : "This file cannot be played";
                  logWarning("media", "%s: %s", trackPath.c_str(), lastProblem.c_str());
                  // Skips damaged files in a playlist, but gives up rather than spin through a folder of them.
                  if (++consecutiveFailures < static_cast<int>(playlist.size()) && step(1, true)) return;
                  const std::string problem = lastProblem;
                  stop();
                  lastProblem = problem;
                  return;
                }
                consecutiveFailures = 0;
                current = PlaybackState::Playing;
                audio.play(AudioChannel::Media, opened->stream);
                events.post({EventType::MediaChanged});
              });
  events.post({EventType::MediaChanged});
}

void MediaPlayer::endSession() {
  if (!session) return;
  session->cancelled = true;
  session->stream->stop();
  if (current == PlaybackState::Playing) audio.stop(AudioChannel::Media);
  session.reset();
}

void MediaPlayer::handleTrackEnd(uint32_t sessionId) {
  if (!session || session->id != sessionId) return;
  if (repeatMode == RepeatMode::One) {
    startTrack(trackPath);
  } else if (!step(1, true)) {
    stop();
  }
}

bool MediaPlayer::step(int direction, bool automatic) {
  if (playlist.empty()) return false;
  const int count = static_cast<int>(playlist.size());
  int target = static_cast<int>(playlistIndex) + direction;
  if (target < 0 || target >= count) {
    if (automatic && repeatMode != RepeatMode::All) return false;
    target = (target + count) % count;
  }
  playlistIndex = static_cast<size_t>(target);
  startTrack(playlist[playlistIndex]);
  return true;
}

void MediaPlayer::next() {
  consecutiveFailures = 0;
  step(1, false);
}

void MediaPlayer::previous() {
  consecutiveFailures = 0;
  if (positionMs() > restartInsteadAfterMs) {
    seek(0);
  } else {
    step(-1, false);
  }
}

void MediaPlayer::pause() {
  if (current != PlaybackState::Playing) return;
  audio.stop(AudioChannel::Media);
  current = PlaybackState::Paused;
  awake.release();
  events.post({EventType::MediaChanged});
}

void MediaPlayer::resume() {
  if (current != PlaybackState::Paused || !session) return;
  awake = power.keepAwake(AwakeLock::System);
  current = PlaybackState::Playing;
  audio.play(AudioChannel::Media, session->stream);
  events.post({EventType::MediaChanged});
}

void MediaPlayer::togglePause() {
  if (current == PlaybackState::Playing) {
    pause();
  } else if (current == PlaybackState::Paused) {
    resume();
  } else if (current == PlaybackState::Stopped && !trackPath.empty()) {
    startTrack(trackPath);
  }
}

void MediaPlayer::stop() {
  endSession();
  awake.release();
  lease.release();
  current = PlaybackState::Stopped;
  events.post({EventType::MediaChanged});
}

void MediaPlayer::seek(uint32_t milliseconds) {
  if (session) session->seekTarget = std::min(milliseconds, trackInfo.durationMs);
}

uint32_t MediaPlayer::positionMs() const {
  if (!session) return 0;
  const uint32_t target = session->seekTarget;
  return target != noSeek ? target : session->stream->audiblePositionMs();
}

}  // namespace cyborg
