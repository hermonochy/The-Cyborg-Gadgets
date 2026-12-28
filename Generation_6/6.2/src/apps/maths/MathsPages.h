#pragma once

#include <memory>

#include "../../core/App.h"
#include "../../maths/BaseConverter.h"
#include "../../maths/EquationSolver.h"
#include "../../maths/InequalitySolver.h"
#include "../../ui/Widgets.h"
#include "FormulaField.h"
#include "MathsState.h"

namespace cyborg {

class CalculatorPage : public Page {
 public:
  explicit CalculatorPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Calculator"; }
  void build() override;
  void onHide() override { state.calculatorText = field->text(); }
  void useHistory(const std::string& text) { field->setText(text); }

 private:
  void calculate();
  void showResult();
  void updateAngles();

  MathsState& state;
  std::unique_ptr<FormulaField> field;
  lv_obj_t* result = nullptr;
  lv_obj_t* angles = nullptr;
  std::string decimalText;
  std::string fractionText;
  bool showsFraction = false;
};

class CalculatorHistoryPage : public Page {
 public:
  CalculatorHistoryPage(MathsState& shared, std::function<void(const std::string&)> chosen) : state(shared), whenChosen(std::move(chosen)) {}
  std::string title() const override { return "History"; }
  void build() override;

 private:
  void rebuild();
  MathsState& state;
  std::function<void(const std::string&)> whenChosen;
  lv_obj_t* list = nullptr;
};

class EquationPage : public Page {
 public:
  explicit EquationPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Equations"; }
  void build() override;

 private:
  void rebuild();
  void addInput(const char* name, std::string& text);
  void solve();
  void showSolution(const EquationResult& solution);
  void showPair(const PairResult& solution);
  void addValue(const std::string& name, const RealValue& value);

  MathsState& state;
  lv_obj_t* inputs = nullptr;
  lv_obj_t* results = nullptr;
  bool isPair = false;
  uint32_t run = 0;
};

class InequalityPage : public Page {
 public:
  explicit InequalityPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Inequalities"; }
  void build() override;

 private:
  void solve();
  void drawLine(lv_event_t* event) const;

  MathsState& state;
  lv_obj_t* input = nullptr;
  lv_obj_t* notation = nullptr;
  lv_obj_t* note = nullptr;
  lv_obj_t* numberLine = nullptr;
  InequalityResult solution;
};

class BaseConverterPage : public Page {
 public:
  explicit BaseConverterPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Number bases"; }
  void build() override;

 private:
  void chooseBase(int& base);
  void rebuildKeys();
  void update();

  MathsState& state;
  lv_obj_t* source = nullptr;
  lv_obj_t* target = nullptr;
  lv_obj_t* fromButton = nullptr;
  lv_obj_t* toButton = nullptr;
  lv_obj_t* keys = nullptr;
};

class UnitConverterPage : public Page {
 public:
  explicit UnitConverterPage(MathsState& shared) : state(shared) {}
  std::string title() const override { return "Units"; }
  void build() override;

 private:
  void chooseUnit(int& unit);
  void update();

  MathsState& state;
  ui::ListRow category;
  lv_obj_t* source = nullptr;
  lv_obj_t* target = nullptr;
  lv_obj_t* fromButton = nullptr;
  lv_obj_t* toButton = nullptr;
};

}  // namespace cyborg
