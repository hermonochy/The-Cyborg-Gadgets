#include "JpegReader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <vector>

#include "../core/Rtos.h"
#include "JpegHeader.h"

namespace cyborg {

inline namespace jpeg {  // Has a name, as the decoder in the header is made of these.

constexpr size_t largestCoefficients = 3 * 1024 * 1024;
constexpr int largestSide = 65500;
constexpr int quickBits = 9;

constexpr uint8_t zigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                                41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                                30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

struct HuffmanTable {
  std::array<uint8_t, 256> values{};
  std::array<int32_t, 18> lastCode{};  // Of each length, or -1.
  std::array<int32_t, 17> offset{};
  std::array<uint16_t, 1 << quickBits> quick{};  // Length and value of the code that the next bits begin with, or 0.
  bool isValid = false;

  bool build(const uint8_t counts[16], ByteSource& source) {
    int code = 0, total = 0;
    for (int length = 1; length <= 16; ++length) {
      const int count = counts[length - 1];
      offset[length] = total - code;
      lastCode[length] = count > 0 ? code + count - 1 : -1;
      code += count;
      total += count;
      if (code > 1 << length || total > 256) return false;
      code <<= 1;
    }
    isValid = source.readExactly(values.data(), static_cast<size_t>(total));
    if (!isValid) return false;
    quick.fill(0);
    for (int length = 1; length <= quickBits; ++length) {
      for (int item = lastCode[length] + 1 - counts[length - 1]; item <= lastCode[length]; ++item) {
        const auto entry = static_cast<uint16_t>(length << 8 | values[static_cast<size_t>(item + offset[length])]);
        std::fill_n(quick.begin() + (item << (quickBits - length)), 1 << (quickBits - length), entry);
      }
    }
    return true;
  }
};

struct Component {
  int id = 0;
  int across = 1, down = 1;          // Sampling factors.
  int quantization = 0;
  int blocksWide = 0, blocksHigh = 0;        // Of the picture itself.
  int storedWide = 0, storedHigh = 0;        // Rounded up to whole units.
  HeapArray<int16_t> coefficients;
  HeapArray<uint64_t> occupied;              // Which of the 64 coefficients are not zero; needed to read later passes.
  int predictor = 0;
  std::array<float, 64> steps{};             // For the size that is made.
};

uint8_t toByte(float value) { return static_cast<uint8_t>(std::clamp(static_cast<int>(value), 0, 255)); }

}  // namespace jpeg

class JpegReader::Decoder {
 public:
  Decoder(ByteSource& from, const std::atomic<bool>& stop, int height, int transform) : source(from, 4096), cancelled(stop), heightHint(height), transformHint(transform) {}

  ImageError begin() {
    if (!source.seek(0)) return ImageError::Damaged;
    int marker = nextMarker();
    while (marker >= 0 && marker != 0xD8) marker = nextMarker();
    while (components.empty()) {
      marker = nextMarker();
      if (marker < 0 || marker == 0xD9) return ImageError::Damaged;
      if (marker >= 0xD0 && marker <= 0xD8) continue;
      if (marker == 0xDA) return ImageError::Damaged;
      const ImageError error = readSegment(marker);
      if (error != ImageError::None) return error;
    }
    afterFrame = source.position();
    const auto hasIds = [this](int a, int b, int c) { return components[0].id == a && components[1].id == b && components[2].id == c; };
    if (components.size() == 3) {
      hasTransform = adobeTransform >= 0 ? adobeTransform != 0 : transformHint >= 0 ? transformHint != 0 : isJfif || !hasIds('R', 'G', 'B');
    } else if (components.size() == 4) {
      hasTransform = adobeTransform >= 0 ? adobeTransform == 2 : transformHint == 1;
    }
    const auto isSampled = [this](size_t index, int most) { return components[index].across <= most && components[index].down <= most; };
    details.width = width;
    details.height = height;
    details.components = static_cast<int>(components.size());
    details.isProgressive = isProgressive;
    details.hasInvertedInk = adobeTransform >= 0 && components.size() == 4;
    details.isCommon = !isProgressive && height != heightHint && (components.size() == 1 || (components.size() == 3 && hasTransform && isSampled(0, 2) && isSampled(1, 1) && isSampled(2, 1)));
    return ImageError::None;
  }

