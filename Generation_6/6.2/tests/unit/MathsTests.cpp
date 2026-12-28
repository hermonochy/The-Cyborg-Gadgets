#include <algorithm>
#include <map>
#include <set>

#include "../../src/maths/BaseConverter.h"
#include "../../src/maths/EquationSolver.h"
#include "../../src/maths/InequalitySolver.h"
#include "../../src/maths/RandomGenerator.h"
#include "../../src/maths/UnitConverter.h"
#include "Check.h"

using namespace cyborg;

static double value(const std::string& text, AngleMode angles = AngleMode::Radians, double x = 0, double answer = 0) {
  const Evaluation result = Expression::parse(text).evaluate({x, 0, answer}, angles);
  return result ? result.value : NAN;
}
static std::string errorOf(const std::string& text, AngleMode angles = AngleMode::Radians) {
  return describe(Expression::parse(text).evaluate({}, angles).error);
}

TEST(arithmeticAndPrecedence) {
  NEAR(value("1+2*3"), 7, 0);
  NEAR(value("(1+2)*3"), 9, 0);
  NEAR(value("2^3^2"), 512, 0);
  NEAR(value("-2^2"), -4, 0);
  NEAR(value("(-2)^2"), 4, 0);
  NEAR(value("2^-1"), 0.5, 0);
  NEAR(value("10-4-3"), 3, 0);
  NEAR(value("100/10/2"), 5, 0);
  NEAR(value("3--2"), 5, 0);
  NEAR(value("2*-3"), -6, 0);
  NEAR(value("1.5E3+2e-1"), 1500.2, 1e-12);
  NEAR(value("50%"), 0.5, 0);
  NEAR(value("200*15%"), 30, 1e-12);
  NEAR(value("5!"), 120, 0);
  NEAR(value("3!!"), 720, 0);
  NEAR(value("-3!"), -6, 0);
  NEAR(value(".5+5."), 5.5, 0);
}

TEST(impliedMultiplication) {
  NEAR(value("2(3+4)"), 14, 0);
  NEAR(value("2pi"), 6.283185307179586, 1e-15);
  NEAR(value("3x^2", AngleMode::Radians, 2), 12, 0);
  NEAR(value("(1+1)(2+2)"), 8, 0);
  NEAR(value("2sin(pi/2)"), 2, 0);
  NEAR(value("2e"), 5.43656365691809, 1e-13);
  NEAR(value("2e3"), 2000, 0);
  NEAR(value("x(x+1)", AngleMode::Radians, 3), 12, 0);
  NEAR(value("2|x-5|", AngleMode::Radians, 3), 4, 0);
  NEAR(value("√9+√(16)"), 7, 0);
  NEAR(value("2√9"), 6, 0);
  NEAR(value("5×6÷3−1"), 9, 0);
  NEAR(value("3²+2π", AngleMode::Radians), 9 + 6.283185307179586, 1e-14);
  NEAR(value("2ans", AngleMode::Radians, 0, 21), 42, 0);
}

