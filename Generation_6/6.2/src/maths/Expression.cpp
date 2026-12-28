#include "Expression.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace cyborg {

namespace {

constexpr double pi = 3.14159265358979323846;
constexpr double euler = 2.71828182845904523536;
constexpr int deepestNesting = 40;
constexpr size_t longestProgram = 400;
constexpr size_t stackDepth = 64;
constexpr double negligible = 1e-15;
constexpr double largestFactorial = 170;
constexpr double largestExactInteger = 9007199254740992.0;

struct FunctionInfo {
  const char* name;
  Operation operation;
  int fewestArguments;
  int mostArguments;
};

// Longer names come before names they start with.
constexpr FunctionInfo functions[] = {
    {"asinh", Operation::ArcSinh, 1, 1}, {"acosh", Operation::ArcCosh, 1, 1}, {"atanh", Operation::ArcTanh, 1, 1},
    {"asin", Operation::ArcSin, 1, 1},   {"acos", Operation::ArcCos, 1, 1},   {"atan", Operation::ArcTan, 1, 1},
    {"sinh", Operation::Sinh, 1, 1},     {"cosh", Operation::Cosh, 1, 1},     {"tanh", Operation::Tanh, 1, 1},
    {"sin", Operation::Sin, 1, 1},       {"cos", Operation::Cos, 1, 1},       {"tan", Operation::Tan, 1, 1},
    {"log2", Operation::Log2, 1, 1},     {"log", Operation::Log, 1, 2},       {"ln", Operation::NaturalLog, 1, 1},
    {"exp", Operation::Exponential, 1, 1}, {"sqrt", Operation::SquareRoot, 1, 1}, {"cbrt", Operation::CubeRoot, 1, 1},
    {"root", Operation::Root, 2, 2},     {"abs", Operation::Absolute, 1, 1},  {"floor", Operation::Floor, 1, 1},
    {"ceil", Operation::Ceiling, 1, 1},  {"round", Operation::Round, 1, 1},   {"sign", Operation::Sign, 1, 1},
    {"min", Operation::Minimum, 2, 2},   {"max", Operation::Maximum, 2, 2},   {"mod", Operation::Modulo, 2, 2},
    {"gcd", Operation::GreatestDivisor, 2, 2}, {"lcm", Operation::LeastMultiple, 2, 2},
    {"ncr", Operation::Combinations, 2, 2}, {"npr", Operation::Permutations, 2, 2}, {"fact", Operation::Factorial, 1, 1},
};

struct ConstantInfo {
  const char* name;
  Operation operation;
};
constexpr ConstantInfo constants[] = {
    {"ans", Operation::Answer}, {"pi", Operation::Pi}, {"e", Operation::Euler}, {"x", Operation::VariableX}, {"y", Operation::VariableY}};

// Symbols a keypad or another program may supply in place of plain characters.
struct Substitute {
  const char* symbol;
  const char* replacement;
};
constexpr Substitute substitutes[] = {{"×", "*"}, {"÷", "/"}, {"−", "-"}, {"·", "*"}, {"π", "(pi)"}, {"√", "sqrt"}, {"∛", "cbrt"},
                                      {"²", "^2"}, {"³", "^3"}, {"–", "-"}};

int operandCount(Operation operation) {
  switch (operation) {
    case Operation::Number:
    case Operation::VariableX:
    case Operation::VariableY:
    case Operation::Answer:
    case Operation::Pi:
    case Operation::Euler:
      return 0;
    case Operation::Add:
    case Operation::Subtract:
    case Operation::Multiply:
    case Operation::Divide:
    case Operation::Power:
    case Operation::LogBase:
    case Operation::Root:
    case Operation::Minimum:
    case Operation::Maximum:
    case Operation::Modulo:
    case Operation::GreatestDivisor:
    case Operation::LeastMultiple:
    case Operation::Combinations:
    case Operation::Permutations:
      return 2;
    default:
      return 1;
  }
}

bool isWhole(double value) { return value == std::floor(value) && std::fabs(value) < largestExactInteger; }

double greatestDivisor(double a, double b) {
  a = std::fabs(a);
  b = std::fabs(b);
  while (b >= 1) {
    const double remainder = std::fmod(a, b);
    a = b;
    b = remainder;
  }
  return a;
}

// Sine of an angle in degrees, exact at every multiple of 30 where the result is rational.
double sineOfDegrees(double degrees) {
  double angle = std::fmod(degrees, 360.0);
  if (angle < 0) angle += 360;
  const double sign = angle >= 180 ? -1 : 1;
  if (angle >= 180) angle -= 180;
  if (angle > 90) angle = 180 - angle;
  if (angle == 0) return 0;
  if (angle == 30) return sign * 0.5;
  if (angle == 90) return sign;
  return sign * std::sin(angle * pi / 180);
}

double sineOf(double angle, AngleMode mode) {
  if (mode == AngleMode::Degrees) return sineOfDegrees(angle);
  const double value = std::sin(angle);
  return std::fabs(value) < negligible * std::max(1.0, std::fabs(angle)) ? 0 : value;
}

double cosineOf(double angle, AngleMode mode) {
  if (mode == AngleMode::Degrees) return sineOfDegrees(90 - angle);
  const double value = std::cos(angle);
  return std::fabs(value) < negligible * std::max(1.0, std::fabs(angle)) ? 0 : value;
}

double raise(double base, double exponent, MathError& error) {
  if (base == 0 && exponent < 0) {
    error = MathError::DivisionByZero;
    return 0;
  }
  if (base < 0 && !isWhole(exponent)) {
    // Odd roots of negative numbers are real: (-8)^(1/3) = -2.
    const Rational fraction = approximateFraction(exponent, 99);
    if (!fraction.isValid() || fraction.denominator() % 2 == 0) {
      error = MathError::OutsideDomain;
      return 0;
    }
    const double magnitude = std::pow(-base, exponent);
    return fraction.numerator() % 2 == 0 ? magnitude : -magnitude;
  }
  return std::pow(base, exponent);
}

double factorialOf(double value, MathError& error) {
  if (value < 0 || !isWhole(value)) {
    error = MathError::OutsideDomain;
    return 0;
  }
  if (value > largestFactorial) {
    error = MathError::TooLarge;
    return 0;
  }
  double result = 1;
  for (int factor = 2; factor <= static_cast<int>(value); ++factor) result *= factor;
  return result;
}

double selections(double total, double chosen, bool ordered, MathError& error) {
  if (total < 0 || chosen < 0 || !isWhole(total) || !isWhole(chosen)) {
    error = MathError::OutsideDomain;
    return 0;
  }
  if (chosen > total) return 0;
  if (!ordered && chosen > total - chosen) chosen = total - chosen;
  double result = 1;
  for (double step = 1; step <= chosen; ++step) {
    result *= total - chosen + step;
    if (!ordered) result /= step;
    if (!std::isfinite(result)) break;
  }
  return ordered ? result : std::round(result);
}

}  // namespace

