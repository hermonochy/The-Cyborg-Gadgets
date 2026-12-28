#include "MetronomeService.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace cyborg {

namespace {

constexpr uint32_t restartAfterMs = 2000;
constexpr uint32_t clickFrames = AudioCodec::sampleRate * 35 / 1000;
constexpr float twoPi = 6.2831853f;
constexpr float accentFrequency = 1760;
constexpr float beatFrequency = 1175;

}  // namespace

int TapTempo::tap(uint32_t nowMs) {
  if (count > 0 && nowMs - times[count - 1] > restartAfterMs) count = 0;
  if (count == capacity) {
    std::rotate(times.begin(), times.begin() + 1, times.end());
    --count;
  }
  times[count++] = nowMs;
  if (count < 2) return 0;
  const double interval = static_cast<double>(times[count - 1] - times[0]) / (count - 1);
  return interval <= 0 ? 0 : std::clamp(static_cast<int>(std::lround(60000.0 / interval)), slowestTempo, fastestTempo);
}

MetronomeSource::MetronomeSource(const MetronomeSettings& initial, BeatHandler whenBeat)
    : tempo(initial.beatsPerMinute), beats(initial.beatsPerBar), accent(initial.accentFirstBeat), beatStarted(std::move(whenBeat)) {}

void MetronomeSource::update(const MetronomeSettings& changed) {
  tempo = changed.beatsPerMinute;
  beats = changed.beatsPerBar;
  accent = changed.accentFirstBeat;
}

void MetronomeSource::startBeat() {
  beat = (beat + 1) % std::max(1, beats.load());
  clickPosition = 0;
  phase = 0;
  clickFrequency = beat == 0 && accent ? accentFrequency : beatFrequency;
  // Adding to the remainder keeps the fraction of a frame, so the average tempo is exact.
  framesUntilBeat += 60.0 * AudioCodec::sampleRate / tempo;
  if (beatStarted) beatStarted(beat);
}

size_t MetronomeSource::render(int16_t* frames, size_t count) {
  for (size_t frame = 0; frame < count; ++frame) {
    if (framesUntilBeat < 1) startBeat();
    framesUntilBeat -= 1;
    int16_t sample = 0;
    if (clickPosition < clickFrames) {
      const float decay = std::exp(-6.0f * clickPosition / clickFrames);
      sample = static_cast<int16_t>(std::sin(phase) * decay * 26000);
      phase += twoPi * clickFrequency / AudioCodec::sampleRate;
      ++clickPosition;
    }
    frames[frame * 2] = sample;
    frames[frame * 2 + 1] = sample;
  }
  return count;
}

void MetronomeService::start() {
  if (source) return;
  source = std::make_shared<MetronomeSource>(current, [this](int beat) { events.post({EventType::MetronomeBeat, beat}); });
  audio.play(AudioChannel::Metronome, source);
}

void MetronomeService::stop() {
  if (!source) return;
  audio.stop(AudioChannel::Metronome);
  source.reset();
}

void MetronomeService::configure(const MetronomeSettings& changed) {
  current.beatsPerMinute = std::clamp(changed.beatsPerMinute, slowestTempo, fastestTempo);
  current.beatsPerBar = std::clamp(changed.beatsPerBar, 1, longestBar);
  current.accentFirstBeat = changed.accentFirstBeat;
  if (source) source->update(current);
}

}  // namespace cyborg
