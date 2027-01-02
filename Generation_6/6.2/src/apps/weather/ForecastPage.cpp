#include <algorithm>

#include "../../AppKit.h"
#include "WeatherPages.h"

namespace cyborg {

namespace {

constexpr uint32_t retryDelaysMs[] = {60000, 300000, 900000};
constexpr uint32_t shortestPauseMs = 5000;  // Between two taps on refresh.
constexpr int64_t outdatedSeconds = 3 * 3600;
constexpr size_t largestAnswer = 64 * 1024;
constexpr int hourWidth = 46;
constexpr int chartHeight = 190;
constexpr uint32_t rainColor = 0x3B82F6;

std::string percent(float value) { return std::isnan(value) ? "–" : std::to_string(std::lround(value)) + "%"; }

}  // namespace

void ForecastPage::build() {
  refreshButton = addAction(icons::refresh, [this] { refresh(true); });
  addAction(icons::mapPin, [this] { app().show<PlacesPage>(state); });
  addAction(icons::tune, [this] { app().show<WeatherSettingsPage>(state); });
  list = ui::scrollColumn(content());
  every(30000, [this] {
    showStatus();
    refresh(false);
  });
}

void ForecastPage::onShow() {
  setTitle(title());
  const std::string wanted = state.places.empty() ? "" : state.places[state.shownPlace].key();
  if (wanted != shownKey) {
    shownKey = wanted;
    failures = 0;
    triedAtMs = 0;
    problem.clear();
    forecast = {};
    fetchedAtUtc = 0;
    loadCached();
  }
  rebuild();
  refresh(false);
}

void ForecastPage::onEvent(const Event& event) {
  if (event.type == EventType::WifiChanged && system().wifi.isConnected() && failures > 0) {
    failures = 0;
    refresh(false);
  }
}

void ForecastPage::loadCached() {
  if (shownKey.empty()) return;
  JsonDocument document(LargeJsonAllocator::instance());
  if (!state.cache->load(shownKey, document, &fetchedAtUtc)) return;
  forecast = parseForecast(document.as<JsonObjectConst>());
  if (!forecast.isValid()) fetchedAtUtc = 0;
}

bool ForecastPage::isOutdated() const { return system().time.nowUtc() - fetchedAtUtc > outdatedSeconds; }

// The network is only used while this page is in front, so the application costs nothing once it is closed.
void ForecastPage::refresh(bool isForced) {
  if (state.places.empty() || isLoading) return;
  const uint32_t sinceTry = uptimeMs() - triedAtMs;
  if (isForced) {
    if (triedAtMs != 0 && sinceTry < shortestPauseMs) return;
  } else {
    if (failures > 0 && sinceTry < retryDelaysMs[std::min<size_t>(failures - 1, std::size(retryDelaysMs) - 1)]) return;
    const bool isDue = fetchedAtUtc == 0 || (state.refreshMinutes > 0 && system().time.nowUtc() - fetchedAtUtc >= state.refreshMinutes * 60);
    if (!isDue) return;
  }
  triedAtMs = uptimeMs();
  isLoading = true;
  showStatus();
  HttpRequest wanted;
  const WeatherPlace place = state.places[state.shownPlace];
  wanted.url = forecastUrl(place, system().settings.get().preciseWeather);
  wanted.largestBody = largestAnswer;
  request = system().web.get(wanted, [this, place](const WebResponse& response) {
    isLoading = false;
    accept(response, place);
  });
}

void ForecastPage::accept(const WebResponse& response, const WeatherPlace& place) {
  if (place.key() != shownKey) return;
  JsonDocument document(LargeJsonAllocator::instance());
  problem = describe(response.error);
  const bool isReadable = !response.body.empty() && deserializeJson(document, response.body.data(), response.body.size()) == DeserializationError::Ok;
  if (response.error == WebError::HttpStatus && isReadable && document["reason"].is<const char*>()) problem = document["reason"].as<std::string>();
  if (response.error == WebError::None) {
    const Forecast received = isReadable ? parseForecast(document.as<JsonObjectConst>()) : Forecast{};
    if (received.isValid()) {
      forecast = received;
      fetchedAtUtc = system().time.nowUtc();
      failures = 0;
      state.cache->save(shownKey, document);
      rebuild();
      return;
    }
    problem = "The answer of the weather service could not be read.";
  }
  ++failures;
  forecast.isValid() ? showStatus() : rebuild();
}

void ForecastPage::showStatus() {
  ui::setEnabled(refreshButton, !isLoading && !state.places.empty());
  if (!status) return;
  if (isLoading) {
    ui::setColor(status, colors::muted);
    ui::setText(status, "Updating...");
    return;
  }
  const CivilTime when = system().time.localAt(fetchedAtUtc), now = system().time.now();
  const bool isToday = when.day == now.day && when.month == now.month && when.year == now.year;
  const std::string age = "Updated " + (isToday ? "" : system().time.formatDate(when) + " ") + system().time.formatTime(when);
  const bool warns = !problem.empty() || isOutdated();
  ui::setColor(status, warns ? colors::warning : colors::muted);
  ui::setText(status, problem.empty() ? age + (isOutdated() ? ". It may be out of date." : "") : age + ". " + problem + " It may be out of date.");
}

void ForecastPage::rebuild() {
  lv_obj_clean(list);
  status = nullptr;
  if (state.places.empty()) {
    ui::emptyState(list, icons::cloud, "No place yet", "Search for a town or enter its coordinates.");
    lv_obj_set_width(ui::button(list, "Add a place", ui::ButtonLook::Primary, [this] { app().show<PlacesPage>(state); }, icons::plus), LV_PCT(100));
    showStatus();
    return;
  }
  if (!forecast.isValid()) {
    if (isLoading || problem.empty()) {
      lv_obj_t* busy = ui::box(list);
      lv_obj_set_size(busy, LV_PCT(100), 200);
      lv_obj_center(ui::busySpinner(busy));
    } else {
      ui::emptyState(list, icons::cloud, "No forecast", problem + " Nothing has been saved for this place yet.");
      lv_obj_set_width(ui::button(list, "Try again", ui::ButtonLook::Primary, [this] { refresh(true); }, icons::refresh), LV_PCT(100));
    }
    showStatus();
    return;
  }
  addHeadline();
  addHourly();
  addDetails();
  addDays();
  lv_obj_t* credit = ui::paragraph(list, "Weather data by Open-Meteo.com, CC BY 4.0", fonts::caption, colors::faint);
  lv_obj_set_style_text_align(credit, LV_TEXT_ALIGN_CENTER, 0);
  showStatus();
}

void ForecastPage::addHeadline() {
  const WeatherLook look = lookOf(forecast.current.code, forecast.current.isDay);
  lv_obj_t* line = ui::row(list, 14);
  lv_obj_set_flex_align(line, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  ui::label(line, look.icon, fonts::iconLarge, look.color);
  ui::label(line, formatTemperature(forecast.current.temperature, state.units), fonts::numberLarge);
  lv_obj_t* words = ui::column(line, 0);
  lv_obj_set_width(words, LV_SIZE_CONTENT);
  ui::label(words, look.text, fonts::body);
  ui::label(words, "feels " + formatTemperature(forecast.current.feelsLike, state.units, true), fonts::caption, colors::muted);
  const Forecast::Day& today = forecast.days.front();
  ui::label(words, icons::arrowUp + formatTemperature(today.highest, state.units) + "  " + icons::arrowDown + formatTemperature(today.lowest, state.units), fonts::caption, colors::muted);
  status = ui::paragraph(list, "", fonts::caption);
  lv_obj_set_style_text_align(status, LV_TEXT_ALIGN_CENTER, 0);
}

void ForecastPage::addHourly() {
  if (forecast.hours.size() < 2) return;
  lv_obj_t* card = ui::card(list);
  lv_obj_set_style_pad_hor(card, 0, 0);
  lv_obj_add_flag(card, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
  lv_obj_set_scroll_dir(card, LV_DIR_HOR);
  lv_obj_set_scrollbar_mode(card, LV_SCROLLBAR_MODE_OFF);
  lv_obj_t* chart = ui::box(card);
  lv_obj_set_size(chart, static_cast<int32_t>(forecast.hours.size()) * hourWidth + 20, chartHeight);
  ui::on(chart, LV_EVENT_DRAW_MAIN, [this, chart](lv_event_t* event) { drawHours(event, chart); });
}

// Hours from left to right: time, sky, the temperature curve and the chance of rain as bars.
void ForecastPage::drawHours(lv_event_t* event, lv_obj_t* chart) const {
  lv_area_t area;
  lv_obj_get_coords(chart, &area);
  lv_layer_t* layer = lv_event_get_layer(event);
  constexpr int curveTop = 82, curveBottom = 128, barBottom = 166, barHeight = 28;
  float lowest = 1e6f, highest = -1e6f;
  for (const Forecast::Hour& hour : forecast.hours) {
    if (std::isnan(hour.temperature)) continue;
    lowest = std::min(lowest, hour.temperature);
    highest = std::max(highest, hour.temperature);
  }
  const float range = std::max(1.0f, highest - lowest);
  const auto heightOf = [&](float temperature) { return area.y1 + curveBottom - static_cast<int32_t>((temperature - lowest) / range * (curveBottom - curveTop)); };
  const auto middleOf = [&](size_t index) { return area.x1 + 10 + static_cast<int32_t>(index) * hourWidth + hourWidth / 2; };

  lv_draw_label_dsc_t text;
  lv_draw_label_dsc_init(&text);
  text.align = LV_TEXT_ALIGN_CENTER;
  text.text_local = true;
  const auto write = [&](size_t index, int top, const std::string& content, const lv_font_t* font, uint32_t textColor) {
    text.font = font;
    text.color = color(textColor);
    text.text = content.c_str();
    const lv_area_t box = {middleOf(index) - 34, area.y1 + top, middleOf(index) + 34, area.y1 + top + lv_font_get_line_height(font)};
    lv_draw_label(layer, &text, &box);
  };

  lv_draw_rect_dsc_t bar;
  lv_draw_rect_dsc_init(&bar);
  bar.radius = 3;
  bar.bg_color = color(rainColor);
  lv_draw_line_dsc_t line;
  lv_draw_line_dsc_init(&line);
  line.color = Theme::instance().accent();
  line.width = 4;
  line.round_start = line.round_end = true;
  for (size_t index = 0; index < forecast.hours.size(); ++index) {
    const Forecast::Hour& hour = forecast.hours[index];
    if (!std::isnan(hour.precipitationChance) && hour.precipitationChance >= 1) {
      const auto height = std::max<int32_t>(2, std::lround(hour.precipitationChance / 100 * barHeight));
      const lv_area_t column = {middleOf(index) - 9, area.y1 + barBottom - height, middleOf(index) + 9, area.y1 + barBottom};
      lv_draw_rect(layer, &bar, &column);
    }
    if (index + 1 < forecast.hours.size() && !std::isnan(hour.temperature) && !std::isnan(forecast.hours[index + 1].temperature)) {
      line.p1 = {static_cast<lv_value_precise_t>(middleOf(index)), static_cast<lv_value_precise_t>(heightOf(hour.temperature))};
      line.p2 = {static_cast<lv_value_precise_t>(middleOf(index + 1)), static_cast<lv_value_precise_t>(heightOf(forecast.hours[index + 1].temperature))};
      lv_draw_line(layer, &line);
    }
    if (index % 2 != 0) continue;  // Every other hour leaves room for the numbers.
    const CivilTime local = forecast.localAt(hour.timeUtc);
    const WeatherLook look = lookOf(hour.code, hour.isDay);
    write(index, 0, index == 0 ? "Now" : system().time.formatTime(local), fonts::caption, colors::muted);
    write(index, 24, look.icon, fonts::iconSmall, look.color);
    if (!std::isnan(hour.temperature)) write(index, heightOf(hour.temperature) - area.y1 - 28, formatTemperature(hour.temperature, state.units), fonts::caption, colors::text);
    if (!std::isnan(hour.precipitationChance) && hour.precipitationChance >= 1) write(index, barBottom + 1, percent(hour.precipitationChance), fonts::caption, colors::muted);
  }
}

void ForecastPage::addDetails() {
  const Forecast::Current& now = forecast.current;
  const Forecast::Day& today = forecast.days.front();
  const auto clock = [this](int64_t utc) { return utc > 0 ? system().time.formatTime(forecast.localAt(utc)) : std::string("–"); };
  const float chance = !std::isnan(today.precipitationChance) || forecast.hours.empty() ? today.precipitationChance : forecast.hours.front().precipitationChance;
  const struct {
    const char* icon;
    const char* name;
    std::string value;
  } facts[] = {{icons::wind, "Wind", formatWind(now.windSpeed, state.units) + " " + compassPoint(now.windDirection)},
               {icons::wind, "Gusts", formatWind(now.windGusts, state.units)},
               {icons::droplet, "Humidity", percent(now.humidity)},
               {icons::gauge, "Pressure", formatPressure(now.pressure, state.units)},
               {icons::umbrella, "Rain today", percent(chance)},
               {icons::sun, "UV index", std::isnan(today.uvIndex) ? "–" : std::to_string(std::lround(today.uvIndex))},
               {icons::sunrise, "Sunrise", clock(today.sunriseUtc)},
               {icons::sunset, "Sunset", clock(today.sunsetUtc)}};
  lv_obj_t* grid = ui::row(list, 8);
  lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
  lv_obj_set_style_pad_row(grid, 8, 0);
  for (const auto& fact : facts) {
    lv_obj_t* card = ui::card(grid);
    lv_obj_set_width(card, layout::isLandscape() ? 152 : 187);
    lv_obj_set_style_pad_all(card, 12, 0);
    lv_obj_t* caption = ui::inlineRow(card, 6);
    ui::accentLabel(caption, fact.icon, fonts::iconSmall);
    ui::label(caption, fact.name, fonts::caption, colors::muted);
    ui::label(card, fact.value, fonts::body);
  }
}

// One line per day. The bars share one scale, so warm and cold days can be compared at a glance.
void ForecastPage::addDays() {
  float lowest = 1e6f, highest = -1e6f;
  for (const Forecast::Day& day : forecast.days) {
    if (!std::isnan(day.lowest)) lowest = std::min(lowest, day.lowest);
    if (!std::isnan(day.highest)) highest = std::max(highest, day.highest);
  }
  const float range = std::max(1.0f, highest - lowest);
  lv_obj_t* card = ui::card(list);
  lv_obj_set_style_pad_row(card, 12, 0);
  for (size_t index = 0; index < forecast.days.size(); ++index) {
    const Forecast::Day& day = forecast.days[index];
    const WeatherLook look = lookOf(day.code, true);
    lv_obj_t* line = ui::row(card, 6);
    const auto cell = [&](const std::string& text, int width, const lv_font_t* font, uint32_t textColor) {
      lv_obj_t* object = ui::label(line, text, font, textColor);
      lv_obj_set_width(object, width);
      return object;
    };
    cell(index == 0 ? "Today" : std::string(TimeService::weekdayName(forecast.localAt(day.timeUtc + 12 * 3600).weekday)).substr(0, 3), 62, fonts::body, colors::text);
    cell(look.icon, 30, fonts::icon, look.color);
    cell(std::isnan(day.precipitationChance) || day.precipitationChance < 5 ? "" : percent(day.precipitationChance), 44, fonts::caption, rainColor + 0x202000);
    lv_obj_set_style_text_align(cell(formatTemperature(day.lowest, state.units), 54, fonts::body, colors::muted), LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_t* track = ui::box(line);
    ui::grow(track);
    lv_obj_set_height(track, 8);
    lv_obj_set_style_radius(track, 4, 0);
    lv_obj_set_style_bg_color(track, color(colors::raised), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    if (!std::isnan(day.lowest) && !std::isnan(day.highest)) {
      lv_obj_t* bar = ui::box(track);
      const int from = static_cast<int>((day.lowest - lowest) / range * 100), to = static_cast<int>((day.highest - lowest) / range * 100);
      lv_obj_set_size(bar, LV_PCT(std::max(6, to - from)), 8);
      lv_obj_set_pos(bar, LV_PCT(std::min(from, 94)), 0);
      lv_obj_set_style_radius(bar, 4, 0);
      lv_obj_add_style(bar, Theme::instance().accentFill(), 0);
      lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
    }
    cell(formatTemperature(day.highest, state.units), 54, fonts::body, colors::text);
  }
}

}  // namespace cyborg
