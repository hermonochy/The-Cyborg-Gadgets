#include "GraphPages.h"

#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "FormulaField.h"

namespace cyborg {

namespace {

constexpr uint32_t curveColors[] = {0x22D3EE, 0xFFB52E, 0x4ADE80, 0xF471B5, 0xA78BFA, 0xFF6B6B};
constexpr int width = layout::width;
constexpr int height = layout::height;
constexpr double gridSpacing = 74;
constexpr float curveThickness = 3.4f;
constexpr double narrowestPixel = 1e-9;
constexpr double widestPixel = 1e9;
constexpr double zoomStep = 1.6;
constexpr uint32_t doubleTapMs = 320;

std::string tickText(double value, double step) {
  // Rounding away the noise of repeated addition: -0.30000000000000004 becomes -0.3.
  const double tidy = std::round(value / step) * step;
  return formatNumber(std::fabs(tidy) < step / 2 ? 0 : tidy, 6);
}

}  // namespace

uint32_t graphColor(const GraphFunction& function) { return curveColors[function.colorIndex % std::size(curveColors)]; }

struct GraphPage::Picture {
  HeapArray<uint16_t> pixels;
  GraphView view;
  std::atomic<bool> cancelled{false};
};

GraphPage::~GraphPage() {
  if (working) working->cancelled = true;
  // The image object points into the picture, so it goes first.
  if (image) lv_obj_delete(image);
  lv_image_cache_drop(&imageSource);
}

void GraphPage::build() {
  plane = ui::box(content());
  lv_obj_set_size(plane, width, height);
  lv_obj_add_flag(plane, LV_OBJ_FLAG_CLICKABLE);
  ui::on(plane, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawGrid(event); });
  image = lv_image_create(plane);
  lv_obj_set_style_blend_mode(image, LV_BLEND_MODE_ADDITIVE, 0);
  lv_obj_add_flag(image, LV_OBJ_FLAG_HIDDEN);
  overlay = ui::box(plane);
  lv_obj_set_size(overlay, width, height);
  ui::on(overlay, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawLabels(event); });
  for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(plane, code, [this, code](lv_event_t*) { handlePress(code); });
  }

  lv_obj_t* top = ui::row(content(), 4);
  lv_obj_set_width(top, 300);
  lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 12);
  lv_obj_t* bottom = ui::row(content(), 4);
  lv_obj_set_width(bottom, 270);
  lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, -12);
  const auto tool = [](lv_obj_t* parent, const char* icon, ui::Action action) {
    lv_obj_t* button = ui::iconButton(parent, icon, ui::ButtonLook::Secondary, std::move(action), 54);
    lv_obj_set_style_bg_opa(button, LV_OPA_80, 0);
    return button;
  };
  tool(top, icons::chevronLeft, [this] { back(); });
  tool(top, icons::equation, [this] { app().show<GraphFunctionsPage>(state); });
  traceButton = tool(top, icons::crosshair, [this] {
    isTracing = !isTracing;
    ui::setLook(traceButton, isTracing ? ui::ButtonLook::Primary : ui::ButtonLook::Secondary);
    traceX = state.view.centreX;
    updateReadout();
    lv_obj_invalidate(overlay);
  });
  tool(top, icons::more, [this] {
    ui::dialogs::choose("Graph", {{icons::home, "Reset view", [this] { fitView(); }},
                                  {icons::ruler, "Set the range", [this] { editRange(); }},
                                  {icons::rotate, state.graphAngles == AngleMode::Radians ? "Use degrees" : "Use radians", [this] {
                                     state.graphAngles = state.graphAngles == AngleMode::Radians ? AngleMode::Degrees : AngleMode::Radians;
                                     requestPicture();
                                   }}});
  });
  tool(bottom, icons::minus, [this] { zoom(zoomStep, width / 2, height / 2); });
  readout = ui::label(bottom, "", fonts::caption, colors::text);
  ui::grow(readout);
  lv_obj_set_style_text_align(readout, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_bg_color(readout, color(colors::background), 0);
  lv_obj_set_style_bg_opa(readout, LV_OPA_70, 0);
  lv_obj_set_style_radius(readout, 12, 0);
  tool(bottom, icons::plus, [this] { zoom(1 / zoomStep, width / 2, height / 2); });
}

