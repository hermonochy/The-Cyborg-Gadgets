#include <cmath>
#include <random>
#include <vector>

#include "../../src/apps/tuner/Instruments.h"
#include "../../src/apps/tuner/TunerSession.h"
#include "../../src/media/Fourier.h"
#include "../../src/media/PitchDetector.h"
#include "Check.h"

using namespace cyborg;

namespace {

struct Heard {
  int results = 0, wrong = 0, silent = 0;
  double worst = 0;  // Cents.
  PitchTracker::Reading last;
};

// A note with the given strengths of its harmonics, as the two microphones would deliver it.
std::vector<int16_t> note(double frequency, const std::vector<double>& harmonics, double level, double noise, double seconds = 1, double vibratoCents = 0) {
  std::mt19937 random(1);
  std::normal_distribution<double> hiss(0, 1);
  double power = 0, phase = 0;
  for (const double strength : harmonics) power += strength * strength / 2;
  std::vector<int16_t> frames;
  for (int index = 0; index < 44100 * seconds; ++index) {
    double value = 0;
    for (size_t order = 0; order < harmonics.size(); ++order) {
      if (frequency * static_cast<double>(order + 1) < 20000) value += harmonics[order] * std::sin(phase * static_cast<double>(order + 1) + static_cast<double>(order) * 1.3);
    }
    phase += 2 * M_PI * frequency * std::exp2(vibratoCents * std::sin(2 * M_PI * 5.5 * index / 44100) / 1200) / 44100;
    value = value / std::sqrt(power) * level + hiss(random) * noise;
    const auto sample = static_cast<int16_t>(std::lround(std::clamp(value, -1.0, 1.0) * 32767));
    frames.push_back(sample);
    frames.push_back(sample);
  }
  return frames;
}

Heard listen(const std::vector<int16_t>& frames, double expected, double lowest = 35, double highest = 4500, PitchTracker* tracker = nullptr) {
  PitchDetector detector;
  detector.setRange(static_cast<float>(lowest), static_cast<float>(highest));
  PitchInput input;
  PitchTracker own;
  PitchTracker& follower = tracker ? *tracker : own;
  std::vector<float> window(PitchDetector::window);
  Heard heard;
  for (size_t at = 0; at < frames.size() / 2;) {
    size_t used = std::min<size_t>(256, frames.size() / 2 - at);
    const bool isFull = input.add(frames.data() + at * 2, used);
    at += used;
    if (!isFull) continue;
    input.copyWindow(window.data());
    heard.last = follower.add(detector.analyse(window.data()), 46);
    if (!heard.last.isSounding) {
      ++heard.silent;
      continue;
    }
    ++heard.results;
    const double cents = std::fabs(centsBetween(heard.last.frequency, expected));
    cents > 50 ? static_cast<void>(++heard.wrong) : static_cast<void>(heard.worst = std::max(heard.worst, cents));
  }
  return heard;
}

const std::vector<double> bowed = {1, 0.6, 0.45, 0.4, 0.3, 0.25, 0.2, 0.15, 0.12, 0.1};
const std::vector<double> reed = {1, 0.02, 0.75, 0.05, 0.5, 0.05, 0.14, 0.12, 0.1, 0.1};  // A clarinet has mostly odd harmonics.
const std::vector<double> plainTone = {1};

}  // namespace

TEST(tunerMeasuresNotesExactly) {
  for (int semitone = 55; semitone <= 100; ++semitone) {  // The violin, 13 cents sharp.
    const double frequency = frequencyOf(semitone, 440) * std::exp2(13 / 1200.0);
    const Heard clean = listen(note(frequency, bowed, 0.1, 0), frequency), noisy = listen(note(frequency, bowed, 0.05, 0.008), frequency);
    CHECK(clean.wrong == 0 && clean.results > 15);
    NEAR(clean.worst, 0, 0.5);
    CHECK(noisy.wrong == 0 && noisy.results > 15);
    NEAR(noisy.worst, 0, 2.5);
  }
  for (int semitone = 50; semitone <= 94; ++semitone) {
    const double frequency = frequencyOf(semitone, 442);
    const Heard heard = listen(note(frequency, reed, 0.1, 0.005), frequency, 120, 2200);
    CHECK(heard.wrong == 0 && heard.results > 15);
    NEAR(heard.worst, 0, 1.5);
  }
  for (const double frequency : {41.2, 55.0, 98.0, 440.0, 2637.0, 4186.0}) {
    const Heard heard = listen(note(frequency, plainTone, 0.2, 0), frequency);
    CHECK(heard.wrong == 0 && heard.results > 15);
    NEAR(heard.worst, 0, 1);
  }
}

TEST(tunerIsNotFooledByHarmonics) {
  // The fundamental is far weaker than what lies above it.
  for (const double frequency : {98.0, 196.0, 293.66, 440.0, 880.0}) {
    const Heard heard = listen(note(frequency, {0.05, 1, 0.6, 0.7, 0.3, 0.3, 0.2}, 0.1, 0.002), frequency);
    CHECK(heard.wrong == 0 && heard.results > 15);
  }
  // A plucked string loses its odd harmonics first. The note stays the same.
  PitchTracker tracker;
  listen(note(82.41, {0.6, 1, 0.5, 0.4, 0.3}, 0.1, 0), 82.41, 70, 1300, &tracker);
  const Heard faded = listen(note(82.41, {0.03, 1, 0.03, 0.2}, 0.05, 0), 82.41, 70, 1300, &tracker);
  EQUAL(faded.wrong, 0);
}