  ImageError decode(int scale, const Accept& accept) {
    receiver = &accept;
    side = 8 / scale;
    hasStopped = false;
    rowsDone = 0;
    for (int index = 0; index < 64; ++index) {
      const int row = zigzag[index] / 8, column = zigzag[index] % 8;
      slots[index] = static_cast<int8_t>(row < side && column < side ? row * side + column : -1);
    }
    prepareTransform();
    if (!source.seek(afterFrame)) return ImageError::Damaged;
    pendingMarker = 0;
    bool hasPicture = false;
    for (;;) {
      if (cancelled) return ImageError::Cancelled;
      const int marker = nextMarker();
      if (marker < 0 || marker == 0xD9) break;
      if (marker >= 0xD0 && marker <= 0xD8) continue;
      if (marker != 0xDA) {
        // What follows the picture does not matter any more, even when it is damaged.
        if (readSegment(marker) != ImageError::None && !hasPicture) return ImageError::Damaged;
        continue;
      }
      if (word() < 2) break;
      const ImageError error = readScan(hasPicture);
      if (error != ImageError::None) return error;
      hasPicture = true;
      if (rowsDone > 0 || hasStopped) return cancelled ? ImageError::Cancelled : ImageError::None;
    }
    if (cancelled) return ImageError::Cancelled;
    if (!hasPicture) return ImageError::Damaged;
    if (!prepareRows()) return ImageError::NoMemory;
    for (int row = 0; row < unitsHigh && !hasStopped; ++row) {
      breathe();
      if (cancelled) return ImageError::Cancelled;
      renderUnits(row, row);
    }
    return ImageError::None;
  }

  JpegInfo details;

 private:
  int byte() {
    uint8_t value;
    return source.read(&value, 1) == 1 ? value : -1;
  }
  int word() {
    const int high = byte(), low = byte();
    return high < 0 || low < 0 ? -1 : high << 8 | low;
  }

  int nextMarker() {
    if (pendingMarker) return std::exchange(pendingMarker, 0);
    int value = byte();
    while (value >= 0) {
      if (value != 0xFF) {
        value = byte();
        continue;
      }
      do value = byte();
      while (value == 0xFF);
      if (value > 0) return value;
      if (value == 0) value = byte();
    }
    return -1;
  }

  ImageError readSegment(int marker) {
    const int length = word();
    if (length < 2) return ImageError::Damaged;
    const uint32_t end = source.position() + static_cast<uint32_t>(length) - 2;
    if (end > source.size()) return ImageError::Damaged;
    ImageError error = ImageError::None;
    if (marker == 0xDB) {
      if (!readQuantization(end)) error = ImageError::Damaged;
    } else if (marker == 0xC4) {
      if (!readHuffman(end)) error = ImageError::Damaged;
    } else if (marker == 0xDD) {
      restartInterval = std::max(0, word());
    } else if (marker == 0xE0) {
      isJfif = byte() == 'J' && byte() == 'F';
    } else if (marker == 0xE1) {
      LargeVector<uint8_t> exif(std::min<size_t>(static_cast<size_t>(length) - 2, 4096));
      exif.resize(source.read(exif.data(), exif.size()));
      if (exif.size() > 6 && std::equal(exif.begin(), exif.begin() + 4, "Exif")) details.clockwiseDegrees = degreesFromExif(exif.data() + 6, exif.size() - 6);
    } else if (marker == 0xEE && length >= 14) {
      char name[5];
      if (source.readExactly(name, sizeof(name)) && std::equal(name, name + 5, "Adobe") && source.skip(6)) adobeTransform = std::max(0, byte());
    } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
      if (!components.empty()) return ImageError::Damaged;
      isProgressive = marker == 0xC2;
      error = readFrame();
    } else if (marker > 0xC2 && marker < 0xD0 && marker != 0xC8 && marker != 0xCC) {
      return ImageError::Unsupported;
    }
    if (error == ImageError::None) source.seek(end);
    return error;
  }