// ---- Picture ----

void GraphPage::requestPicture() {
  parsed.clear();
  for (const GraphFunction& function : state.functions) parsed.push_back(std::make_shared<Expression>(Expression::parse(function.text)));
  updateReadout();
  lv_obj_invalidate(plane);
  if (working) {
    working->cancelled = true;
    pictureWanted = true;
    return;
  }
  pictureWanted = false;
  working = std::make_shared<Picture>();
  working->view = state.view;
  struct Curve {
    std::shared_ptr<const Expression> expression;
    uint32_t color;
  };
  std::vector<Curve> curves;
  for (size_t index = 0; index < state.functions.size(); ++index) {
    if (state.functions[index].isShown) curves.push_back({parsed[index], graphColor(state.functions[index])});
  }
  inBackground(
      system().workJobs,
      [picture = working, curves, angles = state.graphAngles] {
        const size_t size = static_cast<size_t>(width) * height;
        HeapArray<uint8_t> coverage = allocateLarge<uint8_t>(size);
        picture->pixels = allocateLarge<uint16_t>(size);
        if (!picture->pixels || !coverage) return;
        std::fill_n(picture->pixels.get(), size, uint16_t{0});
        for (const Curve& curve : curves) {
          const auto points = sampleGraph(*curve.expression, angles, picture->view, width, height, picture->cancelled);
          if (picture->cancelled) return;
          drawGraph(points, picture->pixels.get(), coverage.get(), width, height, curve.color, curveThickness);
        }
      },
      [this] {
        std::shared_ptr<Picture> finished = std::move(working);
        working = nullptr;
        if (!finished->cancelled && finished->pixels) {
          imageSource.header.magic = LV_IMAGE_HEADER_MAGIC;
          imageSource.header.cf = LV_COLOR_FORMAT_RGB565;
          imageSource.header.w = width;
          imageSource.header.h = height;
          imageSource.header.stride = width * 2;
          imageSource.data_size = static_cast<uint32_t>(width) * height * 2;
          imageSource.data = reinterpret_cast<const uint8_t*>(finished->pixels.get());
          lv_image_cache_drop(&imageSource);
          shown = std::move(finished);
          lv_image_set_src(image, &imageSource);
          lv_obj_remove_flag(image, LV_OBJ_FLAG_HIDDEN);
          placePicture();
        }
        if (pictureWanted) requestPicture();
      });
}

// Until the new picture is ready, the old one is moved to where it belongs now. After zooming it is hidden instead.
void GraphPage::placePicture() {
  if (!shown) return;
  const bool sameScale = shown->view.unitsPerPixelX == state.view.unitsPerPixelX && shown->view.unitsPerPixelY == state.view.unitsPerPixelY;
  lv_obj_set_flag(image, LV_OBJ_FLAG_HIDDEN, !sameScale);
  if (!sameScale) return;
  const double x = (shown->view.centreX - state.view.centreX) / state.view.unitsPerPixelX;
  const double y = (state.view.centreY - shown->view.centreY) / state.view.unitsPerPixelY;
  lv_obj_set_pos(image, static_cast<int>(std::clamp<double>(std::round(x), -width, width)), static_cast<int>(std::clamp<double>(std::round(y), -height, height)));
}

// ---- View ----

void GraphPage::drag(int dx, int dy) {
  state.view.centreX -= dx * state.view.unitsPerPixelX;
  state.view.centreY += dy * state.view.unitsPerPixelY;
  placePicture();
  requestPicture();
}

void GraphPage::zoom(double factor, int aroundX, int aroundY) {
  GraphView& view = state.view;
  const double x = view.fromPixelX(aroundX, width), y = view.fromPixelY(aroundY, height);
  const double wantedX = view.unitsPerPixelX * factor, wantedY = view.unitsPerPixelY * factor;
  if (std::min(wantedX, wantedY) < narrowestPixel || std::max(wantedX, wantedY) > widestPixel) return;
  view.unitsPerPixelX = wantedX;
  view.unitsPerPixelY = wantedY;
  view.centreX += x - view.fromPixelX(aroundX, width);
  view.centreY += y - view.fromPixelY(aroundY, height);
  placePicture();
  requestPicture();
}

