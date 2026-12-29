#pragma once

#include <array>
#include <memory>
#include <vector>

#include "../../media/SoundClip.h"
#include "../../services/AudioService.h"

namespace cyborg {

enum class Wave : uint8_t { Square, Triangle, Saw, Sine, Noise };

// A sound effect, computed while it plays.
struct Sound {
  Wave wave = Wave::Square;
  float startHz = 440;
  float endHz = 440;      // The pitch slides there over the length of the sound.
  float seconds = 0.1f;
  float volume = 0.5f;    // 0 to 1
  float attack = 0.004f;  // Seconds until full volume; the rest of the sound fades out.
};

// A looping melody for up to two voices and a drum. Notes are written as text, one step each: "C4" plays, "--" holds
// the last note and ".." is silence. The drum line uses x for a kick, s for a snare, h for a hat and . for nothing.
struct Tune {
  float stepSeconds = 0.14f;
  const char* melody = "";
  const char* bass = "";
  const char* drums = "";
};

class GameAudio {
 public:
  explicit GameAudio(AudioService& service);
  ~GameAudio() { stop(); }

  void play(const Sound& sound);
  void play(std::shared_ptr<const SoundClip> clip, float volume = 1);
  void setTone(Wave wave, float frequency, float volume);  // One lasting tone, for engines and wind. Volume 0 ends it.
  void startTune(const Tune& tune);  // The texts must stay valid while it plays.
  void stopTune();
  void suspend();  // While the game is paused.
  void resume();
  void stop();

 private:
  class Mixer;
  AudioService& audio;
  std::shared_ptr<Mixer> mixer;
};

// Effects that several games share.
namespace sounds {
inline constexpr Sound tick{Wave::Square, 880, 880, 0.03f, 0.25f};
inline constexpr Sound jump{Wave::Square, 260, 620, 0.16f, 0.3f};
inline constexpr Sound shot{Wave::Square, 900, 200, 0.12f, 0.25f};
inline constexpr Sound laser{Wave::Saw, 1500, 300, 0.18f, 0.25f};
inline constexpr Sound hit{Wave::Noise, 2500, 600, 0.12f, 0.45f};
inline constexpr Sound explosion{Wave::Noise, 1200, 80, 0.55f, 0.7f};
inline constexpr Sound coin{Wave::Square, 988, 1319, 0.14f, 0.25f};
inline constexpr Sound powerUp{Wave::Triangle, 440, 1760, 0.35f, 0.5f};
inline constexpr Sound hurt{Wave::Saw, 320, 90, 0.25f, 0.45f};
inline constexpr Sound lose{Wave::Triangle, 440, 80, 0.9f, 0.6f};
inline constexpr Sound win{Wave::Triangle, 523, 1568, 0.7f, 0.5f};
inline constexpr Sound bounce{Wave::Triangle, 520, 420, 0.05f, 0.5f};
}  // namespace sounds

namespace tunes {
extern const Tune chase;    // Quick and driving.
extern const Tune drift;    // Calm, for strategy and simulation.
extern const Tune march;    // Steady, for adventures.
}  // namespace tunes

}  // namespace cyborg
