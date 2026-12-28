#include "Polynomial.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace cyborg {

namespace {

constexpr int highestPower = 12;
constexpr int64_t largestFactorable = 1000000000;
constexpr double rootTolerance = 1e-13;

bool allValid(const RationalForm::Terms& terms) {
  return std::all_of(terms.begin(), terms.end(), [](const auto& term) { return term.second.isValid(); });
}

RationalForm::Terms constantTerms(const Rational& value) {
  if (value.isZero()) return {};
  return {{{0, 0}, value}};
}

RationalForm::Terms addTerms(const RationalForm::Terms& a, const RationalForm::Terms& b, int sign) {
  RationalForm::Terms sum = a;
  for (const auto& [powers, coefficient] : b) {
    const auto existing = sum.find(powers);
    const Rational value = (existing == sum.end() ? Rational(0) : existing->second) + (sign < 0 ? -coefficient : coefficient);
    if (value.isZero()) {
      sum.erase(powers);
    } else {
      sum[powers] = value;
    }
  }
  return sum;
}

bool multiplyTerms(const RationalForm::Terms& a, const RationalForm::Terms& b, RationalForm::Terms& product) {
  product.clear();
  for (const auto& [powersA, coefficientA] : a) {
    for (const auto& [powersB, coefficientB] : b) {
      const std::pair<int, int> powers{powersA.first + powersB.first, powersA.second + powersB.second};
      if (powers.first + powers.second > highestPower) return false;
      product = addTerms(product, {{powers, coefficientA * coefficientB}}, 1);
    }
  }
  return allValid(product);
}

bool isConstant(const RationalForm::Terms& terms) { return terms.empty() || (terms.size() == 1 && terms.begin()->first == std::pair<int, int>{0, 0}); }

Rational constantOf(const RationalForm::Terms& terms) { return terms.empty() ? Rational(0) : terms.begin()->second; }

bool asConstant(const RationalForm& form, Rational& value) {
  if (!isConstant(form.numerator) || !isConstant(form.denominator)) return false;
  value = constantOf(form.numerator) / constantOf(form.denominator);
  return value.isValid();
}

int64_t wholeRoot(int64_t value) {
  if (value < 0) return -1;
  auto root = static_cast<int64_t>(std::llround(std::sqrt(static_cast<double>(value))));
  return root * root == value ? root : -1;
}

bool exactSquareRoot(const Rational& value, Rational& root) {
  const int64_t top = wholeRoot(value.numerator()), bottom = wholeRoot(value.denominator());
  if (top < 0 || bottom < 0) return false;
  root = Rational(top, bottom);
  return true;
}

bool raiseForm(const RationalForm& base, const Rational& exponent, RationalForm& result) {
  if (!exponent.isInteger()) {
    Rational constant, root;
    if (exponent == Rational(1, 2) && asConstant(base, constant) && exactSquareRoot(constant, root)) {
      result = {constantTerms(root), constantTerms(1)};
      return true;
    }
    return false;
  }
  const int64_t power = std::llabs(exponent.numerator());
  if (power > highestPower && !(isConstant(base.numerator) && isConstant(base.denominator))) return false;
  if (power > 200) return false;
  result = {constantTerms(1), constantTerms(1)};
  for (int64_t step = 0; step < power; ++step) {
    RationalForm next;
    if (!multiplyTerms(result.numerator, base.numerator, next.numerator) || !multiplyTerms(result.denominator, base.denominator, next.denominator)) {
      return false;
    }
    result = std::move(next);
  }
  if (exponent.sign() < 0) std::swap(result.numerator, result.denominator);
  return !result.denominator.empty();
}

int64_t greatestDivisorOf(int64_t a, int64_t b) {
  while (b != 0) {
    const int64_t remainder = a % b;
    a = b;
    b = remainder;
  }
  return std::llabs(a);
}

std::vector<int64_t> divisorsOf(int64_t value) {
  std::vector<int64_t> divisors;
  value = std::llabs(value);
  for (int64_t candidate = 1; candidate * candidate <= value; ++candidate) {
    if (value % candidate != 0) continue;
    divisors.push_back(candidate);
    if (candidate != value / candidate) divisors.push_back(value / candidate);
  }
  return divisors;
}

void insertRoot(std::vector<RealValue>& roots, RealValue root) {
  for (RealValue& existing : roots) {
    if (std::fabs(existing.value - root.value) > 1e-9 * std::max(1.0, std::fabs(root.value))) continue;
    if (root.isExact && !existing.isExact) existing = std::move(root);
    return;
  }
  roots.push_back(std::move(root));
}

// "(p ± q√r)/s" in lowest terms, with parts that are one or zero left out.
std::string surdText(int64_t p, int64_t q, int64_t r, int64_t s, char sign, bool imaginary) {
  const int64_t divisor = greatestDivisorOf(greatestDivisorOf(p, q), s);
  p /= divisor;
  q /= divisor;
  s /= divisor;
  if (s < 0) {
    p = -p;
    s = -s;
  }
  std::string root = r == 1 ? "" : "√" + std::to_string(r);
  if (imaginary) root += "i";
  std::string tail = (q == 1 && !root.empty() ? "" : std::to_string(q)) + root;
  const std::string signText = sign == '+' ? "+" : sign == '-' ? "-" : "±";
  std::string text;
  if (p == 0) {
    text = (sign == '+' ? "" : signText) + tail;
    return s == 1 ? text : text + "/" + std::to_string(s);
  }
  text = std::to_string(p) + " " + signText + " " + tail;
  return s == 1 ? text : "(" + text + ")/" + std::to_string(s);
}

void addQuadraticRoots(const Polynomial& integers, RootSet& result) {
  const int64_t a = integers.at(2).numerator(), b = integers.at(1).numerator(), c = integers.at(0).numerator();
  int64_t square, product, discriminant;
  const double approximateDiscriminant = static_cast<double>(b) * b - 4.0 * a * c;
  if (__builtin_mul_overflow(b, b, &square) || __builtin_mul_overflow(a, c, &product) || __builtin_mul_overflow(product, int64_t{4}, &product) ||
      __builtin_sub_overflow(square, product, &discriminant) || std::llabs(discriminant) > (int64_t{1} << 52)) {
    if (approximateDiscriminant < 0) return;
    // The sum of like signs avoids cancellation; the other root follows from their product.
    const double q = -0.5 * (b + (b >= 0 ? 1 : -1) * std::sqrt(approximateDiscriminant));
    insertRoot(result.roots, approximateValue(q / a));
    if (q != 0) insertRoot(result.roots, approximateValue(c / q));
    return;
  }
  // Write the discriminant as outside² × inside.
  int64_t outside = 1, inside = std::llabs(discriminant);
  for (int64_t factor = 2; factor * factor <= inside && factor < 2000000; ++factor) {
    while (inside % (factor * factor) == 0) {
      inside /= factor * factor;
      outside *= factor;
    }
  }
  if (discriminant < 0) {
    result.complexPair = surdText(-b, outside, inside, 2 * a, '*', true);
    return;
  }
  if (discriminant == 0 || inside == 1) {
    insertRoot(result.roots, exactValue(Rational(-b - outside * (discriminant == 0 ? 0 : 1), 2 * a)));
    insertRoot(result.roots, exactValue(Rational(-b + outside * (discriminant == 0 ? 0 : 1), 2 * a)));
    return;
  }
  const double root = std::sqrt(static_cast<double>(discriminant));
  // With a negative denominator the signs trade places when it is made positive.
  const char plus = a > 0 ? '+' : '-', minus = a > 0 ? '-' : '+';
  insertRoot(result.roots, {(-b + root) / (2.0 * a), surdText(-b, outside, inside, 2 * a, plus, false), true});
  insertRoot(result.roots, {(-b - root) / (2.0 * a), surdText(-b, outside, inside, 2 * a, minus, false), true});
}

// Between neighbouring turning points a polynomial crosses zero at most once, so bisection there finds every root.
std::vector<double> numericRoots(const Polynomial& polynomial) {
  const int degree = polynomial.degree();
  if (degree < 1) return {};
  if (degree == 1) return {-polynomial.at(0).toDouble() / polynomial.at(1).toDouble()};
  double bound = 0;
  for (int power = 0; power < degree; ++power) bound = std::max(bound, std::fabs(polynomial.at(power).toDouble() / polynomial.at(degree).toDouble()));
  bound += 1;

  std::vector<double> edges{-bound};
  for (const double turning : numericRoots(polynomial.derivative())) edges.push_back(turning);
  edges.push_back(bound);
  std::sort(edges.begin(), edges.end());

  std::vector<double> roots;
  const auto touchesZero = [&polynomial](double x) {
    double scale = 0, power = 1;
    for (int index = 0; index <= polynomial.degree(); ++index, power *= x) scale += std::fabs(polynomial.at(index).toDouble() * power);
    return std::fabs(polynomial.evaluate(x)) <= rootTolerance * 100 * scale;
  };
  for (size_t index = 0; index + 1 < edges.size(); ++index) {
    double low = edges[index], high = edges[index + 1];
    if (index > 0 && touchesZero(low)) {
      roots.push_back(low);
      continue;
    }
    if (index + 2 < edges.size() && touchesZero(high)) continue;
    const double signLow = polynomial.evaluate(low), signHigh = polynomial.evaluate(high);
    if ((signLow > 0) == (signHigh > 0)) continue;
    for (int step = 0; step < 200 && high - low > rootTolerance * std::max(1.0, std::fabs(low)); ++step) {
      const double middle = (low + high) / 2;
      ((polynomial.evaluate(middle) > 0) == (signLow > 0) ? low : high) = middle;
    }
    roots.push_back((low + high) / 2);
  }
  return roots;
}

}  // namespace