void GraphPage::fitView() {
  state.view = GraphView{};
  if (state.graphAngles == AngleMode::Degrees) state.view.unitsPerPixelX = 2;
  placePicture();
  requestPicture();
}

void GraphPage::editRange() {
  const auto limits = std::make_shared<std::array<double, 4>>();
  const GraphView& view = state.view;
  *limits = {view.fromPixelX(0, width), view.fromPixelX(width, width), view.fromPixelY(height, height), view.fromPixelY(0, height)};
  static constexpr const char* names[] = {"x from", "x to", "y from", "y to"};
  // Asks for the four limits one after another.
  const auto ask = std::make_shared<std::function<void(int)>>();
  *ask = [this, limits, weak = std::weak_ptr(ask)](int index) {
    const auto again = weak.lock();
    const double lowest = index % 2 == 1 ? (*limits)[index - 1] : -1e9;
    ui::dialogs::enterNumber(names[index], {(*limits)[index], lowest, 1e9, 3, ""}, [this, limits, index, again, lowest](double value) {
      if (index % 2 == 1 && value <= lowest) return;
      (*limits)[index] = value;
      if (index < 3) return (*again)(index + 1);
      const auto& [left, right, bottom, top] = *limits;
      if (right <= left || top <= bottom) return;
      state.view = {(left + right) / 2, (bottom + top) / 2, (right - left) / width, (top - bottom) / height};
      placePicture();
      requestPicture();
    });
  };
  (*ask)(0);
}

// ---- Touch ----

void GraphPage::handlePress(lv_event_code_t code) {
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  switch (code) {
    case LV_EVENT_PRESSED:
      lastPoint = point;
      hasMoved = false;
      if (isTracing) updateTrace(point.x);
      break;
    case LV_EVENT_PRESSING: {
      if (isTracing) {
        if (point.x != lastPoint.x) updateTrace(point.x);
        lastPoint = point;
        break;
      }
      const int dx = point.x - lastPoint.x, dy = point.y - lastPoint.y;
      if (!hasMoved && std::abs(dx) + std::abs(dy) < 6) break;
      hasMoved = true;
      lastPoint = point;
      if (dx != 0 || dy != 0) drag(dx, dy);
      break;
    }
    default:
      if (isTracing || hasMoved || code != LV_EVENT_RELEASED) break;
      if (lv_tick_elaps(lastTapMs) < doubleTapMs) {
        zoom(1 / zoomStep / zoomStep, point.x, point.y);
        lastTapMs = 0;
      } else {
        lastTapMs = lv_tick_get();
      }
      break;
  }
}

void GraphPage::updateTrace(int pixelX) {
  traceX = state.view.fromPixelX(pixelX, width);
  // A tap near another curve follows that one from now on.
  if (!hasMoved) {
    double nearest = INFINITY;
    for (size_t index = 0; index < parsed.size(); ++index) {
      if (!state.functions[index].isShown || !parsed[index]->isValid()) continue;
      Variables variables;
      variables.x = traceX;
      const Evaluation value = parsed[index]->evaluate(variables, state.graphAngles);
      if (!value) continue;
      const double distance = std::fabs(state.view.toPixelY(value.value, height) - lastPoint.y);
      if (distance < nearest) {
        nearest = distance;
        tracedFunction = index;
      }
    }
  }
  hasMoved = true;
  updateReadout();
  lv_obj_invalidate(overlay);
}

