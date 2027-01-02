#pragma once

#include "ByteSource.h"
#include "Movie.h"

namespace cyborg {

// MPEG-1 program streams (.mpg, as on Video CDs) and plain MPEG-1 video. They have no index, so jumps estimate a place
// from the length and go on from the next complete picture.
class MpegReader : public MovieReader {
 public:
  MovieError open(OpenFile source) override;
  MoviePacket next() override;
  size_t read(uint8_t* buffer, size_t capacity) override;
  bool canSeek() const override { return details.durationMs > 0; }
  uint32_t seek(uint32_t milliseconds, uint32_t laterThanMs) override;

 private:
  enum class Kind : uint8_t { None, Video, Audio };

  bool nextPart(Kind& kind, LargeVector<uint8_t>& payload, double& timeMs);  // One packet of the program stream.
  bool completePicture(size_t& length);
  void drop(size_t length);
  double lastTime();
  void restart(uint32_t position);

  std::unique_ptr<FileSource> file;
  std::unique_ptr<BufferedSource> input;
  bool isPlain = false;  // Video without a surrounding stream.
  bool isMpeg2 = false;

  LargeVector<uint8_t> pictures;  // Video data that has not been handed out; starts with the headers of a picture.
  size_t searchedTo = 0;
  size_t given = 0;               // Of what next() announced.
  LargeVector<uint8_t> soundPart;
  LargeVector<uint8_t> part;
  bool atEnd = false;
  bool currentIsVideo = false;
  size_t readOffset = 0;

  double firstTimeMs = -1;        // The streams rarely start at zero.
  double groupStartMs = 0;        // Time of the picture numbered zero in the current group.
  struct Stamp {
    size_t from;                  // The first picture that starts here or later...
    double timeMs;                // ...is shown at this time.
  };
  std::vector<Stamp> stamps;
  bool hasGroupTime = false;
  bool needsKey = false;
  double soundFromMs = 0;
  int highestNumber = -1;         // Of the pictures in the current group.
};

}  // namespace cyborg