  bool readQuantization(uint32_t end) {
    while (source.position() < end) {
      const int info = byte();
      if (info < 0 || (info & 15) > 3) return false;
      for (const uint8_t position : zigzag) {
        const int value = info >> 4 ? word() : byte();
        if (value < 0) return false;
        quantization[info & 15][position] = static_cast<float>(value);
      }
    }
    return true;
  }

  bool readHuffman(uint32_t end) {
    while (source.position() < end) {
      const int info = byte();
      uint8_t counts[16];
      if (info < 0 || (info & 15) > 3 || info >> 4 > 1 || !source.readExactly(counts, sizeof(counts))) return false;
      if (!(info >> 4 ? acTables : dcTables)[info & 15].build(counts, source)) return false;
    }
    return true;
  }

  ImageError readFrame() {
    const int precision = byte();
    height = word();
    width = word();
    if (height == 0) height = heightHint;
    const int count = byte();
    if (precision == 12) return ImageError::Unsupported;
    if (precision != 8 || height <= 0 || width <= 0) return ImageError::Damaged;
    if (height > largestSide || width > largestSide) return ImageError::TooLarge;
    if (count != 1 && count != 3 && count != 4) return ImageError::Unsupported;
    std::vector<Component> found(static_cast<size_t>(count));
    for (Component& component : found) {
      component.id = byte();
      const int sampling = byte();
      component.quantization = byte();
      component.across = sampling >> 4;
      component.down = sampling & 15;
      if (component.quantization < 0 || component.quantization > 3) return ImageError::Damaged;
      if (component.across < 1 || component.across > 4 || component.down < 1 || component.down > 4) return ImageError::Damaged;
      // A single component is stored block by block, whatever its sampling says.
      if (count == 1) component.across = component.down = 1;
      mostAcross = std::max(mostAcross, component.across);
      mostDown = std::max(mostDown, component.down);
    }
    unitsWide = (width + 8 * mostAcross - 1) / (8 * mostAcross);
    unitsHigh = (height + 8 * mostDown - 1) / (8 * mostDown);
    for (Component& component : found) {
      component.storedWide = unitsWide * component.across;
      component.storedHigh = unitsHigh * component.down;
      component.blocksWide = ((width * component.across + mostAcross - 1) / mostAcross + 7) / 8;
      component.blocksHigh = ((height * component.down + mostDown - 1) / mostDown + 7) / 8;
    }
    components = std::move(found);
    return ImageError::None;
  }

  // For the whole picture, or for one row of units that is used again and again.
  ImageError reserve(bool isWhole) {
    size_t bytes = 0;
    const int rows = isWhole ? unitsHigh : 1;
    for (const Component& component : components) bytes += static_cast<size_t>(component.storedWide) * component.down * rows * (side * side * 2 + (isProgressive ? 8 : 0));
    if (bytes > largestCoefficients) return ImageError::NoMemory;
    for (Component& component : components) {
      const size_t blocks = static_cast<size_t>(component.storedWide) * component.down * rows;
      component.coefficients = allocateLarge<int16_t>(blocks * side * side);
      component.occupied = isProgressive ? allocateLarge<uint64_t>(blocks) : nullptr;
      if (!component.coefficients || (isProgressive && !component.occupied)) return ImageError::NoMemory;
      std::fill_n(component.coefficients.get(), blocks * side * side, 0);
      if (component.occupied) std::fill_n(component.occupied.get(), blocks, 0);
    }
    return ImageError::None;
  }

  // ---- Bits ----

