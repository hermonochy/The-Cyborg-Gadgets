#pragma once

#include <cstddef>
#include <cstdint>

#include "../core/Memory.h"

namespace cyborg {

struct Pitch {
  float frequency = 0;   // In hertz; zero when nothing with a clear pitch is heard.
  float lower = 0;       // An octave or a twelfth below, when that is just as likely; decided by what was heard before.
  float confidence = 0;  // How well the sound repeats itself, from 0 to 1.
  float level = -120;    // Loudness in decibels below the loudest possible sound.
};

// Finds the fundamental frequency of a single sustained note with the McLeod pitch method: the sound is compared with
// itself at every delay, and the first delay at which it matches almost as well as at the best one is the period.
// Unlike the strongest line of a spectrum this does not depend on how loud the fundamental is.
class PitchDetector {
 public:
  static constexpr int sampleRate = 22050;
  static constexpr size_t window = 2048;  // 93 ms, four periods of the lowest notes of a double bass.
  static constexpr size_t hop = 1024;     // A new result every 46 ms.

  PitchDetector();
  explicit operator bool() const { return static_cast<bool>(spectrum); }

  void setRange(float lowest, float highest);  // Of the frequencies that are expected.
  // Looks at one window of mono samples between -1 and 1.
  Pitch analyse(const float* samples);

 private:
  float matchAt(float lag) const;  // Between two delays.
  float refine(float lag, bool isFine) const;  // The delay of the best match near this one, to a fraction of a sample.

  HeapArray<float> spectrum;       // Complex, twice as long as the window.
  HeapArray<float> match;          // Normalised, from -1 to 1, for each delay.
  size_t shortest, longest;        // Delays to look at.
};

// Feeds a detector from the microphones: halves their sampling rate and keeps the last window.
class PitchInput {
 public:
  // Returns true each time there is a new window to analyse; call window() then.
  bool add(const int16_t* stereoFrames, size_t& frames);  // Uses up what it can and says so in frames.
  void copyWindow(float* target) const;
  void clear();

 private:
  static constexpr size_t taps = 16;
  float history[taps] = {};
  size_t historyAt = 0;
  bool isOdd = false;
  float samples[PitchDetector::window] = {};
  size_t position = 0;
  size_t fresh = 0;
  size_t held = 0;
};

// Steadies the results of a detector: single wrong ones are dropped, the shown note does not flicker between
// neighbours, and it stays for a moment after the sound has ended.
class PitchTracker {
 public:
  struct Reading {
    bool isSounding = false;
    bool isStable = false;  // The pitch has kept still for long enough to be trusted.
    float frequency = 0;    // Smoothed. Kept after the sound ends until it has been quiet for a while.
    float confidence = 0;
    float level = -120;
    uint32_t sinceMs = 0;   // How long it has been quiet.
  };

  const Reading& add(const Pitch& pitch, uint32_t elapsedMs);
  const Reading& current() const { return reading; }
  void clear();

  float leastConfidence = 0.86f;
  float quietest = -62;     // Fainter sounds are taken for silence. Rises by itself with the noise of the room.

 private:
  static constexpr size_t kept = 5;
  static constexpr uint32_t holdMs = 1500;

  float recent[kept] = {};  // In semitones.
  size_t count = 0;
  float smooth = 0;         // As above.
  int doubts = 0;           // Results in a row that do not fit the current note.
  float doubtful = 0;
  float noise = -80;
  int steady = 0;
  Reading reading;
};

}  // namespace cyborg
