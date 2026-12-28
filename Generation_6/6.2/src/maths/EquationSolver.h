#pragma once

#include <string>
#include <vector>

#include "Expression.h"
#include "Polynomial.h"

namespace cyborg {

enum class SolutionKind : uint8_t { Error, None, Finite, Infinite };

struct EquationResult {
  SolutionKind kind = SolutionKind::Error;
  std::vector<RealValue> solutions;
  std::string method;  // How the answer was found, for example "Quadratic formula".
  std::string note;    // Limits of the answer, or the reason there is none.
};

// Solves one equation in x. Polynomial and rational equations are solved completely, exactly where possible.
// Anything else is searched numerically between low and high, which can miss solutions that lie very close together.
EquationResult solveEquation(const std::string& equation, AngleMode angles, double low = -10, double high = 10);

struct PairResult {
  SolutionKind kind = SolutionKind::Error;
  RealValue x;
  RealValue y;
  std::string note;
};

// Solves two linear equations in x and y exactly.
PairResult solvePair(const std::string& first, const std::string& second);

}  // namespace cyborg
