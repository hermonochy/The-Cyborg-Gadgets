#include "ImageDecoder.h"

#include <JPEGDEC.h>
#include <PNGdec.h>

#include <algorithm>
#include <cstring>

#include "../core/Rtos.h"
#include "ByteOrder.h"
#include "JpegReader.h"
#include "PngReader.h"
#include "SvgDecoder.h"

namespace cyborg {

namespace {

constexpr size_t bitmapHeaderBytes = 54;
constexpr size_t largestDrawing = 1024 * 1024;
constexpr uint32_t bitmapBitFields = 3;
constexpr int widestImage = 16000;
constexpr int widestPng = 2048;  // Set by PNG_MAX_BUFFERED_PIXELS in build_opt.h.

struct DecodeContext {
  ByteSource& file;
  DecodedImage& image;
  const std::atomic<bool>& cancelled;
  size_t maximumPixels;
  uint16_t background;
};

bool reserve(DecodedImage& image, int width, int height) {
  image.width = width;
  image.height = height;
  image.pixels = allocateLarge<uint16_t>(static_cast<size_t>(width) * height);
  return image.pixels != nullptr;
}

int wholeReduction(int width, int height, size_t maximumPixels) {
  int factor = 1;
  while (static_cast<size_t>(width / factor) * (height / factor) > maximumPixels) ++factor;
  return factor;
}

// Averages squares of factor x factor pixels as lines arrive.
class LineReducer {
 public:
  LineReducer(DecodedImage& target, int reduction) : image(target), factor(reduction), sums(target.width * 3) {}

  void add(int sourceRow, const uint16_t* line) {
    const int targetRow = sourceRow / factor;
    if (targetRow >= image.height) return;
    uint16_t* target = image.pixels.get() + static_cast<size_t>(targetRow) * image.width;
    if (factor == 1) {
      std::memcpy(target, line, image.width * sizeof(uint16_t));
      return;
    }
    if (sourceRow % factor == 0) std::fill(sums.begin(), sums.end(), 0);
    for (int column = 0; column < image.width; ++column) {
      for (int offset = 0; offset < factor; ++offset) {
        const uint16_t pixel = line[column * factor + offset];
        sums[column * 3] += pixel >> 11;
        sums[column * 3 + 1] += pixel >> 5 & 0x3F;
        sums[column * 3 + 2] += pixel & 0x1F;
      }
    }
    if (sourceRow % factor != factor - 1) return;
    const uint32_t area = factor * factor;
    for (int column = 0; column < image.width; ++column) {
      target[column] =
          static_cast<uint16_t>(sums[column * 3] / area << 11 | sums[column * 3 + 1] / area << 5 | sums[column * 3 + 2] / area);
    }
  }

