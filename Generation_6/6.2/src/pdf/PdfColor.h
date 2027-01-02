#pragma once

#include <memory>

#include "PdfFile.h"

namespace cyborg::pdf {

// A calculation described in the file: a table, a curve, several of them in a row, or a little program.
class Function {
 public:
  static constexpr int mostValues = 32;
  virtual ~Function() = default;
  virtual void run(const float* in, float* out) const = 0;  // out has room for mostValues.
  int inputs = 1, outputs = 1;

  // Null when it cannot be understood. Several functions with one result each may stand in an array.
  static std::shared_ptr<const Function> read(File& file, const Value& value, int depth = 0);
};

// Turns the numbers of a page into colours of the screen.
class ColorSpace {
 public:
  enum class Kind : uint8_t { Gray, Rgb, Cmyk, Lab, Indexed, Separation, Pattern };
  Kind kind = Kind::Gray;
  int components = 1;

  uint32_t color(const float* values) const;                 // 0xRRGGBB
  // For pictures: how samples between 0 and 1 are spread over the values, unless the picture says otherwise.
  void usualRange(int component, int bits, float& least, float& most) const;
  void start(float* values) const;                           // The colour before any has been chosen.

  static std::shared_ptr<const ColorSpace> read(File& file, const Value& value, const Value& resources, int depth = 0);
  static std::shared_ptr<const ColorSpace> device(Kind kind);
  const std::shared_ptr<const ColorSpace>& below() const { return base; }

 private:
  std::shared_ptr<const ColorSpace> base;                    // Of Indexed, Separation and Pattern.
  std::shared_ptr<const Function> tint;
  LargeVector<uint32_t> palette;
  float white[3] = {0.9505f, 1, 1.089f};
  float range[4] = {-100, 100, -100, 100};
  bool paintsNothing = false;
  float exponent = 1;                                        // For red, green and blue in light rather than in brightness.
};

}  // namespace cyborg::pdf
