#include "Movie.h"

#include <cstring>

#include "AviReader.h"
#include "MatroskaReader.h"
#include "Mp4Reader.h"
#include "MpegReader.h"

namespace cyborg {

const char* const supportedVideoExtensions[] = {"avi", "mp4", "m4v", "mov", "mkv", "mpg", "mpeg", nullptr};

const char* describe(MovieError error) {
  switch (error) {
    case MovieError::None:
      return "";
    case MovieError::NotMovie:
      return "This is not a complete video file.";
    case MovieError::NoVideo:
      return "The file contains no video.";
    case MovieError::UnsupportedVideo:
      return "Its video coding is not supported. Motion JPEG, H.264 Baseline and MPEG-1 can be played. The media guide has commands to convert files.";
    case MovieError::UnsupportedProfile:
      return "H.264 video has to be in the Baseline profile; this file uses a richer one. The media guide has a command to convert it.";
    case MovieError::Fragmented:
      return "Fragmented MP4 files, made for streaming, cannot be played. The media guide has a command to convert them.";
    case MovieError::NoMemory:
      return "There is not enough memory for this video.";
  }
  return "";
}

const char* nameOf(VideoCoding coding) {
  static constexpr const char* names[] = {"no video", "Motion JPEG", "H.264", "MPEG-1"};
  return names[static_cast<int>(coding)];
}

std::unique_ptr<MovieReader> openMovie(OpenFile file, MovieError& error) {
  error = MovieError::NotMovie;
  uint8_t start[12];
  if (!file || file.read(start, sizeof(start)) != sizeof(start) || !file.seek(0)) return nullptr;
  std::unique_ptr<MovieReader> reader;
  if (std::memcmp(start, "RIFF", 4) == 0) {
    reader = std::make_unique<AviReader>();
  } else if (start[0] == 0 && start[1] == 0 && start[2] == 1 && start[3] >= 0xB3) {
    reader = std::make_unique<MpegReader>();
  } else if (start[0] == 0x1A && start[1] == 0x45 && start[2] == 0xDF && start[3] == 0xA3) {
    reader = std::make_unique<MatroskaReader>();
  } else if (std::memcmp(start + 4, "ftyp", 4) == 0 || std::memcmp(start + 4, "moov", 4) == 0 || std::memcmp(start + 4, "mdat", 4) == 0 ||
             std::memcmp(start + 4, "wide", 4) == 0 || std::memcmp(start + 4, "free", 4) == 0 || std::memcmp(start + 4, "skip", 4) == 0) {
    reader = std::make_unique<Mp4Reader>();
  }
  if (!reader) return nullptr;
  try {
    error = reader->open(std::move(file));
  } catch (const std::bad_alloc&) {
    error = MovieError::NoMemory;
  }
  return error == MovieError::None ? std::move(reader) : nullptr;
}

}  // namespace cyborg
