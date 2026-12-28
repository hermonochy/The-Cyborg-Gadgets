#pragma once

#include <string>
#include <vector>

#include "Polynomial.h"

namespace cyborg {

struct Interval {
  RealValue low;
  RealValue high;
  bool lowIsOpenEnded = false;   // Extends to minus infinity.
  bool highIsOpenEnded = false;  // Extends to infinity.
  bool includesLow = false;
  bool includesHigh = false;
  bool isPoint() const { return !lowIsOpenEnded && !highIsOpenEnded && low.value == high.value; }
};

struct InequalityResult {
  bool isSolved = false;
  std::string error;
  std::vector<Interval> intervals;  // In ascending order and separate from each other.
  bool isExact = true;              // False when a boundary had to be rounded.
  std::string notation;             // "(−∞, 2] ∪ (3, ∞)"
};

// Solves inequalities in x built from polynomials and their quotients: "x^2 < 4", "-3 < 2x+1 <= 7", "x < 1 or x >= 5".
// "and" binds more tightly than "or".
InequalityResult solveInequality(const std::string& text);

}  // namespace cyborg
