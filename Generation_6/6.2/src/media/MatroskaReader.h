#pragma once

#include "ByteSource.h"
#include "Movie.h"

namespace cyborg {

// Matroska files (.mkv).
class MatroskaReader : public MovieReader {
 public:
  MovieError open(OpenFile source) override;
  MoviePacket next() override;
  size_t read(uint8_t* buffer, size_t capacity) override;
  bool canSeek() const override { return !cues.empty(); }
  uint32_t seek(uint32_t milliseconds, uint32_t laterThanMs) override;

 private:
  struct Element {
    uint32_t id = 0;
    uint32_t start = 0;
    uint32_t end = 0;
  };
  struct Cue {
    uint32_t timeMs;
    uint32_t cluster;
  };

  bool nextElement(uint32_t position, uint32_t limit, Element& element);
  bool readSize(uint64_t& value, int& bytes);
  uint64_t readNumber(const Element& element);
  double readFloat(const Element& element);
  void readSegment(const Element& segment);
  void readTracks(const Element& tracks);
  void readCues(const Element& list);
  bool startBlock(const Element& block, bool isSimple, bool isKey, MoviePacket& packet);

  std::unique_ptr<FileSource> file;
  std::unique_ptr<BufferedSource> input;
  uint32_t segmentStart = 0, segmentEnd = 0;
  uint32_t firstCluster = 0;
  double timescaleMs = 1;
  uint64_t videoTrack = 0, soundTrack = 0;
  bool isPlayableH264 = false;
  std::vector<Cue> cues;

  uint32_t position = 0;     // Of the next element.
  uint64_t clusterTime = 0;
  std::vector<uint32_t> pieces;  // Sizes of the frames that share a block, last one first.
  uint32_t pieceStart = 0;
  uint32_t pieceTimeMs = 0;
  uint32_t remaining = 0;
  uint32_t readPosition = 0;
  bool currentIsVideo = false;
};

}  // namespace cyborg