TEST(tunerKeepsQuietWithoutANote) {
  EQUAL(listen(std::vector<int16_t>(88200, 0), 440).results, 0);
  EQUAL(listen(note(440, plainTone, 0, 0.05), 440).results, 0);     // Noise alone.
  EQUAL(listen(note(440, bowed, 0.0004, 0), 440).results, 0);       // Too faint.
  PitchTracker tracker;
  CHECK(listen(note(440, bowed, 0.1, 0), 440, 35, 4500, &tracker).last.isStable);
  CHECK(tracker.current().frequency > 0);
  listen(std::vector<int16_t>(20000, 0), 440, 35, 4500, &tracker);
  CHECK(tracker.current().frequency > 0 && !tracker.current().isSounding);  // Stays readable for a moment.
  listen(std::vector<int16_t>(200000, 0), 440, 35, 4500, &tracker);
  EQUAL(tracker.current().frequency, 0.0f);
}

TEST(tunerNeedleIsSteady) {
  // One wrong result among right ones is not shown.
  PitchTracker tracker;
  for (int index = 0; index < 10; ++index) tracker.add({440, 0, 0.99f, -20}, 46);
  tracker.add({880, 0, 0.95f, -20}, 46);
  NEAR(tracker.current().frequency, 440, 0.5);
  for (int index = 0; index < 10; ++index) tracker.add({660, 0, 0.99f, -20}, 46);
  NEAR(tracker.current().frequency, 660, 0.5);
  // Vibrato moves the needle, but the note stays.
  const Heard vibrato = listen(note(440, bowed, 0.1, 0, 2, 25), 440);
  CHECK(vibrato.wrong == 0 && vibrato.worst < 30);
}

TEST(tunerKnowsInstruments) {
  EQUAL(noteName(69), "A4");
  EQUAL(noteName(61), "C♯4");
  EQUAL(noteName(0), "C-1");
  NEAR(frequencyOf(60, 440), 261.6256, 1e-3);
  EQUAL(nearestNote(466, 440), 70);
  NEAR(centsBetween(442, 440), 7.85, 0.01);
  const auto find = [](const std::string& name) {
    for (const Instrument& instrument : instruments()) {
      if (name == instrument.name) return instrument;
    }
    return Instrument{};
  };
  // A written C5 sounds B♭4 on the usual clarinet, A4 on the one in A, and E♭5 on the small one.
  EQUAL(noteName(70 + find("Clarinet in B♭").transposition), "C5");
  EQUAL(noteName(69 + find("Clarinet in A").transposition), "C5");
  EQUAL(noteName(75 + find("Clarinet in E♭").transposition), "C5");
  const Instrument violin = find("Violin");
  NEAR(stringFrequency(violin, 0, 440, true), 440 / 2.25, 1e-6);
  NEAR(stringFrequency(violin, 1, 440, true), 440 / 1.5, 1e-6);
  NEAR(stringFrequency(violin, 3, 440, true), 660, 1e-6);
  NEAR(stringFrequency(violin, 3, 440, false), 659.2551, 1e-3);
  for (const Instrument& instrument : instruments()) CHECK(instrument.lowest < instrument.highest && instrument.highest <= 103);
}

TEST(tunerTonesAreInTune) {
  ReferenceTone tone;
  tone.set(440, 100, 0);
  std::vector<int16_t> frames(44100 * 2);
  EQUAL(tone.render(frames.data(), 44100), 44100u);
  const Heard heard = listen(frames, 440);
  CHECK(heard.wrong == 0 && heard.results > 10);
  NEAR(heard.last.frequency, 440, 0.05);
  tone.release();
  CHECK(tone.render(frames.data(), 44100) < 10000u);
  ReferenceTone timed;
  timed.set(1000, 50, 200);
  const size_t length = timed.render(frames.data(), 44100);
  CHECK(length >= 8800 && length < 14000);
}

TEST(fourierMatchesTheDefinition) {
  std::vector<float> numbers(32);
  for (size_t index = 0; index < 32; ++index) numbers[index] = static_cast<float>(std::sin(static_cast<double>(index * index)));
  const std::vector<float> before = numbers;
  fourierTransform(numbers.data(), 16);
  for (int line = 0; line < 16; ++line) {
    double real = 0, imaginary = 0;
    for (int index = 0; index < 16; ++index) {
      const double angle = -2 * M_PI * line * index / 16;
      real += before[static_cast<size_t>(index) * 2] * std::cos(angle) - before[static_cast<size_t>(index) * 2 + 1] * std::sin(angle);
      imaginary += before[static_cast<size_t>(index) * 2] * std::sin(angle) + before[static_cast<size_t>(index) * 2 + 1] * std::cos(angle);
    }
    NEAR(numbers[static_cast<size_t>(line) * 2], real, 1e-4);
    NEAR(numbers[static_cast<size_t>(line) * 2 + 1], imaginary, 1e-4);
  }
}
