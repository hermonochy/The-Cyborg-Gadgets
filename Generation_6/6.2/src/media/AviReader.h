#pragma once

#include <cstdint>
#include <vector>

#include "../services/FileService.h"
#include "Movie.h"

namespace cyborg {

// AVI files with Motion JPEG or H.264 video.
class AviReader : public MovieReader {
 public:
  MovieError open(OpenFile source) override;
  MoviePacket next() override;
  size_t read(uint8_t* buffer, size_t capacity) override;
  bool canSeek() const override { return !seekPoints.empty(); }
  uint32_t seek(uint32_t milliseconds, uint32_t laterThanMs) override;

 private:
  struct SeekPoint {
    uint32_t frame;
    uint32_t offset;
  };

  MovieError readHeaders();
  void readStreamList(uint32_t cursor, uint32_t end);
  void examineFirstPicture();
  void readIndex(uint32_t position, uint32_t length);

  uint32_t timeOf(uint32_t frame) const { return static_cast<uint32_t>(static_cast<uint64_t>(frame) * microsecondsPerFrame / 1000); }

  OpenFile file;
  uint32_t microsecondsPerFrame = 0;
  uint32_t frameCount = 0;
  std::vector<SeekPoint> seekPoints;
  int videoStream = -1;
  int audioStream = -1;
  double frameAspect = 0;   // Width to height of the whole picture as the file states it; zero when it does not.
  uint32_t movieStart = 0;  // Position of the "movi" tag.
  uint32_t position = 0;
  uint32_t chunkRemaining = 0;
  uint32_t nextFrame = 0;
};

}  // namespace cyborg
