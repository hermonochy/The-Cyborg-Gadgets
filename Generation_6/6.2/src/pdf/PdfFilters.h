#pragma once

#include <functional>
#include <memory>

#include "PdfValue.h"

namespace cyborg::pdf {

// One step of undoing what a stream was packed with. Data goes in as it is read and comes out as it is ready, so that
// no stream has to fit in memory.
class Filter {
 public:
  using Sink = std::function<bool(const uint8_t* data, size_t length)>;
  virtual ~Filter() = default;
  // False when nothing more is wanted or can be made sense of. What came out until then is still good.
  virtual bool write(const uint8_t* data, size_t length, const Sink& sink) = 0;
  virtual bool finish(const Sink&) { return true; }
};

// Null for the ones that are left to the picture decoders.
std::unique_ptr<Filter> makeFilter(std::string_view name);
// Undoes the prediction that may come on top of Flate and LZW. Null when there is none.
std::unique_ptr<Filter> makePredictor(int predictor, int colors, int bitsPerComponent, int columns);
std::unique_ptr<Filter> makeLzwFilter(bool changesEarly);

// Fax pages, as in most scanned documents. rows of zero means until the data ends.
struct FaxOptions {
  int k = 0;
  int columns = 1728, rows = 0;
  bool isByteAligned = false, isBlackOne = false;
};
// Gives one row after the other, eight pixels in each byte, with 1 for white unless isBlackOne.
bool decodeFax(const uint8_t* data, size_t length, const FaxOptions& options, const std::function<bool(const uint8_t* row)>& sink, size_t* used = nullptr);

}  // namespace cyborg::pdf