  void refill() {
    while (heldBits <= 24) {
      int value = pendingMarker ? 0 : byte();
      if (value == 0xFF) {
        int next = byte();
        while (next == 0xFF) next = byte();
        if (next > 0) {
          pendingMarker = next;  // The pass ends here; what is still missing counts as zero.
          value = 0;
        }
      }
      if (value < 0 || pendingMarker) {
        value = 0;
        if (++missingBytes > 64) isExhausted = true;
      }
      held |= static_cast<uint32_t>(value) << (24 - heldBits);
      heldBits += 8;
    }
  }
  int bits(int count) {
    if (count == 0) return 0;
    if (heldBits < count) refill();
    const auto value = static_cast<int>(held >> (32 - count));
    held <<= count;
    heldBits -= count;
    return value;
  }
  int symbol(const HuffmanTable& table) {
    if (heldBits < 16) refill();
    if (const uint16_t entry = table.quick[held >> (32 - quickBits)]) {
      held <<= entry >> 8;
      heldBits -= entry >> 8;
      return entry & 255;
    }
    for (int length = quickBits + 1; length <= 16; ++length) {
      const auto code = static_cast<int>(held >> (32 - length));
      if (table.lastCode[length] >= 0 && code <= table.lastCode[length]) {
        held <<= length;
        heldBits -= length;
        const int index = code + table.offset[length];
        return index >= 0 && index < 256 ? table.values[static_cast<size_t>(index)] : -1;
      }
    }
    return -1;
  }
  int extended(int size) {
    const int value = bits(size);
    return value < 1 << (size - 1) ? value - (1 << size) + 1 : value;
  }

  // ---- Passes ----

  ImageError readScan(bool isLater) {
    const int count = byte();
    if (count < 1 || count > static_cast<int>(components.size())) return ImageError::Damaged;
    struct Part {
      Component* component;
      const HuffmanTable* dc;
      const HuffmanTable* ac;
    };
    std::array<Part, 4> parts{};
    for (int index = 0; index < count; ++index) {
      const int id = byte(), tables = byte();
      const auto match = std::find_if(components.begin(), components.end(), [id](const Component& item) { return item.id == id; });
      if (match == components.end() || (tables >> 4) > 3 || (tables & 15) > 3) return ImageError::Damaged;
      parts[static_cast<size_t>(index)] = {&*match, &dcTables[tables >> 4], &acTables[tables & 15]};
    }
    firstIndex = byte();
    lastIndex = byte();
    const int approximation = byte();
    highBit = approximation >> 4;
    lowBit = approximation & 15;
    if (!isProgressive) {
      firstIndex = highBit = lowBit = 0;
      lastIndex = 63;
    } else if (firstIndex < 0 || lastIndex > 63 || lastIndex < firstIndex || lowBit > 13 || (firstIndex > 0 && count != 1)) {
      return ImageError::Damaged;
    }
    for (Component& component : components) setSteps(component);
    const bool isWhole = isProgressive || count != static_cast<int>(components.size());
    if (!isLater) {
      const ImageError error = reserve(isWhole);
      if (error != ImageError::None) return error;
      if (!isWhole && !prepareRows()) return ImageError::NoMemory;
    }

    held = 0;
    heldBits = 0;
    runLeft = 0;
    missingBytes = 0;
    isExhausted = false;
    for (Component& component : components) component.predictor = 0;
    int untilRestart = restartInterval;
    const auto restartIfDue = [&] {
      if (restartInterval <= 0 || --untilRestart > 0) return;
      untilRestart = restartInterval;
      held = 0;
      heldBits = 0;
      runLeft = 0;
      if (!pendingMarker) pendingMarker = std::max(0, nextMarker());
      if (pendingMarker >= 0xD0 && pendingMarker <= 0xD7) pendingMarker = 0;
      missingBytes = 0;
      for (Component& component : components) component.predictor = 0;
    };

    // A picture that breaks off is shown as far as it goes.
    if (count == 1 && isWhole) {
      Component& component = *parts[0].component;
      for (int row = 0; row < component.blocksHigh; ++row) {
        breathe();
        if (cancelled) return ImageError::Cancelled;
        for (int column = 0; column < component.blocksWide; ++column) {
          if (!readBlock(component, static_cast<size_t>(row) * component.storedWide + column, *parts[0].dc, *parts[0].ac)) return ImageError::None;
          restartIfDue();
        }
      }
      return ImageError::None;
    }
    for (int unitRow = 0; unitRow < unitsHigh; ++unitRow) {
      breathe();
      if (cancelled) return ImageError::Cancelled;
      const int stored = isWhole ? unitRow : 0;
      bool isBroken = false;
      if (!isWhole) {
        for (Component& component : components) std::fill_n(component.coefficients.get(), static_cast<size_t>(component.storedWide) * component.down * side * side, 0);
      }
      for (int unitColumn = 0; unitColumn < unitsWide && !isBroken; ++unitColumn) {
        for (int index = 0; index < count && !isBroken; ++index) {
          const Part& part = parts[static_cast<size_t>(index)];
          for (int y = 0; y < part.component->down && !isBroken; ++y) {
            for (int x = 0; x < part.component->across && !isBroken; ++x) {
              const size_t block = static_cast<size_t>(stored * part.component->down + y) * part.component->storedWide + unitColumn * part.component->across + x;
              isBroken = !readBlock(*part.component, block, *part.dc, *part.ac);
            }
          }
        }
        restartIfDue();
      }
      if (!isWhole) {
        renderUnits(0, unitRow);
        if (hasStopped) return ImageError::None;
      }
      if (isBroken) return unitRow == 0 && !isWhole ? ImageError::Damaged : ImageError::None;
    }
    return ImageError::None;
  }

