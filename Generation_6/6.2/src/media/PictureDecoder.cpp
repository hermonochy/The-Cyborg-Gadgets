#include "PictureDecoder.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "../core/Rtos.h"
#include "../vendor/single/pl_mpeg_stream.h"
#include "JpegFrame.h"

extern "C" {
#include "../vendor/h264bsd/src/h264bsd_decoder.h"
#include "../vendor/h264bsd/src/h264bsd_util.h"
}

namespace cyborg {

namespace {

inline uint16_t pack(int red, int green, int blue) {
  if ((red | green | blue) & ~0xFF) {
    red = std::clamp(red, 0, 255);
    green = std::clamp(green, 0, 255);
    blue = std::clamp(blue, 0, 255);
  }
  return static_cast<uint16_t>((red & 0xF8) << 8 | (green & 0xFC) << 3 | blue >> 3);
}

// Whether the working memory that a library is about to ask for exists. Not all of them check.
bool hasRoomFor(size_t bytes) { return allocateLarge<uint8_t>(bytes) != nullptr; }

class JpegPictures : public PictureDecoder {
 public:
  bool isReady() const { return decoder.isReady(); }
  bool accept(uint8_t* data, size_t length, uint32_t&) override {
    current = data;
    currentLength = length;
    return true;
  }
  bool draw(const BlockScaler& scaler, uint16_t* frame) override { return current && decoder.decode(current, currentLength, scaler, frame); }
  void reset() override { current = nullptr; }
  bool dependsOnEarlier() const override { return false; }

 private:
  JpegFrame decoder;
  uint8_t* current = nullptr;
  size_t currentLength = 0;
};

class H264Pictures : public PictureDecoder {
 public:
  explicit H264Pictures(const std::vector<uint8_t>& parameterSets) : setup(parameterSets) { reset(); }
  ~H264Pictures() override { release(); }
  bool isReady() const { return storage != nullptr; }

  bool accept(uint8_t* data, size_t length, uint32_t&) override {
    if (!storage) return false;
    bool hasNew = false;
    while (length > 0) {
      u32 used = 0;
      const u32 result = h264bsdDecode(storage, data, static_cast<u32>(length), 0, &used);
      if (result == H264BSD_MEMALLOC_ERROR) return false;
      if (result == H264BSD_PIC_RDY) {
        u32 id, isKey, damaged;
        if (const u8* output = h264bsdNextOutputPicture(storage, &id, &isKey, &damaged)) {
          show(output);
          hasNew = true;
        }
      }
      if (used == 0 && result != H264BSD_HDRS_RDY) break;
      used = std::min<u32>(used, static_cast<u32>(length));
      data += used;
      length -= used;
      breathe();
    }
    return hasNew;
  }
  bool draw(const BlockScaler& scaler, uint16_t* frame) override {
    if (!picture.luma) return false;
    drawPlanar(picture, scaler, frame, row);
    return true;
  }
  void reset() override {
    release();
    picture = {};
    storage = h264bsdAlloc();
    if (!storage) return;
    if (h264bsdInit(storage, 1) != HANTRO_OK) return release();
    std::vector<uint8_t> headers = setup;  // The decoder changes what it reads.
    uint32_t ignored = 0;
    accept(headers.data(), headers.size(), ignored);
  }

 private:
  void release() {
    if (!storage) return;
    h264bsdShutdown(storage);
    h264bsdFree(storage);
    storage = nullptr;
  }
  void show(const u8* output) {
    const int stride = static_cast<int>(h264bsdPicWidth(storage)) * 16, lines = static_cast<int>(h264bsdPicHeight(storage)) * 16;
    u32 isCropped = 0, left = 0, width = 0, top = 0, height = 0;
    h264bsdCroppingParams(storage, &isCropped, &left, &width, &top, &height);
    if (!isCropped || left + width > static_cast<u32>(stride) || top + height > static_cast<u32>(lines)) left = top = 0, width = static_cast<u32>(stride), height = static_cast<u32>(lines);
    const size_t area = static_cast<size_t>(stride) * lines;
    const size_t colourOffset = static_cast<size_t>(top / 2) * (stride / 2) + left / 2;
    picture.luma = output + static_cast<size_t>(top) * stride + left;
    picture.blue = output + area + colourOffset;
    picture.red = output + area + area / 4 + colourOffset;
    picture.width = static_cast<int>(width);
    picture.height = static_cast<int>(height);
    picture.stride = stride;
    picture.isFullRange = h264bsdVideoRange(storage) != 0;
  }

