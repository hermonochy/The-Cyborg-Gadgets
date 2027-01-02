#pragma once

#include "AudioDecoder.h"
#include "ByteSource.h"
#include "OggReader.h"
#include "PacketDecoder.h"

struct stb_vorbis;

namespace cyborg {

// Gives out the sound of whole packets in pieces of the size that players expect.
class QueuedDecoder : public AudioDecoder {
 public:
  size_t decode(int16_t* samples) override;

 protected:
  virtual bool decodeMore() = 0;  // Calls enqueue(), possibly with nothing. False at the end.
  bool enqueue(const PacketDecoder::Sound& sound);
  void clearQueue() { queue.clear(), queueUsed = 0; }
  void skipFrames(uint64_t frames) { framesToSkip = frames; }  // From the start of what is enqueued next.

 private:
  LargeVector<int16_t> queue;
  size_t queueUsed = 0;
  uint64_t framesToSkip = 0;
};

// FLAC, also inside Ogg. 4 to 32 bits; more than two channels are mixed down.
class FlacDecoder : public AudioDecoder {
 public:
  FlacDecoder();
  ~FlacDecoder() override;
  bool open(OpenFile source) override;
  size_t decode(int16_t* samples) override;
  bool seek(uint32_t milliseconds) override;

 private:
  std::unique_ptr<FileSource> file;
  struct Library;
  std::unique_ptr<Library> library;
  LargeVector<int16_t> wide;
};

class OggOpusDecoder : public QueuedDecoder {
 public:
  bool open(OpenFile source) override;
  bool seek(uint32_t milliseconds) override;

 private:
  bool decodeMore() override;

  std::unique_ptr<FileSource> file;
  OggReader reader;
  std::unique_ptr<PacketDecoder> packets;
  LargeVector<uint8_t> packet;
  uint32_t delay = 0;  // Samples the encoder put before the start.
  uint32_t audioStart = 0;
};

class VorbisDecoder : public QueuedDecoder {
 public:
  ~VorbisDecoder() override;
  bool open(OpenFile source) override;
  bool seek(uint32_t milliseconds) override;

 private:
  bool decodeMore() override;
  bool refill();

  std::unique_ptr<FileSource> file;
  OggReader reader;
  stb_vorbis* decoder = nullptr;
  HeapArray<char> workspace;
  LargeVector<uint8_t> input;
  size_t inputUsed = 0;
  LargeVector<int16_t> samples;
  int64_t wantedFrame = -1;  // Where to go on after a jump, once the decoder knows its place.
};

// AAC as a plain stream of frames, as in .aac files.
class AacStreamDecoder : public QueuedDecoder {
 public:
  bool open(OpenFile source) override;
  bool seek(uint32_t milliseconds) override;

 private:
  bool decodeMore() override;
  bool readFrame();

  std::unique_ptr<FileSource> file;
  std::unique_ptr<BufferedSource> buffered;
  std::unique_ptr<PacketDecoder> packets;
  LargeVector<uint8_t> frame;
  uint32_t audioStart = 0;
  double bytesPerMs = 0;
};

bool looksLikeAac(const uint8_t* data, size_t length);

}  // namespace cyborg
