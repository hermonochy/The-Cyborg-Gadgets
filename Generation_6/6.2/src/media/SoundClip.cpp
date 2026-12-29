#include "SoundClip.h"

#include <algorithm>
#include <cstring>

#include "AudioDecoder.h"
#include "Resampler.h"

namespace cyborg {

std::shared_ptr<const SoundClip> SoundClip::load(FileService& files, const std::string& path, uint32_t longestMs) {
  const std::unique_ptr<AudioDecoder> decoder = openAudio(files, path);
  if (!decoder || decoder->info().sampleRate == 0) return nullptr;
  // MP3 files without an index only estimate their length, so a little is added.
  const uint32_t expectedMs = decoder->info().durationMs == 0 ? longestMs : std::min(longestMs, decoder->info().durationMs + 300);
  const size_t capacity = static_cast<size_t>(expectedMs) * AudioCodec::sampleRate / 1000;
  const auto clip = std::make_shared<SoundClip>();
  clip->samples = allocateLarge<int16_t>(capacity * 2);
  const HeapArray<int16_t> block = allocateLarge<int16_t>(AudioDecoder::maximumBlockFrames * 2);
  if (!clip->samples || !block) return nullptr;
  Resampler resampler;
  resampler.configure(decoder->info().sampleRate, decoder->info().channels, AudioCodec::sampleRate);
  while (clip->count < capacity) {
    size_t frames = decoder->decode(block.get());
    if (frames == 0) break;
    const int16_t* input = block.get();
    for (;;) {
      size_t consumed = 0;
      const size_t produced = resampler.process(input, frames, consumed, clip->samples.get() + clip->count * 2, capacity - clip->count);
      clip->count += produced;
      input += consumed * decoder->info().channels;
      frames -= consumed;
      if (produced == 0 || clip->count == capacity) break;
    }
  }
  return clip->count > 0 ? clip : nullptr;
}

size_t ClipSource::render(int16_t* frames, size_t count) {
  const size_t held = std::min(count, clip->length() - position);
  std::memcpy(frames, clip->frames() + position * 2, held * 2 * sizeof(int16_t));
  position += held;
  return held;
}

}  // namespace cyborg