TEST(functionsAndAngles) {
  NEAR(value("sin(30)", AngleMode::Degrees), 0.5, 0);
  NEAR(value("sin(180)", AngleMode::Degrees), 0, 0);
  NEAR(value("cos(60)", AngleMode::Degrees), 0.5, 0);
  NEAR(value("cos(90)", AngleMode::Degrees), 0, 0);
  NEAR(value("tan(45)", AngleMode::Degrees), 1, 1e-15);
  NEAR(value("sin(-30)", AngleMode::Degrees), -0.5, 0);
  NEAR(value("sin(390)", AngleMode::Degrees), 0.5, 0);
  NEAR(value("asin(1)", AngleMode::Degrees), 90, 1e-12);
  NEAR(value("sin(pi)"), 0, 0);
  NEAR(value("cos(pi/2)"), 0, 0);
  NEAR(value("ln(e)"), 1, 0);
  NEAR(value("log(1000)"), 3, 1e-15);
  NEAR(value("log(8,2)"), 3, 1e-14);
  NEAR(value("log2(1024)"), 10, 0);
  NEAR(value("root(27,3)"), 3, 1e-14);
  NEAR(value("root(-27,3)"), -3, 1e-14);
  NEAR(value("(-8)^(1/3)"), -2, 1e-14);
  NEAR(value("cbrt(-8)"), -2, 0);
  NEAR(value("nCr(5,2)"), 10, 0);
  NEAR(value("nCr(52,5)"), 2598960, 0);
  NEAR(value("nPr(5,2)"), 20, 0);
  NEAR(value("mod(-7,3)"), 2, 0);
  NEAR(value("gcd(84,36)"), 12, 0);
  NEAR(value("lcm(4,6)"), 12, 0);
  NEAR(value("asinh(sinh(1.5))"), 1.5, 1e-14);
  NEAR(value("max(3,7)-min(3,7)"), 4, 0);
  NEAR(value("floor(-2.5)+ceil(2.1)"), 0, 0);
}

TEST(errorMessages) {
  EQUAL(errorOf("1/0"), "Cannot divide by zero");
  EQUAL(errorOf("0^-1"), "Cannot divide by zero");
  EQUAL(errorOf("sqrt(-1)"), "Not defined for this value");
  EQUAL(errorOf("ln(0)"), "Not defined for this value");
  EQUAL(errorOf("tan(90)", AngleMode::Degrees), "Not defined for this value");
  EQUAL(errorOf("tan(pi/2)"), "Not defined for this value");
  EQUAL(errorOf("asin(2)"), "Not defined for this value");
  EQUAL(errorOf("2.5!"), "Not defined for this value");
  EQUAL(errorOf("171!"), "Result is too large");
  EQUAL(errorOf("10^400"), "Result is too large");
  EQUAL(errorOf("1+"), "Something is missing");
  EQUAL(errorOf("1+*2"), "Unexpected symbol");
  EQUAL(errorOf("foo(2)"), "Unknown name");
  EQUAL(errorOf("(1+2))"), "Missing bracket");
  EQUAL(errorOf("log(1,2,3)"), "Wrong number of values");
  EQUAL(errorOf(""), "Enter an expression");
  EQUAL(errorOf("1.2.3"), "Unexpected symbol");
  EQUAL(Expression::parse("√9+√)").errorPosition(), 8u);
  NEAR(value("(1+2"), 3, 0);
  EQUAL(errorOf(std::string(500, '(') + "1"), "Too long");
  EQUAL(errorOf(std::string(3000, '-') + "1"), "Too long");
}

TEST(numberFormatting) {
  EQUAL(formatNumber(0.1 + 0.2), "0.3");
  EQUAL(formatNumber(1e20), "1E20");
  EQUAL(formatNumber(1.5e-9), "1.5E-9");
  EQUAL(formatNumber(-0.0), "0");
  EQUAL(approximateFraction(0.75).toString(), "3/4");
  EQUAL(approximateFraction(1.0 / 3 + 1.0 / 6).toString(), "1/2");
  EQUAL(approximateFraction(-2.2).toString(), "-11/5");
  CHECK(!approximateFraction(3.14159265358979).isValid());
  EQUAL(Rational::fromDecimal("1.25e-1").toString(), "1/8");
  CHECK(!(Rational(INT64_MAX) * Rational(2)).isValid());
  CHECK(!(Rational(INT64_MAX) + Rational(1)).isValid());
}

static std::string solutionsOf(const std::string& equation, AngleMode angles = AngleMode::Radians, double low = -10, double high = 10) {
  const EquationResult result = solveEquation(equation, angles, low, high);
  switch (result.kind) {
    case SolutionKind::Error:
      return "error: " + result.note;
    case SolutionKind::None:
      return "none: " + result.note;
    case SolutionKind::Infinite:
      return "all";
    case SolutionKind::Finite:
      break;
  }
  std::string text;
  for (const RealValue& root : result.solutions) text += (text.empty() ? "" : "; ") + std::string(root.isExact ? "" : "~") + root.text;
  return text;
}

