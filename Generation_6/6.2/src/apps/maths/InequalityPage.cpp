#include <algorithm>
#include <cmath>
#include <map>

#include "../../AppKit.h"
#include "MathsPages.h"

namespace cyborg {

namespace {

constexpr int lineHeight = 130;
constexpr int lineInset = 34;
constexpr int dotRadius = 10;

}  // namespace

void InequalityPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  input = ui::card(list);
  lv_obj_add_flag(input, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_style(input, Theme::instance().pressed(), LV_STATE_PRESSED);
  ui::paragraph(input, "", fonts::monoLarge, colors::text);
  ui::label(input, "Tap to change", fonts::caption, colors::muted);
  ui::onClick(input, [this] {
    const auto check = [](const std::string& text, size_t&) { return solveInequality(text).error; };
    app().show<FormulaPage>("Inequality", state.inequality, KeypadKind::Inequality, check, [this](const std::string& entered) {
      state.inequality = entered;
      solve();
    });
  });
  ui::sectionLabel(list, "Solution");
  notation = ui::paragraph(list, "", fonts::monoLarge, colors::text);
  numberLine = ui::box(list);
  lv_obj_set_size(numberLine, LV_PCT(100), lineHeight);
  ui::on(numberLine, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawLine(event); });
  note = ui::paragraph(list, "", fonts::caption);
  solve();
}

void InequalityPage::solve() {
  solution = solveInequality(state.inequality);
  ui::setText(lv_obj_get_child(input, 0), state.inequality);
  ui::setText(notation, solution.isSolved ? solution.notation : solution.error);
  ui::setColor(notation, solution.isSolved ? colors::text : colors::danger);
  std::string text;
  if (solution.isSolved && solution.intervals.empty()) text = "No real number satisfies this.";
  if (solution.isSolved && !solution.isExact) text = "Some limits are rounded.";
  if (solution.isSolved && solution.isExact && !solution.intervals.empty()) text = "Exact. A filled dot belongs to the solution, a hollow one does not.";
  ui::setText(note, text);
  lv_obj_set_flag(numberLine, LV_OBJ_FLAG_HIDDEN, !solution.isSolved);
  lv_obj_invalidate(numberLine);
}

void InequalityPage::drawLine(lv_event_t* event) const {
  lv_area_t area;
  lv_obj_get_coords(numberLine, &area);
  lv_layer_t* layer = lv_event_get_layer(event);
  const int width = lv_area_get_width(&area), y = area.y1 + lineHeight / 2;

  std::map<double, std::string> limits;
  for (const Interval& interval : solution.intervals) {
    if (!interval.lowIsOpenEnded) limits[interval.low.value] = interval.low.text;
    if (!interval.highIsOpenEnded) limits[interval.high.value] = interval.high.text;
  }
  // Limits are spread evenly when their true distances would put them on top of each other.
  const double lowest = limits.empty() ? 0 : limits.begin()->first, highest = limits.empty() ? 0 : limits.rbegin()->first;
  const int usable = width - 2 * lineInset - 60;
  double closest = 1;
  double previous = NAN;
  for (const auto& [value, name] : limits) {
    if (!std::isnan(previous)) closest = std::min(closest, (value - previous) / (highest - lowest));
    previous = value;
  }
  const bool isEven = closest * usable < 3 * dotRadius;
  std::map<double, int> places;
  int order = 0;
  for (const auto& [value, name] : limits) {
    const double share = limits.size() == 1 ? 0.5 : isEven ? static_cast<double>(order) / (limits.size() - 1) : (value - lowest) / (highest - lowest);
    places[value] = area.x1 + lineInset + 30 + static_cast<int>(share * usable);
    ++order;
  }

  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);
  const auto strike = [&](int fromX, int fromY, int toX, int toY, int thickness, lv_color_t lineColor) {
    line.p1.x = fromX;
    line.p1.y = fromY;
    line.p2.x = toX;
    line.p2.y = toY;
    line.width = thickness;
    line.color = lineColor;
    line.round_start = line.round_end = true;
    lv_draw_line(layer, &line);
  };
  const lv_color_t quiet = color(colors::faint), accent = Theme::instance().accent();
  const int left = area.x1 + 8, right = area.x2 - 8;
  strike(left, y, right, y, 3, quiet);
  for (const int direction : {-1, 1}) {
    const int tip = direction < 0 ? left : right;
    strike(tip, y, tip - direction * 10, y - 8, 3, quiet);
    strike(tip, y, tip - direction * 10, y + 8, 3, quiet);
  }
  for (const Interval& interval : solution.intervals) {
    const int from = interval.lowIsOpenEnded ? left : places[interval.low.value];
    const int to = interval.highIsOpenEnded ? right : places[interval.high.value];
    if (to > from) strike(from, y, to, y, 7, accent);
  }
  lv_draw_rect_dsc_t dot;
  lv_draw_rect_dsc_init(&dot);
  dot.radius = LV_RADIUS_CIRCLE;
  dot.border_color = accent;
  dot.border_width = 4;
  const auto mark = [&](double value, bool included) {
    dot.bg_color = included ? accent : color(colors::background);
    const int x = places[value];
    const lv_area_t spot = {x - dotRadius, y - dotRadius, x + dotRadius, y + dotRadius};
    lv_draw_rect(layer, &dot, &spot);
  };
  for (const Interval& interval : solution.intervals) {
    if (!interval.lowIsOpenEnded) mark(interval.low.value, interval.includesLow);
    if (!interval.highIsOpenEnded && !interval.isPoint()) mark(interval.high.value, interval.includesHigh);
  }
  lv_draw_label_dsc_t text;
  lv_draw_label_dsc_init(&text);
  text.font = fonts::caption;
  text.color = color(colors::text);
  text.align = LV_TEXT_ALIGN_CENTER;
  text.text_local = true;
  bool isBelow = true;
  for (const auto& [value, name] : limits) {
    const int top = isBelow ? y + dotRadius + 8 : y - dotRadius - 32;
    const lv_area_t spot = {places[value] - 90, top, places[value] + 90, top + 24};
    text.text = name.c_str();
    lv_draw_label(layer, &text, &spot);
    isBelow = !isBelow;
  }
}

}  // namespace cyborg
