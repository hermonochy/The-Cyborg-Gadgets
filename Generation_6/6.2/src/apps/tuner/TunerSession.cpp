#include "TunerSession.h"

#include <algorithm>
#include <cmath>

namespace cyborg {

namespace {
constexpr const char* storeName = "tuner";
constexpr float twoPi = 6.2831853f;
constexpr uint32_t echoMs = 350;  // Until a tone has left the speaker and the room.
constexpr uint32_t hopMs = PitchDetector::hop * 1000 / PitchDetector::sampleRate;
}  // namespace

// ---- Tone ----

void ReferenceTone::set(double wanted, int volumePercent, uint32_t milliseconds) {
  frequency = static_cast<float>(wanted);
  const float volume = static_cast<float>(std::clamp(volumePercent, 0, 100)) / 100;
  level = 0.75f * volume * volume;
  isEndless = milliseconds == 0;
  framesLeft = milliseconds * (AudioCodec::sampleRate / 1000);
}

size_t ReferenceTone::render(int16_t* frames, size_t count) {
  // Below about 300 Hz the speaker is weak, and the ear completes the note from its harmonics.
  const float pitch = frequency;
  const float second = std::clamp((600 - pitch) / 900, 0.06f, 0.5f), third = std::clamp((450 - pitch) / 900, 0.02f, 0.4f);
  const float scale = 1 / (1 + second * 0.7f + third * 0.7f), step = twoPi * pitch / AudioCodec::sampleRate;
  for (size_t frame = 0; frame < count; ++frame) {
    if (!isEndless && framesLeft > 0 && --framesLeft == 0) isReleased = true;
    const float target = isReleased ? 0 : level.load();
    shown += (target - shown) * 0.002f;
    if (isReleased && shown < 0.0005f) return frame;
    const float value = (std::sin(phase) + second * std::sin(phase * 2) + third * std::sin(phase * 3)) * scale * shown;
    phase += step;
    if (phase > twoPi) phase -= twoPi;
    frames[frame * 2] = frames[frame * 2 + 1] = static_cast<int16_t>(std::clamp(value, -1.0f, 1.0f) * 32767);
  }
  return count;
}

void TunerSession::playTone(double frequency) {
  system.media.pause();
  end();
  tone = std::make_shared<ReferenceTone>();
  tone->set(frequency, options.toneVolume, static_cast<uint32_t>(options.toneSeconds) * 1000);
  system.audio.play(AudioChannel::Media, tone);
}

void TunerSession::changeTone(double frequency) {
  if (tone && isTonePlaying()) tone->set(frequency, options.toneVolume, static_cast<uint32_t>(options.toneSeconds) * 1000);
}

void TunerSession::stopTone() {
  if (tone) tone->release();
}

// The audio service drops a source that has ended, which leaves this as its only owner.
bool TunerSession::isTonePlaying() const { return tone && tone.use_count() > 1; }

// ---- Listening ----

TunerSession::~TunerSession() {
  stopListening();
  stopTone();
}

bool TunerSession::listen(std::function<void(const PitchTracker::Reading&)> whenHeard) {
  heard = std::move(whenHeard);
  wantsToListen = true;
  return isTonePlaying() || begin();
}

void TunerSession::stopListening() {
  wantsToListen = false;
  heard = nullptr;
  end();
}

bool TunerSession::begin() {
  if (listening) return true;
  auto started = std::make_shared<Listening>();
  if (!started->detector || !started->samples) return false;
  const Instrument& played = instrument();
  // Three semitones of room for instruments that are far out of tune.
  started->detector.setRange(static_cast<float>(frequencyOf(played.lowest - 3, options.referenceA)), static_cast<float>(frequencyOf(played.highest + 3, options.referenceA)));
  const bool isOn = system.audio.startCapture([this, started](const int16_t* frames, size_t count) {
    while (count > 0) {
      size_t used = count;
      const bool isFull = started->input.add(frames, used);
      frames += used * 2;
      count -= std::min(count, used);
      if (!isFull) return;
      // When the last window is still being looked at, this one is left out.
      if (started->isBusy.exchange(true)) continue;
      started->input.copyWindow(started->samples.get());
      const auto pitch = std::make_shared<Pitch>();
      system.workJobs.submit(
          [started, pitch] {
            *pitch = started->detector.analyse(started->samples.get());
            started->isBusy = false;
          },
          [this, started, pitch] {
            if (started->isOver) return;
            const auto& reading = started->tracker.add(*pitch, hopMs);
            if (heard) heard(reading);
          });
    }
  });
  if (!isOn) return false;
  listening = std::move(started);
  return true;
}

void TunerSession::end() {
  if (!listening) return;
  listening->isOver = true;
  system.audio.stopCapture();
  listening.reset();
}

void TunerSession::tick() {
  if (isTonePlaying()) {
    quietSinceMs = uptimeMs();
    return;
  }
  tone.reset();
  if (wantsToListen && !listening && uptimeMs() - quietSinceMs > echoMs) begin();
}

// ---- Options ----

void TunerSession::load() {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!system.store.load(storeName, document)) return;
  options.instrument = std::clamp(document["instrument"] | 0, 0, static_cast<int>(instruments().size()) - 1);
  options.referenceA = std::clamp(document["reference"] | 440.0, 400.0, 480.0);
  options.toleranceCents = std::clamp(document["tolerance"] | 5, 1, 25);
  options.showsWritten = document["written"] | true;
  options.usesPureFifths = document["pure"] | true;
  options.toneNote = std::clamp(document["tone"] | 69, 24, 103);
  options.toneVolume = std::clamp(document["volume"] | 60, 0, 100);
  options.toneSeconds = std::clamp(document["seconds"] | 0, 0, 60);
}

void TunerSession::save() const {
  JsonDocument document(LargeJsonAllocator::instance());
  document["instrument"] = options.instrument;
  document["reference"] = options.referenceA;
  document["tolerance"] = options.toleranceCents;
  document["written"] = options.showsWritten;
  document["pure"] = options.usesPureFifths;
  document["tone"] = options.toneNote;
  document["volume"] = options.toneVolume;
  document["seconds"] = options.toneSeconds;
  system.store.save(storeName, document);
}

}  // namespace cyborg
