#include <algorithm>
#include <cstdio>

#include "../../AppKit.h"
#include "../../hardware/SystemInfo.h"
#include "GamePages.h"

namespace cyborg {

namespace {

constexpr float holdAfterPause = 0.7f;
constexpr uint32_t idlePauseMs = 180000;  // A game that nobody plays should not keep the screen on.
constexpr size_t largestAsset = 64 * 1024;
constexpr int pauseReach = 38, pauseDepth = 46;  // The area around the pause sign that takes touches.
constexpr const char* assetFolder = "Games";

}  // namespace

GamePage::GamePage(GameRecords& gameRecords, const GameInfo& chosen, bool continuesSession)
    : records(gameRecords), info(chosen), wantsSession(continuesSession), audio(System::instance().audio) {
  lockOrientation(info.view.isWide ? OrientationLock::SteadyLandscape : OrientationLock::Portrait);
}

GamePage::~GamePage() {
  records.setRunningSession(nullptr);
  // The display task may still be reading a picture.
  while (!system().display.isFrameDone()) sleepMs(1);
  lv_image_cache_drop(&image);
}

void GamePage::build() {
  stage = ui::box(content());
  lv_obj_set_size(stage, LV_PCT(100), LV_PCT(100));
  lv_obj_add_flag(stage, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(stage, LV_OBJ_FLAG_GESTURE_BUBBLE);
  ui::on(stage, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawThroughInterface(event); });
  for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
    ui::on(stage, code, [this, code](lv_event_t*) { handleTouch(code); });
  }
  showsPerformance = records.showsPerformance();
  records.notePlayed(info);
  records.setRunningSession([this] { keepSession(); });
  begin(wantsSession);
  every(4, [this] { tick(); });
}

void GamePage::begin(bool continuesSession) {
  if (!session) {
    GameSession::Setup setup;
    setup.option = [this](const char* key) { return info.scoredBy && std::string(key) == info.scoredBy ? variant : records.option(info, key); };
    setup.readAsset = [this](const char* fileName, AssetPlace place) {
      if (place == AssetPlace::Card && !system().files.isCardAvailable()) return std::string();
      LargeVector<char> text;
      const std::string path = (place == AssetPlace::Card ? SdCard::mountPoint : FileService::internalFolder()) + "/" + assetFolder + "/" + info.id + "/" + fileName;
      return system().files.read(path, text, largestAsset) == FileError::None ? std::string(text.begin(), text.end()) : std::string();
    };
    setup.seed = static_cast<uint32_t>(system().time.nowUtcMs()) ^ uptimeMs() << 8;
    session = std::make_unique<GameSession>(info, audio, std::move(setup));
    const size_t pixels = static_cast<size_t>(session->width()) * session->height();
    for (HeapArray<uint16_t>& buffer : buffers) buffer = allocateLarge<uint16_t>(pixels);
    if (!buffers[0] || !buffers[1]) {
      phase = Phase::Broken;
      lv_obj_center(ui::emptyState(content(), icons::warning, "Not enough memory", "Close other applications or restart the watch, then try again."));
      return;
    }
    for (HeapArray<uint16_t>& buffer : buffers) std::fill_n(buffer.get(), pixels, uint16_t{0});
    image.header.magic = LV_IMAGE_HEADER_MAGIC;
    image.header.cf = LV_COLOR_FORMAT_RGB565;
    image.header.w = static_cast<uint16_t>(session->width());
    image.header.h = static_cast<uint16_t>(session->height());
    image.header.stride = static_cast<uint16_t>(session->width() * 2);
    image.data_size = static_cast<uint32_t>(pixels * 2);
  }
  JsonDocument saved(LargeJsonAllocator::instance());
  const bool hasSession = continuesSession && records.loadSession(info, saved);
  variant = hasSession ? saved["variant"] | 0 : records.variant(info);  // Stays the same until the session ends.
  session->start();
  hasUnsavedProgress = false;
  if (continuesSession && (!hasSession || !session->load(saved.as<JsonObjectConst>()))) {
    session->start();
    system().shell.toast("The saved game could not be read");
  }
  phase = Phase::Paused;
}

// ---- Running and pausing ----

void GamePage::onShow() {
  if (phase == Phase::Broken) return;
  if (phase == Phase::Over) return showResult();
  if (hasUnsavedProgress) return showPauseMenu();  // Back from another page, or the screen was off.
  run();
}

void GamePage::onHide() {
  if (phase == Phase::Running) pause();
  keepSession();
}