void GraphPage::updateReadout() {
  if (!isTracing) {
    ui::setText(readout, "");
    return;
  }
  // As many digits as one pixel can tell apart.
  const int digits = std::clamp(static_cast<int>(std::ceil(std::log10(std::max(1e-12, std::fabs(traceX) / state.view.unitsPerPixelX)))) + 1, 2, 9);
  std::string text = "x = " + formatNumber(traceX, digits) + "\n";
  if (tracedFunction < parsed.size() && parsed[tracedFunction]->isValid()) {
    Variables variables;
    variables.x = std::strtod(formatNumber(traceX, digits).c_str(), nullptr);
    const Evaluation value = parsed[tracedFunction]->evaluate(variables, state.graphAngles);
    text += value ? "y = " + formatNumber(value.value, 6) : "undefined";
    ui::setColor(readout, graphColor(state.functions[tracedFunction]));
  }
  ui::setText(readout, text);
}

// ---- Drawing ----

void GraphPage::drawGrid(lv_event_t* event) const {
  lv_layer_t* layer = lv_event_get_layer(event);
  const GraphView& view = state.view;
  lv_draw_rect_dsc_t line;
  lv_draw_rect_dsc_init(&line);
  const auto drawLine = [&](double pixel, bool isVertical, bool isAxis) {
    const int place = static_cast<int>(std::lround(pixel)), reach = isAxis ? 1 : 0;
    line.bg_color = color(isAxis ? colors::muted : colors::raised);
    const lv_area_t area = isVertical ? lv_area_t{place, 0, place + reach, height - 1} : lv_area_t{0, place, width - 1, place + reach};
    lv_draw_rect(layer, &line, &area);
  };
  const double stepX = gridStep(view.unitsPerPixelX, gridSpacing), stepY = gridStep(view.unitsPerPixelY, gridSpacing);
  const double left = view.fromPixelX(0, width), bottom = view.fromPixelY(height, height);
  for (double x = std::ceil(left / stepX) * stepX; view.toPixelX(x, width) < width; x += stepX) drawLine(view.toPixelX(x, width), true, false);
  for (double y = std::ceil(bottom / stepY) * stepY; view.toPixelY(y, height) > 0; y += stepY) drawLine(view.toPixelY(y, height), false, false);
  const double axisX = view.toPixelX(0, width), axisY = view.toPixelY(0, height);
  if (axisX >= 0 && axisX < width) drawLine(axisX, true, true);
  if (axisY >= 0 && axisY < height) drawLine(axisY, false, true);
}

void GraphPage::drawLabels(lv_event_t* event) const {
  lv_layer_t* layer = lv_event_get_layer(event);
  const GraphView& view = state.view;
  lv_draw_label_dsc_t text;
  lv_draw_label_dsc_init(&text);
  text.font = fonts::caption;
  text.color = color(colors::muted);
  text.text_local = true;
  // Labels follow the axes but stay on screen, clear of the buttons.
  const int axisX = std::clamp(static_cast<int>(std::clamp<double>(view.toPixelX(0, width), 0, width)), 20, width - 84);
  const int axisY = std::clamp(static_cast<int>(std::clamp<double>(view.toPixelY(0, height), 0, height)), 80, height - 104);
  const double stepX = gridStep(view.unitsPerPixelX, gridSpacing), stepY = gridStep(view.unitsPerPixelY, gridSpacing);
  const auto write = [&](const std::string& content, const lv_area_t& area, lv_text_align_t align) {
    text.text = content.c_str();
    text.align = align;
    lv_draw_label(layer, &text, &area);
  };
  for (double x = std::ceil(view.fromPixelX(0, width) / stepX) * stepX; view.toPixelX(x, width) < width; x += stepX) {
    if (std::fabs(x) < stepX / 2) continue;
    const int place = static_cast<int>(view.toPixelX(x, width));
    write(tickText(x, stepX), {place - 40, axisY + 5, place + 40, axisY + 28}, LV_TEXT_ALIGN_CENTER);
  }
  for (double y = std::ceil(view.fromPixelY(height, height) / stepY) * stepY; view.toPixelY(y, height) > 0; y += stepY) {
    const int place = static_cast<int>(view.toPixelY(y, height));
    if (std::fabs(y) < stepY / 2 || place < 74 || place > height - 90) continue;
    write(tickText(y, stepY), {axisX + 7, place - 12, axisX + 90, place + 12}, LV_TEXT_ALIGN_LEFT);
  }

  if (!isTracing) return;
  const double pixelX = view.toPixelX(traceX, width);
  if (pixelX < 0 || pixelX >= width) return;
  lv_draw_rect_dsc_t shape;
  lv_draw_rect_dsc_init(&shape);
  shape.bg_color = color(colors::muted);
  shape.bg_opa = LV_OPA_60;
  const int x = static_cast<int>(pixelX);
  const lv_area_t cursor = {x, 0, x, height - 1};
  lv_draw_rect(layer, &shape, &cursor);
  shape.radius = LV_RADIUS_CIRCLE;
  shape.bg_opa = LV_OPA_COVER;
  shape.border_color = color(colors::background);
  shape.border_width = 3;
  Variables variables;
  variables.x = traceX;
  for (size_t index = 0; index < parsed.size(); ++index) {
    if (!state.functions[index].isShown || !parsed[index]->isValid()) continue;
    const Evaluation value = parsed[index]->evaluate(variables, state.graphAngles);
    const double pixelY = value ? view.toPixelY(value.value, height) : -100;
    if (pixelY < -20 || pixelY > height + 20) continue;
    const int y = static_cast<int>(pixelY), radius = index == tracedFunction ? 11 : 7;
    shape.bg_color = color(graphColor(state.functions[index]));
    const lv_area_t spot = {x - radius, y - radius, x + radius, y + radius};
    lv_draw_rect(layer, &shape, &spot);
  }
}