RealValue exactValue(const Rational& value) { return {value.toDouble(), value.toString(), true}; }

RealValue approximateValue(double value) { return {value, formatNumber(value, 10), false}; }

Polynomial::Polynomial(std::vector<Rational> terms) : coefficients(std::move(terms)) {
  while (!coefficients.empty() && coefficients.back().isZero()) coefficients.pop_back();
}

double Polynomial::evaluate(double x) const {
  double value = 0;
  for (int power = degree(); power >= 0; --power) value = value * x + coefficients[power].toDouble();
  return value;
}

Rational Polynomial::evaluate(const Rational& x) const {
  Rational value(0);
  for (int power = degree(); power >= 0; --power) value = value * x + coefficients[power];
  return value;
}

Polynomial Polynomial::derivative() const {
  std::vector<Rational> terms;
  for (int power = 1; power <= degree(); ++power) terms.push_back(coefficients[power] * Rational(power));
  return Polynomial(std::move(terms));
}

Polynomial Polynomial::withIntegerCoefficients() const {
  int64_t multiple = 1, shared = 0;
  for (const Rational& coefficient : coefficients) {
    const int64_t factor = coefficient.denominator() / greatestDivisorOf(multiple, coefficient.denominator());
    if (__builtin_mul_overflow(multiple, factor, &multiple)) return {};
  }
  std::vector<Rational> terms;
  for (const Rational& coefficient : coefficients) {
    const Rational scaled = coefficient * Rational(multiple);
    if (!scaled.isValid()) return {};
    shared = greatestDivisorOf(shared, scaled.numerator());
    terms.push_back(scaled);
  }
  for (Rational& term : terms) term = Rational(term.numerator() / shared);
  return Polynomial(std::move(terms));
}

