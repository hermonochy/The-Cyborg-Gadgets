#pragma once

#include <memory>

#include "PdfColor.h"
#include "PdfFile.h"

namespace cyborg::pdf {

// A picture of the page, at about the size it is shown at. It covers the unit square, or the part of it given by the
// edges, with its first row on top.
struct Picture {
  int width = 0, height = 0;
  float left = 0, top = 0, right = 1, bottom = 1;
  HeapArray<uint16_t> pixels;  // RGB565; none for a stencil, which only lets the current colour through.
  HeapArray<uint8_t> alpha;    // None when it is solid.
  size_t bytes() const { return static_cast<size_t>(width) * static_cast<size_t>(height) * ((pixels ? 2 : 0) + (alpha ? 1 : 0)); }
};

struct PictureRequest {
  float width = 100, height = 100;                 // Pixels for the whole picture.
  float left = 0, top = 0, right = 1, bottom = 1;  // The part that is needed.
};

enum class PictureProblem : uint8_t { None, Unsupported, Damaged, NoMemory, Cancelled };

// data is what stands in the page for an inline picture; then dictionary is no stream.
std::shared_ptr<const Picture> readPicture(File& file, const Value& dictionary, const Value& resources, const PictureRequest& request, PictureProblem& problem, std::string_view data = {});

}  // namespace cyborg::pdf
