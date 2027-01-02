#include "Inflater.h"

#include "../vendor/memory.h"
#include "../vendor/single/tinfl.h"

namespace cyborg {

namespace {
enum HeaderStep { First, Second, Method, Flags, Fixed, ExtraLow, ExtraHigh, Extra, Name, Comment, Checksum, Body };
constexpr uint8_t hasChecksum = 2, hasExtra = 4, hasName = 8, hasComment = 16;
}  // namespace

Inflater::~Inflater() { vendorFree(state); }

bool Inflater::skipHeader(const uint8_t*& data, size_t& length) {
  while (headerStep != Body && length > 0) {
    // Optional parts that are not there are passed over without reading.
    if (headerStep == ExtraLow && !(flags & hasExtra)) headerStep = Name;
    if (headerStep == Extra && toSkip == 0) headerStep = Name;
    if (headerStep == Name && !(flags & hasName)) headerStep = Comment;
    if (headerStep == Comment && !(flags & hasComment)) headerStep = Checksum, toSkip = flags & hasChecksum ? 2 : 0;
    if (headerStep == Checksum && toSkip == 0) headerStep = Body;
    if (headerStep == Body) break;
    const uint8_t value = *data++;
    --length;
    switch (headerStep) {
      case First:
        first = value;
        isZlib = value != 0x1F;
        if (isZlib) {
          // Without the gzip mark this is zlib data, whose own header the decompressor reads. Give the byte back.
          --data;
          ++length;
          headerStep = Body;
          break;
        }
        headerStep = Second;
        break;
      case Second:
        if (value != 0x8B) return false;
        headerStep = Method;
        break;
      case Method:
        if (value != 8) return false;
        headerStep = Flags;
        break;
      case Flags:
        flags = value;
        toSkip = 6;
        headerStep = Fixed;
        break;
      case Fixed:
        if (--toSkip == 0) headerStep = ExtraLow;
        break;
      case ExtraLow:
        toSkip = value;
        headerStep = ExtraHigh;
        break;
      case ExtraHigh:
        toSkip |= static_cast<uint32_t>(value) << 8;
        headerStep = Extra;
        break;
      case Extra:
        --toSkip;
        break;
      case Name:
        if (value == 0) headerStep = Comment;
        break;
      case Comment:
        if (value == 0) headerStep = Checksum, toSkip = flags & hasChecksum ? 2 : 0;
        break;
      case Checksum:
        --toSkip;
        break;
      default:
        break;
    }
  }
  return true;
}

bool Inflater::write(const uint8_t* data, size_t length, const Sink& sink) {
  if (finished) return true;  // A checksum follows, and some servers add padding.
  if (!state) {
    state = tinfl_create();
    window = allocateLarge<uint8_t>(tinfl_window);
    if (!state || !window) return false;
  }
  if (!skipHeader(data, length)) return false;
  while (!finished) {
    size_t used = length, produced = 0;
    const int result = tinfl_run(state, data, &used, window.get(), position, &produced, 1, isZlib);
    data += used;
    length -= used;
    if (produced > 0 && !sink(window.get() + position, produced)) return false;
    position = (position + produced) % tinfl_window;
    if (result < 0) return false;
    finished = result == tinfl_done;
    if (result == tinfl_needs_input && length == 0) return true;
  }
  return true;
}

}  // namespace cyborg
