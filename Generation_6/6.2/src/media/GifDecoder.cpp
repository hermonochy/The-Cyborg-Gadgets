#include <algorithm>
#include <array>
#include <cstring>

#include "../core/Rtos.h"
#include "AnimatedImage.h"
#include "ByteOrder.h"

namespace cyborg {

namespace {

constexpr int largestSide = 8192;
constexpr int codeCount = 4096;
constexpr uint32_t shortestFrameMs = 20;
constexpr uint32_t usualFrameMs = 100;  // What browsers use for files that ask for no delay at all.

class GifDecoder : public AnimatedImage {
 public:
  GifDecoder(ByteSource& from, const AnimationOptions& wanted) : source(from), options(wanted) {}

  bool open() {
    uint8_t header[13];
    if (!source.seek(0) || !source.readExactly(header, sizeof(header)) || !looksLikeGif(header, sizeof(header))) return false;
    fileWidth = readLittle16(header + 6);
    fileHeight = readLittle16(header + 8);
    if (fileWidth <= 0 || fileHeight <= 0 || fileWidth > largestSide || fileHeight > largestSide) return false;
    reduction = 1;
    while (static_cast<size_t>(fileWidth / reduction) * (fileHeight / reduction) > options.maximumPixels) ++reduction;
    shownWidth = std::max(1, fileWidth / reduction);
    shownHeight = std::max(1, fileHeight / reduction);
    canvas = allocateLarge<uint16_t>(static_cast<size_t>(shownWidth) * shownHeight);
    prefixes = allocateLarge<uint16_t>(codeCount);
    suffixes = allocateLarge<uint8_t>(codeCount);
    stack = allocateLarge<uint8_t>(codeCount + 1);
    if (!canvas || !prefixes || !suffixes || !stack) return false;
    if (header[10] & 0x80 && !readPalette(globalPalette, 2 << (header[10] & 7))) return false;
    firstFrame = source.position();
    clear();
    return true;
  }

  bool next(uint32_t& milliseconds) override {
    if (!findFrame()) {
      if (frames == 0) return false;
      framesInFile = frames;
      frames = 0;
      clear();
      disposal = 0;
      if (!source.seek(firstFrame) || !findFrame()) return false;
    }
    if (!drawFrame() && frames == 0) return false;  // A later frame that breaks off is shown as far as it goes.
    ++frames;
    milliseconds = delayMs < shortestFrameMs ? usualFrameMs : delayMs;
    if (framesInFile == 0 && frames == 1) lookAhead();
    return true;
  }

  bool hasSeveralFrames() const override { return severalFrames; }

 private:
  using Palette = std::array<uint16_t, 256>;

  struct Area {
    int left = 0, top = 0, width = 0, height = 0;
  };

  void clear() { std::fill_n(canvas.get(), static_cast<size_t>(shownWidth) * shownHeight, options.background); }

  bool readPalette(Palette& palette, int count) {
    uint8_t colours[768];
    if (!source.readExactly(colours, static_cast<size_t>(count) * 3)) return false;
    for (int index = 0; index < count; ++index) {
      const uint8_t* colour = colours + index * 3;
      palette[index] = static_cast<uint16_t>((colour[0] & 0xF8) << 8 | (colour[1] & 0xFC) << 3 | colour[2] >> 3);
    }
    return true;
  }

  bool skipBlocks() {
    uint8_t length = 0;
    while (source.read(&length, 1) == 1) {
      if (length == 0) return true;
      if (!source.skip(length)) return false;
    }
    return false;
  }

  // Moves to the next picture and reads the settings before it.
  bool findFrame() {
    transparent = -1;
    delayMs = 0;
    nextDisposal = 0;
    uint8_t kind;
    while (source.read(&kind, 1) == 1) {
      if (kind == 0x2C) return true;
      if (kind != 0x21) return false;  // Usually the end marker.
      uint8_t label;
      if (source.read(&label, 1) != 1) return false;
      if (label == 0xF9) {
        uint8_t control[6];
        if (!source.readExactly(control, sizeof(control))) return false;
        nextDisposal = control[1] >> 2 & 7;
        delayMs = readLittle16(control + 2) * 10u;
        transparent = control[1] & 1 ? control[4] : -1;
        if (control[5] != 0 && !source.seek(source.position() - 1)) return false;
        if (control[5] != 0 && !skipBlocks()) return false;
      } else if (!skipBlocks()) {
        return false;
      }
    }
    return false;
  }

  void lookAhead() {
    const uint32_t here = source.position();
    const int keptTransparent = transparent, keptDisposal = nextDisposal;
    const uint32_t keptDelay = delayMs;
    severalFrames = findFrame();
    transparent = keptTransparent;
    nextDisposal = keptDisposal;
    delayMs = keptDelay;
    source.seek(here);
  }

  void restoreArea() {
    if (disposal == 2) {
      forEachRow([this](uint16_t* row, int from, int to) { std::fill(row + from, row + to, options.background); });
    } else if (disposal == 3 && saved) {
      std::memcpy(canvas.get(), saved.get(), static_cast<size_t>(shownWidth) * shownHeight * sizeof(uint16_t));
    }
  }

  template <typename Action>
  void forEachRow(Action action) {
    const int from = std::clamp(area.left / reduction, 0, shownWidth), to = std::clamp((area.left + area.width + reduction - 1) / reduction, 0, shownWidth);
    const int bottom = std::clamp((area.top + area.height + reduction - 1) / reduction, 0, shownHeight);
    for (int row = std::clamp(area.top / reduction, 0, shownHeight); row < bottom; ++row) action(canvas.get() + static_cast<size_t>(row) * shownWidth, from, to);
  }

