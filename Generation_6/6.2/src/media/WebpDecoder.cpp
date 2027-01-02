#include <cstring>

#include "../core/Rtos.h"
#include "../vendor/libwebp/src/webp/decode.h"
#include "../vendor/libwebp/src/webp/demux.h"
#include "AnimatedImage.h"

namespace cyborg {

namespace {

constexpr uint32_t largestFile = 4 * 1024 * 1024;
constexpr size_t largestAnimation = 320000;  // Pixels. An animation needs ten bytes for each.
constexpr uint32_t shortestFrameMs = 20;

uint16_t blend(const uint8_t* rgba, uint16_t background) {
  const uint32_t alpha = rgba[3];
  if (alpha == 255) return static_cast<uint16_t>((rgba[0] & 0xF8) << 8 | (rgba[1] & 0xFC) << 3 | rgba[2] >> 3);
  const uint32_t red = (background >> 11) * 255 / 31, green = (background >> 5 & 63) * 255 / 63, blue = (background & 31) * 255 / 31;
  const auto mix = [alpha](uint32_t front, uint32_t back) { return (front * alpha + back * (255 - alpha)) / 255; };
  return static_cast<uint16_t>((mix(rgba[0], red) & 0xF8) << 8 | (mix(rgba[1], green) & 0xFC) << 3 | mix(rgba[2], blue) >> 3);
}

class WebpDecoder : public AnimatedImage {
 public:
  explicit WebpDecoder(const AnimationOptions& wanted) : options(wanted) {}
  ~WebpDecoder() override { WebPAnimDecoderDelete(animation); }

  bool open(ByteSource& source) {
    const uint32_t length = source.size();
    if (length > largestFile || !source.seek(0)) return false;
    data.resize(length);
    if (!source.readExactly(data.data(), length)) return false;
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(data.data(), length, &features) != VP8_STATUS_OK || features.width <= 0 || features.height <= 0) return false;
    fileWidth = features.width;
    fileHeight = features.height;
    hasAlpha = features.has_alpha;
    if (features.has_animation) return openAnimation();
    int reduction = 1;
    while (static_cast<size_t>(fileWidth / reduction) * (fileHeight / reduction) > options.maximumPixels) ++reduction;
    shownWidth = std::max(1, fileWidth / reduction);
    shownHeight = std::max(1, fileHeight / reduction);
    canvas = allocateLarge<uint16_t>(pixelCount());
    return canvas != nullptr;
  }

  bool next(uint32_t& milliseconds) override { return animation ? nextFrame(milliseconds) : drawStill(milliseconds); }
  bool hasSeveralFrames() const override { return frameCount > 1; }

 private:
  size_t pixelCount() const { return static_cast<size_t>(shownWidth) * shownHeight; }

  bool openAnimation() {
    shownWidth = fileWidth;
    shownHeight = fileHeight;
    if (pixelCount() > largestAnimation) return false;
    WebPAnimDecoderOptions settings;
    if (!WebPAnimDecoderOptionsInit(&settings)) return false;
    settings.color_mode = MODE_RGBA;
    const WebPData file{data.data(), data.size()};
    animation = WebPAnimDecoderNew(&file, &settings);
    WebPAnimInfo info;
    if (!animation || !WebPAnimDecoderGetInfo(animation, &info)) return false;
    frameCount = info.frame_count;
    canvas = allocateLarge<uint16_t>(pixelCount());
    return canvas != nullptr;
  }

  void show(const uint8_t* rgba) {
    for (size_t index = 0; index < pixelCount(); ++index) canvas[index] = blend(rgba + index * 4, options.background);
  }

  bool nextFrame(uint32_t& milliseconds) {
    if (!WebPAnimDecoderHasMoreFrames(animation)) {
      WebPAnimDecoderReset(animation);
      shownUntilMs = 0;
    }
    uint8_t* rgba = nullptr;
    int endsAtMs = 0;
    breathe();
    if (!WebPAnimDecoderGetNext(animation, &rgba, &endsAtMs)) return false;
    show(rgba);
    milliseconds = std::max<uint32_t>(shortestFrameMs, static_cast<uint32_t>(std::max(0, endsAtMs - shownUntilMs)));
    shownUntilMs = endsAtMs;
    return true;
  }

  bool drawStill(uint32_t& milliseconds) {
    WebPDecoderConfig settings;
    if (!WebPInitDecoderConfig(&settings)) return false;
    HeapArray<uint8_t> rgba;
    settings.output.is_external_memory = 1;
    if (hasAlpha) {
      rgba = allocateLarge<uint8_t>(pixelCount() * 4);
      if (!rgba) return false;
      settings.output.colorspace = MODE_RGBA;
      settings.output.u.RGBA = {rgba.get(), shownWidth * 4, pixelCount() * 4};
    } else {
      settings.output.colorspace = MODE_RGB_565;
      settings.output.u.RGBA = {reinterpret_cast<uint8_t*>(canvas.get()), shownWidth * 2, pixelCount() * 2};
    }
    if (shownWidth != fileWidth) {
      settings.options.use_scaling = 1;
      settings.options.scaled_width = shownWidth;
      settings.options.scaled_height = shownHeight;
    }
    std::fill_n(canvas.get(), pixelCount(), options.background);
    if (rgba) std::memset(rgba.get(), 0, pixelCount() * 4);
    // Fed in pieces, so that a long decode leaves room for others.
    WebPIDecoder* decoder = WebPIDecode(nullptr, 0, &settings);
    if (!decoder) return false;
    VP8StatusCode status = VP8_STATUS_SUSPENDED;
    for (size_t held = 0; held < data.size() && status == VP8_STATUS_SUSPENDED;) {
      held = std::min(data.size(), held + 4096);
      status = WebPIUpdate(decoder, data.data(), held);
      breathe();
    }
    WebPIDelete(decoder);
    if (rgba) show(rgba.get());
    milliseconds = 0;
    return status == VP8_STATUS_OK;
  }

  AnimationOptions options;
  LargeVector<uint8_t> data;
  bool hasAlpha = false;
  WebPAnimDecoder* animation = nullptr;
  uint32_t frameCount = 1;
  int shownUntilMs = 0;
};

}  // namespace

bool looksLikeWebp(const uint8_t* data, size_t length) { return length >= 12 && std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0; }

std::unique_ptr<AnimatedImage> openWebp(ByteSource& source, const AnimationOptions& options) {
  auto decoder = std::make_unique<WebpDecoder>(options);
  if (!decoder->open(source)) return nullptr;
  return decoder;
}

}  // namespace cyborg