const char* describe(MathError error) {
  switch (error) {
    case MathError::None:
      return "";
    case MathError::Empty:
      return "Enter an expression";
    case MathError::UnexpectedSymbol:
      return "Unexpected symbol";
    case MathError::UnknownName:
      return "Unknown name";
    case MathError::MissingOperand:
      return "Something is missing";
    case MathError::MissingParenthesis:
      return "Missing bracket";
    case MathError::WrongArgumentCount:
      return "Wrong number of values";
    case MathError::TooComplex:
      return "Too long";
    case MathError::DivisionByZero:
      return "Cannot divide by zero";
    case MathError::OutsideDomain:
      return "Not defined for this value";
    case MathError::TooLarge:
      return "Result is too large";
  }
  return "";
}

// Recursive descent, one function per precedence level.
class ExpressionParser {
 public:
  explicit ExpressionParser(const std::string& original) {
    // Remembers where each character came from so that errors point into the text the user typed.
    for (size_t index = 0; index < original.size();) {
      bool replaced = false;
      for (const Substitute& substitute : substitutes) {
        const size_t length = std::strlen(substitute.symbol);
        if (original.compare(index, length, substitute.symbol) != 0) continue;
        for (const char* c = substitute.replacement; *c; ++c) append(*c, index);
        index += length;
        replaced = true;
        break;
      }
      if (replaced) continue;
      append(original[index], index);
      ++index;
    }
    append('\0', original.size());
  }

