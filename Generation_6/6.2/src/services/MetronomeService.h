#pragma once

#include <array>
#include <cstdint>
#include <memory>

#include "AudioService.h"

namespace cyborg {

struct MetronomeSettings {
  int beatsPerMinute = 100;
  int beatsPerBar = 4;
  bool accentFirstBeat = true;
};

inline constexpr int slowestTempo = 20;
inline constexpr int fastestTempo = 300;
inline constexpr int longestBar = 12;

// Estimates a tempo from taps. A pause of two seconds starts over.
class TapTempo {
 public:
  int tap(uint32_t nowMs);  // Returns zero until there are two taps.

 private:
  static constexpr int capacity = 6;
  std::array<uint32_t, capacity> times{};
  int count = 0;
};

// Counts beats in audio samples, so timing depends only on the codec's clock.
class MetronomeSource : public AudioSource {
 public:
  using BeatHandler = std::function<void(int beat)>;

  MetronomeSource(const MetronomeSettings& initial, BeatHandler whenBeat);
  void update(const MetronomeSettings& changed);
  size_t render(int16_t* frames, size_t count) override;

 private:
  void startBeat();

  std::atomic<int> tempo;
  std::atomic<int> beats;
  std::atomic<bool> accent;
  BeatHandler beatStarted;
  double framesUntilBeat = 0;
  int beat = -1;
  uint32_t clickPosition = UINT32_MAX;
  float clickFrequency = 0;
  float phase = 0;
};

class MetronomeService {
 public:
  MetronomeService(EventBus& eventBus, AudioService& audioService) : events(eventBus), audio(audioService) {}

  void start();
  void stop();
  bool isRunning() const { return source != nullptr; }
  const MetronomeSettings& settings() const { return current; }
  void configure(const MetronomeSettings& changed);

 private:
  EventBus& events;
  AudioService& audio;
  MetronomeSettings current;
  std::shared_ptr<MetronomeSource> source;
};

}  // namespace cyborg