  bool readBlock(Component& component, size_t block, const HuffmanTable& dc, const HuffmanTable& ac) {
    if (isExhausted) return false;
    int16_t* coefficients = component.coefficients.get() + block * side * side;
    if (firstIndex == 0) {
      if (highBit > 0) {
        if (bits(1)) coefficients[0] = static_cast<int16_t>(coefficients[0] | 1 << lowBit);
        return true;
      }
      if (!dc.isValid) return false;
      const int size = symbol(dc);
      if (size < 0 || size > 15) return false;
      component.predictor += size == 0 ? 0 : extended(size);
      coefficients[0] = static_cast<int16_t>(component.predictor * (1 << lowBit));
      if (isProgressive) return true;
      return ac.isValid && readAtOnce(coefficients, ac);
    }
    if (!ac.isValid) return false;
    uint64_t& occupied = component.occupied[block];
    return highBit == 0 ? readFirstPass(coefficients, occupied, ac) : readRefinement(coefficients, occupied, ac);
  }

  // Everything but the first coefficient, in pictures that are not progressive.
  bool readAtOnce(int16_t* coefficients, const HuffmanTable& ac) {
    for (int index = 1; index < 64; ++index) {
      const int code = symbol(ac);
      if (code < 0) return false;
      const int size = code & 15;
      if (size == 0) {
        if (code != 0xF0) return true;
        index += 15;
        continue;
      }
      index += code >> 4;
      if (index > 63) return false;
      const int value = extended(size);
      if (slots[index] >= 0) coefficients[slots[index]] = static_cast<int16_t>(value);
    }
    return true;
  }

  bool readFirstPass(int16_t* coefficients, uint64_t& occupied, const HuffmanTable& ac) {
    if (runLeft > 0) {
      --runLeft;
      return true;
    }
    for (int index = firstIndex; index <= lastIndex; ++index) {
      const int code = symbol(ac);
      if (code < 0) return false;
      const int run = code >> 4, size = code & 15;
      if (size == 0) {
        if (run < 15) {
          runLeft = (1 << run) - 1 + bits(run);
          return true;
        }
        index += 15;
        continue;
      }
      index += run;
      if (index > 63) return false;
      occupied |= uint64_t{1} << index;
      const int value = extended(size) * (1 << lowBit);
      if (slots[index] >= 0) coefficients[slots[index]] = static_cast<int16_t>(value);
    }
    return true;
  }

  void refine(int16_t* coefficients, int index) {
    if (!bits(1) || slots[index] < 0) return;
    int16_t& value = coefficients[slots[index]];
    if ((std::abs(value) & 1 << lowBit) == 0) value = static_cast<int16_t>(value + (value >= 0 ? 1 << lowBit : -(1 << lowBit)));
  }

