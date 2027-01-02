#pragma once

#include <memory>

#include "../services/FileService.h"
#include "AudioFormat.h"

namespace cyborg {

enum class MovieError : uint8_t { None, NotMovie, NoVideo, UnsupportedVideo, UnsupportedProfile, Fragmented, NoMemory };
const char* describe(MovieError error);

enum class VideoCoding : uint8_t { None, Jpeg, H264, Mpeg1 };
const char* nameOf(VideoCoding coding);

struct MovieInfo {
  const char* container = "";
  VideoCoding video = VideoCoding::None;
  int width = 0;             // Of the stored pictures.
  int height = 0;
  double pixelAspect = 1;    // Width of one pixel divided by its height. Not 1 in material from discs and television.
  int clockwiseDegrees = 0;  // How far the pictures have to be turned to stand upright.
  double framesPerSecond = 0;
  uint32_t durationMs = 0;
  AudioFormat audio;
  std::string soundProblem;  // Why a video plays silently although it has sound.
  std::string title;
  std::string artist;

  bool hasAudio() const { return audio.coding != AudioCoding::None; }
  bool isSideways() const { return clockwiseDegrees % 180 != 0; }
  // The size the picture is meant to be seen at.
  double displayWidth() const { return isSideways() ? height : width * pixelAspect; }
  double displayHeight() const { return isSideways() ? width * pixelAspect : height; }
};

enum class PacketKind : uint8_t { Video, Audio, End };

struct MoviePacket {
  PacketKind kind = PacketKind::End;
  uint32_t length = 0;
  uint32_t timeMs = 0;
  bool isKey = true;  // The picture does not depend on earlier ones.
};

// Walks a file with video and sound from start to end without loading it. To support another container, derive from
// this and add it to openMovie().
class MovieReader {
 public:
  virtual ~MovieReader() = default;
  const MovieInfo& info() const { return details; }

  virtual MovieError open(OpenFile source) = 0;
  virtual MoviePacket next() = 0;                             // Moves to the next video or audio packet.
  virtual size_t read(uint8_t* buffer, size_t capacity) = 0;  // Reads the current packet, all or part.

  virtual bool canSeek() const = 0;
  // Goes to a key picture near the time and returns where that is. Where key pictures are far apart, laterThanMs keeps
  // a jump forward from ending behind the place it started from.
  virtual uint32_t seek(uint32_t milliseconds, uint32_t laterThanMs) = 0;
  // Leaves out pictures up to the first key picture after the time, for a decoder that has fallen behind.
  virtual bool skipToKey(uint32_t) { return false; }

  const std::vector<uint8_t>& videoSetup() const { return setup; }  // What the decoder needs before the first picture.

 protected:
  MovieInfo details;
  std::vector<uint8_t> setup;
};

// Chooses a reader from the file's contents.
std::unique_ptr<MovieReader> openMovie(OpenFile file, MovieError& error);

extern const char* const supportedVideoExtensions[];  // Ends with nullptr.

}  // namespace cyborg
