#include "GameAudio.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace cyborg {

namespace {

constexpr int voiceCount = 10;
constexpr float rate = AudioCodec::sampleRate;
constexpr float perFrame = 1 / rate;
constexpr float twoPi = 6.2831853f;

float noteFrequency(const char* text) {
  static constexpr int semitones[] = {9, 11, 0, 2, 4, 5, 7};  // A to G
  if (text[0] < 'A' || text[0] > 'G') return 0;
  const int octave = text[1] - '0';
  return 440 * std::exp2((semitones[text[0] - 'A'] + (octave - 4) * 12 - 9) / 12.0f);
}

}  // namespace

// Renders on the audio task; the game changes it under a mutex that is only ever held for a moment.
class GameAudio::Mixer : public AudioSource {
 public:
  void add(const Sound& sound) {
    LockGuard guard(mutex);
    startVoice(sound);
  }

  void add(std::shared_ptr<const SoundClip> sound, float volume) {
    LockGuard guard(mutex);
    clip = std::move(sound);
    clipPosition = 0;
    clipVolume = volume;
  }

  void setTone(Wave wave, float frequency, float volume) {
    LockGuard guard(mutex);
    toneWave = wave;
    toneFrequency = frequency;
    toneGoal = volume;
  }

  void setTune(const Tune* next) {
    LockGuard guard(mutex);
    hasTune = next != nullptr;
    if (next) tune = *next;
    step = 0;
    stepFrames = 0;
    melody = bass = {};
  }

  std::atomic<bool> isEnding{false};

  size_t render(int16_t* frames, size_t count) override {
    if (isEnding) return 0;
    LockGuard guard(mutex);
    for (size_t frame = 0; frame < count; ++frame) {
      float sum = 0;
      if (hasTune) sum += tuneSample();
      for (Voice& voice : voices) {
        if (voice.left > 0) sum += voiceSample(voice);
      }
      toneVolume += (toneGoal - toneVolume) * 0.0008f;
      if (toneVolume > 0.001f) {
        tonePhase += toneFrequency * perFrame;
        if (tonePhase >= 1) tonePhase -= 1;
        sum += waveAt(toneWave, tonePhase, toneNoise) * toneVolume;
      }
      if (clip) {
        sum += clip->frames()[clipPosition * 2] / 32768.0f * clipVolume;
        if (++clipPosition >= clip->length()) clip.reset();
      }
      // A soft limit instead of hard clipping when many sounds meet.
      const float limited = sum / (1 + std::fabs(sum) * 0.35f);
      frames[frame * 2] = frames[frame * 2 + 1] = static_cast<int16_t>(limited * 21000);
    }
    return count;
  }

 private:
  struct Noise {
    uint32_t seed = 0x2F6E2B1;
    float value = 0;
    float phase = 0;
  };
  struct Voice {
    Wave wave = Wave::Square;
    float phase = 0, frequency = 0, slide = 0, volume = 0;
    uint32_t left = 0, total = 0, attack = 0;
    Noise noise;
  };
  struct Note {
    float frequency = 0, phase = 0, volume = 0;
  };