  std::vector<uint8_t> setup;
  storage_t* storage = nullptr;
  PlanarPicture picture;
  LargeVector<uint16_t> row;
};

class MpegPictures : public PictureDecoder {
 public:
  MpegPictures() {
    buffer = plm_buffer_create_with_capacity(65536);
    decoder = buffer ? plm_video_create_with_buffer(buffer, 1) : nullptr;
  }
  ~MpegPictures() override {
    if (decoder) plm_video_destroy(decoder);
  }
  bool isReady() const { return decoder != nullptr; }

  bool accept(uint8_t* data, size_t length, uint32_t& dueMs) override {
    const uint32_t thisMs = dueMs;
    const plm_frame_t* output = plm_video_decode_packet(decoder, data, length);
    // Pictures that others refer to come out one step late, because those shown before them follow them in the file.
    if (plm_video_get_picture_type(decoder) != 3) dueMs = std::exchange(referenceMs, thisMs);
    if (!output) return false;
    picture = {output->y.data, output->cb.data, output->cr.data, static_cast<int>(output->width), static_cast<int>(output->height), static_cast<int>(output->y.width), false};
    return true;
  }
  bool draw(const BlockScaler& scaler, uint16_t* frame) override {
    if (!picture.luma) return false;
    drawPlanar(picture, scaler, frame, row);
    return true;
  }
  void reset() override {
    plm_video_rewind(decoder);
    picture = {};
  }

 private:
  plm_buffer_t* buffer = nullptr;
  plm_video_t* decoder = nullptr;
  uint32_t referenceMs = 0;
  PlanarPicture picture;
  LargeVector<uint16_t> row;
};

}  // namespace

void drawPlanar(const PlanarPicture& picture, const BlockScaler& scaler, uint16_t* frame, LargeVector<uint16_t>& row) {
  row.resize(static_cast<size_t>(picture.width) + 1);
  const int black = picture.isFullRange ? 0 : 16, contrast = picture.isFullRange ? 256 : 298;
  const int redFromRed = picture.isFullRange ? 359 : 409, greenFromBlue = picture.isFullRange ? 88 : 100, greenFromRed = picture.isFullRange ? 183 : 208,
            blueFromBlue = picture.isFullRange ? 454 : 516;
  for (int y = 0; y < picture.height; ++y) {
    if (!scaler.usesRow(y)) continue;
    const uint8_t* luma = picture.luma + static_cast<size_t>(y) * picture.stride;
    const uint8_t* blue = picture.blue + static_cast<size_t>(y / 2) * (picture.stride / 2);
    const uint8_t* red = picture.red + static_cast<size_t>(y / 2) * (picture.stride / 2);
    for (int x = 0; x < picture.width; x += 2) {
      const int cb = blue[x / 2] - 128, cr = red[x / 2] - 128;
      const int toRed = redFromRed * cr + 128, toGreen = 128 - greenFromBlue * cb - greenFromRed * cr, toBlue = blueFromBlue * cb + 128;
      const int first = (luma[x] - black) * contrast;
      row[static_cast<size_t>(x)] = pack((first + toRed) >> 8, (first + toGreen) >> 8, (first + toBlue) >> 8);
      if (x + 1 >= picture.width) break;
      const int second = (luma[x + 1] - black) * contrast;
      row[static_cast<size_t>(x) + 1] = pack((second + toRed) >> 8, (second + toGreen) >> 8, (second + toBlue) >> 8);
    }
    scaler.place(row.data(), 0, y, picture.width, 1, picture.width, frame);
  }
}

std::unique_ptr<PictureDecoder> createPictureDecoder(const MovieInfo& info, const std::vector<uint8_t>& setup) {
  const size_t area = static_cast<size_t>((info.width + 15) / 16 * 16) * ((info.height + 15) / 16 * 16);
  if (info.video == VideoCoding::Jpeg) {
    auto decoder = std::make_unique<JpegPictures>();
    if (decoder->isReady()) return decoder;
  } else if (info.video == VideoCoding::H264) {
    if (!hasRoomFor(area * 6)) return nullptr;
    auto decoder = std::make_unique<H264Pictures>(setup);
    if (decoder->isReady()) return decoder;
  } else if (info.video == VideoCoding::Mpeg1) {
    if (!hasRoomFor(area * 5 + 65536)) return nullptr;
    auto decoder = std::make_unique<MpegPictures>();
    if (decoder->isReady()) return decoder;
  }
  return nullptr;
}

}  // namespace cyborg
