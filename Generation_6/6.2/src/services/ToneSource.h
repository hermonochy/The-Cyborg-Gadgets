#pragma once

#include <vector>

#include "AudioService.h"

namespace cyborg {

struct Note {
  float frequency;  // Zero is a rest.
  uint16_t milliseconds;
};

// Plays a sequence of sine notes with softened edges.
class ToneSource : public AudioSource {
 public:
  ToneSource(std::vector<Note> sequence, float peakLevel, bool repeats = false);
  size_t render(int16_t* frames, size_t count) override;

 private:
  void startNote();

  std::vector<Note> notes;
  float level;
  bool repeat;
  size_t index = 0;
  uint32_t framesInNote = 0;
  uint32_t framePosition = 0;
  float phase = 0;
};

}  // namespace cyborg
