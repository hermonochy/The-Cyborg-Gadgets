#pragma once

#include <atomic>
#include <memory>
#include <string>

#include "../services/AudioService.h"
#include "../services/FileService.h"
#include "RingBuffer.h"

namespace cyborg {

// Records the microphones to a 16-bit mono WAV file. Sound passes through a PSRAM buffer, so a slow
// moment on the SD card does not lose any of it.
class WavRecorder {
 public:
  WavRecorder(FileService& fileService, AudioService& audioService) : files(fileService), audio(audioService) {}
  ~WavRecorder() { stop(); }

  bool start(const std::string& path);
  void stop();  // Waits for the rest to be written.
  bool isRecording() const { return state != nullptr; }
  uint32_t recordedMs() const;
  int level() const;  // Peak of the last block, 0 to 100.

 private:
  struct State;
  static void write(const std::shared_ptr<State>& state);

  FileService& files;
  AudioService& audio;
  std::shared_ptr<State> state;
};

}  // namespace cyborg
