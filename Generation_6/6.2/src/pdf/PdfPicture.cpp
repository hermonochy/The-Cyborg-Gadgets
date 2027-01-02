#include "PdfPicture.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "../core/Rtos.h"
#include "../media/JpegReader.h"
#include "PdfFilters.h"
#include "PdfJbig2.h"
#include "PdfPaint.h"

namespace cyborg::pdf {

namespace {

constexpr int widest = 100000, mostChannels = 8;
constexpr size_t largestPicture = 1100000;                     // Pixels kept of one.
constexpr size_t largestPacked = 4 * 1024 * 1024;              // Of data that has to be complete to be unpacked.

// Averages rows of samples into fewer pixels as they come. Colours are only worked out for the result.
class Reducer {
 public:
  int sourceWidth = 0, sourceHeight = 0, bits = 8, channels = 1;
  std::shared_ptr<const ColorSpace> space;                     // None for stencils and masks, which give alpha alone.
  float least[Function::mostValues] = {}, most[Function::mostValues] = {};
  bool isStencil = false;                                      // Zero paints.
  LargeVector<int> transparent;                                // Two limits for each channel.
  int fullWidth = 0, fullHeight = 0, firstColumn = 0, firstRow = 0;  // The result would be fullWidth wide; it starts at firstColumn.
  Picture* result = nullptr;

  bool prepare() {
    rowBytes = (static_cast<size_t>(sourceWidth) * static_cast<size_t>(channels * bits) + 7) / 8;
    row.resize(rowBytes);
    kept = isIndexed() ? 3 : channels;
    if (kept > mostChannels) return false;
    sums.assign(static_cast<size_t>(result->width * kept), 0);
    counts.assign(static_cast<size_t>(result->width), 0);
    if (!transparent.empty()) solid.assign(static_cast<size_t>(result->width), 0);
    if (channels == 1 && space && bits <= 8) {
      for (int value = 0; value < 1 << bits; ++value) palette.push_back(colorOf(static_cast<float>(value) / static_cast<float>((1 << bits) - 1)));
    }
    return true;
  }

  // Takes data in pieces of any size. False once nothing more is needed.
  bool write(const uint8_t* data, size_t length) {
    while (length > 0) {
      const size_t count = std::min(length, rowBytes - filled);
      std::memcpy(row.data() + filled, data, count);
      filled += count;
      data += count;
      length -= count;
      if (filled < rowBytes) return true;
      filled = 0;
      if (!add(row.data())) return false;
    }
    return true;
  }

  bool add(const uint8_t* samples) {
    if (number >= sourceHeight) return false;
    const int target = static_cast<int>(static_cast<int64_t>(number) * fullHeight / sourceHeight) - firstRow;
    if (target != current) {
      finishRow();
      current = target;
    }
    ++number;
    if (target >= result->height) return false;
    if (target < 0) return true;
    if (number % 16 == 0) breathe();
    const int from = static_cast<int>((static_cast<int64_t>(firstColumn) * sourceWidth + fullWidth - 1) / fullWidth);
    const int to = std::min(sourceWidth, static_cast<int>((static_cast<int64_t>(firstColumn + result->width) * sourceWidth + fullWidth - 1) / fullWidth));
    int column = 0, rest = static_cast<int>((static_cast<int64_t>(from) * fullWidth) % sourceWidth);
    column = static_cast<int>(static_cast<int64_t>(from) * fullWidth / sourceWidth) - firstColumn;
    for (int x = from; x < to; ++x) {
      const size_t place = static_cast<size_t>(column);
      if (place < counts.size()) {
        uint32_t* sum = &sums[place * static_cast<size_t>(kept)];
        if (channels == 1) {
          const uint32_t value = sample(samples, static_cast<size_t>(x));
          if (isIndexed()) {
            const uint32_t color = value < palette.size() ? palette[value] : 0;
            sum[0] += color >> 16;
            sum[1] += color >> 8 & 255;
            sum[2] += color & 255;
          } else {
            sum[0] += value;
          }
          if (!transparent.empty() && !(static_cast<int>(value) >= transparent[0] && static_cast<int>(value) <= transparent[1])) ++solid[place];
        } else {
          bool isKey = !transparent.empty();
          for (int channel = 0; channel < channels; ++channel) {
            const uint32_t value = sample(samples, static_cast<size_t>(x) * static_cast<size_t>(channels) + static_cast<size_t>(channel));
            sum[channel] += value;
            isKey = isKey && static_cast<int>(value) >= transparent[static_cast<size_t>(channel) * 2] && static_cast<int>(value) <= transparent[static_cast<size_t>(channel) * 2 + 1];
          }
          if (!transparent.empty() && !isKey) ++solid[place];
        }
        ++counts[place];
      }
      rest += fullWidth;
      while (rest >= sourceWidth) rest -= sourceWidth, ++column;
    }
    return true;
  }

