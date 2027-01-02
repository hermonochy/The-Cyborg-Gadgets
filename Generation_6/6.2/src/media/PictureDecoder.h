#pragma once

#include <memory>

#include "BlockScaler.h"
#include "Movie.h"

namespace cyborg {

// Turns the packets of a video into pictures. To support another coding, derive from this and add it to
// createPictureDecoder().
class PictureDecoder {
 public:
  virtual ~PictureDecoder() = default;

  // Takes in a packet and says whether there is a picture to draw. The data may be changed and has to stay as it is
  // until the next call. dueMs comes in as the packet's time and goes out as the picture's, which can be an earlier one.
  virtual bool accept(uint8_t* data, size_t length, uint32_t& dueMs) = 0;
  virtual bool draw(const BlockScaler& scaler, uint16_t* frame) = 0;  // The newest picture; may be repeated.
  virtual void reset() {}                                             // After a jump.
  virtual bool dependsOnEarlier() const { return true; }              // Whether leaving out a packet spoils those after it.
};

std::unique_ptr<PictureDecoder> createPictureDecoder(const MovieInfo& info, const std::vector<uint8_t>& setup);  // Null without memory.

// A decoded picture as three planes, the colour ones at half the size.
struct PlanarPicture {
  const uint8_t* luma = nullptr;
  const uint8_t* blue = nullptr;
  const uint8_t* red = nullptr;
  int width = 0, height = 0;
  int stride = 0;       // Of the luma plane; the others have half of it.
  bool isFullRange = false;
};
void drawPlanar(const PlanarPicture& picture, const BlockScaler& scaler, uint16_t* frame, LargeVector<uint16_t>& row);

}  // namespace cyborg
