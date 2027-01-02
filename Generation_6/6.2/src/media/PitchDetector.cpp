#include "PitchDetector.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Fourier.h"

namespace cyborg {

namespace {

constexpr size_t transformSize = PitchDetector::window * 2;
constexpr size_t fineBelow = 40;    // Samples per period.
constexpr float pi = 3.14159265f;
constexpr float goodEnough = 0.91f;  // Of the best match: the first delay that reaches it is the period.

// Passes everything below 8 kHz and stops what would be mirrored into the audible range at half the sampling rate.
constexpr float lowPass[16] = {-0.00290f, -0.00630f, 0.00700f, 0.02900f, -0.00940f, -0.08200f, 0.05000f, 0.51460f, 0.51460f, 0.05000f, -0.08200f, -0.00940f, 0.02900f, 0.00700f, -0.00630f, -0.00290f};

}  // namespace

// ---- Detection ----

// In PSRAM although internal memory would be quicker: it is 32 KB, which Wi-Fi and Bluetooth need more.
PitchDetector::PitchDetector() : spectrum(allocateLarge<float>(transformSize * 2)), match(allocateLarge<float>(window)) {
  if (!match) spectrum.reset();
  setRange(35, 4500);
}

void PitchDetector::setRange(float lowest, float highest) {
  shortest = std::max<size_t>(3, static_cast<size_t>(sampleRate / highest) - 1);
  longest = std::min<size_t>(window * 3 / 4, static_cast<size_t>(sampleRate / lowest) + 2);
}

Pitch PitchDetector::analyse(const float* samples) {
  Pitch pitch;
  float mean = 0;
  for (size_t index = 0; index < window; ++index) mean += samples[index];
  mean /= window;
  float energy = 0;
  float* numbers = spectrum.get();
  for (size_t index = 0; index < window; ++index) {
    const float value = samples[index] - mean;
    numbers[index * 2] = value;
    numbers[index * 2 + 1] = 0;
    energy += value * value;
  }
  pitch.level = 10 * std::log10(std::max(1e-12f, energy / window));
  if (energy < 1e-7f) return pitch;
  std::memset(numbers + window * 2, 0, window * 2 * sizeof(float));

  // The transform of the power spectrum is the correlation of the sound with itself at every delay.
  fourierTransform(numbers, transformSize);
  for (size_t index = 0; index < transformSize; ++index) {
    const float real = numbers[index * 2], imaginary = numbers[index * 2 + 1];
    numbers[index * 2] = real * real + imaginary * imaginary;
    numbers[index * 2 + 1] = 0;
  }
  fourierTransform(numbers, transformSize);

  // Fewer samples overlap at longer delays; dividing by their energy makes the results comparable.
  float overlap = 2 * energy;
  const float scale = 2.0f / transformSize;
  const size_t end = std::min(window - 1, longest * 2 + 2);
  match[0] = 1;
  for (size_t lag = 1; lag <= end; ++lag) {
    const float first = samples[lag - 1] - mean, last = samples[window - lag] - mean;
    overlap -= first * first + last * last;
    match[lag] = overlap > energy * 1e-4f ? numbers[lag * 2] * scale / overlap : 0;
  }

  // The highest point of each stretch above zero, after the one at no delay.
  size_t lag = 1;
  while (lag < longest && match[lag] > 0) ++lag;
  float best = 0;
  constexpr size_t mostPeaks = 80;
  size_t peaks[mostPeaks];
  size_t count = 0;
  while (lag <= longest && count < mostPeaks) {
    while (lag <= longest && match[lag] <= 0) ++lag;
    size_t top = lag;
    while (lag <= longest && match[lag] > 0) {
      if (match[lag] > match[top]) top = lag;
      ++lag;
    }
    // One that is still rising at the end belongs to a longer period than expected.
    if (top > longest || top < shortest || (top == longest && match[top + 1] > match[top])) continue;
    peaks[count++] = top;
    best = std::max(best, matchAt(refine(static_cast<float>(top), top < fineBelow)));
  }
  if (count == 0 || best <= 0) return pitch;
  float period = 0;
  for (size_t index = 0; index < count; ++index) {
    const float candidate = refine(static_cast<float>(peaks[index]), peaks[index] < fineBelow);
    if (matchAt(candidate) < best * goodEnough) continue;
    period = candidate;
    break;
  }
  if (period <= 0) return pitch;
  pitch.confidence = std::clamp(matchAt(period), 0.0f, 1.0f);

  // Several periods together measure one of them more exactly, for as long as the sound keeps repeating.
  const bool isFine = period < fineBelow;
  float periods = 1;
  while (true) {
    const float next = periods * 2, expected = period * next;
    if (expected + 2 >= static_cast<float>(std::min(end, window / 2))) break;
    const float found = refine(std::round(expected), isFine);
    if (std::fabs(found - expected) > std::max(1.0f, period * 0.2f) || matchAt(found) < pitch.confidence * 0.85f) break;
    period = found / next;
    periods = next;
  }
  pitch.frequency = sampleRate / period;

  // When the fundamental and its odd harmonics have nearly died away, as on a plucked string, half or a third of the
  // period matches almost as well. What is left of them still makes the real one match better.
  const float mismatch = 1 - pitch.confidence;
  for (const float multiple : {2.0f, 3.0f}) {
    const float expected = period * multiple;
    if (expected > static_cast<float>(longest) || mismatch < 0.001f) continue;
    const float longer = refine(expected, expected < fineBelow);
    if (std::fabs(longer - expected) < period * 0.1f && 1 - matchAt(longer) < mismatch * 0.7f) {
      pitch.lower = sampleRate / longer;
      break;
    }
  }
  return pitch;
}

// High notes repeat after a handful of samples, too few for a parabola. The curve has no detail finer than the samples
// allow, so it can be worked out exactly between them.
float PitchDetector::matchAt(float lag) const {
  constexpr int reach = 8;
  const int left = static_cast<int>(lag);
  const float offset = lag - static_cast<float>(left);
  if (offset < 1e-3f) return match[static_cast<size_t>(left)];
  const float sine = std::sin(pi * offset);
  float sum = 0;
  for (int step = 1 - reach; step <= reach; ++step) {
    const float distance = offset - static_cast<float>(step);
    const float shape = std::cos(pi / 2 * distance / (reach + 1));
    const float weight = (step % 2 ? -sine : sine) / (pi * distance) * shape * shape;
    const auto index = static_cast<size_t>(std::abs(left + step));
    if (index < window) sum += match[index] * weight;
  }
  return sum;
}

float PitchDetector::refine(float lag, bool isFine) const {
  auto top = static_cast<size_t>(std::max(1.0f, std::round(lag)));
  for (int step = 0; step < 3 && top + 2 < window; ++step) {
    if (match[top + 1] > match[top]) {
      ++top;
    } else if (top > 1 && match[top - 1] > match[top]) {
      --top;
    } else {
      break;
    }
  }
  float centre = static_cast<float>(top);
  if (!isFine) {
    const float before = match[top - 1], here = match[top], after = match[top + 1];
    const float bend = before + after - 2 * here;
    return bend >= 0 ? centre : centre + std::clamp((before - after) / (2 * bend), -0.5f, 0.5f);
  }
  for (const float width : {0.5f, 0.1f}) {
    const float before = matchAt(centre - width), here = matchAt(centre), after = matchAt(centre + width);
    const float bend = before + after - 2 * here;
    if (bend < 0) centre += width * std::clamp((before - after) / (2 * bend), -1.0f, 1.0f);
  }
  return centre;
}

// ---- Input ----

bool PitchInput::add(const int16_t* stereoFrames, size_t& frames) {
  for (size_t frame = 0; frame < frames; ++frame) {
    history[historyAt] = static_cast<float>(stereoFrames[frame * 2] + stereoFrames[frame * 2 + 1]) / 65536;
    historyAt = (historyAt + 1) % taps;
    isOdd = !isOdd;
    if (isOdd) continue;
    float sum = 0;
    for (size_t tap = 0; tap < taps; ++tap) sum += lowPass[tap] * history[(historyAt + tap) % taps];
    samples[position] = sum;
    position = (position + 1) % PitchDetector::window;
    held = std::min(held + 1, PitchDetector::window);
    if (++fresh < PitchDetector::hop || held < PitchDetector::window) continue;
    fresh = 0;
    frames = frame + 1;
    return true;
  }
  return false;
}

void PitchInput::copyWindow(float* target) const {
  std::memcpy(target, samples + position, (PitchDetector::window - position) * sizeof(float));
  std::memcpy(target + (PitchDetector::window - position), samples, position * sizeof(float));
}

void PitchInput::clear() { *this = PitchInput(); }

// ---- Tracking ----

void PitchTracker::clear() {
  count = 0;
  doubts = steady = 0;
  reading = {};
}

const PitchTracker::Reading& PitchTracker::add(const Pitch& pitch, uint32_t elapsedMs) {
  reading.level = pitch.level;
  reading.confidence = pitch.confidence;
  // The noise of the room is what remains when nothing with a pitch is heard.
  const bool isTonal = pitch.frequency > 0 && pitch.confidence >= leastConfidence;
  if (!isTonal) noise += (pitch.level - noise) * (pitch.level < noise ? 0.3f : 0.05f);
  const float threshold = std::max(quietest, std::min(noise + 6, -30.0f));
  if (!isTonal || pitch.level < threshold) {
    reading.isSounding = reading.isStable = false;
    reading.sinceMs += elapsedMs;
    steady = 0;
    if (reading.sinceMs > holdMs) {
      reading.frequency = 0;
      count = 0;
    }
    return reading;
  }

  float height = 12 * std::log2(pitch.frequency / 440);
  if (count > 0 && pitch.lower > 0 && std::fabs(height - smooth) > 0.8f) {
    const float lower = 12 * std::log2(pitch.lower / 440);
    if (std::fabs(lower - smooth) < 0.8f) height = lower;
  }
  // A result far from the last ones has to come again before it is believed: beginnings of notes and passing noises
  // often give a wrong octave once.
  if (count > 0 && std::fabs(height - smooth) > 0.8f) {
    doubts = doubts > 0 && std::fabs(height - doubtful) < 0.8f ? doubts + 1 : 1;
    doubtful = height;
    const float distance = std::fabs(height - smooth);
    const bool isOctave = std::fabs(distance - 12) < 0.8f || std::fabs(distance - 19) < 0.8f || std::fabs(distance - 24) < 0.8f;
    if (doubts < (isOctave && reading.sinceMs == 0 ? 4 : 2)) return reading;
    count = 0;
    steady = 0;
  }
  doubts = 0;
  reading.sinceMs = 0;
  if (count == kept) {
    std::memmove(recent, recent + 1, (kept - 1) * sizeof(float));
    --count;
  }
  recent[count++] = height;
  float sorted[kept] = {};
  std::copy(recent, recent + count, sorted);
  std::sort(sorted, sorted + std::min(count, kept));
  const float median = count % 2 ? sorted[count / 2] : (sorted[count / 2 - 1] + sorted[count / 2]) / 2;
  // Large movements are followed at once, small ones slowly, which keeps the needle calm on a steady note.
  const float difference = median - smooth;
  smooth = count == 1 ? median : smooth + difference * std::clamp(0.25f + std::fabs(difference) * 3, 0.0f, 1.0f);
  steady = std::fabs(height - smooth) < 0.15f ? steady + 1 : 0;
  reading.isSounding = true;
  reading.isStable = steady >= 4;
  reading.frequency = 440 * std::exp2(smooth / 12);
  return reading;
}

}  // namespace cyborg
