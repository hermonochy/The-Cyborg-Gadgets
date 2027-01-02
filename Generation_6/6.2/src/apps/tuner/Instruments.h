#pragma once

#include <string>
#include <vector>

namespace cyborg {

// Notes are numbered in semitones as in MIDI: 60 is C4, 69 is A4.
struct Instrument {
  const char* name;
  const char* detail;
  int transposition;                // Semitones from what sounds to what the player reads and calls the note.
  int lowest, highest;              // Of the sounding notes; anything outside is not expected.
  std::vector<int> strings = {};    // Sounding notes of the open strings, from low to high.
  bool hasPureFifths = false;       // Players tune the strings to each other in exact fifths, starting from A.
};

const std::vector<Instrument>& instruments();

std::string noteName(int note, bool withOctave = true);  // "C♯4"
double frequencyOf(int note, double referenceA);
int nearestNote(double frequency, double referenceA);
double centsBetween(double frequency, double target);
// The frequency an open string should have. Differs from frequencyOf() for pure fifths.
double stringFrequency(const Instrument& instrument, size_t string, double referenceA, bool isPure);

}  // namespace cyborg
