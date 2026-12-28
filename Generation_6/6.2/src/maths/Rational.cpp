#include "Rational.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace cyborg {

namespace {

int64_t greatestCommonDivisor(int64_t a, int64_t b) {
  while (b != 0) {
    const int64_t remainder = a % b;
    a = b;
    b = remainder;
  }
  return a < 0 ? -a : a;
}

}  // namespace

Rational Rational::invalid() {
  Rational value;
  value.bottom = 0;
  return value;
}

Rational Rational::make(int64_t numerator, int64_t denominator) {
  if (denominator == 0 || numerator == std::numeric_limits<int64_t>::min() || denominator == std::numeric_limits<int64_t>::min()) return invalid();
  const int64_t divisor = numerator == 0 ? denominator : greatestCommonDivisor(numerator, denominator);
  Rational value;
  value.top = numerator / divisor;
  value.bottom = denominator / divisor;
  if (value.bottom < 0) {
    value.top = -value.top;
    value.bottom = -value.bottom;
  }
  return value;
}

Rational Rational::operator-() const { return isValid() ? make(-top, bottom) : invalid(); }

Rational operator+(const Rational& a, const Rational& b) {
  if (!a.isValid() || !b.isValid()) return Rational::invalid();
  const int64_t shared = greatestCommonDivisor(a.bottom, b.bottom);
  int64_t left, right, sum, denominator;
  if (__builtin_mul_overflow(a.top, b.bottom / shared, &left) || __builtin_mul_overflow(b.top, a.bottom / shared, &right) ||
      __builtin_add_overflow(left, right, &sum) || __builtin_mul_overflow(a.bottom, b.bottom / shared, &denominator)) {
    return Rational::invalid();
  }
  return Rational::make(sum, denominator);
}

Rational operator-(const Rational& a, const Rational& b) { return a + -b; }

Rational operator*(const Rational& a, const Rational& b) {
  if (!a.isValid() || !b.isValid()) return Rational::invalid();
  if (a.top == 0 || b.top == 0) return Rational(0);
  // Cancelling first keeps the products as small as they can be.
  const int64_t first = greatestCommonDivisor(a.top, b.bottom), second = greatestCommonDivisor(b.top, a.bottom);
  int64_t numerator, denominator;
  if (__builtin_mul_overflow(a.top / first, b.top / second, &numerator) ||
      __builtin_mul_overflow(a.bottom / second, b.bottom / first, &denominator)) {
    return Rational::invalid();
  }
  return Rational::make(numerator, denominator);
}

Rational operator/(const Rational& a, const Rational& b) {
  if (!a.isValid() || !b.isValid() || b.top == 0) return Rational::invalid();
  return a * Rational::make(b.bottom, b.top);
}

std::string Rational::toString() const {
  if (!isValid()) return "?";
  return isInteger() ? std::to_string(top) : std::to_string(top) + "/" + std::to_string(bottom);
}

Rational Rational::fromDecimal(const std::string& text) {
  Rational value(0);
  int exponent = 0;
  size_t index = 0;
  bool afterPoint = false;
  for (; index < text.size(); ++index) {
    const char c = text[index];
    if (c == '.') {
      afterPoint = true;
    } else if (std::isdigit(static_cast<unsigned char>(c))) {
      value = value * Rational(10) + Rational(c - '0');
      if (afterPoint) --exponent;
    } else {
      break;
    }
  }
  if (index < text.size() && (text[index] == 'e' || text[index] == 'E')) exponent += std::atoi(text.c_str() + index + 1);
  for (; exponent > 0 && value.isValid(); --exponent) value = value * Rational(10);
  for (; exponent < 0 && value.isValid(); ++exponent) value = value / Rational(10);
  return value;
}

Rational approximateFraction(double value, int64_t largestDenominator) {
  if (!std::isfinite(value) || std::fabs(value) > 1e12) return Rational::invalid();
  // Continued fraction expansion.
  double remainder = std::fabs(value);
  int64_t previousTop = 1, previousBottom = 0;
  int64_t top = static_cast<int64_t>(std::floor(remainder)), bottom = 1;
  for (int step = 0; step < 24; ++step) {
    if (std::fabs(static_cast<double>(top) / bottom - std::fabs(value)) <= std::fabs(value) * 1e-14) return Rational(value < 0 ? -top : top, bottom);
    const double fraction = remainder - std::floor(remainder);
    if (fraction < 1e-12) break;
    remainder = 1.0 / fraction;
    const auto whole = static_cast<int64_t>(std::floor(remainder));
    const int64_t nextTop = whole * top + previousTop, nextBottom = whole * bottom + previousBottom;
    if (nextBottom > largestDenominator || nextBottom <= 0) break;
    previousTop = top;
    previousBottom = bottom;
    top = nextTop;
    bottom = nextBottom;
  }
  return Rational::invalid();
}

}  // namespace cyborg