 private:
  DecodedImage& image;
  int factor;
  LargeVector<uint32_t> sums;
};

// The libraries read through C callbacks that carry the file as an opaque handle.
template <typename LibraryFile>
int32_t readFile(LibraryFile* file, uint8_t* buffer, int32_t length) {
  auto* source = static_cast<ByteSource*>(file->fHandle);
  const size_t received = source->read(buffer, static_cast<size_t>(std::max<int32_t>(0, length)));
  file->iPos += static_cast<int32_t>(received);
  return static_cast<int32_t>(received);
}

template <typename LibraryFile>
int32_t seekFile(LibraryFile* file, int32_t position) {
  if (position < 0) position = 0;
  if (!static_cast<ByteSource*>(file->fHandle)->seek(static_cast<uint32_t>(position))) return -1;
  file->iPos = position;
  return position;
}

int placeJpegBlock(JPEGDRAW* block) {
  breathe();
  auto* context = static_cast<DecodeContext*>(block->pUser);
  DecodedImage& image = context->image;
  const int width = std::min(block->iWidthUsed, image.width - block->x), height = std::min(block->iHeight, image.height - block->y);
  for (int row = 0; row < height && width > 0; ++row) {
    std::memcpy(image.pixels.get() + static_cast<size_t>(block->y + row) * image.width + block->x, block->pPixels + row * block->iWidth,
                width * sizeof(uint16_t));
  }
  return context->cancelled ? 0 : 1;
}

// The library is quick, but does not know every kind.
ImageError decodeCommonJpeg(DecodeContext& context) {
  void* memory = heap_caps_aligned_alloc(16, sizeof(JPEGDEC), MALLOC_CAP_SPIRAM);
  if (!memory) return ImageError::NoMemory;
  const auto decoder = std::unique_ptr<JPEGDEC, HeapDeleter>(new (memory) JPEGDEC());
  if (!decoder->open(&context.file, static_cast<int>(context.file.size()), nullptr, readFile<JPEGFILE>, seekFile<JPEGFILE>, placeJpegBlock)) {
    return ImageError::Unsupported;
  }
  DecodedImage& image = context.image;
  image.sourceWidth = decoder->getWidth();
  image.sourceHeight = decoder->getHeight();
  if (image.sourceWidth <= 0 || image.sourceHeight <= 0 || decoder->getJPEGType() == JPEG_MODE_PROGRESSIVE) return ImageError::Unsupported;

  int scale = 1;
  while (scale < 8 && static_cast<size_t>(image.sourceWidth / scale) * (image.sourceHeight / scale) > context.maximumPixels) scale *= 2;
  const int width = (image.sourceWidth + scale - 1) / scale, height = (image.sourceHeight + scale - 1) / scale;
  if (static_cast<size_t>(width) * height > context.maximumPixels) return ImageError::TooLarge;
  if (!reserve(image, width, height)) return ImageError::NoMemory;
  std::memset(image.pixels.get(), 0, static_cast<size_t>(width) * height * sizeof(uint16_t));

  decoder->setUserPointer(&context);
  decoder->setPixelType(RGB565_LITTLE_ENDIAN);
  // The library's scale options happen to equal the divisor.
  static_assert(JPEG_SCALE_HALF == 2 && JPEG_SCALE_QUARTER == 4 && JPEG_SCALE_EIGHTH == 8);
  const bool succeeded = decoder->decode(0, 0, scale == 1 ? 0 : scale) != 0;
  if (context.cancelled) return ImageError::Cancelled;
  return succeeded ? ImageError::None : ImageError::Damaged;
}

ImageError decodeJpeg(DecodeContext& context) {
  JpegReader reader(context.file, context.cancelled);
  const ImageError error = reader.begin();
  if (error != ImageError::None) return error;
  context.image.clockwiseDegrees = reader.info().clockwiseDegrees;
  if (reader.info().isCommon && context.file.seek(0)) {
    const ImageError common = decodeCommonJpeg(context);
    if (common != ImageError::Unsupported && common != ImageError::Damaged) return common;
  }
  return decodeJpegWith(reader, context.image, context.cancelled, context.maximumPixels);
}

struct PngTarget {
  DecodeContext& context;
  PNG& decoder;
  LineReducer reducer;
  LargeVector<uint16_t> line;
  uint32_t background;
};

ImageError decodePng(DecodeContext& context) {
  void* memory = heap_caps_aligned_alloc(16, sizeof(PNG), MALLOC_CAP_SPIRAM);
  if (!memory) return ImageError::NoMemory;
  const auto decoder = std::unique_ptr<PNG, HeapDeleter>(new (memory) PNG());

  // Checked here because the library reports an over-wide picture only after it starts decoding.
  uint8_t header[33];
  if (context.file.read(header, sizeof(header)) != sizeof(header) || !context.file.seek(0)) return ImageError::Damaged;
  DecodedImage& image = context.image;
  image.sourceWidth = static_cast<int>(readBig32(header + 16));
  image.sourceHeight = static_cast<int>(readBig32(header + 20));
  const uint8_t bitDepth = header[24], interlaceMethod = header[28];
  if (image.sourceWidth <= 0 || image.sourceHeight <= 0) return ImageError::Damaged;
  // What the library cannot do is rare, so it goes the slower way.
  if (interlaceMethod != 0 || bitDepth == 16 || image.sourceWidth > widestPng) return decodeAnyPng(context.file, image, context.cancelled, context.maximumPixels, context.background);

  static thread_local ByteSource* source;  // open() has no parameter for the caller's data.
  source = &context.file;
  const auto drawLine = [](PNGDRAW* row) -> int {
    breathe();
    auto* target = static_cast<PngTarget*>(row->pUser);
    target->decoder.getLineAsRGB565(row, target->line.data(), PNG_RGB565_LITTLE_ENDIAN, target->background);
    target->reducer.add(row->y, target->line.data());
    return target->context.cancelled ? 0 : 1;
  };
  const int opened = decoder->open(
      "",
      [](const char*, int32_t* size) -> void* {
        *size = static_cast<int32_t>(source->size());
        return source;
      },
      [](void*) {}, readFile<PNGFILE>, seekFile<PNGFILE>, drawLine);
  if (opened != PNG_SUCCESS) return ImageError::Damaged;

  const int factor = wholeReduction(image.sourceWidth, image.sourceHeight, context.maximumPixels);
  if (!reserve(image, std::max(1, image.sourceWidth / factor), std::max(1, image.sourceHeight / factor))) return ImageError::NoMemory;
  const uint32_t behind = context.background;
  PngTarget target{context, *decoder, LineReducer(image, factor), LargeVector<uint16_t>(image.sourceWidth + 8),
                   (behind >> 11) * 255 / 31 | (behind >> 5 & 63) * 255 / 63 << 8 | (behind & 31) * 255 / 31 << 16};
  const int result = decoder->decode(&target, 0);
  if (context.cancelled) return ImageError::Cancelled;
  return result == PNG_SUCCESS ? ImageError::None : result == PNG_UNSUPPORTED_FEATURE ? ImageError::Unsupported : ImageError::Damaged;
}

ImageError decodeBitmap(DecodeContext& context) {
  uint8_t header[bitmapHeaderBytes];
  ByteSource& file = context.file;
  if (file.read(header, sizeof(header)) != sizeof(header)) return ImageError::Damaged;
  DecodedImage& image = context.image;
  const uint32_t pixelStart = readLittle32(header + 10), headerSize = readLittle32(header + 14);
  const auto signedHeight = static_cast<int32_t>(readLittle32(header + 22));
  const uint16_t bits = readLittle16(header + 28);
  const uint32_t compression = readLittle32(header + 30);
  image.sourceWidth = static_cast<int32_t>(readLittle32(header + 18));
  image.sourceHeight = signedHeight < 0 ? -signedHeight : signedHeight;
  if (headerSize < 40 || image.sourceWidth <= 0 || image.sourceHeight <= 0) return ImageError::Damaged;
  if (image.sourceWidth > widestImage) return ImageError::TooLarge;
  const bool isSupported = (compression == 0 && (bits == 8 || bits == 16 || bits == 24 || bits == 32)) || (compression == bitmapBitFields && (bits == 16 || bits == 32));
  if (!isSupported) return ImageError::Unsupported;

  uint16_t palette[256] = {};
  if (bits == 8) {
    uint8_t colours[1024] = {};
    file.seek(14 + headerSize);
    file.read(colours, sizeof(colours));
    for (int index = 0; index < 256; ++index) {
      const uint8_t* colour = colours + index * 4;
      palette[index] = static_cast<uint16_t>((colour[2] & 0xF8) << 8 | (colour[1] & 0xFC) << 3 | colour[0] >> 3);
    }
  }
  bool isFiveSixFive = false;
  if (bits == 16 && compression == bitmapBitFields) {
    uint8_t masks[4];
    isFiveSixFive = file.seek(bitmapHeaderBytes) && file.read(masks, sizeof(masks)) == sizeof(masks) && readLittle32(masks) == 0xF800;
  }

  const int factor = wholeReduction(image.sourceWidth, image.sourceHeight, context.maximumPixels);
  if (!reserve(image, std::max(1, image.sourceWidth / factor), std::max(1, image.sourceHeight / factor))) return ImageError::NoMemory;
  LineReducer reducer(image, factor);
  const size_t rowBytes = (static_cast<size_t>(image.sourceWidth) * bits + 31) / 32 * 4;
  LargeVector<uint8_t> row(rowBytes);
  LargeVector<uint16_t> line(image.sourceWidth);

  for (int index = 0; index < image.sourceHeight; ++index) {
    breathe();
    if (context.cancelled) return ImageError::Cancelled;
    // Rows are stored bottom up unless the height is negative.
    const int storedRow = signedHeight < 0 ? index : image.sourceHeight - 1 - index;
    if (!file.seek(pixelStart + static_cast<uint32_t>(storedRow * rowBytes)) || file.read(row.data(), rowBytes) != rowBytes) return ImageError::Damaged;
    for (int column = 0; column < image.sourceWidth; ++column) {
      if (bits == 8) {
        line[column] = palette[row[column]];
      } else if (bits == 16) {
        const uint16_t value = readLittle16(&row[column * 2]);
        line[column] = isFiveSixFive ? value : static_cast<uint16_t>((value & 0x7FE0) << 1 | (value & 0x1F));
      } else {
        const uint8_t* pixel = &row[column * bits / 8];
        line[column] = static_cast<uint16_t>((pixel[2] & 0xF8) << 8 | (pixel[1] & 0xFC) << 3 | pixel[0] >> 3);
      }
    }
    reducer.add(index, line.data());
  }
  return ImageError::None;
}

ImageError decodeFirstFrame(DecodeContext& context, std::unique_ptr<AnimatedImage> picture) {
  if (!picture) return ImageError::Damaged;
  uint32_t milliseconds;
  if (!picture->next(milliseconds)) return ImageError::Damaged;
  if (context.cancelled) return ImageError::Cancelled;
  DecodedImage& image = context.image;
  image.width = picture->width();
  image.height = picture->height();
  image.sourceWidth = picture->sourceWidth();
  image.sourceHeight = picture->sourceHeight();
  image.isAnimated = picture->hasSeveralFrames();
  image.pixels = picture->takePixels();
  return ImageError::None;
}

}  // namespace

const char* const supportedImageExtensions[] = {"jpg", "jpeg", "png", "gif", "webp", "bmp", nullptr};

const char* describe(ImageError error) {
  switch (error) {
    case ImageError::None:
      return "";
    case ImageError::NotFound:
      return "The file could not be opened.";
    case ImageError::Unsupported:
      return "This kind of image is not supported.";
    case ImageError::Damaged:
      return "The image is damaged or incomplete.";
    case ImageError::TooLarge:
      return "The image is too large.";
    case ImageError::NoMemory:
      return "There is not enough memory for this image.";
    case ImageError::Cancelled:
      return "Cancelled";
  }
  return "";
}

ImageError decodeImage(ByteSource& source, DecodedImage& image, const std::atomic<bool>& cancelled, const ImageOptions& options) {
  DecodeContext context{source, image, cancelled, options.maximumPixels, options.background};
  uint8_t signature[12] = {};
  if (source.read(signature, sizeof(signature)) < 8 || !source.seek(0)) return ImageError::Damaged;
  static constexpr uint8_t pngSignature[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  const AnimationOptions animation{options.maximumPixels, options.background};
  try {
    if (signature[0] == 0xFF && signature[1] == 0xD8) return decodeJpeg(context);
    if (std::memcmp(signature, pngSignature, sizeof(pngSignature)) == 0) return decodePng(context);
    if (signature[0] == 'B' && signature[1] == 'M') return decodeBitmap(context);
    if (looksLikeGif(signature, sizeof(signature))) return decodeFirstFrame(context, openGif(source, animation));
    if (looksLikeWebp(signature, sizeof(signature))) return decodeFirstFrame(context, openWebp(source, animation));
    if (options.drawingWidth > 0 && source.size() <= largestDrawing) {
      LargeVector<char> text(source.size());
      text.resize(source.read(text.data(), text.size()));
      const std::string_view content(text.data(), text.size());
      if (looksLikeSvg(content)) return decodeSvg(content, options.drawingWidth, options.drawingHeight, options, image, cancelled);
    }
  } catch (const std::bad_alloc&) {
    return ImageError::NoMemory;
  }
  return ImageError::Unsupported;
}

ImageError decodeImage(FileService& files, const std::string& path, DecodedImage& image, const std::atomic<bool>& cancelled, size_t maximumPixels) {
  FileSource source(files.open(path));
  if (!source || source.size() == 0) return ImageError::NotFound;
  ImageOptions options;
  options.maximumPixels = maximumPixels;
  return decodeImage(source, image, cancelled, options);
}

std::unique_ptr<AnimatedImage> openAnimation(ByteSource& source, const AnimationOptions& options) {
  uint8_t signature[12] = {};
  if (!source.seek(0) || source.read(signature, sizeof(signature)) < 8 || !source.seek(0)) return nullptr;
  try {
    if (looksLikeGif(signature, sizeof(signature))) return openGif(source, options);
    if (looksLikeWebp(signature, sizeof(signature))) return openWebp(source, options);
  } catch (const std::bad_alloc&) {
  }
  return nullptr;
}

}  // namespace cyborg
