#pragma once

#include "ByteSource.h"
#include "Movie.h"

namespace cyborg {

// MP4, M4A, M4V, MOV and 3GP files. The tables that say where each sample lies stay in the file and are read through
// small windows, so a film of hours needs no more memory than a clip.
class Mp4Reader : public MovieReader {
 public:
  enum class Purpose : uint8_t { Video, SoundOnly };
  explicit Mp4Reader(Purpose wanted = Purpose::Video) : purpose(wanted) {}

  MovieError open(OpenFile source) override;
  MoviePacket next() override;
  size_t read(uint8_t* buffer, size_t capacity) override;
  bool canSeek() const override { return true; }
  uint32_t seek(uint32_t milliseconds, uint32_t laterThanMs) override;
  bool skipToKey(uint32_t afterMs) override;

 private:
  // One table of numbers in the file.
  struct Table {
    uint32_t start = 0;
    uint32_t count = 0;
    uint32_t windowStart = UINT32_MAX;
    LargeVector<uint8_t> window;
  };

  struct Track {
    bool isPresent = false;
    uint32_t timescale = 0;
    uint64_t duration = 0;
    AudioFormat audio;
    VideoCoding video = VideoCoding::None;
    bool isHighProfile = false;
    int width = 0, height = 0;
    double pixelAspect = 1;
    int degrees = 0;
    std::vector<uint8_t> setup;
    std::string problem;

    uint32_t fixedSize = 0;     // Zero when every sample has its own.
    uint32_t samples = 0;
    int entryBytes = 0;         // Of one chunk offset: 4 or 8.
    Table sizes, times, chunks, chunkRuns, keys;

    // Where the next sample is.
    uint32_t sample = 0;
    uint64_t time = 0;
    uint32_t timeRun = 0, leftInTimeRun = 0, timeStep = 0;
    uint32_t chunk = 0, chunkRun = 0, samplesPerChunk = 0, sampleInChunk = 0;
    uint64_t offset = 0;

    bool isAtEnd() const { return sample >= samples; }
    uint32_t milliseconds() const { return timescale ? static_cast<uint32_t>(time * 1000 / timescale) : 0; }
  };

  struct Box {
    char type[5] = {};
    uint32_t start = 0;  // Of the contents.
    uint32_t end = 0;
  };

  bool nextBox(uint32_t position, uint32_t limit, Box& box);
  void readMovie(const Box& movie);
  void readTrack(const Box& box);
  void readMedia(const Box& box, Track& track, std::string& handler);
  void readSampleTable(const Box& box, Track& track, const std::string& handler);
  void readDescription(const Box& box, Track& track, const std::string& handler);
  void readVideoDescription(const Box& entry, Track& track);
  void readSoundDescription(const Box& entry, Track& track);
  void readDecoderConfig(const Box& box, Track& track);
  void readTags(const Box& box);
  Table readTable(const Box& box, uint32_t headerBytes, uint32_t entryBytes, uint32_t count);

  uint32_t entry(Table& table, uint32_t index, uint32_t bytes, uint32_t field = 0);
  uint32_t sizeOf(Track& track, uint32_t sample);
  void startAt(Track& track, uint32_t sample);
  void advance(Track& track);
  uint32_t sampleAt(Track& track, uint32_t milliseconds);
  uint32_t keyAtOrBefore(Track& track, uint32_t sample);
  bool isKey(Track& track, uint32_t sample);
  bool goToKeyAfter(uint32_t milliseconds);

  Purpose purpose;
  OpenFile file;
  Track video, sound;
  bool isFragmented = false;
  uint32_t remaining = 0;  // Of the current packet.
  uint32_t readPosition = 0;
  bool currentIsVideo = false;
};

}  // namespace cyborg