// ---- Functions ----

void GraphFunctionsPage::build() {
  list = ui::scrollColumn(content());
  addAction(icons::plus, [this] {
    if (state.functions.size() >= maximumFunctions) {
      system().shell.toast("There is room for " + std::to_string(maximumFunctions) + " functions");
      return;
    }
    edit(state.functions.size());
  });
  rebuild();
}

void GraphFunctionsPage::rebuild() {
  lv_obj_clean(list);
  if (state.functions.empty()) ui::emptyState(list, icons::graph, "Nothing to plot", "Tap + to add a function of x.");
  for (size_t index = 0; index < state.functions.size(); ++index) {
    const GraphFunction& function = state.functions[index];
    const ui::ListRow row = ui::listRow(list, icons::graph, function.text, function.isShown ? "" : "Hidden", [this, index] { edit(index); }, " ");
    lv_obj_remove_style(row.icon, Theme::instance().accentText(), 0);
    ui::setColor(row.icon, function.isShown ? graphColor(function) : colors::faint);
    lv_obj_set_style_text_font(row.title, fonts::mono, 0);
    lv_obj_set_style_pad_right(row.root, 4, 0);
    ui::iconButton(row.root, function.isShown ? icons::eye : icons::eyeOff, ui::ButtonLook::Quiet, [this, index] {
      state.functions[index].isShown = !state.functions[index].isShown;
      rebuild();
    });
    ui::iconButton(row.root, icons::trash, ui::ButtonLook::Quiet, [this, index] {
      state.functions.erase(state.functions.begin() + static_cast<long>(index));
      rebuild();
    });
    lv_obj_delete(row.trailing);
  }
}

void GraphFunctionsPage::edit(size_t index) {
  const auto check = [](const std::string& text, size_t& position) -> std::string {
    const Expression parsed = Expression::parse(text);
    if (parsed.usesY()) return "Write y in terms of x";
    if (parsed.isValid()) return "";
    position = parsed.errorPosition();
    return describe(parsed.error());
  };
  const bool isNew = index == state.functions.size();
  app().show<FormulaPage>("y =", isNew ? "" : state.functions[index].text, KeypadKind::Function, check, [this, index, isNew](const std::string& text) {
    if (isNew) {
      uint8_t unused = 0;
      const auto isTaken = [&](const GraphFunction& other) { return other.colorIndex == unused; };
      while (std::any_of(state.functions.begin(), state.functions.end(), isTaken)) ++unused;
      state.functions.push_back({text, true, unused});
    } else {
      state.functions[index].text = text;
    }
    rebuild();
  });
}

}  // namespace cyborg
