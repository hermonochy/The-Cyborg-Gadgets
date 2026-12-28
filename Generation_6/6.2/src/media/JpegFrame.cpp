#include "JpegFrame.h"

#include <JPEGDEC.h>

namespace cyborg {

namespace {

struct Target {
  const BlockScaler& scaler;
  uint16_t* frame;
};

int drawBlock(JPEGDRAW* block) {
  const auto* target = static_cast<const Target*>(block->pUser);
  target->scaler.place(block->pPixels, block->x, block->y, block->iWidthUsed, block->iHeight, block->iWidth, target->frame);
  return 1;
}

}  // namespace

// The decoder's tables and coefficients are touched for every pixel, so it goes in fast memory when there is room.
JpegFrame::JpegFrame() {
  void* memory = heap_caps_aligned_alloc(16, sizeof(JPEGDEC), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!memory) memory = heap_caps_aligned_alloc(16, sizeof(JPEGDEC), MALLOC_CAP_SPIRAM);
  decoder = memory ? new (memory) JPEGDEC() : nullptr;
}

JpegFrame::~JpegFrame() { heap_caps_free(decoder); }

bool JpegFrame::decode(uint8_t* data, size_t length, const BlockScaler& scaler, uint16_t* frame) {
  if (!decoder || !decoder->openRAM(data, static_cast<int>(length), drawBlock)) return false;
  Target target{scaler, frame};
  decoder->setUserPointer(&target);
  decoder->setPixelType(RGB565_LITTLE_ENDIAN);
  const bool succeeded = decoder->decode(0, 0, 0) != 0;
  decoder->close();
  return succeeded;
}

}  // namespace cyborg
