#include "EquationSolver.h"

#include <algorithm>
#include <cmath>

#include "../core/Rtos.h"

namespace cyborg {

namespace {

constexpr int samples = 4000;
constexpr size_t maximumSolutions = 60;

struct Sides {
  Expression difference;  // left - (right)
  std::string error;
};

Sides splitEquation(const std::string& equation) {
  Sides sides;
  const size_t equals = equation.find('=');
  if (equals == std::string::npos || equation.find('=', equals + 1) != std::string::npos) {
    sides.error = "Write one equation with a single = sign";
    return sides;
  }
  const std::string left = equation.substr(0, equals), right = equation.substr(equals + 1);
  for (const std::string* side : {&left, &right}) {
    const Expression parsed = Expression::parse(*side);
    if (!parsed.isValid()) {
      sides.error = std::string(describe(parsed.error())) + (side == &left ? " on the left" : " on the right");
      return sides;
    }
  }
  sides.difference = Expression::parse("(" + left + ")-(" + right + ")");
  if (!sides.difference.isValid()) sides.error = describe(sides.difference.error());
  return sides;
}

EquationResult solveRational(const Polynomial& numerator, const Polynomial& denominator) {
  EquationResult result;
  const bool hasDenominator = denominator.degree() > 0;
  if (numerator.isZero()) {
    result.kind = SolutionKind::Infinite;
    result.method = "Identity";
    result.note = hasDenominator ? "True for every x that does not divide by zero" : "True for every value of x";
    return result;
  }
  if (numerator.degree() == 0) {
    result.kind = SolutionKind::None;
    result.method = "Contradiction";
    result.note = "No value of x can make this true";
    return result;
  }
  RootSet found = findRoots(numerator);
  if (hasDenominator) {
    const RootSet excluded = findRoots(denominator);
    found.roots.erase(std::remove_if(found.roots.begin(), found.roots.end(),
                                     [&excluded](const RealValue& root) {
                                       return std::any_of(excluded.roots.begin(), excluded.roots.end(), [&root](const RealValue& pole) {
                                         return std::fabs(pole.value - root.value) <= 1e-9 * std::max(1.0, std::fabs(root.value));
                                       });
                                     }),
                      found.roots.end());
  }
  result.solutions = std::move(found.roots);
  result.kind = result.solutions.empty() ? SolutionKind::None : SolutionKind::Finite;
  const bool allExact = std::all_of(result.solutions.begin(), result.solutions.end(), [](const RealValue& value) { return value.isExact; });
  switch (numerator.degree()) {
    case 1:
      result.method = "Linear equation";
      break;
    case 2:
      result.method = "Quadratic formula";
      break;
    default:
      result.method = allExact ? "Factored polynomial" : "Polynomial, solved numerically";
      break;
  }
  if (result.solutions.empty()) {
    result.note = found.complexPair.empty() ? "No real solutions" : "No real solutions. Complex: x = " + found.complexPair;
  }
  return result;
}

// Narrows a sign change to the limit of double precision.
double bisect(const Expression& function, AngleMode angles, double low, double high, double valueLow) {
  for (int step = 0; step < 100; ++step) {
    const double middle = (low + high) / 2;
    if (middle == low || middle == high) break;
    const Evaluation value = function.evaluate({middle}, angles);
    if (!value) return std::nan("");
    if (value.value == 0) return middle;
    if ((value.value > 0) == (valueLow > 0)) {
      low = middle;
    } else {
      high = middle;
    }
  }
  return (low + high) / 2;
}

// Golden-section search for a point where |f| touches zero without crossing it.
double touchingPoint(const Expression& function, AngleMode angles, double low, double high) {
  constexpr double ratio = 0.6180339887498949;
  const auto size = [&](double x) {
    const Evaluation value = function.evaluate({x}, angles);
    return value ? std::fabs(value.value) : HUGE_VAL;
  };
  double left = high - ratio * (high - low), right = low + ratio * (high - low);
  double sizeLeft = size(left), sizeRight = size(right);
  for (int step = 0; step < 80; ++step) {
    if (sizeLeft < sizeRight) {
      high = right;
      right = left;
      sizeRight = sizeLeft;
      left = high - ratio * (high - low);
      sizeLeft = size(left);
    } else {
      low = left;
      left = right;
      sizeLeft = sizeRight;
      right = low + ratio * (high - low);
      sizeRight = size(right);
    }
  }
  return (low + high) / 2;
}

EquationResult searchNumerically(const Expression& function, AngleMode angles, double low, double high) {
  EquationResult result;
  result.method = "Numerical search";
  const double step = (high - low) / samples;
  std::vector<Evaluation> values(samples + 1);
  double typical = 0;
  int defined = 0, zeros = 0;
  for (int index = 0; index <= samples; ++index) {
    breathe();
    values[index] = function.evaluate({low + index * step}, angles);
    if (!values[index]) continue;
    ++defined;
    zeros += std::fabs(values[index].value) < 1e-13;
    typical += std::min(std::fabs(values[index].value), 1e6);
  }
  if (defined == 0) {
    result.note = "The equation is not defined anywhere in this range";
    return result;
  }
  typical /= defined;
  if (zeros > defined * 9 / 10) {
    result.kind = SolutionKind::Infinite;
    result.note = "True throughout the range that was searched";
    return result;
  }
  const double tolerance = 1e-9 * std::max(typical, 1e-3);
  const auto add = [&](double x) {
    if (std::isnan(x) || result.solutions.size() >= maximumSolutions) return;
    const Evaluation value = function.evaluate({x}, angles);
    // At a pole the sign changes too, but the value there is enormous rather than tiny.
    if (!value || std::fabs(value.value) > std::max(tolerance, 1e-6 * std::max(1.0, typical))) return;
    const double nearest = std::round(x * 1e9) / 1e9;
    if (!result.solutions.empty() && std::fabs(result.solutions.back().value - x) < step / 100) return;
    result.solutions.push_back(approximateValue(std::fabs(nearest - x) < 1e-12 ? nearest : x));
  };
  for (int index = 0; index < samples; ++index) {
    breathe();
    const Evaluation &here = values[index], &next = values[index + 1];
    const double x = low + index * step;
    if (!here) continue;
    if (std::fabs(here.value) < 1e-14) {
      add(x);
      continue;
    }
    if (next && std::fabs(next.value) >= 1e-14 && (here.value > 0) != (next.value > 0)) {
      add(bisect(function, angles, x, x + step, here.value));
      continue;
    }
    if (index == 0 || !values[index - 1] || !next) continue;
    const double before = std::fabs(values[index - 1].value), middle = std::fabs(here.value), after = std::fabs(next.value);
    if (middle < before && middle <= after && (values[index - 1].value > 0) == (here.value > 0)) {
      const double x0 = touchingPoint(function, angles, x - step, x + step);
      const Evaluation value = function.evaluate({x0}, angles);
      if (value && std::fabs(value.value) < tolerance) add(x0);
    }
  }
  if (values[samples] && std::fabs(values[samples].value) < 1e-14) add(high);

  result.kind = result.solutions.empty() ? SolutionKind::None : SolutionKind::Finite;
  const std::string range = formatNumber(low, 6) + " to " + formatNumber(high, 6);
  result.note = result.solutions.empty() ? "Nothing found from " + range + ". There may be solutions outside it."
                                         : "Searched from " + range + " only";
  return result;
}

}  // namespace

EquationResult solveEquation(const std::string& equation, AngleMode angles, double low, double high) {
  EquationResult result;
  const Sides sides = splitEquation(equation);
  if (!sides.error.empty()) {
    result.note = sides.error;
    return result;
  }
  if (sides.difference.usesY()) {
    result.note = "Use only x here, or solve a pair of equations";
    return result;
  }
  RationalForm form;
  Polynomial numerator, denominator;
  if (toRationalForm(sides.difference, form) && toPolynomialInX(form.numerator, numerator) && toPolynomialInX(form.denominator, denominator)) {
    return solveRational(numerator, denominator);
  }
  if (!(low < high) || !std::isfinite(high - low)) {
    result.note = "The range must run from a smaller to a larger number";
    return result;
  }
  return searchNumerically(sides.difference, angles, low, high);
}

PairResult solvePair(const std::string& first, const std::string& second) {
  PairResult result;
  Rational a[2], b[2], c[2];
  int index = 0;
  for (const std::string* equation : {&first, &second}) {
    const std::string which = index == 0 ? "First equation: " : "Second equation: ";
    const Sides sides = splitEquation(*equation);
    if (!sides.error.empty()) {
      result.note = which + sides.error;
      return result;
    }
    RationalForm form;
    if (!toRationalForm(sides.difference, form)) {
      result.note = which + "only linear equations with plain numbers can be solved";
      return result;
    }
    const bool isLinear = std::all_of(form.numerator.begin(), form.numerator.end(), [](const auto& term) { return term.first.first + term.first.second <= 1; }) &&
                          form.denominator.size() == 1 && form.denominator.begin()->first == std::pair<int, int>{0, 0};
    if (!isLinear) {
      result.note = which + "x and y must appear on their own, without powers or products";
      return result;
    }
    const auto coefficient = [&form](int x, int y) {
      const auto term = form.numerator.find({x, y});
      return term == form.numerator.end() ? Rational(0) : term->second;
    };
    a[index] = coefficient(1, 0);
    b[index] = coefficient(0, 1);
    c[index] = -coefficient(0, 0);
    ++index;
  }
  const Rational determinant = a[0] * b[1] - a[1] * b[0];
  const Rational xTop = c[0] * b[1] - c[1] * b[0], yTop = a[0] * c[1] - a[1] * c[0];
  if (!determinant.isValid() || !xTop.isValid() || !yTop.isValid()) {
    result.note = "The numbers are too large to solve exactly";
    return result;
  }
  if (!determinant.isZero()) {
    result.kind = SolutionKind::Finite;
    result.x = exactValue(xTop / determinant);
    result.y = exactValue(yTop / determinant);
    return result;
  }
  // An equation that says 0 = 5 rules out everything; the determinant alone does not notice it.
  const auto isImpossible = [&](int row) { return a[row].isZero() && b[row].isZero() && !c[row].isZero(); };
  if (!xTop.isZero() || !yTop.isZero() || isImpossible(0) || isImpossible(1)) {
    result.kind = SolutionKind::None;
    result.note = isImpossible(0) || isImpossible(1) ? "One of the equations can never be true" : "The lines are parallel and never meet";
  } else {
    result.kind = SolutionKind::Infinite;
    result.note = "Both equations describe the same line, so every point on it is a solution";
  }
  return result;
}

}  // namespace cyborg