  bool readRefinement(int16_t* coefficients, uint64_t& occupied, const HuffmanTable& ac) {
    int index = firstIndex;
    if (runLeft == 0) {
      while (index <= lastIndex) {
        const int code = symbol(ac);
        if (code < 0) return false;
        int run = code >> 4, value = 0;
        if ((code & 15) == 0) {
          if (run < 15) {
            runLeft = (1 << run) + bits(run);
            break;
          }
        } else {
          value = bits(1) ? 1 << lowBit : -(1 << lowBit);
        }
        for (; index <= lastIndex; ++index) {
          if (occupied >> index & 1) {
            refine(coefficients, index);
            continue;
          }
          if (run-- > 0) continue;
          if (value != 0) {
            occupied |= uint64_t{1} << index;
            if (slots[index] >= 0) coefficients[slots[index]] = static_cast<int16_t>(value);
          }
          ++index;
          break;
        }
      }
    }
    if (runLeft > 0) {
      for (; index <= lastIndex; ++index) {
        if (occupied >> index & 1) refine(coefficients, index);
      }
      --runLeft;
    }
    return true;
  }

  // ---- Picture ----

  // Full size uses the quick method of Arai, Agui and Nakajima, which wants its factors multiplied into the steps.
  void prepareTransform() {
    for (int x = 0; x < side; ++x) {
      for (int frequency = 0; frequency < side; ++frequency) {
        waves[x][frequency] = static_cast<float>((frequency == 0 ? std::sqrt(0.125) : 0.5) * std::cos((2 * x + 1) * frequency * M_PI / (2 * side)));
      }
    }
  }
  void setSteps(Component& component) {
    static constexpr float factors[8] = {1.0f, 1.387039845f, 1.306562965f, 1.175875602f, 1.0f, 0.785694958f, 0.541196100f, 0.275899379f};
    const std::array<float, 64>& table = quantization[component.quantization];
    for (int row = 0; row < side; ++row) {
      for (int column = 0; column < side; ++column) {
        const float step = table[static_cast<size_t>(row * 8 + column)];
        component.steps[static_cast<size_t>(row * side + column)] = side == 8 ? step * factors[row] * factors[column] / 8 : step;
      }
    }
  }

  static void quickWave(float* values, int stride) {
    const auto v = [&](int index) -> float& { return values[index * stride]; };
    const float a = v(0) + v(4), b = v(0) - v(4), c = v(2) + v(6), d = (v(2) - v(6)) * 1.414213562f - c;
    const float e0 = a + c, e3 = a - c, e1 = b + d, e2 = b - d;
    const float z13 = v(5) + v(3), z10 = v(5) - v(3), z11 = v(1) + v(7), z12 = v(1) - v(7);
    const float o7 = z11 + z13, both = (z10 + z12) * 1.847759065f;
    const float o6 = both - z10 * 2.613125930f - o7, o5 = (z11 - z13) * 1.414213562f - o6, o4 = both - z12 * 1.082392200f - o5;
    v(0) = e0 + o7, v(7) = e0 - o7;
    v(1) = e1 + o6, v(6) = e1 - o6;
    v(2) = e2 + o5, v(5) = e2 - o5;
    v(3) = e3 + o4, v(4) = e3 - o4;
  }

