#pragma once

#include <cstdint>
#include <string>

namespace cyborg {

// An exact fraction in lowest terms. An operation that does not fit in 64 bits gives an invalid value,
// which stays invalid through further arithmetic.
class Rational {
 public:
  Rational() = default;
  Rational(int64_t whole) : top(whole) {}
  Rational(int64_t numerator, int64_t denominator) : Rational(make(numerator, denominator)) {}

  static Rational invalid();
  static Rational fromDecimal(const std::string& text);  // "12.5", "1.2e-3"

  bool isValid() const { return bottom != 0; }
  bool isZero() const { return isValid() && top == 0; }
  bool isInteger() const { return bottom == 1; }
  int sign() const { return top > 0 ? 1 : top < 0 ? -1 : 0; }
  int64_t numerator() const { return top; }
  int64_t denominator() const { return bottom; }
  double toDouble() const { return static_cast<double>(top) / static_cast<double>(bottom); }
  std::string toString() const;  // "-3/4"

  Rational operator-() const;
  friend Rational operator+(const Rational& a, const Rational& b);
  friend Rational operator-(const Rational& a, const Rational& b);
  friend Rational operator*(const Rational& a, const Rational& b);
  friend Rational operator/(const Rational& a, const Rational& b);
  friend bool operator==(const Rational& a, const Rational& b) { return a.isValid() && b.isValid() && a.top == b.top && a.bottom == b.bottom; }
  friend bool operator!=(const Rational& a, const Rational& b) { return !(a == b); }

 private:
  static Rational make(int64_t numerator, int64_t denominator);

  int64_t top = 0;
  int64_t bottom = 1;  // Zero marks an invalid value.
};

// The closest fraction with a denominator up to the limit, or an invalid value if none is within rounding error.
Rational approximateFraction(double value, int64_t largestDenominator = 100000);

}  // namespace cyborg
