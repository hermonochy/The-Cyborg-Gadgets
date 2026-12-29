#pragma once

#include <cstdint>
#include <vector>

#include "../services/FileService.h"
#include "WavDecoder.h"

namespace cyborg {

enum class AviError : uint8_t { None, NotAvi, NoVideo, UnsupportedVideo, UnsupportedAudio };
const char* describe(AviError error);

struct AviInfo {
  int width = 0;             // Of the stored pictures.
  int height = 0;
  double pixelAspect = 1;    // Width of one pixel divided by its height. Not 1 in material from discs and television.
  int clockwiseDegrees = 0;  // How far the pictures have to be turned to stand upright.
  uint32_t microsecondsPerFrame = 0;
  uint32_t frameCount = 0;
  bool hasAudio = false;
  WaveFormat audio;
  bool isSideways() const { return clockwiseDegrees % 180 != 0; }
  // The size the picture is meant to be seen at.
  double displayWidth() const { return isSideways() ? height : width * pixelAspect; }
  double displayHeight() const { return isSideways() ? width * pixelAspect : height; }
  uint32_t durationMs() const { return static_cast<uint32_t>(static_cast<uint64_t>(frameCount) * microsecondsPerFrame / 1000); }
};

enum class AviChunkKind : uint8_t { Video, Audio, End };

struct AviChunk {
  AviChunkKind kind = AviChunkKind::End;
  uint32_t length = 0;
  uint32_t frame = 0;  // Video only.
};

// Walks an AVI file from start to end without loading it. Accepts Motion JPEG video with PCM or MP3 audio.
class AviReader {
 public:
  AviError open(OpenFile source);
  const AviInfo& info() const { return details; }

  AviChunk next();                                      // Moves to the next video or audio chunk.
  size_t readChunk(uint8_t* buffer, size_t capacity);  // Reads the current chunk's data, all or part.

  bool canSeek() const { return !seekPoints.empty(); }
  uint32_t seekToFrame(uint32_t frame);  // Returns the frame it reached, at or shortly before the one asked for.

 private:
  struct SeekPoint {
    uint32_t frame;
    uint32_t offset;
  };

  AviError readHeaders();
  void readStreamList(uint32_t cursor, uint32_t end);
  void examineFirstPicture();
  void readIndex(uint32_t position, uint32_t length);

  OpenFile file;
  AviInfo details;
  std::vector<SeekPoint> seekPoints;
  int videoStream = -1;
  int audioStream = -1;
  double frameAspect = 0;   // Width to height of the whole picture as the file states it; zero when it does not.
  bool videoIsJpeg = false;
  bool audioIsPlayable = false;
  uint32_t movieStart = 0;  // Position of the "movi" tag.
  uint32_t position = 0;
  uint32_t chunkRemaining = 0;
  uint32_t nextFrame = 0;
};

}  // namespace cyborg
