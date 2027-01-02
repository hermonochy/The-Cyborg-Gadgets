#pragma once

#include <memory>

#include "../../pdf/PdfOutline.h"
#include "../../pdf/PdfRenderer.h"

namespace cyborg {

// An open PDF file with everything that is kept to draw it. After it has been opened, only one job at a time works with
// it, on the task for deep work; the interface merely sets file.cancelled.
struct PdfDocument {
  explicit PdfDocument(std::unique_ptr<ByteSource> from) : file(std::move(from)), renderer(file) {}

  pdf::File file;
  pdf::Renderer renderer;
};

}  // namespace cyborg