Polynomial Polynomial::dividedByRoot(const Rational& root) const {
  std::vector<Rational> quotient(degree());
  Rational carry(0);
  for (int power = degree(); power > 0; --power) {
    carry = carry * root + coefficients[power];
    quotient[power - 1] = carry;
  }
  return Polynomial(std::move(quotient));
}

RootSet findRoots(const Polynomial& polynomial) {
  RootSet result;
  Polynomial remaining = polynomial.withIntegerCoefficients();
  bool isExact = !remaining.isZero();
  if (!isExact) remaining = polynomial;

  while (isExact && remaining.degree() > 0 && remaining.at(0).isZero()) {
    insertRoot(result.roots, exactValue(0));
    remaining = remaining.dividedByRoot(0);
  }
  // Rational root theorem: a root p/q in lowest terms has p dividing the constant term and q the leading one.
  bool searching = isExact;
  while (searching && remaining.degree() > 2) {
    searching = false;
    remaining = remaining.withIntegerCoefficients();
    const int64_t last = remaining.at(0).numerator(), first = remaining.at(remaining.degree()).numerator();
    if (std::llabs(last) > largestFactorable || std::llabs(first) > largestFactorable) break;
    for (const int64_t top : divisorsOf(last)) {
      for (const int64_t bottom : divisorsOf(first)) {
        for (const int sign : {1, -1}) {
          const Rational candidate(sign * top, bottom);
          if (searching || !remaining.evaluate(candidate).isZero()) continue;
          insertRoot(result.roots, exactValue(candidate));
          remaining = remaining.dividedByRoot(candidate);
          searching = true;
        }
        if (searching) break;
      }
      if (searching) break;
    }
  }
  if (isExact && remaining.degree() == 2) {
    addQuadraticRoots(remaining.withIntegerCoefficients(), result);
  } else if (isExact && remaining.degree() == 1) {
    insertRoot(result.roots, exactValue(-remaining.at(0) / remaining.at(1)));
  } else {
    for (const double root : numericRoots(remaining)) insertRoot(result.roots, approximateValue(root));
  }
  std::sort(result.roots.begin(), result.roots.end(), [](const RealValue& a, const RealValue& b) { return a.value < b.value; });
  return result;
}