  void finishRow() {
    if (current < 0 || current >= result->height) return;
    const size_t start = static_cast<size_t>(current) * static_cast<size_t>(result->width);
    const float whole = static_cast<float>(bits == 16 ? 255 : (1 << bits) - 1);
    uint32_t beforeKey = UINT32_MAX;
    uint16_t before = 0;
    for (size_t x = 0; x < counts.size(); ++x) {
      const uint32_t count = std::max<uint32_t>(1, counts[x]);
      uint32_t* sum = &sums[x * static_cast<size_t>(kept)];
      if (!space) {
        const float value = static_cast<float>(sum[0]) / static_cast<float>(count) / whole;
        const float share = least[0] + value * (most[0] - least[0]);
        result->alpha[start + x] = static_cast<uint8_t>(std::clamp(isStencil ? 1 - share : share, 0.0f, 1.0f) * 255 + 0.5f);
      } else if (isIndexed()) {
        result->pixels[start + x] = toFiveSixFive(sum[0] / count << 16 | sum[1] / count << 8 | sum[2] / count);
      } else {
        uint32_t key = 0;
        float values[Function::mostValues];
        for (int channel = 0; channel < channels; ++channel) {
          const float value = static_cast<float>(sum[channel]) / static_cast<float>(count) / whole;
          key = key * 257 + static_cast<uint32_t>(value * 255 + 0.5f);
          values[channel] = least[channel] + value * (most[channel] - least[channel]);
        }
        // Neighbours are often alike, and some colour spaces take long to work out.
        if (channels > 4 || key != beforeKey) before = toFiveSixFive(space->color(values));
        beforeKey = key;
        result->pixels[start + x] = before;
      }
      if (!transparent.empty()) result->alpha[start + x] = static_cast<uint8_t>(solid[x] * 255 / count);
    }
    std::fill(sums.begin(), sums.end(), 0);
    std::fill(counts.begin(), counts.end(), 0);
    std::fill(solid.begin(), solid.end(), 0);
  }

 private:
  bool isIndexed() const { return space && space->kind == ColorSpace::Kind::Indexed; }
  uint32_t colorOf(float share) const {
    const float value = least[0] + share * (most[0] - least[0]);
    return space->color(&value);
  }
  uint32_t sample(const uint8_t* samples, size_t index) const {
    if (bits == 8) return samples[index];
    if (bits == 1) return samples[index >> 3] >> (7 - (index & 7)) & 1;
    if (bits == 16) return samples[index * 2];
    const size_t bit = index * static_cast<size_t>(bits);
    return samples[bit >> 3] >> (8 - static_cast<size_t>(bits) - (bit & 7)) & ((1u << bits) - 1);
  }

