#pragma once

#include "CompressedDecoders.h"
#include "Mp4Reader.h"

namespace cyborg {

// The sound of an MP4 file, usually with the extension .m4a.
class MovieSoundDecoder : public QueuedDecoder {
 public:
  bool open(OpenFile source) override;
  bool seek(uint32_t milliseconds) override;

 private:
  bool decodeMore() override;

  Mp4Reader reader{Mp4Reader::Purpose::SoundOnly};
  std::unique_ptr<PacketDecoder> packets;
  LargeVector<uint8_t> packet;
};

}  // namespace cyborg