  static float random(uint32_t& seed) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return static_cast<float>(seed >> 8) / 8388608.0f - 1;
  }

  static float waveAt(Wave wave, float phase, Noise& noise) {
    switch (wave) {
      case Wave::Square:
        return phase < 0.5f ? 0.6f : -0.6f;
      case Wave::Triangle:
        return 1 - 4 * std::fabs(phase - 0.5f);
      case Wave::Saw:
        return (2 * phase - 1) * 0.7f;
      case Wave::Sine:
        return std::sin(phase * twoPi);
      case Wave::Noise:
        // A new random level each time the phase comes round gives noise a pitch.
        if (phase < noise.phase) noise.value = random(noise.seed);
        noise.phase = phase;
        return noise.value;
    }
    return 0;
  }

  void startVoice(const Sound& sound) {
    Voice* chosen = &voices[0];
    for (Voice& voice : voices) {
      if (voice.left < chosen->left) chosen = &voice;  // The one closest to its end makes room.
    }
    Voice& voice = *chosen;
    voice.wave = sound.wave;
    voice.phase = 0;
    voice.frequency = sound.startHz;
    voice.total = voice.left = std::max<uint32_t>(1, static_cast<uint32_t>(sound.seconds * rate));
    voice.attack = static_cast<uint32_t>(sound.attack * rate);
    voice.slide = std::pow(std::max(1.0f, sound.endHz) / std::max(1.0f, sound.startHz), 1.0f / static_cast<float>(voice.total));
    voice.volume = sound.volume;
  }

  static float voiceSample(Voice& voice) {
    const uint32_t played = voice.total - voice.left--;
    voice.phase += voice.frequency * perFrame;
    if (voice.phase >= 1) voice.phase -= 1;
    voice.frequency *= voice.slide;
    const float fade = static_cast<float>(voice.left) / static_cast<float>(voice.total), rise = played < voice.attack ? static_cast<float>(played) / static_cast<float>(voice.attack) : 1;
    return waveAt(voice.wave, voice.phase, voice.noise) * voice.volume * fade * rise;
  }

  static void readNote(const char* line, size_t length, uint32_t at, Note& note, float volume) {
    if (length == 0) return;
    const char* text = line + at % (length / 2) * 2;
    if (text[0] == '-') return;
    note.frequency = noteFrequency(text);
    note.volume = note.frequency > 0 ? volume : 0;
  }

  float tuneSample() {
    if (stepFrames == 0) {
      stepFrames = std::max<uint32_t>(1, static_cast<uint32_t>(tune.stepSeconds * rate));
      readNote(tune.melody, std::strlen(tune.melody), step, melody, 0.17f);
      readNote(tune.bass, std::strlen(tune.bass), step, bass, 0.3f);
      const size_t beats = std::strlen(tune.drums);
      const char drum = beats > 0 ? tune.drums[step % beats] : '.';
      if (drum == 'x') startVoice({Wave::Sine, 150, 45, 0.12f, 0.5f});
      if (drum == 's') startVoice({Wave::Noise, 6000, 3000, 0.08f, 0.16f});
      if (drum == 'h') startVoice({Wave::Noise, 14000, 12000, 0.025f, 0.1f});
      ++step;
    }
    --stepFrames;
    float sum = 0;
    const auto add = [&sum](Note& note, Wave wave, float decay) {
      static Noise unused;
      note.phase += note.frequency * perFrame;
      if (note.phase >= 1) note.phase -= 1;
      note.volume *= decay;
      sum += waveAt(wave, note.phase, unused) * note.volume;
    };
    add(melody, Wave::Square, 0.99994f);
    add(bass, Wave::Triangle, 0.99997f);
    return sum;
  }

  Mutex mutex;
  std::array<Voice, voiceCount> voices;
  std::shared_ptr<const SoundClip> clip;
  size_t clipPosition = 0;
  float clipVolume = 1;
  Wave toneWave = Wave::Saw;
  float toneFrequency = 0, toneGoal = 0, toneVolume = 0, tonePhase = 0;
  Noise toneNoise;
  bool hasTune = false;
  Tune tune;
  uint32_t step = 0, stepFrames = 0;
  Note melody, bass;
};

GameAudio::GameAudio(AudioService& service) : audio(service), mixer(std::make_shared<Mixer>()) {}

void GameAudio::play(const Sound& sound) { mixer->add(sound); }
void GameAudio::play(std::shared_ptr<const SoundClip> clip, float volume) {
  if (clip) mixer->add(std::move(clip), volume);
}
void GameAudio::setTone(Wave wave, float frequency, float volume) { mixer->setTone(wave, frequency, volume); }
void GameAudio::startTune(const Tune& tune) { mixer->setTune(&tune); }
void GameAudio::stopTune() { mixer->setTune(nullptr); }

void GameAudio::suspend() { audio.stop(AudioChannel::Game); }
void GameAudio::resume() { audio.play(AudioChannel::Game, mixer); }
void GameAudio::stop() {
  mixer->isEnding = true;
  audio.stop(AudioChannel::Game);
}

namespace tunes {

const Tune chase{0.125f,
                 "A4--C5--E5--D5C5B4--G4--B4--D5--A4--C5--E5--G5E5F5--D5--E5------"
                 "A4--C5--E5--D5C5B4--G4--B4--D5--C5--A4--F4--G4A4B4--G4--A4------",
                 "A2--A3A2A2--A3A2G2--G3G2G2--G3G2A2--A3A2A2--A3A2F2--F3F2E2--E3E2"
                 "A2--A3A2A2--A3A2G2--G3G2G2--G3G2F2--F3F2F2--F3F2E2--E3E2A2--A3A2",
                 "x.hhs.h.x.hxs.hh"};

const Tune drift{0.3f,
                 "C5----..G4----..A4----..E4------F4----..C5----..B4----..G4------"
                 "E5----..C5----..D5----..A4------F4--A4--C5----..B4--D5--G4------",
                 "C3------E3------A2------E2------F2------A2------G2------B2------"
                 "C3------E3------D3------A2------F2------A2------G2------G2------",
                 ""};

const Tune march{0.17f,
                 "D4--F4--A4--F4--E4--C4--E4------D4--F4--A4--D5--C5--A4--G4------"
                 "F4--A4--C5--A4--G4--E4--C4------D4--E4--F4--E4--D4--C4--D4------",
                 "D3--A2--D3--A2--C3--G2--C3--G2--D3--A2--D3--A2--F2--C3--C3--G2--"
                 "F2--C3--F2--C3--C3--G2--C3--G2--D3--A2--A2--A2--D3--A2--D2------",
                 "x...h...s...h..."};

}  // namespace tunes

}  // namespace cyborg