  int nextCode(int bits) {
    while (heldBits < bits) {
      if (blockUsed == blockLength) {
        uint8_t length = 0;
        if (source.read(&length, 1) != 1 || length == 0 || !source.readExactly(block, length)) return -1;
        blockLength = length;
        blockUsed = 0;
      }
      held |= static_cast<uint32_t>(block[blockUsed++]) << heldBits;
      heldBits += 8;
    }
    const int code = static_cast<int>(held & ((1u << bits) - 1));
    held >>= bits;
    heldBits -= bits;
    return code;
  }

  void put(uint8_t index) {
    if (row < area.height) {
      const int x = area.left + column, y = area.top + row;
      if (index != transparent && x < fileWidth && y < fileHeight && (reduction == 1 || (x % reduction == 0 && y % reduction == 0))) {
        const int targetX = x / reduction, targetY = y / reduction;
        if (targetX < shownWidth && targetY < shownHeight) canvas[static_cast<size_t>(targetY) * shownWidth + targetX] = (*palette)[index];
      }
    }
    if (++column < area.width) return;
    column = 0;
    breathe();
    if (!isInterlaced) {
      ++row;
      return;
    }
    static constexpr int steps[] = {8, 8, 4, 2}, starts[] = {0, 4, 2, 1};
    row += steps[pass];
    while (row >= area.height && pass < 3) row = starts[++pass];
  }

  bool drawFrame() {
    uint8_t description[9];
    if (!source.readExactly(description, sizeof(description))) return false;
    restoreArea();
    area = {readLittle16(description), readLittle16(description + 2), readLittle16(description + 4), readLittle16(description + 6)};
    disposal = nextDisposal;
    const uint8_t flags = description[8];
    Palette localPalette;
    palette = &globalPalette;
    if (flags & 0x80) {
      localPalette.fill(0);
      if (!readPalette(localPalette, 2 << (flags & 7))) return false;
      palette = &localPalette;
    }
    if (disposal == 3) {
      const size_t bytes = static_cast<size_t>(shownWidth) * shownHeight;
      if (!saved) saved = allocateLarge<uint16_t>(bytes);
      if (saved) std::memcpy(saved.get(), canvas.get(), bytes * sizeof(uint16_t));
    }
    isInterlaced = flags & 0x40;
    column = row = pass = 0;

    uint8_t rootBits;
    if (source.read(&rootBits, 1) != 1 || rootBits < 2 || rootBits > 8) return false;
    const int clearCode = 1 << rootBits, endCode = clearCode + 1;
    int bits = rootBits + 1, nextFree = clearCode + 2, previous = -1;
    uint8_t first = 0;
    held = 0;
    heldBits = 0;
    blockLength = blockUsed = 0;
    for (int index = 0; index < clearCode; ++index) suffixes[index] = static_cast<uint8_t>(index);

    const int64_t wanted = static_cast<int64_t>(area.width) * area.height;
    int64_t drawn = 0;
    while (drawn < wanted) {
      const int code = nextCode(bits);
      if (code < 0) return drawn > 0;
      if (code == endCode) break;
      if (code == clearCode) {
        bits = rootBits + 1;
        nextFree = clearCode + 2;
        previous = -1;
        continue;
      }
      if (previous < 0) {
        if (code >= clearCode) return false;
        put(first = static_cast<uint8_t>(code));
        ++drawn;
        previous = code;
        continue;
      }
      if (code > nextFree) return false;
      int depth = 0, walk = code;
      if (code == nextFree) {
        stack[depth++] = first;
        walk = previous;
      }
      while (walk >= clearCode + 2 && depth < codeCount) {
        stack[depth++] = suffixes[walk];
        walk = prefixes[walk];
      }
      first = suffixes[walk];
      stack[depth++] = first;
      if (nextFree < codeCount) {
        prefixes[nextFree] = static_cast<uint16_t>(previous);
        suffixes[nextFree] = first;
        if (++nextFree == 1 << bits && bits < 12) ++bits;
      }
      previous = code;
      for (; depth > 0 && drawn < wanted; ++drawn) put(stack[--depth]);
    }
    skipBlocks();
    return true;
  }

  ByteSource& source;
  AnimationOptions options;
  int reduction = 1;
  Palette globalPalette{};
  const Palette* palette = nullptr;
  uint32_t firstFrame = 0;
  int frames = 0;
  int framesInFile = 0;
  bool severalFrames = false;

  Area area;
  int transparent = -1;
  int disposal = 0;      // What to do with the frame on the canvas before the next one.
  int nextDisposal = 0;
  uint32_t delayMs = 0;
  HeapArray<uint16_t> saved;

  bool isInterlaced = false;
  int column = 0, row = 0, pass = 0;

  HeapArray<uint16_t> prefixes;
  HeapArray<uint8_t> suffixes;
  HeapArray<uint8_t> stack;
  uint8_t block[255];
  int blockLength = 0, blockUsed = 0;
  uint32_t held = 0;
  int heldBits = 0;
};

}  // namespace

bool looksLikeGif(const uint8_t* data, size_t length) { return length >= 6 && (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0); }

std::unique_ptr<AnimatedImage> openGif(ByteSource& source, const AnimationOptions& options) {
  auto decoder = std::make_unique<GifDecoder>(source, options);
  if (!decoder->open()) return nullptr;
  return decoder;
}

}  // namespace cyborg
