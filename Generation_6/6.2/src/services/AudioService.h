#pragma once

#include <array>
#include <atomic>
#include <functional>
#include <memory>

#include "../core/EventBus.h"
#include "../hardware/AudioCodec.h"
#include "SettingsService.h"

namespace cyborg {

// From lowest to highest priority. See gainWhileActive() for how they share the speaker.
enum class AudioChannel : uint8_t { Media, Game, Metronome, Effect, Alert };
inline constexpr int audioChannelCount = 5;

// Anything that can be heard. render() runs on the audio task, so it must never block.
class AudioSource {
 public:
  virtual ~AudioSource() = default;
  // Writes interleaved stereo at AudioCodec::sampleRate. Returning less than count ends the source.
  virtual size_t render(int16_t* frames, size_t count) = 0;
};

enum class SoundEffect : uint8_t { Tap, Notification, Success, Failure };

struct ChannelGain {
  float gain;
  bool renders;  // False freezes the source, so media resumes where it was interrupted.
};

// Alerts silence and pause media. Notifications duck it. The metronome keeps counting under an alert so that
// it is still in time afterwards.
ChannelGain gainWhileActive(AudioChannel channel, bool effectActive, bool alertActive);

class AudioService {
 public:
  using CaptureSink = std::function<void(const int16_t* stereoFrames, size_t count)>;

  AudioService(EventBus& eventBus, SettingsService& settingsService, AudioCodec& audioCodec)
      : events(eventBus), settings(settingsService), codec(audioCodec) {}

  void begin();

  void play(AudioChannel channel, std::shared_ptr<AudioSource> source);
  void stop(AudioChannel channel);
  bool isActive(AudioChannel channel) const { return active[static_cast<int>(channel)]; }
  bool isAnythingActive() const;

  void playTone(float frequency, uint32_t milliseconds, float level = 0.5f);
  void playEffect(SoundEffect effect);

  void setMediaMuted(bool muted) { mediaMuted = muted; }
  bool isMediaMuted() const { return mediaMuted; }

  // Delivers both microphones at AudioCodec::sampleRate on the capture task. The sink must return quickly;
  // WavRecorder shows how to write to storage from it.
  bool startCapture(CaptureSink sink);
  void stopCapture();
  bool isCapturing() const { return capturing; }

 private:
  static constexpr size_t blockFrames = 256;

  void runMixer();
  bool mixBlock(int16_t* output);
  float volumeOf(AudioChannel channel) const;
  void runCapture();

  EventBus& events;
  SettingsService& settings;
  AudioCodec& codec;
  Mutex mutex;
  Mutex codecMutex;
  Signal work;
  std::array<std::shared_ptr<AudioSource>, audioChannelCount> sources;
  std::array<std::atomic<bool>, audioChannelCount> active{};
  std::array<float, audioChannelCount> currentGain{};
  std::atomic<bool> mediaMuted{false};
  std::atomic<bool> capturing{false};
  CaptureSink captureSink;
  Signal captureEnded;
};

}  // namespace cyborg
