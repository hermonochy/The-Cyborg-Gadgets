#pragma once

#include <string>
#include <vector>

#include "../../maths/Expression.h"
#include "../../maths/GraphSampler.h"
#include "../../services/JsonStore.h"

namespace cyborg {

struct CalculatorEntry {
  std::string expression;
  std::string result;
};

struct GraphFunction {
  std::string text;
  bool isShown = true;
  uint8_t colorIndex = 0;
};

// What the mathematical tools remember between visits.
struct MathsState {
  AngleMode angles = AngleMode::Degrees;
  std::string calculatorText;
  double answer = 0;
  std::string exactAnswer = "0";  // Empty when the last answer is only known as a decimal.
  std::vector<CalculatorEntry> history;  // Latest first.

  AngleMode graphAngles = AngleMode::Radians;
  std::vector<GraphFunction> functions = {{"sin(x)", true, 0}, {"x^2-4", true, 1}};
  GraphView view;

  std::string equation = "x^2-5x+6=0";
  double searchFrom = -10;
  double searchTo = 10;
  std::string firstOfPair = "2x+3y=12";
  std::string secondOfPair = "x-y=1";
  std::string inequality = "x^2-x-6≤0";

  std::string baseNumber = "255";
  int fromBase = 10;
  int toBase = 16;
  int unitCategory = 0;
  int fromUnit = 0;
  int toUnit = 1;
  std::string unitValue = "1";

  void load(JsonStore& store);
  void save(JsonStore& store) const;
};

inline constexpr size_t maximumHistory = 50;
inline constexpr size_t maximumFunctions = 6;

}  // namespace cyborg
