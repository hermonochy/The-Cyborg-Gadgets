#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include "../core/Memory.h"
#include "BlockScaler.h"

class JPEGDEC;

namespace cyborg {

// Decodes complete JPEG pictures held in memory straight into a scaled frame. Used for video.
class JpegFrame {
 public:
  JpegFrame();
  ~JpegFrame();
  JpegFrame(const JpegFrame&) = delete;
  JpegFrame& operator=(const JpegFrame&) = delete;

  bool isReady() const { return decoder != nullptr; }
  bool decode(uint8_t* data, size_t length, const BlockScaler& scaler, uint16_t* frame);

 private:
  JPEGDEC* decoder;
};

}  // namespace cyborg
