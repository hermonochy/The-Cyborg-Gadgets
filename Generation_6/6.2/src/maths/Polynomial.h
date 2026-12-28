#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "Expression.h"
#include "Rational.h"

namespace cyborg {

// A polynomial in one variable with exact coefficients, lowest power first.
class Polynomial {
 public:
  Polynomial() = default;
  explicit Polynomial(std::vector<Rational> terms);

  int degree() const { return static_cast<int>(coefficients.size()) - 1; }  // -1 for zero.
  bool isZero() const { return coefficients.empty(); }
  Rational at(int power) const { return power <= degree() ? coefficients[power] : Rational(0); }
  double evaluate(double x) const;
  Rational evaluate(const Rational& x) const;
  Polynomial derivative() const;
  Polynomial withIntegerCoefficients() const;          // Same roots; empty if the numbers grow too large.
  Polynomial dividedByRoot(const Rational& root) const;  // Requires that root is one.

 private:
  std::vector<Rational> coefficients;
};

// A real number that may be known exactly.
struct RealValue {
  double value = 0;
  std::string text;      // "3/4", "1 + √2", or a rounded decimal.
  bool isExact = false;
};

struct RootSet {
  std::vector<RealValue> roots;  // Distinct real roots in ascending order.
  std::string complexPair;       // Set for a quadratic without real roots, for example "-1 ± 2i".
};

// Finds every real root. Rational and quadratic parts are exact; what remains is found numerically by locating
// the turning points first, which cannot miss a root the way sampling can.
RootSet findRoots(const Polynomial& polynomial);

// A quotient of polynomials in x and y, produced by running an Expression on symbols instead of numbers.
struct RationalForm {
  using Terms = std::map<std::pair<int, int>, Rational>;  // (power of x, power of y) to coefficient
  Terms numerator;
  Terms denominator;
};

// False when the expression is not such a quotient or its numbers do not fit in exact fractions.
bool toRationalForm(const Expression& expression, RationalForm& form);
bool toPolynomialInX(const RationalForm::Terms& terms, Polynomial& polynomial);

RealValue exactValue(const Rational& value);
RealValue approximateValue(double value);

}  // namespace cyborg
