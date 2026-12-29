#include "RecorderService.h"

#include <algorithm>
#include <cstdio>

#include "../config/Icons.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "recorder";
constexpr const char* defaultFolderName = "Recordings";
constexpr uint64_t reservedBytes = 2 * 1024 * 1024;  // Room for the system to keep saving its own files.

}  // namespace

void RecorderService::begin() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!store.load(storeName, document)) return;
  chosenQuality = static_cast<RecordingQuality>(std::clamp(document["quality"] | 1, 0, recordingQualityCount - 1));
  chosenFolder = document["folder"] | "";
}

void RecorderService::save() {
  JsonDocument document(LargeJsonAllocator::instance());
  document["quality"] = static_cast<int>(chosenQuality);
  document["folder"] = chosenFolder;
  store.save(storeName, document);
}

void RecorderService::setQuality(RecordingQuality quality) {
  chosenQuality = quality;
  save();
}

void RecorderService::setFolder(const std::string& folder) {
  chosenFolder = folder;
  save();
  measureSpace();
}

std::string RecorderService::folder() const {
  if (!chosenFolder.empty() && files.isAvailable(chosenFolder) && files.exists(chosenFolder)) return chosenFolder;
  return paths::join(files.defaultFolder(), defaultFolderName);
}

void RecorderService::measureSpace() {
  isSpaceKnown = false;
  const auto space = std::make_shared<VolumeSpace>();
  jobs.submit([this, space, folder = folder()] { *space = files.spaceOf(folder); },
              [this, space] {
                isSpaceKnown = space->totalBytes > 0;
                freeBytes = space->totalBytes - std::min(space->usedBytes, space->totalBytes);
                events.post({EventType::RecorderChanged});
              });
}

int64_t RecorderService::secondsLeft() const {
  if (!isSpaceKnown) return -1;
  const uint64_t used = current == RecorderState::Idle ? 0 : static_cast<uint64_t>(elapsedMs()) * formatOf(chosenQuality).bytesPerSecond() / 1000;
  const uint64_t usable = freeBytes > reservedBytes + used ? freeBytes - reservedBytes - used : 0;
  return static_cast<int64_t>(usable / formatOf(chosenQuality).bytesPerSecond());
}

bool RecorderService::start() {
  if (current != RecorderState::Idle) return false;
  const std::string target = folder();
  if (!files.exists(target)) files.createFolder(paths::parent(target), paths::name(target));
  const CivilTime now = time.now();
  char name[48];
  snprintf(name, sizeof(name), "Recording %04d-%02d-%02d %02d.%02d.%02d.wav", now.year, now.month, now.day, now.hour, now.minute, now.second);
  currentPath = paths::join(target, files.unusedName(target, name));
  lastProblem.clear();
  if (isSpaceKnown && secondsLeft() < 5) {
    lastProblem = "There is no room left on the storage.";
    return false;
  }
  if (media.state() == PlaybackState::Playing) media.pause();  // Otherwise it would be on the recording.
  const uint64_t limit = isSpaceKnown ? freeBytes - reservedBytes : UINT64_MAX;
  const bool started = recorder.start(currentPath, chosenQuality, limit, [this](const char* problem) {
    if (problem) loop.post([this, text = std::string(problem)] { handleEnd(text); });
    loop.post([this] { events.post({EventType::FilesChanged}); });
  });
  if (!started) {
    lastProblem = files.isAvailable(target) ? "The microphones are in use or did not answer." : "The storage is not available.";
    return false;
  }
  awake = power.keepAwake(AwakeLock::System);
  current = RecorderState::Recording;
  events.post({EventType::RecorderChanged});
  return true;
}

void RecorderService::pause() {
  if (current != RecorderState::Recording) return;
  recorder.setPaused(true);
  current = RecorderState::Paused;
  events.post({EventType::RecorderChanged});
}

void RecorderService::resume() {
  if (current != RecorderState::Paused) return;
  recorder.setPaused(false);
  current = RecorderState::Recording;
  events.post({EventType::RecorderChanged});
}

void RecorderService::stop() {
  if (current == RecorderState::Idle) return;
  recorder.stop();
  awake.release();
  current = RecorderState::Idle;
  events.post({EventType::RecorderChanged});
  measureSpace();
}

void RecorderService::finishNow() {
  stop();
  recorder.waitUntilWritten();
}

void RecorderService::handleEnd(const std::string& problem) {
  if (current == RecorderState::Idle) return;
  lastProblem = problem;
  notifications.post(icons::microphone, "Recording stopped", problem + ". What was recorded has been kept.", "recorder");
  stop();
}

}  // namespace cyborg
