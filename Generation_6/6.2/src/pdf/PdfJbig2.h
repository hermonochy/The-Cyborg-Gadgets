#pragma once

#include <atomic>
#include <functional>

#include "PdfValue.h"

namespace cyborg::pdf {

// JBIG2, which packs scanned pages by drawing each shape once. globals holds what several pictures share. Rows come with
// eight pixels in each byte, 1 for black. False when nothing could be made of it.
bool decodeJbig2(const Bytes& globals, const Bytes& data, int width, int height, const std::atomic<bool>& cancelled, const std::function<bool(const uint8_t* row)>& sink);

}  // namespace cyborg::pdf
