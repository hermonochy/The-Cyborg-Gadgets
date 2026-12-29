#include <algorithm>

#include "../../AppKit.h"
#include "../../maths/Polynomial.h"
#include "MathsPages.h"

namespace cyborg {

namespace {

int displayHeight() { return layout::isLandscape() ? 92 : 116; }

// The value as a fraction in lowest terms, or nothing when the calculation is not exact.
Rational exactResult(std::string text, const std::string& exactAnswer) {
  for (size_t position = 0; (position = text.find("Ans", position)) != std::string::npos;) {
    if (exactAnswer.empty()) return Rational::invalid();
    text.replace(position, 3, "(" + exactAnswer + ")");
  }
  RationalForm form;
  Polynomial numerator, denominator;
  if (!toRationalForm(Expression::parse(text), form) || !toPolynomialInX(form.numerator, numerator) || !toPolynomialInX(form.denominator, denominator)) {
    return Rational::invalid();
  }
  if (numerator.degree() > 0 || denominator.degree() != 0) return Rational::invalid();
  return numerator.at(0) / denominator.at(0);
}

}  // namespace

void CalculatorPage::build() {
  lv_obj_t* display = ui::box(content());
  ui::fit(display, [display] { lv_obj_set_size(display, LV_PCT(93), displayHeight()); });
  lv_obj_align(display, LV_ALIGN_TOP_MID, 0, 0);
  field = std::make_unique<FormulaField>(display);
  field->setText(state.calculatorText);
  field->finish();
  result = ui::label(display, "", fonts::number, colors::text);
  lv_obj_set_width(result, LV_PCT(100));
  lv_obj_set_height(result, lv_font_get_line_height(fonts::number));
  lv_obj_set_style_text_align(result, LV_TEXT_ALIGN_RIGHT, 0);
  lv_obj_align(result, LV_ALIGN_BOTTOM_MID, 0, -2);
  ui::onClick(result, [this] {
    if (fractionText.empty()) return;
    showsFraction = !showsFraction;
    showResult();
  });
  angles = ui::button(content(), "", ui::ButtonLook::Quiet, [this] {
    state.angles = state.angles == AngleMode::Degrees ? AngleMode::Radians : AngleMode::Degrees;
    updateAngles();
  });
  // Shares the header with the title.
  lv_obj_set_parent(angles, lv_obj_get_parent(addAction(icons::history, [this] {
    app().show<CalculatorHistoryPage>(state, [this](const std::string& text) { field->setText(text); });
  })));
  lv_obj_move_to_index(angles, 0);
  lv_obj_set_style_pad_hor(angles, 8, 0);
  updateAngles();

  lv_obj_t* pad = formulaKeypad(content(), KeypadKind::Calculator, *field, [this] { calculate(); });
  ui::fit(pad, [pad] { lv_obj_set_size(pad, layout::width, layout::height - layout::contentTop - displayHeight()); });
  lv_obj_align(pad, LV_ALIGN_BOTTOM_MID, 0, 0);
}

void CalculatorPage::updateAngles() { ui::setButtonText(angles, state.angles == AngleMode::Degrees ? "DEG" : "RAD"); }

void CalculatorPage::calculate() {
  const std::string text = field->text();
  if (text.empty()) return;
  const Expression expression = Expression::parse(text);
  Variables variables;
  variables.answer = state.answer;
  Evaluation evaluation;
  evaluation.error = expression.error();
  if (expression.isValid()) evaluation = expression.usesX() || expression.usesY() ? Evaluation{0, MathError::UnknownName} : expression.evaluate(variables, state.angles);
  fractionText.clear();
  if (!evaluation) {
    if (!expression.isValid()) field->placeCursorAtByte(expression.errorPosition());
    lv_obj_set_style_text_font(result, fonts::body, 0);
    ui::setColor(result, colors::danger);
    ui::setText(result, describe(evaluation.error));
    return;
  }
  const Rational exact = exactResult(text, state.exactAnswer);
  state.answer = evaluation.value;
  state.exactAnswer = exact.isValid() ? exact.toString() : "";
  decimalText = formatNumber(evaluation.value);
  if (exact.isValid() && !exact.isInteger()) fractionText = exact.toString();
  // Someone who typed a fraction usually wants one back.
  showsFraction = !fractionText.empty() && text.find('.') == std::string::npos && fractionText.size() <= 14;
  showResult();
  state.history.insert(state.history.begin(), {text, fractionText.empty() ? decimalText : fractionText + " = " + decimalText});
  if (state.history.size() > maximumHistory) state.history.pop_back();
  state.calculatorText = text;
  field->finish();
}

void CalculatorPage::showResult() {
  const std::string& text = showsFraction ? fractionText : decimalText;
  lv_obj_set_style_text_font(result, text.size() > 13 ? fonts::numberSmall : fonts::number, 0);
  ui::setColor(result, colors::text);
  ui::setText(result, text);
}

void CalculatorHistoryPage::build() {
  list = ui::scrollColumn(content());
  addAction(icons::trash, [this] {
    if (state.history.empty()) return;
    ui::dialogs::confirm("Clear history?", "All earlier calculations are removed.", "Clear", true, [this] {
      state.history.clear();
      rebuild();
    });
  });
  rebuild();
}

void CalculatorHistoryPage::rebuild() {
  lv_obj_clean(list);
  if (state.history.empty()) ui::emptyState(list, icons::history, "No calculations yet", "Results appear here. Tap one to use it again.");
  for (const CalculatorEntry& entry : state.history) {
    ui::listRow(list, nullptr, entry.result, entry.expression, [this, text = entry.expression] {
      whenChosen(text);
      back();
    });
  }
}

}  // namespace cyborg
