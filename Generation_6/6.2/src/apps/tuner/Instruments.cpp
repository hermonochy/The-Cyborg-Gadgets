#include "Instruments.h"

#include <algorithm>
#include <cmath>

namespace cyborg {

const std::vector<Instrument>& instruments() {
  static const std::vector<Instrument> all = {
      {"Chromatic", "Every note, as it sounds", 0, 24, 103},
      {"Violin", "G3 D4 A4 E5", 0, 55, 103, {55, 62, 69, 76}, true},
      {"Viola", "C3 G3 D4 A4", 0, 48, 91, {48, 55, 62, 69}, true},
      {"Cello", "C2 G2 D3 A3", 0, 36, 84, {36, 43, 50, 57}, true},
      {"Double bass", "E1 A1 D2 G2", 0, 27, 67, {28, 33, 38, 43}},
      {"Clarinet in B♭", "Sounds a tone lower than written", 2, 50, 94},
      {"Clarinet in A", "Sounds a minor third lower", 3, 49, 91},
      {"Clarinet in E♭", "Sounds a minor third higher", -3, 55, 98},
      {"Bass clarinet", "Sounds a ninth lower", 14, 34, 82},
      {"Flute", "Sounds as written", 0, 59, 98},
      {"Oboe", "Sounds as written", 0, 58, 93},
      {"Alto saxophone", "In E♭, sounds a sixth lower", 9, 49, 81},
      {"Tenor saxophone", "In B♭, sounds a ninth lower", 14, 44, 76},
      {"Trumpet in B♭", "Sounds a tone lower", 2, 52, 86},
      {"Horn in F", "Sounds a fifth lower", 7, 34, 77},
      {"Guitar", "E2 A2 D3 G3 B3 E4", 0, 38, 88, {40, 45, 50, 55, 59, 64}},
      {"Ukulele", "G4 C4 E4 A4", 0, 55, 84, {60, 64, 67, 69}},
  };
  return all;
}

std::string noteName(int note, bool withOctave) {
  static constexpr const char* names[] = {"C", "C♯", "D", "E♭", "E", "F", "F♯", "G", "A♭", "A", "B♭", "B"};
  const int octave = (note >= 0 ? note / 12 : (note - 11) / 12) - 1;
  const std::string name = names[((note % 12) + 12) % 12];
  return withOctave ? name + std::to_string(octave) : name;
}

double frequencyOf(int note, double referenceA) { return referenceA * std::exp2((note - 69) / 12.0); }

int nearestNote(double frequency, double referenceA) { return static_cast<int>(std::lround(69 + 12 * std::log2(frequency / referenceA))); }

double centsBetween(double frequency, double target) { return 1200 * std::log2(frequency / target); }

double stringFrequency(const Instrument& instrument, size_t string, double referenceA, bool isPure) {
  const int note = instrument.strings[string];
  if (!isPure || !instrument.hasPureFifths) return frequencyOf(note, referenceA);
  const auto a = std::find_if(instrument.strings.begin(), instrument.strings.end(), [](int other) { return other % 12 == 9; });
  const auto fifths = static_cast<int>(string) - static_cast<int>(a - instrument.strings.begin());
  return frequencyOf(*a, referenceA) * std::pow(1.5, fifths);
}

}  // namespace cyborg