  Expression run() {
    skipSpaces();
    if (current() == '\0') {
      fail(MathError::Empty);
    } else {
      parseSum();
      if (!failed() && current() != '\0') fail(current() == ')' ? MathError::MissingParenthesis : MathError::UnexpectedSymbol);
    }
    if (!failed()) result.parseError = MathError::None;
    return std::move(result);
  }

 private:
  void append(char c, size_t origin) {
    text += c;
    origins.push_back(origin);
  }

  char current() const { return text[cursor]; }
  bool failed() const { return hasFailed; }

  void fail(MathError error) {
    if (hasFailed) return;
    hasFailed = true;
    result.parseError = error;
    result.position = origins[cursor];
  }

  void skipSpaces() {
    while (current() == ' ') ++cursor;
  }

  bool accept(char expected) {
    if (current() != expected) return false;
    ++cursor;
    skipSpaces();
    return true;
  }

  void emit(Operation operation) {
    result.program.push_back({operation, 0, {}});
    if (result.program.size() > longestProgram) fail(MathError::TooComplex);
  }

  void parseSum() {
    if (++depth > deepestNesting) fail(MathError::TooComplex);
    parseProduct();
    while (!failed()) {
      if (accept('+')) {
        parseProduct();
        emit(Operation::Add);
      } else if (accept('-')) {
        parseProduct();
        emit(Operation::Subtract);
      } else {
        break;
      }
    }
    --depth;
  }

  bool startsFactor() const {
    const char c = current();
    return std::isalnum(static_cast<unsigned char>(c)) || c == '(' || c == '.' || (c == '|' && !insideAbsolute);
  }

  void parseProduct() {
    parseSigned();
    while (!failed()) {
      if (accept('*')) {
        parseSigned();
        emit(Operation::Multiply);
      } else if (accept('/')) {
        parseSigned();
        emit(Operation::Divide);
      } else if (startsFactor()) {
        parsePower();
        emit(Operation::Multiply);
      } else {
        break;
      }
    }
  }

  // A sign binds more loosely than a power, so -2^2 is -4.
  void parseSigned() {
    if (++depth > deepestNesting) fail(MathError::TooComplex);
    if (!failed() && accept('-')) {
      parseSigned();
      emit(Operation::Negate);
    } else if (!failed() && accept('+')) {
      parseSigned();
    } else if (!failed()) {
      parsePower();
    }
    --depth;
  }

  void parsePower() {
    parsePostfix();
    if (!failed() && accept('^')) {
      parseSigned();
      emit(Operation::Power);
    }
  }

  void parsePostfix() {
    parsePrimary();
    while (!failed()) {
      if (accept('!')) {
        emit(Operation::Factorial);
      } else if (accept('%')) {
        emit(Operation::Percent);
      } else {
        break;
      }
    }
  }

  void parsePrimary() {
    const char c = current();
    if (std::isdigit(static_cast<unsigned char>(c)) || c == '.') {
      parseNumber();
    } else if (accept('(')) {
      const bool outer = std::exchange(insideAbsolute, false);
      parseSum();
      insideAbsolute = outer;
      closeParenthesis();
    } else if (accept('|')) {
      insideAbsolute = true;
      parseSum();
      insideAbsolute = false;
      if (!failed() && !accept('|')) fail(MathError::MissingParenthesis);
      emit(Operation::Absolute);
    } else if (std::isalpha(static_cast<unsigned char>(c))) {
      parseName();
    } else {
      fail(c == '\0' || c == ')' ? MathError::MissingOperand : MathError::UnexpectedSymbol);
    }
  }

  // Brackets still open at the end of the input are closed for the user, as most calculators do.
  void closeParenthesis() {
    if (!failed() && !accept(')') && current() != '\0') fail(MathError::MissingParenthesis);
  }

  void parseNumber() {
    const size_t start = cursor;
    int digits = 0, points = 0;
    while (std::isdigit(static_cast<unsigned char>(current())) || current() == '.') {
      current() == '.' ? ++points : ++digits;
      ++cursor;
    }
    if (digits == 0 || points > 1) {
      fail(MathError::UnexpectedSymbol);
      return;
    }
    // "2e3" is an exponent, but "2e" and "2e+x" multiply by the constant e.
    if (current() == 'e' || current() == 'E') {
      size_t next = cursor + 1;
      if (text[next] == '+' || text[next] == '-') ++next;
      if (std::isdigit(static_cast<unsigned char>(text[next]))) {
        cursor = next;
        while (std::isdigit(static_cast<unsigned char>(current()))) ++cursor;
      }
    }
    const std::string literal = text.substr(start, cursor - start);
    result.program.push_back({Operation::Number, std::strtod(literal.c_str(), nullptr), Rational::fromDecimal(literal)});
    skipSpaces();
  }