TEST(exactEquations) {
  EQUAL(solutionsOf("2x+3=7"), "2");
  EQUAL(solutionsOf("3x=2"), "2/3");
  EQUAL(solutionsOf("0.5x+0.25=1"), "3/2");
  EQUAL(solutionsOf("x^2-5x+6=0"), "2; 3");
  EQUAL(solutionsOf("x^2=2"), "-√2; √2");
  EQUAL(solutionsOf("x^2-2x-1=0"), "1 - √2; 1 + √2");
  EQUAL(solutionsOf("3x^2+2x-4=0"), "(-1 - √13)/3; (-1 + √13)/3");
  EQUAL(solutionsOf("-x^2+x+1=0"), "(1 - √5)/2; (1 + √5)/2");
  EQUAL(solutionsOf("4x^2=8"), "-√2; √2");
  EQUAL(solutionsOf("x^2=1/8"), "-√2/4; √2/4");
  EQUAL(solutionsOf("(x-3)^2=0"), "3");
  EQUAL(solutionsOf("x^2+1=0"), "none: No real solutions. Complex: x = ±i");
  EQUAL(solutionsOf("x^2+2x+5=0"), "none: No real solutions. Complex: x = -1 ± 2i");
  EQUAL(solutionsOf("x^3-6x^2+11x-6=0"), "1; 2; 3");
  EQUAL(solutionsOf("x^3-2x=0"), "-√2; 0; √2");
  EQUAL(solutionsOf("2x^3-3x^2-3x+2=0"), "-1; 1/2; 2");
  EQUAL(solutionsOf("x^3-x-1=0"), "~1.324717957");
  EQUAL(solutionsOf("x^4-10x^2+1=0"), "~-3.14626437; ~-0.3178372452; ~0.3178372452; ~3.14626437");
  EQUAL(solutionsOf("1/x=4"), "1/4");
  EQUAL(solutionsOf("(x^2-1)/(x-1)=0"), "-1");
  EQUAL(solutionsOf("(x^2-1)/(x-1)=2"), "none: No real solutions");
  EQUAL(solutionsOf("2(x+1)=2x+2"), "all");
  EQUAL(solutionsOf("x+1=x+2"), "none: No value of x can make this true");
  EQUAL(solutionsOf("x^2=0"), "0");
  EQUAL(solutionsOf("sqrt(16)x=8"), "2");
}

TEST(numericalEquations) {
  EQUAL(solutionsOf("cos(x)=x"), "~0.7390851332");
  EQUAL(solutionsOf("sin(x)=0.5", AngleMode::Degrees, 0, 360), "~30; ~150");
  EQUAL(solutionsOf("e^x=2"), "~0.6931471806");
  EQUAL(solutionsOf("ln(x)=1"), "~2.718281828");
  EQUAL(solutionsOf("tan(x)=0", AngleMode::Degrees, -100, 100), "~0");
  EQUAL(solutionsOf("abs(x)=0"), "~0");
  EQUAL(solutionsOf("sin(x)^2=0", AngleMode::Radians, 1, 5), "~3.141592654");
  EQUAL(solutionsOf("e^x=-1").substr(0, 12), "none: Nothin");
  EQUAL(solutionsOf("sin(x)^2+cos(x)^2=1"), "all");
  EQUAL(solutionsOf("x+1"), "error: Write one equation with a single = sign");
  EQUAL(solutionsOf("x+=3"), "error: Something is missing on the left");
}