  void transform(const int16_t* coefficients, const std::array<float, 64>& steps, uint8_t* output, int stride) const {
    const int count = side * side;
    int last = count - 1;
    while (last > 0 && coefficients[last] == 0) --last;
    if (last == 0) {
      const uint8_t level = toByte(coefficients[0] * steps[0] / (side == 8 ? 1 : 8) + 128.5f);
      for (int y = 0; y < side; ++y) std::fill_n(output + y * stride, side, level);
      return;
    }
    if (side == 8) {
      float values[64];
      for (int index = 0; index < 64; ++index) values[index] = coefficients[index] * steps[static_cast<size_t>(index)];
      for (int column = 0; column < 8; ++column) quickWave(values + column, 8);
      for (int y = 0; y < 8; ++y) {
        quickWave(values + y * 8, 1);
        for (int x = 0; x < 8; ++x) output[y * stride + x] = toByte(values[y * 8 + x] + 128.5f);
      }
      return;
    }
    float half[4][4];
    for (int row = 0; row < side; ++row) {
      for (int x = 0; x < side; ++x) {
        float sum = 0;
        for (int column = 0; column < side; ++column) sum += waves[x][column] * coefficients[row * side + column] * steps[static_cast<size_t>(row * side + column)];
        half[row][x] = sum;
      }
    }
    for (int y = 0; y < side; ++y) {
      for (int x = 0; x < side; ++x) {
        float sum = 128.5f;
        for (int row = 0; row < side; ++row) sum += waves[y][row] * half[row][x];
        output[y * stride + x] = toByte(sum);
      }
    }
  }

  bool prepareRows() {
    const int scale = 8 / side;
    madeWidth = scaled(width, scale);
    madeHeight = scaled(height, scale);
    size_t bytes = static_cast<size_t>(madeWidth) * components.size();
    for (const Component& component : components) bytes += static_cast<size_t>(component.storedWide) * side * component.down * side;
    samples = allocateLarge<uint8_t>(bytes);
    if (!samples) return false;
    line = samples.get();
    uint8_t* next = line + static_cast<size_t>(madeWidth) * components.size();
    for (size_t index = 0; index < components.size(); ++index) {
      planes[index] = next;
      next += static_cast<size_t>(components[index].storedWide) * side * components[index].down * side;
    }
    return true;
  }

  void renderUnits(int storedRow, int unitRow) {
    for (size_t index = 0; index < components.size(); ++index) {
      const Component& component = components[index];
      const int stride = component.storedWide * side;
      for (int row = 0; row < component.down; ++row) {
        for (int column = 0; column < component.storedWide; ++column) {
          const size_t block = static_cast<size_t>(storedRow * component.down + row) * component.storedWide + column;
          transform(component.coefficients.get() + block * side * side, component.steps, planes[index] + static_cast<size_t>(row * side) * stride + column * side, stride);
        }
      }
    }
    const int unitLines = mostDown * side;
    for (int row = 0; row < unitLines && unitRow * unitLines + row < madeHeight && !hasStopped; ++row) {
      combine(row);
      ++rowsDone;
      hasStopped = !(*receiver)(unitRow * unitLines + row, line);
    }
  }

  void combine(int row) {
    const size_t count = components.size();
    const auto lineOf = [&](size_t index) {
      const Component& component = components[index];
      return planes[index] + static_cast<size_t>(row * component.down / mostDown) * component.storedWide * side;
    };
    if (count == 1) {
      std::copy_n(lineOf(0), madeWidth, line);
      return;
    }
    for (size_t index = 0; index < count; ++index) {
      const uint8_t* from = lineOf(index);
      uint8_t* to = line + index;
      const int across = components[index].across;
      if (across == mostAcross) {
        for (int x = 0; x < madeWidth; ++x) to[static_cast<size_t>(x) * count] = from[x];
      } else if (across * 2 == mostAcross) {
        for (int x = 0; x < madeWidth; ++x) to[static_cast<size_t>(x) * count] = from[x >> 1];
      } else {
        for (int x = 0; x < madeWidth; ++x) to[static_cast<size_t>(x) * count] = from[x * across / mostAcross];
      }
    }
    if (!hasTransform) return;
    // Inks are the opposite of light.
    const int flip = count == 4 ? 255 : 0;
    for (uint8_t *pixel = line, *end = line + static_cast<size_t>(madeWidth) * count; pixel < end; pixel += count) {
      const int y = pixel[0], cb = pixel[1] - 128, cr = pixel[2] - 128;
      pixel[0] = static_cast<uint8_t>(std::clamp(y + ((359 * cr + 128) >> 8), 0, 255) ^ flip);
      pixel[1] = static_cast<uint8_t>(std::clamp(y - ((88 * cb + 183 * cr + 128) >> 8), 0, 255) ^ flip);
      pixel[2] = static_cast<uint8_t>(std::clamp(y + ((454 * cb + 128) >> 8), 0, 255) ^ flip);
    }
  }

