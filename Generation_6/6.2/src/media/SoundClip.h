#pragma once

#include <memory>
#include <string>

#include "../services/AudioService.h"
#include "../services/FileService.h"

namespace cyborg {

// A short sound held in PSRAM, ready to be played at once and as often as needed.
class SoundClip {
 public:
  // Decodes any supported file. Blocks, so it belongs on a background task. Empty when the file cannot be played.
  static std::shared_ptr<const SoundClip> load(FileService& files, const std::string& path, uint32_t longestMs = 15000);

  const int16_t* frames() const { return samples.get(); }  // Stereo at AudioCodec::sampleRate.
  size_t length() const { return count; }

 private:
  HeapArray<int16_t> samples;
  size_t count = 0;
};

class ClipSource : public AudioSource {
 public:
  explicit ClipSource(std::shared_ptr<const SoundClip> sound) : clip(std::move(sound)) {}
  size_t render(int16_t* frames, size_t count) override;

 private:
  std::shared_ptr<const SoundClip> clip;
  size_t position = 0;
};

}  // namespace cyborg