TEST(simultaneousEquations) {
  const auto solve = [](const char* a, const char* b) {
    const PairResult result = solvePair(a, b);
    return result.kind == SolutionKind::Finite ? result.x.text + ", " + result.y.text : result.note;
  };
  EQUAL(solve("x+y=5", "x-y=1"), "3, 2");
  EQUAL(solve("2x+3y=7", "4x-y=1"), "5/7, 13/7");
  EQUAL(solve("y=2x+1", "y=-x+4"), "1, 3");
  EQUAL(solve("x+y=1", "2x+2y=2"), "Both equations describe the same line, so every point on it is a solution");
  EQUAL(solve("x+y=1", "x+y=2"), "The lines are parallel and never meet");
  EQUAL(solve("0=5", "x+y=2"), "One of the equations can never be true");
  EQUAL(solve("x*y=5", "x+y=2"), "First equation: x and y must appear on their own, without powers or products");
}

TEST(inequalities) {
  const auto solve = [](const char* text) {
    const InequalityResult result = solveInequality(text);
    return result.isSolved ? result.notation : result.error;
  };
  EQUAL(solve("2x+3<7"), "(−∞, 2)");
  EQUAL(solve("2x+3≤7"), "(−∞, 2]");
  EQUAL(solve("-2x>4"), "(−∞, -2)");
  EQUAL(solve("x^2<4"), "(-2, 2)");
  EQUAL(solve("x^2>=4"), "(−∞, -2] ∪ [2, ∞)");
  EQUAL(solve("x^2>4"), "(−∞, -2) ∪ (2, ∞)");
  EQUAL(solve("x^2<=0"), "{0}");
  EQUAL(solve("x^2<0"), "∅");
  EQUAL(solve("x^2>0"), "(−∞, 0) ∪ (0, ∞)");
  EQUAL(solve("x^2+1>0"), "(−∞, ∞)");
  EQUAL(solve("(x-1)^2(x-3)>=0"), "{1} ∪ [3, ∞)");
  EQUAL(solve("x^2-2<0"), "(-√2, √2)");
  EQUAL(solve("-3<2x+1<=7"), "(-2, 3]");
  EQUAL(solve("x<1 or x>=5"), "(−∞, 1) ∪ [5, ∞)");
  EQUAL(solve("x>1 and x<=5"), "(1, 5]");
  EQUAL(solve("x>5 and x<1"), "∅");
  EQUAL(solve("x<=2 or x>=2"), "(−∞, ∞)");
  EQUAL(solve("x<2 or x>2"), "(−∞, 2) ∪ (2, ∞)");
  EQUAL(solve("1/x>2"), "(0, 1/2)");
  EQUAL(solve("1/x<=2"), "(−∞, 0) ∪ [1/2, ∞)");
  EQUAL(solve("(x+1)/(x-2)>=0"), "(−∞, -1] ∪ (2, ∞)");
  EQUAL(solve("x≠3"), "(−∞, 3) ∪ (3, ∞)");
  EQUAL(solve("x>=3 and x<=3"), "{3}");
  EQUAL(solve("1<2"), "(−∞, ∞)");
  EQUAL(solve("2<1"), "∅");
  EQUAL(solve("sin(x)>0"), "Only powers of x with plain numbers, and quotients of them, can be solved");
  EQUAL(solve("x+3"), "Use one of <  ≤  >  ≥ in each part");
}

TEST(bases) {
  const auto convert = [](const char* text, int from, int to) { return convertBase(text, from, to).text; };
  EQUAL(convert("255", 10, 16), "FF");
  EQUAL(convert("ff", 16, 2), "11111111");
  EQUAL(convert("-1010", 2, 10), "-10");
  EQUAL(convert("ZZ", 36, 10), "1295");
  EQUAL(convert("0.5", 10, 2), "0.1");
  EQUAL(convert("0.1", 3, 10), "0.3333333333333333");
  CHECK(convertBase("0.1", 10, 2).isRounded);
  CHECK(!convertBase("0.A", 16, 10).isRounded);
  EQUAL(convert("0.A", 16, 10), "0.625");
  EQUAL(convert("340282366920938463463374607431768211456", 10, 16), "100000000000000000000000000000000");
  EQUAL(convert("12", 2, 10), "'2' is not a digit in base 2");
  EQUAL(convert("000", 10, 2), "0");
  EQUAL(convert("-0", 10, 2), "0");
  for (int base = smallestBase; base <= largestBase; ++base) {
    EQUAL(convertBase(convertBase("9876543210987654321", 10, base).text, base, 10).text, "9876543210987654321");
  }
}

