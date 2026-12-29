#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../services/AudioService.h"
#include "../services/FileService.h"

namespace cyborg {

enum class RecordingQuality : uint8_t { Low, Standard, High, Stereo };
inline constexpr int recordingQualityCount = 4;

struct RecordingFormat {
  const char* name;
  const char* description;
  uint32_t sampleRate;
  uint8_t channels;
  constexpr uint32_t bytesPerSecond() const { return sampleRate * channels * 2; }
};
const RecordingFormat& formatOf(RecordingQuality quality);

// Records the microphones to a 16-bit WAV file. Sound passes through a PSRAM buffer, so a slow moment on the SD
// card does not lose any of it. The file's header is brought up to date every few seconds: after a power cut the
// recording still plays, up to the last update.
class WavRecorder {
 public:
  // whenEnded runs on the writing task once the file is closed. The text says what went wrong, if anything.
  using Ended = std::function<void(const char* problem)>;

  WavRecorder(FileService& fileService, AudioService& audioService) : files(fileService), audio(audioService) {}
  ~WavRecorder() { stop(); }

  bool start(const std::string& path, RecordingQuality quality, uint64_t largestBytes, Ended whenEnded);
  void setPaused(bool paused);
  void stop();       // Returns at once; the rest is written in the background.
  void waitUntilWritten();
  bool isRecording() const { return state != nullptr; }
  uint32_t recordedMs() const;
  int level() const;  // Peak of the last moments, 0 to 100.

  // Loudness over time, one value from 0 to 255 for each twentieth of a second, oldest first.
  std::vector<uint8_t> recentPeaks(size_t count) const;

 private:
  struct State;
  static void write(const std::shared_ptr<State>& state);

  FileService& files;
  AudioService& audio;
  std::shared_ptr<State> state;
  std::weak_ptr<State> finishing;
};

}  // namespace cyborg
