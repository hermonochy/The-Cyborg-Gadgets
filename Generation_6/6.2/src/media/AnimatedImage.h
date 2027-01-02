#pragma once

#include <cstdint>
#include <memory>

#include "../core/Memory.h"
#include "ByteSource.h"

namespace cyborg {

// A picture that is made of frames. Each one builds on the last, so they can only be drawn in order.
class AnimatedImage {
 public:
  virtual ~AnimatedImage() = default;

  int width() const { return shownWidth; }  // Of pixels(); smaller than the file's when that would take too much memory.
  int height() const { return shownHeight; }
  int sourceWidth() const { return fileWidth; }
  int sourceHeight() const { return fileHeight; }

  // Draws the next frame and says how long it stays. After the last one it starts again. False when nothing can be drawn.
  virtual bool next(uint32_t& milliseconds) = 0;
  virtual bool hasSeveralFrames() const = 0;  // Known once the first frame has been drawn.
  const uint16_t* pixels() const { return canvas.get(); }  // RGB565
  HeapArray<uint16_t> takePixels() { return std::move(canvas); }

 protected:
  int fileWidth = 0, fileHeight = 0;
  int shownWidth = 0, shownHeight = 0;
  HeapArray<uint16_t> canvas;
};

struct AnimationOptions {
  size_t maximumPixels = 1600000;
  uint16_t background = 0;  // Shows through transparent parts.
};

// Null when the data is not a readable GIF or WebP. The source has to outlive the animation.
std::unique_ptr<AnimatedImage> openGif(ByteSource& source, const AnimationOptions& options);
std::unique_ptr<AnimatedImage> openWebp(ByteSource& source, const AnimationOptions& options);

bool looksLikeGif(const uint8_t* data, size_t length);
bool looksLikeWebp(const uint8_t* data, size_t length);

}  // namespace cyborg