static double unit(double amount, const char* category, const char* from, const char* to) {
  for (size_t index = 0; index < unitCategoryCount; ++index) {
    const UnitCategory& item = unitCategories[index];
    if (std::string(item.name) != category) continue;
    const Unit *source = nullptr, *target = nullptr;
    for (size_t u = 0; u < item.count; ++u) {
      if (std::string(item.units[u].symbol) == from) source = &item.units[u];
      if (std::string(item.units[u].symbol) == to) target = &item.units[u];
    }
    if (source && target) return convertUnit(amount, *source, *target);
  }
  return NAN;
}

TEST(units) {
  EQUAL(unitCategoryCount, 11u);
  NEAR(unit(1, "Length", "mi", "km"), 1.609344, 1e-12);
  NEAR(unit(100, "Temperature", "°C", "°F"), 212, 1e-10);
  NEAR(unit(-40, "Temperature", "°F", "°C"), -40, 1e-10);
  NEAR(unit(0, "Temperature", "K", "°C"), -273.15, 1e-12);
  NEAR(unit(1, "Area", "ac", "m²"), 4046.8564224, 1e-9);
  NEAR(unit(1, "Volume", "gal", "L"), 4.54609, 1e-12);
  NEAR(unit(8, "Volume", "pt", "gal"), 1, 1e-12);
  NEAR(unit(1, "Volume", "US gal", "in³"), 231, 1e-9);
  NEAR(unit(1, "Mass", "st", "lb"), 14, 1e-12);
  NEAR(unit(1, "Speed", "kn", "km/h"), 1.852, 1e-12);
  NEAR(unit(1, "Energy", "kWh", "MJ"), 3.6, 1e-12);
  NEAR(unit(1, "Pressure", "atm", "Torr"), 760, 1e-9);
  NEAR(unit(180, "Angle", "°", "rad"), 3.14159265358979, 1e-12);
}

TEST(randomNumbers) {
  std::vector<int64_t> values;
  CHECK(randomIntegers(1, 6, 1000, false, values) == RandomError::None);
  std::map<int64_t, int> counts;
  for (const int64_t v : values) ++counts[v];
  EQUAL(counts.size(), 6u);
  CHECK(counts.begin()->first == 1 && counts.rbegin()->first == 6);
  for (const auto& [face, count] : counts) CHECK(count > 110 && count < 230);
  CHECK(randomIntegers(1, 50, 50, true, values) == RandomError::None);
  EQUAL(std::set<int64_t>(values.begin(), values.end()).size(), 50u);
  CHECK(randomIntegers(1, 5, 6, true, values) == RandomError::TooFewValues);
  CHECK(randomIntegers(5, 1, 1, false, values) == RandomError::EmptyRange);
  CHECK(randomIntegers(INT64_MIN, INT64_MAX, 10, true, values) == RandomError::None);
  CHECK(randomIntegers(-3, -3, 1, true, values) == RandomError::None && values[0] == -3);
  std::vector<double> decimals;
  CHECK(randomDecimals(0, 1, 2, 101, true, decimals) == RandomError::None);
  EQUAL(std::set<double>(decimals.begin(), decimals.end()).size(), 101u);
  CHECK(*std::max_element(decimals.begin(), decimals.end()) == 1 && *std::min_element(decimals.begin(), decimals.end()) == 0);
}
