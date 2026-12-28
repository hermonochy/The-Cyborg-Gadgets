#pragma once

#include <string>

namespace cyborg {

inline constexpr int smallestBase = 2;
inline constexpr int largestBase = 36;

struct BaseConversion {
  bool isValid = false;
  bool isRounded = false;  // The fraction does not end in the target base and was cut off.
  std::string text;        // Upper case, or the reason it is not valid.
};

// Converts whole numbers of any size exactly, and fractions to maximumFractionDigits places.
BaseConversion convertBase(const std::string& number, int fromBase, int toBase, int maximumFractionDigits = 16);

}  // namespace cyborg
