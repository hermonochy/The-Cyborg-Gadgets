#include "AudioService.h"

#include <algorithm>
#include <cmath>

#include "../core/Log.h"
#include "ToneSource.h"

namespace cyborg {

namespace {

constexpr TaskConfig mixerTask{"audio", 4096, 12, Core::System};
constexpr TaskConfig captureTask{"capture", 4096, 11, Core::System};
constexpr uint32_t idleBeforePowerDownMs = 1500;
constexpr float duckedGain = 0.25f;

}  // namespace

ChannelGain gainWhileActive(AudioChannel channel, bool effectActive, bool alertActive) {
  switch (channel) {
    case AudioChannel::Alert:
      return {1.0f, true};
    case AudioChannel::Effect:
      return {alertActive ? 0.0f : 1.0f, true};
    case AudioChannel::Metronome:
      return {alertActive ? 0.0f : 1.0f, true};
    case AudioChannel::Media:
    case AudioChannel::Game:
      if (alertActive) return {0.0f, false};
      return {effectActive ? duckedGain : 1.0f, true};
  }
  return {0.0f, true};
}

void AudioService::begin() {
  if (!startTask(mixerTask, [this] { runMixer(); })) logError("audio", "nothing will be heard");
}

void AudioService::play(AudioChannel channel, std::shared_ptr<AudioSource> source) {
  {
    LockGuard guard(mutex);
    sources[static_cast<int>(channel)] = std::move(source);
    active[static_cast<int>(channel)] = true;
  }
  work.give();
  events.post({EventType::AudioChanged});
}

void AudioService::stop(AudioChannel channel) {
  std::shared_ptr<AudioSource> released;
  {
    LockGuard guard(mutex);
    released = std::move(sources[static_cast<int>(channel)]);
    active[static_cast<int>(channel)] = false;
  }
  if (released) events.post({EventType::AudioChanged});
}

bool AudioService::isAnythingActive() const {
  return std::any_of(active.begin(), active.end(), [](const std::atomic<bool>& flag) { return flag.load(); });
}

void AudioService::playTone(float frequency, uint32_t milliseconds, float level) {
  play(AudioChannel::Effect, std::make_shared<ToneSource>(std::vector<Note>{{frequency, static_cast<uint16_t>(milliseconds)}}, level));
}

void AudioService::playEffect(SoundEffect effect) {
  if (settings.get().silentMode || capturing) return;  // A recording should not contain the watch's own clicks.
  switch (effect) {
    case SoundEffect::Tap:
      if (settings.get().interfaceSounds) playTone(1800, 12, 0.2f);
      return;
    case SoundEffect::Notification:
      play(AudioChannel::Effect, std::make_shared<ToneSource>(std::vector<Note>{{1175, 90}, {0, 40}, {1568, 140}}, 0.45f));
      return;
    case SoundEffect::Success:
      play(AudioChannel::Effect, std::make_shared<ToneSource>(std::vector<Note>{{988, 70}, {1319, 110}}, 0.4f));
      return;
    case SoundEffect::Failure:
      play(AudioChannel::Effect, std::make_shared<ToneSource>(std::vector<Note>{{440, 110}, {330, 160}}, 0.4f));
      return;
  }
}

float AudioService::volumeOf(AudioChannel channel) const {
  const SystemSettings& current = settings.get();
  if (channel == AudioChannel::Media && mediaMuted) return 0;
  if (channel == AudioChannel::Game && current.gameMuted) return 0;
  const float slider = (channel == AudioChannel::Alert ? current.alarmVolume : channel == AudioChannel::Game ? current.gameVolume : current.mediaVolume) / 100.0f;
  return slider * slider;  // Closer to perceived loudness than a straight line.
}

bool AudioService::mixBlock(int16_t* output) {
  static int16_t rendered[blockFrames * 2];
  static int32_t sum[blockFrames * 2];
  std::fill(std::begin(sum), std::end(sum), 0);

  LockGuard guard(mutex);
  const bool effectActive = sources[static_cast<int>(AudioChannel::Effect)] != nullptr;
  const bool alertActive = sources[static_cast<int>(AudioChannel::Alert)] != nullptr;
  bool audible = false;
  for (int index = 0; index < audioChannelCount; ++index) {
    if (!sources[index]) continue;
    audible = true;
    const auto channel = static_cast<AudioChannel>(index);
    const ChannelGain target = gainWhileActive(channel, effectActive, alertActive);
    if (!target.renders) {
      currentGain[index] = 0;
      continue;
    }
    const size_t count = sources[index]->render(rendered, blockFrames);
    // Gains slide across one block, which keeps ducking and volume changes free of clicks.
    const float goal = target.gain * volumeOf(channel);
    const float step = (goal - currentGain[index]) / blockFrames;
    float gain = currentGain[index];
    for (size_t frame = 0; frame < count; ++frame) {
      gain += step;
      sum[frame * 2] += static_cast<int32_t>(rendered[frame * 2] * gain);
      sum[frame * 2 + 1] += static_cast<int32_t>(rendered[frame * 2 + 1] * gain);
    }
    currentGain[index] = goal;
    if (count < blockFrames) {
      sources[index].reset();
      active[index] = false;
      events.post({EventType::AudioChanged});
    }
  }
  for (size_t sample = 0; sample < blockFrames * 2; ++sample) {
    output[sample] = static_cast<int16_t>(std::clamp<int32_t>(sum[sample], INT16_MIN, INT16_MAX));
  }
  return audible;
}

void AudioService::runMixer() {
  static int16_t output[blockFrames * 2];
  for (;;) {
    if (!isAnythingActive() && !codec.isRunning()) work.take();
    uint32_t lastAudibleMs = uptimeMs();
    bool started;
    {
      LockGuard guard(codecMutex);
      started = codec.start();
    }
    while (started) {
      if (mixBlock(output)) lastAudibleMs = uptimeMs();
      if (!codec.write(output, blockFrames)) break;
      if (uptimeMs() - lastAudibleMs > idleBeforePowerDownMs) break;
    }
    {
      LockGuard guard(codecMutex);
      codec.stop();
    }
    if (!started) {
      // Without a codec, sources still have to finish so that players and alerts do not wait forever.
      while (isAnythingActive()) {
        mixBlock(output);
        sleepMs(blockFrames * 1000 / AudioCodec::sampleRate);
      }
    }
  }
}

bool AudioService::startCapture(CaptureSink sink) {
  if (capturing) return false;
  {
    LockGuard guard(codecMutex);
    if (!codec.startCapture()) return false;
  }
  captureSink = std::move(sink);
  capturing = true;
  if (startTask(captureTask, [this] { runCapture(); })) return true;
  capturing = false;
  LockGuard guard(codecMutex);
  codec.stopCapture();
  return false;
}

void AudioService::stopCapture() {
  if (!capturing) return;
  capturing = false;
  captureEnded.take();
  LockGuard guard(codecMutex);
  codec.stopCapture();
  captureSink = nullptr;
}

void AudioService::runCapture() {
  static int16_t frames[blockFrames * 2];
  while (capturing) {
    const size_t count = codec.read(frames, blockFrames, 100);
    if (count > 0) captureSink(frames, count);
  }
  captureEnded.give();
}

}  // namespace cyborg
