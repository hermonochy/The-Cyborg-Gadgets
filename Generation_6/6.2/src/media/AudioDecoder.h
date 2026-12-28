#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "../services/FileService.h"

namespace cyborg {

struct AudioInfo {
  uint32_t sampleRate = 0;
  uint8_t channels = 0;
  uint32_t durationMs = 0;
  uint32_t bitsPerSecond = 0;
  std::string title;   // From ID3 tags; may be empty.
  std::string artist;
};

// Decodes one file format to interleaved 16-bit samples, reading from storage in small blocks.
// To support another format, derive from this and add it to openAudio() and supportedAudioExtensions.
class AudioDecoder {
 public:
  static constexpr size_t maximumBlockFrames = 1152;

  virtual ~AudioDecoder() = default;
  virtual bool open(OpenFile file) = 0;
  // Fills up to maximumBlockFrames frames in the source's own rate and channel count. Zero means the end.
  virtual size_t decode(int16_t* samples) = 0;
  virtual bool seek(uint32_t milliseconds) = 0;
  const AudioInfo& info() const { return details; }

 protected:
  AudioInfo details;
};

extern const char* const supportedAudioExtensions[];  // Ends with nullptr.

// Chooses a decoder from the file's contents. Returns an empty pointer for unsupported or damaged files.
std::unique_ptr<AudioDecoder> openAudio(FileService& files, const std::string& path);

}  // namespace cyborg