  size_t rowBytes = 0, filled = 0;
  int number = 0, current = -1, kept = 1;
  Bytes row;
  LargeVector<uint32_t> sums, counts, solid;
  LargeVector<uint32_t> palette;
};

// How large the whole would be, and which part of it is worth keeping.
void plan(const PictureRequest& request, int sourceWidth, int sourceHeight, Picture& picture, int& fullWidth, int& fullHeight, int& firstColumn, int& firstRow) {
  fullWidth = std::clamp(static_cast<int>(std::ceil(request.width)), 1, sourceWidth);
  fullHeight = std::clamp(static_cast<int>(std::ceil(request.height)), 1, sourceHeight);
  float left = 0, top = 0, right = 1, bottom = 1;
  if (static_cast<size_t>(fullWidth) * static_cast<size_t>(fullHeight) > largestPicture) {
    left = std::clamp(request.left, 0.0f, 1.0f);
    top = std::clamp(request.top, 0.0f, 1.0f);
    right = std::clamp(request.right, left, 1.0f);
    bottom = std::clamp(request.bottom, top, 1.0f);
  }
  firstColumn = std::clamp(static_cast<int>(left * static_cast<float>(fullWidth)), 0, fullWidth - 1);
  firstRow = std::clamp(static_cast<int>(top * static_cast<float>(fullHeight)), 0, fullHeight - 1);
  picture.width = std::clamp(static_cast<int>(std::ceil(right * static_cast<float>(fullWidth))) - firstColumn, 1, fullWidth - firstColumn);
  picture.height = std::clamp(static_cast<int>(std::ceil(bottom * static_cast<float>(fullHeight))) - firstRow, 1, fullHeight - firstRow);
  while (static_cast<size_t>(picture.width) * static_cast<size_t>(picture.height) > largestPicture) {  // Still too much: less detail.
    fullWidth = std::max(1, fullWidth / 2);
    fullHeight = std::max(1, fullHeight / 2);
    firstColumn /= 2;
    firstRow /= 2;
    picture.width = std::clamp(picture.width / 2, 1, fullWidth - firstColumn);
    picture.height = std::clamp(picture.height / 2, 1, fullHeight - firstRow);
  }
  picture.left = static_cast<float>(firstColumn) / static_cast<float>(fullWidth);
  picture.top = static_cast<float>(firstRow) / static_cast<float>(fullHeight);
  picture.right = static_cast<float>(firstColumn + picture.width) / static_cast<float>(fullWidth);
  picture.bottom = static_cast<float>(firstRow + picture.height) / static_cast<float>(fullHeight);
}

// How samples become colours, and which of them count as transparent.
void readRanges(File& file, const Value& dictionary, Reducer& reducer) {
  const Value decode = file.get(dictionary, "Decode", "D");
  for (int channel = 0; channel < reducer.channels; ++channel) {
    float least = 0, most = 1;
    if (reducer.space) reducer.space->usualRange(channel, reducer.bits, least, most);
    const auto at = static_cast<size_t>(channel) * 2;
    reducer.least[channel] = decode.size() > at + 1 ? file.at(decode, at).toFloat() : least;
    reducer.most[channel] = decode.size() > at + 1 ? file.at(decode, at + 1).toFloat() : most;
  }
  const Value key = file.get(dictionary, "Mask");
  if (reducer.space && key.isArray() && key.size() >= static_cast<size_t>(reducer.channels) * 2) {
    for (size_t index = 0; index < static_cast<size_t>(reducer.channels) * 2; ++index) reducer.transparent.push_back(file.at(key, index).toInt());
  }
}

PictureProblem begin(Reducer& reducer, const PictureRequest& request, Picture& picture) {
  plan(request, reducer.sourceWidth, reducer.sourceHeight, picture, reducer.fullWidth, reducer.fullHeight, reducer.firstColumn, reducer.firstRow);
  reducer.result = &picture;
  const size_t count = static_cast<size_t>(picture.width) * static_cast<size_t>(picture.height);
  const bool hasColor = reducer.space != nullptr, hasAlpha = !hasColor || !reducer.transparent.empty();
  picture.pixels = hasColor ? allocateLarge<uint16_t>(count) : nullptr;
  picture.alpha = hasAlpha ? allocateLarge<uint8_t>(count) : nullptr;
  if ((hasColor && !picture.pixels) || (hasAlpha && !picture.alpha)) return PictureProblem::NoMemory;
  if (picture.pixels) std::memset(picture.pixels.get(), 0xFF, count * 2);
  if (picture.alpha) std::memset(picture.alpha.get(), hasColor ? 0xFF : 0, count);
  return reducer.prepare() ? PictureProblem::None : PictureProblem::Unsupported;
}

PictureProblem readJpeg(File& file, const Value& dictionary, const Value& parameters, const Bytes& packed, std::shared_ptr<const ColorSpace> space, bool isAlpha, const PictureRequest& request, Picture& picture) {
  MemorySource source(packed.data(), packed.size());
  JpegReader reader(source, file.cancelled, file.get(dictionary, "Height", "H").toInt(), file.get(parameters, "ColorTransform").toInt(-1));
  const auto problemOf = [](ImageError error) {
    return error == ImageError::None ? PictureProblem::None : error == ImageError::Unsupported ? PictureProblem::Unsupported : error == ImageError::NoMemory || error == ImageError::TooLarge ? PictureProblem::NoMemory : error == ImageError::Cancelled ? PictureProblem::Cancelled : PictureProblem::Damaged;
  };
  ImageError error = reader.begin();
  if (error != ImageError::None) return problemOf(error);
  const JpegInfo& info = reader.info();
  // The picture knows best how many channels it has.
  if (!isAlpha && (!space || space->components != info.components)) {
    space = ColorSpace::device(info.components == 1 ? ColorSpace::Kind::Gray : info.components == 3 ? ColorSpace::Kind::Rgb : ColorSpace::Kind::Cmyk);
  }
  if (isAlpha && info.components != 1) return PictureProblem::Unsupported;
  // Numbers of a palette must not be mixed.
  const bool isExact = space && space->kind == ColorSpace::Kind::Indexed;
  int scale = 1;
  while (!isExact && scale < 8 && static_cast<float>(info.width) >= request.width * static_cast<float>(scale) * 2 && static_cast<float>(info.height) >= request.height * static_cast<float>(scale) * 2) scale *= 2;
  for (; scale <= 8; scale *= 2) {
    Reducer reducer;
    reducer.sourceWidth = JpegReader::scaled(info.width, scale);
    reducer.sourceHeight = JpegReader::scaled(info.height, scale);
    reducer.channels = info.components;
    reducer.bits = 8;
    reducer.space = space;
    readRanges(file, dictionary, reducer);
    const PictureProblem start = begin(reducer, request, picture);
    if (start != PictureProblem::None) return start;
    error = reader.decode(scale, [&](int, const uint8_t* samples) { return !file.cancelled && reducer.add(samples); });
    reducer.finishRow();
    if (error != ImageError::NoMemory) break;
  }
  return problemOf(error);
}

PictureProblem readSamples(File& file, const Value& dictionary, std::string_view data, const std::shared_ptr<const ColorSpace>& space, bool isStencil, const PictureRequest& request, Picture& picture) {
  Reducer reducer;
  reducer.sourceWidth = file.get(dictionary, "Width", "W").toInt();
  reducer.sourceHeight = file.get(dictionary, "Height", "H").toInt();
  if (reducer.sourceWidth < 1 || reducer.sourceHeight < 1 || reducer.sourceWidth > widest || reducer.sourceHeight > widest) return PictureProblem::Damaged;
  reducer.bits = isStencil ? 1 : file.get(dictionary, "BitsPerComponent", "BPC").toInt(8);
  reducer.channels = space ? space->components : 1;
  reducer.space = space;
  reducer.isStencil = isStencil;
  if (reducer.bits != 1 && reducer.bits != 2 && reducer.bits != 4 && reducer.bits != 8 && reducer.bits != 16) return PictureProblem::Damaged;
  if (reducer.channels < 1 || reducer.channels > mostChannels) return PictureProblem::Unsupported;

  // The packing decides about the bits, whatever the page says.
  Packing packing = Packing::None;
  Value parameters;
  Bytes packed;
  const auto decodeAll = [&](const File::Sink& sink) { return data.data() ? file.decode(data, dictionary, sink, packing, parameters) : file.decode(dictionary, sink, packing, parameters); };
  const Value filters = file.get(dictionary, "Filter", "F");
  const Value last = filters.isArray() ? file.at(filters, filters.size() - 1) : filters;
  const bool isFax = last.isName("CCITTFaxDecode") || last.isName("CCF"), isScan = isFax || last.isName("JBIG2Decode");
  if (isScan) reducer.bits = 1;

  readRanges(file, dictionary, reducer);
  const PictureProblem start = begin(reducer, request, picture);
  if (start != PictureProblem::None) return start;

  const bool isFine = decodeAll([&](const uint8_t* bytes, size_t length) {
    if (!isScan) return reducer.write(bytes, length);
    if (packed.size() + length > largestPacked) return false;
    packed.insert(packed.end(), bytes, bytes + length);
    return true;
  });
  if (!isFine) return PictureProblem::Damaged;
  if (packing == Packing::Fax) {
    FaxOptions options;
    options.k = file.get(parameters, "K").toInt();
    options.columns = file.get(parameters, "Columns").toInt(1728);
    options.rows = reducer.sourceHeight;
    options.isByteAligned = file.get(parameters, "EncodedByteAlign").toBool();
    options.isBlackOne = file.get(parameters, "BlackIs1").toBool();
    if (options.columns != reducer.sourceWidth) return PictureProblem::Damaged;
    decodeFax(packed.data(), packed.size(), options, [&](const uint8_t* row) { return !file.cancelled && reducer.add(row); });
  } else if (packing == Packing::Jbig2) {
    const Value shared = file.get(parameters, "JBIG2Globals");
    const Bytes globals = shared.isStream() ? file.read(shared, largestPacked) : Bytes();
    Bytes light((static_cast<size_t>(reducer.sourceWidth) + 7) / 8);
    const bool hasPage = decodeJbig2(globals, packed, reducer.sourceWidth, reducer.sourceHeight, file.cancelled, [&](const uint8_t* row) {
      for (size_t index = 0; index < light.size(); ++index) light[index] = static_cast<uint8_t>(~row[index]);
      return !file.cancelled && reducer.add(light.data());
    });
    if (!hasPage) return file.cancelled ? PictureProblem::Cancelled : PictureProblem::Damaged;
  } else if (packing != Packing::None) {
    return PictureProblem::Unsupported;
  }
  reducer.finishRow();
  return file.cancelled ? PictureProblem::Cancelled : PictureProblem::None;
}

std::shared_ptr<Picture> readPlain(File& file, const Value& dictionary, const Value& resources, bool isAlpha, const PictureRequest& request, PictureProblem& problem, std::string_view data) {
  auto picture = std::make_shared<Picture>();
  const bool isStencil = file.get(dictionary, "ImageMask", "IM").toBool();
  const Value spaceValue = file.get(dictionary, "ColorSpace", "CS");
  std::shared_ptr<const ColorSpace> space;
  if (!isStencil && !isAlpha) space = ColorSpace::read(file, spaceValue, resources);

  const Value filters = file.get(dictionary, "Filter", "F");
  const Value last = filters.isArray() ? file.at(filters, filters.size() - 1) : filters;
  if (last.isName("DCTDecode") || last.isName("DCT")) {
    Bytes packed;
    Packing packing;
    Value parameters;
    const auto keep = [&](const uint8_t* bytes, size_t length) {
      if (packed.size() + length > largestPacked) return false;
      packed.insert(packed.end(), bytes, bytes + length);
      return true;
    };
    data.data() ? file.decode(data, dictionary, keep, packing, parameters) : file.decode(dictionary, keep, packing, parameters);
    problem = readJpeg(file, dictionary, parameters, packed, space, isAlpha, request, *picture);
  } else {
    if (!isStencil && !isAlpha && !space) space = ColorSpace::device(ColorSpace::Kind::Gray);
    problem = readSamples(file, dictionary, data, space, isStencil, request, *picture);
  }
  return problem == PictureProblem::None ? picture : nullptr;
}

}  // namespace

std::shared_ptr<const Picture> readPicture(File& file, const Value& dictionary, const Value& resources, const PictureRequest& request, PictureProblem& problem, std::string_view data) {
  try {
    const std::shared_ptr<Picture> picture = readPlain(file, dictionary, resources, false, request, problem, data);
    if (!picture || !picture->pixels || data.data()) return picture;
    const Value soft = file.get(dictionary, "SMask"), hard = file.get(dictionary, "Mask");
    const Value& mask = soft.isStream() ? soft : hard;
    if (!mask.isStream()) return picture;
    PictureProblem maskProblem = PictureProblem::None;
    const std::shared_ptr<Picture> veil = readPlain(file, mask, resources, soft.isStream(), request, maskProblem, {});
    if (!veil || !veil->alpha) return picture;
    // Both may have been kept at different sizes. The finer one decides, so that text cut out of a mask stays sharp.
    const bool isFiner = veil->width > picture->width && picture->left == 0 && picture->right == 1;
    auto result = std::make_shared<Picture>();
    const Picture& model = isFiner ? *veil : *picture;
    result->width = model.width;
    result->height = model.height;
    result->left = model.left;
    result->top = model.top;
    result->right = model.right;
    result->bottom = model.bottom;
    const size_t count = static_cast<size_t>(model.width) * static_cast<size_t>(model.height);
    result->alpha = allocateLarge<uint8_t>(count);
    if (!result->alpha) return picture;
    if (!isFiner) {
      result->pixels = std::move(picture->pixels);
    } else {
      result->pixels = allocateLarge<uint16_t>(count);
      if (!result->pixels) return picture;
    }
    const auto place = [](const Picture& of, float u, float v) {
      const int x = std::clamp(static_cast<int>((u - of.left) / (of.right - of.left) * static_cast<float>(of.width)), 0, of.width - 1), y = std::clamp(static_cast<int>((v - of.top) / (of.bottom - of.top) * static_cast<float>(of.height)), 0, of.height - 1);
      return static_cast<size_t>(y) * static_cast<size_t>(of.width) + static_cast<size_t>(x);
    };
    for (int y = 0; y < model.height; ++y) {
      const float v = model.top + (static_cast<float>(y) + 0.5f) / static_cast<float>(model.height) * (model.bottom - model.top);
      for (int x = 0; x < model.width; ++x) {
        const float u = model.left + (static_cast<float>(x) + 0.5f) / static_cast<float>(model.width) * (model.right - model.left);
        const size_t index = static_cast<size_t>(y) * static_cast<size_t>(model.width) + static_cast<size_t>(x);
        result->alpha[index] = veil->alpha[place(*veil, u, v)];
        if (isFiner) result->pixels[index] = picture->pixels[place(*picture, u, v)];
      }
    }
    return result;
  } catch (const std::bad_alloc&) {
    problem = PictureProblem::NoMemory;
    return nullptr;
  }
}

}  // namespace cyborg::pdf
