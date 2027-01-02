#pragma once

#include <functional>
#include <memory>
#include <string>

#include "../../core/System.h"
#include "../../media/PitchDetector.h"
#include "Instruments.h"

namespace cyborg {

struct TunerOptions {
  int instrument = 0;
  double referenceA = 440;
  int toleranceCents = 5;
  bool showsWritten = true;     // For instruments whose notes sound different from how they are called.
  bool usesPureFifths = true;
  int toneNote = 69;            // Sounding.
  int toneVolume = 60;
  int toneSeconds = 0;          // Zero until it is stopped.
};

// A steady tone that can change its pitch and loudness while it sounds. Soft harmonics make low notes audible on the
// small speaker.
class ReferenceTone : public AudioSource {
 public:
  void set(double frequency, int volumePercent, uint32_t milliseconds);  // Zero milliseconds for no end.
  void release() { isReleased = true; }  // Fades out instead of clicking.
  size_t render(int16_t* frames, size_t count) override;

 private:
  std::atomic<float> frequency{440};
  std::atomic<float> level{0.3f};
  std::atomic<uint32_t> framesLeft{0};
  std::atomic<bool> isEndless{true}, isReleased{false};
  float phase = 0;
  float shown = 0;  // The level that has been reached.
};

// Listens for the tuner and plays its reference tones, never both at once. The microphones are only on while listening.
class TunerSession {
 public:
  explicit TunerSession(System& owner) : system(owner) {}
  ~TunerSession();

  void load();
  void save() const;
  TunerOptions options;
  const Instrument& instrument() const { return instruments()[static_cast<size_t>(options.instrument)]; }

  // Results arrive on the interface task. False when the microphones are in use.
  bool listen(std::function<void(const PitchTracker::Reading&)> whenHeard);
  void stopListening();
  bool isListening() const { return static_cast<bool>(listening); }

  void playTone(double frequency);
  void changeTone(double frequency);
  void stopTone();
  bool isTonePlaying() const;

  void tick();  // Resumes listening once a tone has died away.

 private:
  struct Listening {
    PitchDetector detector;
    PitchInput input;
    HeapArray<float> samples = allocateLarge<float>(PitchDetector::window);
    std::atomic<bool> isBusy{false}, isOver{false};
    PitchTracker tracker;  // Interface task only.
  };
  bool begin();
  void end();

  System& system;
  std::function<void(const PitchTracker::Reading&)> heard;
  std::shared_ptr<Listening> listening;
  std::shared_ptr<ReferenceTone> tone;
  uint32_t quietSinceMs = 0;
  bool wantsToListen = false;
};

}  // namespace cyborg