  void parseName() {
    std::string letters;
    for (size_t index = cursor; std::isalnum(static_cast<unsigned char>(text[index])); ++index) {
      letters += static_cast<char>(std::tolower(static_cast<unsigned char>(text[index])));
    }
    for (const FunctionInfo& function : functions) {
      if (letters.compare(0, std::strlen(function.name), function.name) != 0) continue;
      const size_t next = cursor + std::strlen(function.name);
      if (text[next] != '(' && !(function.operation == Operation::SquareRoot || function.operation == Operation::CubeRoot)) continue;
      cursor = next;
      parseArguments(function);
      return;
    }
    // Letters run together as a product: "xy", "2pix".
    for (const ConstantInfo& constant : constants) {
      if (letters.compare(0, std::strlen(constant.name), constant.name) != 0) continue;
      cursor += std::strlen(constant.name);
      skipSpaces();
      emit(constant.operation);
      return;
    }
    fail(MathError::UnknownName);
  }

  void parseArguments(const FunctionInfo& function) {
    if (!accept('(')) {  // "√9" needs no brackets.
      parsePostfix();
      emit(function.operation);
      return;
    }
    const bool outer = std::exchange(insideAbsolute, false);
    int count = 0;
    do {
      parseSum();
      ++count;
    } while (!failed() && accept(','));
    insideAbsolute = outer;
    closeParenthesis();
    if (count < function.fewestArguments || count > function.mostArguments) fail(MathError::WrongArgumentCount);
    emit(function.operation == Operation::Log && count == 2 ? Operation::LogBase : function.operation);
  }

  std::string text;
  std::vector<size_t> origins;
  size_t cursor = 0;
  int depth = 0;
  bool hasFailed = false;
  bool insideAbsolute = false;
  Expression result;
};

Expression Expression::parse(const std::string& text) { return ExpressionParser(text).run(); }

bool Expression::usesX() const {
  return std::any_of(program.begin(), program.end(), [](const Instruction& item) { return item.operation == Operation::VariableX; });
}

bool Expression::usesY() const {
  return std::any_of(program.begin(), program.end(), [](const Instruction& item) { return item.operation == Operation::VariableY; });
}

