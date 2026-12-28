#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "Rational.h"

namespace cyborg {

enum class AngleMode : uint8_t { Radians, Degrees };

enum class MathError : uint8_t {
  None, Empty, UnexpectedSymbol, UnknownName, MissingOperand, MissingParenthesis, WrongArgumentCount, TooComplex,
  DivisionByZero, OutsideDomain, TooLarge,
};
const char* describe(MathError error);

enum class Operation : uint8_t {
  Number, VariableX, VariableY, Answer, Pi, Euler,
  Add, Subtract, Multiply, Divide, Power, Negate, Percent, Factorial,
  Sin, Cos, Tan, ArcSin, ArcCos, ArcTan, Sinh, Cosh, Tanh, ArcSinh, ArcCosh, ArcTanh,
  NaturalLog, Log, LogBase, Log2, Exponential, SquareRoot, CubeRoot, Root, Absolute, Floor, Ceiling, Round, Sign,
  Minimum, Maximum, Modulo, GreatestDivisor, LeastMultiple, Combinations, Permutations,
};

struct Instruction {
  Operation operation;
  double number = 0;   // Operation::Number only.
  Rational exact;      // The same literal as an exact fraction.
};

struct Variables {
  double x = 0;
  double y = 0;
  double answer = 0;
};

struct Evaluation {
  double value = 0;
  MathError error = MathError::None;
  explicit operator bool() const { return error == MathError::None; }
};

// A parsed formula, stored in postfix order. Every mathematical tool shares this parser.
// Supports + - * / ^ ! %, brackets, |x|, implied multiplication such as 2x or 3(x+1), and the functions in Expression.cpp.
class Expression {
 public:
  static Expression parse(const std::string& text);

  bool isValid() const { return parseError == MathError::None; }
  MathError error() const { return parseError; }
  size_t errorPosition() const { return position; }  // Byte offset into the text.
  bool usesX() const;
  bool usesY() const;
  const std::vector<Instruction>& instructions() const { return program; }

  Evaluation evaluate(const Variables& variables, AngleMode angles) const;

 private:
  friend class ExpressionParser;
  std::vector<Instruction> program;
  MathError parseError = MathError::Empty;
  size_t position = 0;
};

std::string formatNumber(double value, int significantDigits = 12);

}  // namespace cyborg
