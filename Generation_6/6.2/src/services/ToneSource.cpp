#include "ToneSource.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cyborg {

namespace {

constexpr float twoPi = 6.2831853f;
constexpr uint32_t fadeFrames = AudioCodec::sampleRate / 200;  // 5 ms

}  // namespace

ToneSource::ToneSource(std::vector<Note> sequence, float peakLevel, bool repeats) : notes(std::move(sequence)), level(peakLevel), repeat(repeats) {
  startNote();
}

void ToneSource::startNote() {
  framePosition = 0;
  framesInNote = index < notes.size() ? notes[index].milliseconds * AudioCodec::sampleRate / 1000 : 0;
}

size_t ToneSource::render(int16_t* frames, size_t count) {
  for (size_t frame = 0; frame < count; ++frame) {
    if (framePosition >= framesInNote) {
      if (++index >= notes.size()) {
        if (!repeat || notes.empty()) return frame;
        index = 0;
      }
      startNote();
    }
    const float frequency = notes[index].frequency;
    float value = 0;
    if (frequency > 0) {
      const uint32_t distanceToEdge = std::min(framePosition, framesInNote - framePosition);
      const float envelope = distanceToEdge < fadeFrames ? static_cast<float>(distanceToEdge) / fadeFrames : 1.0f;
      value = std::sin(phase) * envelope * level;
      phase += twoPi * frequency / AudioCodec::sampleRate;
      if (phase > twoPi) phase -= twoPi;
    }
    const auto sample = static_cast<int16_t>(value * 32767);
    frames[frame * 2] = sample;
    frames[frame * 2 + 1] = sample;
    ++framePosition;
  }
  return count;
}

}  // namespace cyborg