Evaluation Expression::evaluate(const Variables& variables, AngleMode angles) const {
  if (parseError != MathError::None) return {0, parseError};
  double stack[stackDepth];
  size_t height = 0;
  const double toRadians = angles == AngleMode::Degrees ? pi / 180 : 1;
  MathError error = MathError::None;

  for (const Instruction& instruction : program) {
    const int operands = operandCount(instruction.operation);
    if (operands == 0 && height == stackDepth) return {0, MathError::TooComplex};
    const double a = operands > 0 ? stack[height - operands] : 0;
    const double b = operands > 1 ? stack[height - 1] : 0;
    double value = 0;
    const auto require = [&error](bool condition, MathError otherwise = MathError::OutsideDomain) {
      if (!condition) error = otherwise;
      return condition;
    };
    switch (instruction.operation) {
      case Operation::Number:
        value = instruction.number;
        break;
      case Operation::VariableX:
        value = variables.x;
        break;
      case Operation::VariableY:
        value = variables.y;
        break;
      case Operation::Answer:
        value = variables.answer;
        break;
      case Operation::Pi:
        value = pi;
        break;
      case Operation::Euler:
        value = euler;
        break;
      case Operation::Add:
        value = a + b;
        break;
      case Operation::Subtract:
        value = a - b;
        break;
      case Operation::Multiply:
        value = a * b;
        break;
      case Operation::Divide:
        if (require(b != 0, MathError::DivisionByZero)) value = a / b;
        break;
      case Operation::Power:
        value = raise(a, b, error);
        break;
      case Operation::Negate:
        value = -a;
        break;
      case Operation::Percent:
        value = a / 100;
        break;
      case Operation::Factorial:
        value = factorialOf(a, error);
        break;
      case Operation::Sin:
        value = sineOf(a, angles);
        break;
      case Operation::Cos:
        value = cosineOf(a, angles);
        break;
      case Operation::Tan: {
        const double cosine = cosineOf(a, angles);
        if (require(cosine != 0)) value = sineOf(a, angles) / cosine;
        break;
      }
      case Operation::ArcSin:
        if (require(std::fabs(a) <= 1)) value = std::asin(a) / toRadians;
        break;
      case Operation::ArcCos:
        if (require(std::fabs(a) <= 1)) value = std::acos(a) / toRadians;
        break;
      case Operation::ArcTan:
        value = std::atan(a) / toRadians;
        break;
      case Operation::Sinh:
        value = std::sinh(a);
        break;
      case Operation::Cosh:
        value = std::cosh(a);
        break;
      case Operation::Tanh:
        value = std::tanh(a);
        break;
      case Operation::ArcSinh:
        value = std::asinh(a);
        break;
      case Operation::ArcCosh:
        if (require(a >= 1)) value = std::acosh(a);
        break;
      case Operation::ArcTanh:
        if (require(std::fabs(a) < 1)) value = std::atanh(a);
        break;
      case Operation::NaturalLog:
        if (require(a > 0)) value = std::log(a);
        break;
      case Operation::Log:
        if (require(a > 0)) value = std::log10(a);
        break;
      case Operation::Log2:
        if (require(a > 0)) value = std::log2(a);
        break;
      case Operation::LogBase:
        if (require(a > 0 && b > 0 && b != 1)) value = std::log(a) / std::log(b);
        break;
      case Operation::Exponential:
        value = std::exp(a);
        break;
      case Operation::SquareRoot:
        if (require(a >= 0)) value = std::sqrt(a);
        break;
      case Operation::CubeRoot:
        value = std::cbrt(a);
        break;
      case Operation::Root:
        if (!require(b != 0, MathError::DivisionByZero)) break;
        if (a < 0 && isWhole(b) && std::fmod(b, 2) != 0) {
          value = -std::pow(-a, 1 / b);
        } else if (require(a >= 0)) {
          value = raise(a, 1 / b, error);
        }
        break;
      case Operation::Absolute:
        value = std::fabs(a);
        break;
      case Operation::Floor:
        value = std::floor(a);
        break;
      case Operation::Ceiling:
        value = std::ceil(a);
        break;
      case Operation::Round:
        value = std::round(a);
        break;
      case Operation::Sign:
        value = a > 0 ? 1 : a < 0 ? -1 : 0;
        break;
      case Operation::Minimum:
        value = std::min(a, b);
        break;
      case Operation::Maximum:
        value = std::max(a, b);
        break;
      case Operation::Modulo:
        if (require(b != 0, MathError::DivisionByZero)) value = a - b * std::floor(a / b);
        break;
      case Operation::GreatestDivisor:
        if (require(isWhole(a) && isWhole(b))) value = greatestDivisor(a, b);
        break;
      case Operation::LeastMultiple:
        if (require(isWhole(a) && isWhole(b))) value = a == 0 || b == 0 ? 0 : std::fabs(a / greatestDivisor(a, b) * b);
        break;
      case Operation::Combinations:
        value = selections(a, b, false, error);
        break;
      case Operation::Permutations:
        value = selections(a, b, true, error);
        break;
    }
    if (error != MathError::None) return {0, error};
    if (std::isnan(value)) return {0, MathError::OutsideDomain};
    if (std::isinf(value)) return {0, MathError::TooLarge};
    height = height - operands + 1;
    stack[height - 1] = value;
  }
  return {stack[0], MathError::None};
}

std::string formatNumber(double value, int significantDigits) {
  if (value == 0) return "0";
  char text[40];
  snprintf(text, sizeof(text), "%.*g", significantDigits, value);
  std::string result = text;
  // "1e+20" reads better as "1E20".
  const size_t exponent = result.find('e');
  if (exponent != std::string::npos) result = result.substr(0, exponent) + "E" + std::to_string(std::atoi(result.c_str() + exponent + 1));
  return result;
}

}  // namespace cyborg
