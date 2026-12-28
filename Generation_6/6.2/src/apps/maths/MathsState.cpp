#include "MathsState.h"

#include <algorithm>

#include "../../maths/BaseConverter.h"
#include "../../maths/UnitConverter.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "maths";

}  // namespace

void MathsState::load(JsonStore& store) {
  JsonDocument document(LargeJsonAllocator::instance());
  if (!store.load(storeName, document)) return;
  const MathsState initial;
  angles = document["degrees"] | true ? AngleMode::Degrees : AngleMode::Radians;
  graphAngles = document["graphDegrees"] | false ? AngleMode::Degrees : AngleMode::Radians;
  calculatorText = document["calculator"] | "";
  answer = document["answer"] | 0.0;
  exactAnswer = document["exactAnswer"] | "";
  for (const JsonObjectConst item : document["history"].as<JsonArrayConst>()) history.push_back({item["e"] | "", item["r"] | ""});
  if (document["functions"].is<JsonArray>()) functions.clear();
  for (const JsonObjectConst item : document["functions"].as<JsonArrayConst>()) {
    if (functions.size() < maximumFunctions) functions.push_back({item["f"] | "", item["on"] | true, item["c"] | uint8_t{0}});
  }
  const JsonObjectConst saved = document["view"];
  const double stepX = saved["dx"] | 0.0, stepY = saved["dy"] | 0.0;
  if (stepX > 0 && stepY > 0) view = {saved["x"] | 0.0, saved["y"] | 0.0, stepX, stepY};
  equation = document["equation"] | initial.equation;
  searchFrom = document["searchFrom"] | initial.searchFrom;
  searchTo = document["searchTo"] | initial.searchTo;
  firstOfPair = document["pair1"] | initial.firstOfPair;
  secondOfPair = document["pair2"] | initial.secondOfPair;
  inequality = document["inequality"] | initial.inequality;
  baseNumber = document["baseNumber"] | initial.baseNumber;
  fromBase = std::clamp(document["fromBase"] | initial.fromBase, smallestBase, largestBase);
  toBase = std::clamp(document["toBase"] | initial.toBase, smallestBase, largestBase);
  unitValue = document["unitValue"] | initial.unitValue;
  unitCategory = std::clamp(document["unitCategory"] | 0, 0, static_cast<int>(unitCategoryCount) - 1);
  const int units = static_cast<int>(unitCategories[unitCategory].count);
  fromUnit = std::clamp(document["fromUnit"] | 0, 0, units - 1);
  toUnit = std::clamp(document["toUnit"] | 1, 0, units - 1);
}

void MathsState::save(JsonStore& store) const {
  JsonDocument document(LargeJsonAllocator::instance());
  document["degrees"] = angles == AngleMode::Degrees;
  document["graphDegrees"] = graphAngles == AngleMode::Degrees;
  document["calculator"] = calculatorText;
  document["answer"] = answer;
  document["exactAnswer"] = exactAnswer;
  for (const CalculatorEntry& entry : history) {
    const JsonObject item = document["history"].add<JsonObject>();
    item["e"] = entry.expression;
    item["r"] = entry.result;
  }
  document["functions"].to<JsonArray>();
  for (const GraphFunction& function : functions) {
    const JsonObject item = document["functions"].add<JsonObject>();
    item["f"] = function.text;
    item["on"] = function.isShown;
    item["c"] = function.colorIndex;
  }
  const JsonObject saved = document["view"].to<JsonObject>();
  saved["x"] = view.centreX;
  saved["y"] = view.centreY;
  saved["dx"] = view.unitsPerPixelX;
  saved["dy"] = view.unitsPerPixelY;
  document["equation"] = equation;
  document["searchFrom"] = searchFrom;
  document["searchTo"] = searchTo;
  document["pair1"] = firstOfPair;
  document["pair2"] = secondOfPair;
  document["inequality"] = inequality;
  document["baseNumber"] = baseNumber;
  document["fromBase"] = fromBase;
  document["toBase"] = toBase;
  document["unitCategory"] = unitCategory;
  document["fromUnit"] = fromUnit;
  document["toUnit"] = toUnit;
  document["unitValue"] = unitValue;
  store.save(storeName, document);
}

}  // namespace cyborg