bool toRationalForm(const Expression& expression, RationalForm& form) {
  if (!expression.isValid()) return false;
  std::vector<RationalForm> stack;
  for (const Instruction& instruction : expression.instructions()) {
    const auto pushConstant = [&stack](const Rational& value) { stack.push_back({constantTerms(value), constantTerms(1)}); };
    switch (instruction.operation) {
      case Operation::Number:
        if (!instruction.exact.isValid()) return false;
        pushConstant(instruction.exact);
        break;
      case Operation::VariableX:
        stack.push_back({{{{1, 0}, Rational(1)}}, constantTerms(1)});
        break;
      case Operation::VariableY:
        stack.push_back({{{{0, 1}, Rational(1)}}, constantTerms(1)});
        break;
      case Operation::Negate:
        stack.back().numerator = addTerms({}, stack.back().numerator, -1);
        break;
      case Operation::Percent: {
        RationalForm::Terms scaled;
        if (!multiplyTerms(stack.back().numerator, constantTerms(Rational(1, 100)), scaled)) return false;
        stack.back().numerator = std::move(scaled);
        break;
      }
      case Operation::Add:
      case Operation::Subtract: {
        const RationalForm b = std::move(stack.back());
        stack.pop_back();
        RationalForm& a = stack.back();
        const int sign = instruction.operation == Operation::Add ? 1 : -1;
        if (a.denominator == b.denominator) {
          a.numerator = addTerms(a.numerator, b.numerator, sign);
        } else {
          RationalForm::Terms left, right, shared;
          if (!multiplyTerms(a.numerator, b.denominator, left) || !multiplyTerms(b.numerator, a.denominator, right) ||
              !multiplyTerms(a.denominator, b.denominator, shared)) {
            return false;
          }
          a = {addTerms(left, right, sign), std::move(shared)};
        }
        break;
      }
      case Operation::Multiply:
      case Operation::Divide: {
        RationalForm b = std::move(stack.back());
        stack.pop_back();
        if (instruction.operation == Operation::Divide) std::swap(b.numerator, b.denominator);
        if (b.denominator.empty()) return false;
        RationalForm product;
        if (!multiplyTerms(stack.back().numerator, b.numerator, product.numerator) ||
            !multiplyTerms(stack.back().denominator, b.denominator, product.denominator)) {
          return false;
        }
        stack.back() = std::move(product);
        break;
      }
      case Operation::Power: {
        Rational exponent;
        if (!asConstant(stack.back(), exponent)) return false;
        stack.pop_back();
        RationalForm raised;
        if (!raiseForm(stack.back(), exponent, raised)) return false;
        stack.back() = std::move(raised);
        break;
      }
      case Operation::SquareRoot: {
        RationalForm raised;
        if (!raiseForm(stack.back(), Rational(1, 2), raised)) return false;
        stack.back() = std::move(raised);
        break;
      }
      default:
        return false;
    }
    if (!stack.empty() && (!allValid(stack.back().numerator) || !allValid(stack.back().denominator))) return false;
  }
  form = std::move(stack.front());
  return true;
}

bool toPolynomialInX(const RationalForm::Terms& terms, Polynomial& polynomial) {
  std::vector<Rational> coefficients;
  for (const auto& [powers, coefficient] : terms) {
    if (powers.second != 0) return false;
    if (static_cast<int>(coefficients.size()) <= powers.first) coefficients.resize(powers.first + 1);
    coefficients[powers.first] = coefficient;
  }
  polynomial = Polynomial(std::move(coefficients));
  return true;
}

}  // namespace cyborg