  BufferedSource source;
  const std::atomic<bool>& cancelled;
  int heightHint, transformHint;
  const Accept* receiver = nullptr;
  uint32_t afterFrame = 0;
  bool isProgressive = false, isJfif = false, hasTransform = false, hasStopped = false;
  int adobeTransform = -1;
  int side = 8;  // Pixels made from each block of 8.
  int rowsDone = 0, madeWidth = 0, madeHeight = 0;
  HeapArray<uint8_t> samples;
  uint8_t* line = nullptr;
  std::array<uint8_t*, 4> planes{};
  std::array<int8_t, 64> slots{};
  float waves[8][8] = {};
  std::array<std::array<float, 64>, 4> quantization{};
  std::array<HuffmanTable, 4> dcTables, acTables;
  std::vector<Component> components;
  int width = 0, height = 0;
  int mostAcross = 1, mostDown = 1;
  int unitsWide = 0, unitsHigh = 0;
  int restartInterval = 0;
  int pendingMarker = 0;
  uint32_t held = 0;
  int heldBits = 0;
  int missingBytes = 0;
  bool isExhausted = false;
  int runLeft = 0;  // Blocks that end early.
  int firstIndex = 0, lastIndex = 0, highBit = 0, lowBit = 0;
};

JpegReader::JpegReader(ByteSource& source, const std::atomic<bool>& cancelled, int heightHint, int transformHint) : decoder(std::make_unique<Decoder>(source, cancelled, heightHint, transformHint)) {}
JpegReader::~JpegReader() = default;
ImageError JpegReader::begin() { return decoder->begin(); }
const JpegInfo& JpegReader::info() const { return decoder->details; }
ImageError JpegReader::decode(int scale, const Accept& accept) { return decoder->decode(scale, accept); }

ImageError decodeJpegWith(JpegReader& reader, DecodedImage& image, const std::atomic<bool>& cancelled, size_t maximumPixels) {
  const JpegInfo& info = reader.info();
  image.sourceWidth = info.width;
  image.sourceHeight = info.height;
  ImageError error = ImageError::TooLarge;
  int wanted = 0;
  for (const int scale : {1, 2, 4, 8}) {
    const int width = JpegReader::scaled(info.width, scale), height = JpegReader::scaled(info.height, scale);
    if (static_cast<size_t>(width) * height > maximumPixels) continue;
    if (wanted == 0) wanted = scale;
    image.width = width;
    image.height = height;
    image.pixels = allocateLarge<uint16_t>(static_cast<size_t>(width) * height);
    error = ImageError::NoMemory;
    if (!image.pixels) continue;
    std::fill_n(image.pixels.get(), static_cast<size_t>(width) * height, 0);
    error = reader.decode(scale, [&](int y, const uint8_t* samples) {
      uint16_t* row = image.pixels.get() + static_cast<size_t>(y) * width;
      const auto pack = [](int r, int g, int b) { return static_cast<uint16_t>((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3); };
      if (info.components == 1) {
        for (int x = 0; x < width; ++x) row[x] = pack(samples[x], samples[x], samples[x]);
      } else if (info.components == 3) {
        for (int x = 0; x < width; ++x, samples += 3) row[x] = pack(samples[0], samples[1], samples[2]);
      } else {
        const int flip = info.hasInvertedInk ? 0 : 255;
        for (int x = 0; x < width; ++x, samples += 4) {
          const int light = samples[3] ^ flip;
          row[x] = pack((samples[0] ^ flip) * light / 255, (samples[1] ^ flip) * light / 255, (samples[2] ^ flip) * light / 255);
        }
      }
      return !cancelled;
    });
    if (error == ImageError::NoMemory) continue;
    image.isPreview = scale > wanted * 2;
    return error;
  }
  image.pixels = nullptr;
  return error;
}

}  // namespace cyborg
