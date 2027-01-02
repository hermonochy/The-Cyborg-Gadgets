#pragma once

#include <functional>
#include <memory>

#include "AudioFormat.h"

namespace cyborg {

// Decodes sound that a container delivers in packets. To support another coding in videos and M4A files, derive from
// this and add it to createPacketDecoder().
class PacketDecoder {
 public:
  struct Sound {
    const int16_t* samples = nullptr;  // Interleaved.
    size_t frames = 0;
    uint32_t sampleRate = 0;
    uint8_t channels = 0;
  };
  using Sink = std::function<bool(const Sound&)>;  // Returns false to stop.

  virtual ~PacketDecoder() = default;
  // The data may be changed. A damaged packet is skipped.
  virtual void decode(uint8_t* data, size_t length, const Sink& sink) = 0;
  virtual void reset() {}  // After a jump to another place.
};

std::unique_ptr<PacketDecoder> createPacketDecoder(const AudioFormat& format);  // Null when unsupported or out of memory.

}  // namespace cyborg
