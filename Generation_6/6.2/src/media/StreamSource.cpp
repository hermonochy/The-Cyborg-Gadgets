#include "StreamSource.h"

namespace cyborg {

namespace {

constexpr size_t convertedFrames = 256;
constexpr uint32_t waitForSpaceMs = 8;

}  // namespace

bool StreamSource::push(const int16_t* samples, size_t frames) {
  int16_t converted[convertedFrames * 2];
  // The resampler can hold back output, so it is also called with no input left until it produces nothing.
  while (!stopped) {
    size_t consumed = 0;
    const size_t produced = resampler.process(samples, frames, consumed, converted, convertedFrames);
    samples += consumed * resampler.sourceChannels();
    frames -= consumed;
    if (produced == 0) return true;
    while (ring.space() < produced * 2) {
      if (stopped) return false;
      sleepMs(waitForSpaceMs);
    }
    ring.write(converted, produced * 2);
  }
  return false;
}

void StreamSource::flush(uint32_t newPositionMs) {
  flushRequested = true;
  // The mixer owns the read side, so it has to do the discarding. If it is not running, nothing races with us.
  for (int waited = 0; flushRequested && waited < 50; ++waited) sleepMs(2);
  if (flushRequested.exchange(false)) ring.clear();
  basePositionMs = newPositionMs;
  framesPlayed = 0;
  ended = false;
}

uint32_t StreamSource::positionMs() const {
  return basePositionMs + static_cast<uint32_t>(static_cast<uint64_t>(framesPlayed) * 1000 / AudioCodec::sampleRate);
}

uint32_t StreamSource::audiblePositionMs() const {
  const uint32_t played = framesPlayed;
  const uint32_t heard = played > AudioCodec::latencyFrames ? played - AudioCodec::latencyFrames : 0;
  return basePositionMs + static_cast<uint32_t>(static_cast<uint64_t>(heard) * 1000 / AudioCodec::sampleRate);
}

size_t StreamSource::render(int16_t* frames, size_t count) {
  if (flushRequested) {
    ring.discard();
    flushRequested = false;
  }
  if (stopped) return 0;
  const size_t received = ring.read(frames, count * 2) / 2;
  framesPlayed += static_cast<uint32_t>(received);
  if (received < count && isDrained()) return received;
  // An underrun plays silence and keeps the channel.
  std::fill(frames + received * 2, frames + count * 2, 0);
  return count;
}

}  // namespace cyborg
