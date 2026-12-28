#pragma once

#include "../services/AudioService.h"
#include "Resampler.h"
#include "RingBuffer.h"

namespace cyborg {

// Carries decoded audio from a decoding task to the mixer and keeps the playback clock, which video follows.
class StreamSource : public AudioSource {
 public:
  bool allocate(size_t frames) { return ring.allocate(frames * 2); }
  void configure(uint32_t sampleRate, uint8_t channels) { resampler.configure(sampleRate, channels, AudioCodec::sampleRate); }

  // Decoding task: blocks while the buffer is full. Returns false once stopped or flushed.
  bool push(const int16_t* samples, size_t frames);
  void finish() { ended = true; }  // Everything pushed so far still plays.
  void reopen() { ended = false; }

  // Empties the buffer and moves the clock. Decoding task only.
  void flush(uint32_t newPositionMs);

  // To pause, take the source off its AudioService channel; its buffer and clock stay as they are.
  void stop() { stopped = true; }
  bool isDrained() const { return ended && ring.available() == 0; }
  uint32_t bufferedMs() const { return static_cast<uint32_t>(ring.available() / 2 * 1000 / AudioCodec::sampleRate); }

  uint32_t positionMs() const;       // What has been handed to the codec.
  uint32_t audiblePositionMs() const;  // What is being heard now, allowing for the codec's buffers.

  size_t render(int16_t* frames, size_t count) override;

 private:
  RingBuffer<int16_t> ring;
  Resampler resampler;
  std::atomic<bool> stopped{false};
  std::atomic<bool> ended{false};
  std::atomic<bool> flushRequested{false};
  std::atomic<uint32_t> basePositionMs{0};
  std::atomic<uint32_t> framesPlayed{0};
};

}  // namespace cyborg
