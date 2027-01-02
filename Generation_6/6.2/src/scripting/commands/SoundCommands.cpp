#include <algorithm>
#include <cmath>

#include "../../media/PitchDetector.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

// Samples from the microphones for as long as a script needs them. Kept in one block that is made once.
struct Listener {
  HeapArray<int16_t> samples;
  size_t wanted = 0;
  std::atomic<size_t> held{0};
  Signal full;
};

void listen(CommandCall& call) {
  ScriptSession& session = call.session;
  const double seconds = std::clamp(call.number(0, 0.1), 0.01, 10.0);
  session.require(ScriptPermission::Microphone);
  const auto listener = std::make_shared<Listener>();
  listener->wanted = static_cast<size_t>(seconds * PitchDetector::sampleRate);
  listener->samples = allocateLarge<int16_t>(listener->wanted);
  if (!listener->samples) throw ScriptError{ScriptMemoryError, "not enough memory for the recording"};
  bool isOn = false;
  session.onInterface([&] {
    isOn = session.system.audio.startCapture([listener](const int16_t* frames, size_t count) {
      size_t at = listener->held;
      for (size_t frame = 0; frame + 1 < count && at < listener->wanted; frame += 2) {
        listener->samples[at++] = static_cast<int16_t>((frames[frame * 2] + frames[frame * 2 + 1] + frames[frame * 2 + 2] + frames[frame * 2 + 3]) / 4);
      }
      listener->held = at;
      if (at >= listener->wanted) listener->full.give();
    });
  });
  if (!isOn) throw ScriptError{ScriptOsError, "the microphones are in use"};
  const uint32_t started = uptimeMs();
  while (!listener->full.take(50) && uptimeMs() - started < seconds * 1000 + 1500 && !session.isStopping()) {
  }
  session.onInterface([&] { session.system.audio.stopCapture(); });
  call.give(scriptNewBytes(listener->samples.get(), listener->held * 2));
}

void record(CommandCall& call) {
  ScriptSession& session = call.session;
  session.require(ScriptPermission::Microphone);
  const uint32_t seconds = static_cast<uint32_t>(call.integer(0, 1, 3600));
  std::string problem;
  session.onInterface([&] {
    if (!session.system.recorder.start()) problem = session.system.recorder.problem();
  });
  if (!problem.empty()) throw ScriptError{ScriptOsError, problem};
  const uint32_t started = uptimeMs();
  while (uptimeMs() - started < seconds * 1000 && !session.isStopping()) sleepMs(50);
  std::string path;
  session.onInterface([&] {
    session.system.recorder.stop();
    path = session.system.recorder.path();
  });
  call.give(path);
}

const CommandRegistration audio({"audio", "Tones, music and the microphones.", true, {
    {"tone", "frequency, milliseconds=200, level=0.5", "Plays a tone and goes on at once. Level goes from 0 to 1.",
     [](CommandCall& call) {
       const double frequency = call.number(0);
       if (frequency < 20 || frequency > 20000) throw ScriptError{ScriptValueError, "frequency must be between 20 and 20000"};
       const auto length = static_cast<uint32_t>(call.has(1) ? call.integer(1, 1, 60000) : 200);
       const auto level = static_cast<float>(std::clamp(call.number(2, 0.5), 0.0, 1.0));
       call.session.onInterface([&] { call.session.system.audio.playTone(static_cast<float>(frequency), length, level); });
     }},
    {"notify", "sound=\"notification\"", "Plays a sound of the system: notification, success, failure or tap.",
     [](CommandCall& call) {
       const std::string name = call.text(0, "notification");
       const SoundEffect effect = name == "success" ? SoundEffect::Success : name == "failure" ? SoundEffect::Failure : name == "tap" ? SoundEffect::Tap : SoundEffect::Notification;
       call.session.onInterface([&] { call.session.system.audio.playEffect(effect); });
     }},
    {"play", "path", "Plays a sound file with the music player.",
     [](CommandCall& call) {
       const std::string path = call.session.pathOf(call.text(0), false);
       call.session.onInterface([&] { call.session.system.media.play(path); });
     }},
    {"pause", "", "Pauses the music player.", [](CommandCall& call) { call.session.onInterface([&] { call.session.system.media.pause(); }); }},
    {"resume", "", "Goes on playing.", [](CommandCall& call) { call.session.onInterface([&] { call.session.system.media.resume(); }); }},
    {"stop", "", "Stops the music player and any tone.",
     [](CommandCall& call) {
       call.session.onInterface([&] {
         call.session.system.media.stop();
         call.session.system.audio.stop(AudioChannel::Effect);
       });
     }},
    {"is_playing", "", "Whether the music player is playing.",
     [](CommandCall& call) {
       bool isPlaying = false;
       call.session.onInterface([&] { isPlaying = call.session.system.media.state() == PlaybackState::Playing || call.session.system.media.state() == PlaybackState::Loading; });
       call.give(isPlaying);
     }},
    {"position", "", "Seconds since the beginning of the music.",
     [](CommandCall& call) {
       uint32_t position = 0;
       call.session.onInterface([&] { position = call.session.system.media.positionMs(); });
       call.give(position / 1000.0);
     }},
    {"volume", "percent=None", "Reads or sets the volume of music, from 0 to 100.",
     [](CommandCall& call) {
       int volume = 0;
       const bool isNew = call.has(0);
       if (isNew) volume = static_cast<int>(call.integer(0, 0, 100));
       call.session.onInterface([&] {
         SettingsService& settings = call.session.system.settings;
         if (isNew) settings.change([volume](SystemSettings& all) { all.mediaVolume = static_cast<uint8_t>(volume); });
         volume = settings.get().mediaVolume;
       });
       call.give(volume);
     }},
    {"listen", "seconds=0.1", "Listens and returns the sound as bytes: 22050 samples a second, 16 bits each. array.array(\"h\", sound) makes numbers of it, and the dsp commands take it as it is. Asks for permission.", listen},
    {"record", "seconds", "Records into the folder of the recorder and returns the path of the file. Asks for permission.", record},
}});

}  // namespace

}  // namespace cyborg