void GamePage::run() {
  phase = Phase::Running;
  holdSeconds = hasUnsavedProgress ? holdAfterPause : 0;
  tickedAtUs = uptimeUs();
  touchedAtMs = uptimeMs();
  ignoresTouch = true;  // The finger may still be on the menu's button.
  session->touches().reset();
  awake = system().power.keepAwake(AwakeLock::Screen);
  if (records.isTilted(info)) {
    TiltControl& tilt = session->services().tilt;
    tilt.begin(system().motion, system().orientation.current(), records.tiltSettings(info));
    if (!tilt.isActive()) system().shell.toast("The motion sensor does not answer. The settings of the game offer touch.");
  }
  audio.resume();
  session->running().onResume();
}

void GamePage::pause() {
  if (phase != Phase::Running) return;
  phase = Phase::Paused;
  session->running().onPause();
  audio.suspend();
  session->services().tilt.stop();
  awake.release();
  system().power.noteActivity();  // Starts the usual screen timeout afresh.
}

bool GamePage::onBack() {
  if (phase != Phase::Running) return false;
  pause();
  showPauseMenu();
  return true;
}

void GamePage::onEvent(const Event& event) {
  if (event.type == EventType::AlertChanged && system().notifications.currentAlert() && phase == Phase::Running) {
    pause();
    showPauseMenu();
  }
}

void GamePage::showPauseMenu() {
  if (ui::dialogs::isOpen()) return;
  const auto resume = [this] { run(); };
  std::vector<ui::dialogs::Choice> choices = {{icons::play, "Resume", resume}, {icons::restart, "Restart", [this] {
                                                                                  records.dropSession(info);
                                                                                  begin(false);
                                                                                  run();
                                                                                }}};
  if (records.isTilted(info)) {
    choices.push_back({icons::compass, "Set neutral position", [this] {
                         session->services().tilt.calibrate();
                         run();
                       }});
  }
  if (info.canSave) {
    choices.push_back({icons::save, "Save", [this] {
                         keepSession();
                         system().shell.toast("Saved");
                         showPauseMenu();
                       }});
  }
  choices.push_back({icons::settings, "Settings", [this] { app().show<GameOptionsPage>(records, info); }});
  choices.push_back({icons::help, "How to play", [this] { app().show<GameControlsPage>(info); }});
  choices.push_back({icons::close, "Exit", [this] { leave(); }});
  ui::dialogs::ChooseOptions options;
  options.text = session->running().statusLine();
  options.whenDismissed = resume;
  ui::dialogs::choose(info.name, std::move(choices), options);
}

void GamePage::showResult() {
  if (ui::dialogs::isOpen()) return;
  const Game& game = session->running();
  const int place = hasUnsavedProgress ? records.addScore(info, variant, game.score()) : 0;
  if (hasUnsavedProgress && info.canSave) records.dropSession(info);
  hasUnsavedProgress = false;
  ui::dialogs::ChooseOptions options;
  options.text = formatScore(info.scoreKind, game.score());
  if (place == 1) options.text += ". A new record!";
  if (place > 1) options.text += ". Place " + std::to_string(place) + " among your best.";
  options.whenDismissed = [this] { leave(); };
  ui::dialogs::choose(game.verdict(), {{icons::restart, "Play again", [this] {
                                          begin(false);
                                          run();
                                        }},
                                       {icons::close, "Exit", [this] { leave(); }}},
                      options);
}

void GamePage::leave() {
  keepSession();
  phase = Phase::Over;
  hasUnsavedProgress = false;
  back();
}

void GamePage::keepSession() {
  if (!info.canSave || !hasUnsavedProgress || !session || session->running().isOver()) return;
  JsonDocument document(LargeJsonAllocator::instance());
  session->save(document.to<JsonObject>());
  if (document.size() == 0) return;
  if (info.scoredBy) document["variant"] = variant;
  records.saveSession(info, document);
}

// Before a game with tilt control goes on, the hand has to rest for a moment.
bool GamePage::isTakingNeutral() const {
  const TiltControl& tilt = session->services().tilt;
  return tilt.isActive() && tilt.isCalibrating();
}

// ---- Pictures ----

