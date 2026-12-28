#include "../../AppKit.h"
#include "MathsPages.h"

namespace cyborg {

namespace {

std::string checkEquation(const std::string& text, size_t&) {
  const size_t sign = text.find('=');
  if (sign == std::string::npos) return "Needs an = sign";
  if (text.find('=', sign + 1) != std::string::npos) return "Only one = sign";
  for (const std::string& side : {text.substr(0, sign), text.substr(sign + 1)}) {
    const Expression parsed = Expression::parse(side);
    if (!parsed.isValid()) return describe(parsed.error());
  }
  return "";
}

std::string subscript(size_t number) {
  static constexpr const char* digits[] = {"₀", "₁", "₂", "₃", "₄", "₅", "₆", "₇", "₈", "₉"};
  std::string text;
  for (const char digit : std::to_string(number)) text += digits[digit - '0'];
  return text;
}

}  // namespace

void EquationPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  const ui::Segments kinds(list, {"One", "Two unknowns"}, 0, [this](int index) {
    isPair = index == 1;
    rebuild();
  });
  inputs = ui::column(list);
  results = ui::column(list);
  rebuild();
}

void EquationPage::addInput(const char* name, std::string& text) {
  const ui::ListRow row = ui::listRow(inputs, icons::equation, text, name, [this, &text] {
    app().show<FormulaPage>("Equation", text, KeypadKind::Equation, checkEquation, [this, &text](const std::string& entered) {
      text = entered;
      rebuild();
    });
  });
  lv_obj_set_style_text_font(row.title, fonts::mono, 0);
}

void EquationPage::rebuild() {
  lv_obj_clean(inputs);
  if (isPair) {
    addInput("First equation", state.firstOfPair);
    addInput("Second equation", state.secondOfPair);
  } else {
    addInput("Tap to change", state.equation);
    const std::string range = formatNumber(state.searchFrom, 6) + " to " + formatNumber(state.searchTo, 6);
    ui::listRow(inputs, icons::search, "Search range", range + ", if not polynomial", [this] {
      ui::dialogs::NumberOptions options{state.searchFrom, -1e6, 1e6, 3, ""};
      ui::dialogs::enterNumber("Search from", options, [this](double low) {
        ui::dialogs::enterNumber("Search to", {std::max(state.searchTo, low + 1), low, 1e6 + 1, 3, ""}, [this, low](double high) {
          if (high <= low) return;
          state.searchFrom = low;
          state.searchTo = high;
          rebuild();
        });
      });
    });
  }
  solve();
}

void EquationPage::solve() {
  lv_obj_clean(results);
  const uint32_t mine = ++run;
  if (isPair) {
    showPair(solvePair(state.firstOfPair, state.secondOfPair));
    return;
  }
  ui::busySpinner(results);
  const auto solution = std::make_shared<EquationResult>();
  inBackground(
      system().workJobs,
      [solution, text = state.equation, low = state.searchFrom, high = state.searchTo, angles = state.angles] {
        *solution = solveEquation(text, angles, low, high);
      },
      [this, solution, mine] {
        if (mine == run) showSolution(*solution);
      });
}

void EquationPage::addValue(const std::string& name, const RealValue& value) {
  lv_obj_t* card = ui::card(results);
  lv_obj_t* text = ui::label(card, name + (value.isExact ? " = " : " ≈ ") + value.text, fonts::monoLarge);
  lv_obj_set_width(text, LV_PCT(100));
  lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_WRAP);
  std::string detail = value.isExact ? "Exact" : "Rounded";
  const std::string decimal = formatNumber(value.value, 10);
  if (value.isExact && decimal != value.text) detail += ", about " + decimal;
  ui::label(card, detail, fonts::caption, value.isExact ? colors::success : colors::warning);
}

void EquationPage::showSolution(const EquationResult& solution) {
  lv_obj_clean(results);
  if (!solution.method.empty()) ui::sectionLabel(results, solution.method);
  switch (solution.kind) {
    case SolutionKind::Error:
      ui::paragraph(results, solution.note, fonts::body, colors::danger);
      return;
    case SolutionKind::None:
      ui::label(results, "No real solution");
      break;
    case SolutionKind::Infinite:
      ui::label(results, "True for every x");
      break;
    case SolutionKind::Finite:
      for (size_t index = 0; index < solution.solutions.size(); ++index) {
        addValue(solution.solutions.size() == 1 ? "x" : "x" + subscript(index + 1), solution.solutions[index]);
      }
      break;
  }
  if (!solution.note.empty()) ui::paragraph(results, solution.note, fonts::caption);
}

void EquationPage::showPair(const PairResult& solution) {
  if (solution.kind == SolutionKind::Finite) {
    addValue("x", solution.x);
    addValue("y", solution.y);
  }
  if (!solution.note.empty()) {
    ui::paragraph(results, solution.note, fonts::body, solution.kind == SolutionKind::Error ? colors::danger : colors::text);
  }
}

}  // namespace cyborg