void GamePage::tick() {
  if (phase != Phase::Running) return;
  if (hasNewFrame) {
    if (!system().display.isFrameDone()) return;
    present();
  }
  if (uptimeMs() - touchedAtMs > idlePauseMs) {
    pause();
    showPauseMenu();
    return;
  }
  const int64_t now = uptimeUs();
  const float elapsed = std::min(0.25f, static_cast<float>(now - tickedAtUs) / 1e6f);
  if (elapsed < session->stepSeconds() * 0.9f) return;  // Nothing new to show yet.
  tickedAtUs = now;
  TiltControl& tilt = session->services().tilt;
  if (tilt.steer() != 0 || tilt.pull() != 0) touchedAtMs = uptimeMs();
  if (isTakingNeutral()) {
    tilt.update(elapsed);
  } else if (holdSeconds > 0) {
    holdSeconds -= elapsed;
  } else if (session->advance(elapsed) > 0) {
    hasUnsavedProgress = true;
  }
  const int64_t simulatedAt = uptimeUs();
  // The next picture is drawn while the last one is still on its way to the panel.
  Painter painter(buffers[1 - front].get(), session->width(), session->height());
  session->draw(painter);
  drawExtras(painter);
  const int64_t drawnAt = uptimeUs();
  averageStepMs = mix(averageStepMs, static_cast<float>(simulatedAt - now) / 1000, 0.05f);
  averageDrawMs = mix(averageDrawMs, static_cast<float>(drawnAt - simulatedAt) / 1000, 0.05f);
  averageFrameMs = mix(averageFrameMs, elapsed * 1000, 0.05f);
  hasNewFrame = true;
  if (system().display.isFrameDone()) present();
  if (!session->running().isOver()) return;
  pause();
  phase = Phase::Over;
  showResult();
}

void GamePage::present() {
  hasNewFrame = false;
  front = 1 - front;
  image.data = reinterpret_cast<const uint8_t*>(buffers[front].get());
  if (system().shell.isAnythingOnTop()) {
    lv_obj_invalidate(stage);
  } else if (system().power.isScreenOn()) {
    system().display.startFrame({buffers[front].get(), session->width(), session->height(), info.view.scale, system().orientation.current()});
  }
}

void GamePage::drawThroughInterface(lv_event_t* event) {
  if (!image.data) return;
  lv_image_cache_drop(&image);
  lv_draw_image_dsc_t description;
  lv_draw_image_dsc_init(&description);
  description.src = &image;
  description.scale_x = description.scale_y = LV_SCALE_NONE * info.view.scale;
  description.antialias = 0;
  const lv_area_t area = {0, 0, image.header.w - 1, image.header.h - 1};
  lv_draw_image(lv_event_get_layer(event), &description, &area);
}

void GamePage::drawExtras(Painter& painter) const {
  const int scale = info.view.scale, middle = painter.width() / 2, size = 18 / scale, top = 12 / scale;
  const uint16_t signColor = rgb(0x9FB3BF);
  painter.fillBox(middle - size / 2, top, size / 3, size, signColor);
  painter.fillBox(middle + size / 2 - size / 3, top, size / 3, size, signColor);
  if (isTakingNeutral()) {
    const lv_font_t* font = scale == 2 ? fonts::tiny : fonts::title;
    const int line = lv_font_get_line_height(font), y = painter.height() / 2 - line;
    painter.fillBox(0, y - line / 2, painter.width(), line * 3, rgb(0x0B1116));
    painter.text(middle, y, "Hold the watch the way", font, rgb(0xE8F1F5), Align::Center);
    painter.text(middle, y + line, "you like to play", font, rgb(0xE8F1F5), Align::Center);
  }
  if (!showsPerformance) return;
  char text[64];
  snprintf(text, sizeof(text), "%.0f fps  sim %.1f  draw %.1f ms", averageFrameMs > 0 ? 1000 / averageFrameMs : 0, averageStepMs, averageDrawMs);
  painter.text(middle, painter.height() - (scale == 2 ? 14 : 30), text, scale == 2 ? fonts::tiny : fonts::caption, rgb(0xFFB52E), Align::Center);
}

// ---- Touch ----

void GamePage::handleTouch(lv_event_code_t code) {
  if (phase != Phase::Running) return;
  lv_point_t point;
  lv_indev_get_point(lv_indev_active(), &point);
  touchedAtMs = uptimeMs();
  if (code == LV_EVENT_PRESSED) {
    ignoresTouch = std::abs(point.x - layout::width / 2) < pauseReach && point.y < pauseDepth;
    if (ignoresTouch) {
      pause();
      system().loop.post(whileAlive([this] { showPauseMenu(); }));
      return;
    }
  }
  if (ignoresTouch) return;
  const Vec2 position = Vec2{static_cast<float>(point.x), static_cast<float>(point.y)} / static_cast<float>(info.view.scale);
  if (code == LV_EVENT_PRESSED) session->touches().press(position);
  if (code == LV_EVENT_PRESSING) session->touches().move(position);
  if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) session->touches().release();
}

}  // namespace cyborg
