#include <cmath>
#include <cstring>

#include "../../AppKit.h"
#include "GamePages.h"

namespace cyborg {

// ---- One game ----

void GameDetailPage::build() {
  star = addAction(icons::star, [this] {
    records.setFavourite(info, !records.isFavourite(info));
    lv_obj_set_style_text_color(star, color(records.isFavourite(info) ? colors::warning : colors::text), 0);
  });
  lv_obj_set_style_text_color(star, color(records.isFavourite(info) ? colors::warning : colors::text), 0);
  list = ui::scrollColumn(content());
}

void GameDetailPage::rebuild() {
  lv_obj_clean(list);
  ui::paragraph(list, info.description, fonts::body, colors::muted);
  const bool hasSession = records.hasSession(info);
  if (hasSession) lv_obj_set_width(ui::button(list, "Continue", ui::ButtonLook::Primary, [this] { play(true); }, icons::play), LV_PCT(100));
  lv_obj_set_width(ui::button(list, hasSession ? "New game" : "Play", hasSession ? ui::ButtonLook::Secondary : ui::ButtonLook::Primary, [this, hasSession] {
    if (!hasSession) return play(false);
    ui::dialogs::confirm("Start again?", "The saved game will be replaced.", "New game", true, [this] {
      records.dropSession(info);
      play(false);
    });
  }, hasSession ? icons::restart : icons::play), LV_PCT(100));
  ui::listRow(list, icons::help, "How to play", "", [this] { app().show<GameControlsPage>(info); });
  if (!info.options.empty() || info.usesTilt) ui::listRow(list, icons::settings, "Settings", "", [this] { app().show<GameOptionsPage>(records, info); });
  if (info.scoreKind == ScoreKind::None) return;
  const std::vector<GameRecords::Score> best = records.scores(info, records.variant(info));
  if (best.empty()) return;
  std::string heading = "Your best";
  for (const GameOption& option : info.options) {
    if (info.scoredBy && std::string(option.key) == info.scoredBy) heading += std::string(": ") + option.choices[static_cast<size_t>(records.variant(info))];
  }
  ui::sectionLabel(list, heading);
  lv_obj_t* card = ui::card(list);
  for (size_t place = 0; place < best.size(); ++place) {
    lv_obj_t* line = ui::row(card, 10);
    ui::label(line, std::to_string(place + 1) + ".  " + formatScore(info.scoreKind, best[place].value));
    if (best[place].day > 0) ui::label(line, system().time.formatDate(fromUnixSeconds(static_cast<int64_t>(best[place].day) * 86400)), fonts::caption, colors::muted);
  }
  ui::button(list, "Clear scores", ui::ButtonLook::Quiet, [this] {
    ui::dialogs::confirm("Clear scores?", std::string("Your best results in ") + info.name + " are forgotten.", "Clear", true, [this] {
      records.clearScores(info, records.variant(info));
      rebuild();
    });
  });
}

void GameDetailPage::play(bool continuesSession) { app().show<GamePage>(records, info, continuesSession); }

void GameOptionsPage::build() {
  list = ui::scrollColumn(content());
  for (const GameOption& option : info.options) addOption(icons::tune, option.key, option.name, {option.choices.begin(), option.choices.end()});
  if (info.usesTilt) {
    ui::sectionLabel(list, "Tilt control");
    for (const GameOption& option : tiltOptions()) addOption(icons::compass, option.key, option.name, {option.choices.begin(), option.choices.end()});
    ui::listRow(list, icons::target, "Try the tilt control", "", [this] { app().show<TiltTrialPage>(records, info); });
    ui::paragraph(list, "The way you hold the watch when a game starts is its neutral position. The pause menu can set it again.", fonts::caption);
  }
  ui::SliderOptions volume;
  volume.value = system().settings.get().gameVolume;
  volume.suffix = "%";
  ui::sliderRow(list, icons::volume, "Game volume", volume, [this](int value) { system().settings.change([value](SystemSettings& s) { s.gameVolume = static_cast<uint8_t>(value); }); });
  ui::toggleRow(list, icons::bellOff, "Mute games", system().settings.get().gameMuted, [this](bool on) { system().settings.change([on](SystemSettings& s) { s.gameMuted = on; }); });
  ui::paragraph(list, "Some settings take effect when a new game starts.", fonts::caption);
}

void GameOptionsPage::addOption(const char* icon, const std::string& key, const char* name, std::vector<std::string> choices) {
  const ui::ListRow row = ui::listRow(list, icon, name, choices[static_cast<size_t>(records.option(info, key))], [] {});
  ui::onClick(row.root, [this, row, key, name, choices = std::move(choices)] {
    ui::dialogs::pick(name, choices, records.option(info, key), [this, row, key, choices](int index) {
      records.setOption(info, key, index);
      ui::setDetail(row, choices[static_cast<size_t>(index)]);
    });
  });
}

// ---- Trying the tilt control ----

TiltTrialPage::TiltTrialPage(GameRecords& gameRecords, const GameInfo& chosen) : records(gameRecords), info(chosen) {
  lockOrientation(info.view.isWide ? OrientationLock::SteadyLandscape : OrientationLock::Portrait);
}

void TiltTrialPage::build() {
  field = ui::box(content());
  lv_obj_set_style_radius(field, 24, 0);
  lv_obj_set_style_bg_color(field, color(colors::surface), 0);
  lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
  lv_obj_t* rings[2];
  for (lv_obj_t*& ring : rings) {
    ring = ui::box(field);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(ring, 2, 0);
    lv_obj_set_style_border_color(ring, color(colors::outline), 0);
    lv_obj_center(ring);
  }
  ball = ui::box(field);
  lv_obj_set_size(ball, 36, 36);
  lv_obj_set_style_radius(ball, LV_RADIUS_CIRCLE, 0);
  lv_obj_add_style(ball, Theme::instance().accentFill(), 0);
  lv_obj_center(ball);
  note = ui::paragraph(content(), "", fonts::caption);
  lv_obj_set_style_text_align(note, LV_TEXT_ALIGN_CENTER, 0);
  ui::fit(field, [this, outer = rings[0], inner = rings[1]] {
    lv_obj_update_layout(content());
    const int size = std::max<int>(100, std::min<int>(lv_obj_get_content_width(content()), lv_obj_get_content_height(content()) - 110));
    lv_obj_set_size(field, size, size);
    lv_obj_align(field, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_size(outer, size - 24, size - 24);
    lv_obj_set_size(inner, size / 2 - 12, size / 2 - 12);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, size + 6);
  });
  lv_obj_t* again = ui::button(content(), "Set neutral position", ui::ButtonLook::Quiet, [this] { tilt.calibrate(); });
  lv_obj_align(again, LV_ALIGN_BOTTOM_MID, 0, 0);
  every(20, [this] { tick(); });
}

void TiltTrialPage::onShow() {
  tilt.begin(system().motion, system().orientation.current(), records.tiltSettings(info));
  awake = system().power.keepAwake(AwakeLock::Screen);
  tickedAtUs = uptimeUs();
}

void TiltTrialPage::onHide() {
  tilt.stop();
  awake.release();
}

void TiltTrialPage::tick() {
  const int64_t now = uptimeUs();
  tilt.update(std::min(0.1f, static_cast<float>(now - tickedAtUs) / 1e6f));
  tickedAtUs = now;
  const float reach = static_cast<float>(lv_obj_get_width(field) - 48) / 2;
  lv_obj_align(ball, LV_ALIGN_CENTER, static_cast<int>(std::lround(tilt.lean().x * reach)), static_cast<int>(std::lround(tilt.lean().y * reach)));
  const char* text = !tilt.isActive() ? "The motion sensor does not answer" : tilt.isCalibrating() ? "Hold the watch the way you like to play" : "The ball shows what the game gets";
  if (std::strcmp(lv_label_get_text(note), text) != 0) lv_label_set_text(note, text);
}

void GameControlsPage::build() {
  lv_obj_t* list = ui::scrollColumn(content());
  ui::paragraph(list, info.controls, fonts::body, colors::text);
  ui::paragraph(list, "Tap the two bars at the top, or press the BOOT button, to pause.", fonts::body, colors::muted);
}

namespace {

// ---- All games ----

class GamesPage : public Page {
 public:
  explicit GamesPage(GameRecords& gameRecords) : records(gameRecords) {}
  std::string title() const override { return "Games"; }

  void build() override {
    addAction(icons::more, [this] {
      const bool isShown = records.showsPerformance();
      ui::dialogs::choose("Games", {{icons::gauge, isShown ? "Hide the frame rate" : "Show the frame rate", [this, isShown] { records.setShowsPerformance(!isShown); }}});
    });
    list = ui::scrollColumn(content());
  }

  void onShow() override { rebuild(); }

 private:
  void rebuild() {
    const int position = lv_obj_get_scroll_y(list);
    lv_obj_clean(list);
    std::vector<const GameInfo*> unfinished;
    for (const GameInfo& game : GameRegistration::all()) {
      if (records.hasSession(game)) unfinished.push_back(&game);
    }
    if (!unfinished.empty()) {
      ui::sectionLabel(list, "Go on with");
      for (const GameInfo* game : unfinished) {
        ui::listRow(list, game->icon, game->name, "Saved game", [this, game] { app().show<GamePage>(records, *game, true); }, icons::play);
      }
    }
    addTiles("Recent", records.recent());
    addTiles("Favourites", records.favourites());
    int category = -1;
    for (const GameInfo& game : GameRegistration::all()) {
      if (static_cast<int>(game.category) != category) {
        category = static_cast<int>(game.category);
        ui::sectionLabel(list, nameOf(game.category));
      }
      const std::vector<GameRecords::Score> best = records.scores(game, records.variant(game));
      ui::listRow(list, game.icon, game.name, best.empty() ? "" : "Best: " + formatScore(game.scoreKind, best.front().value), [this, &game] { open(game); });
    }
    lv_obj_update_layout(list);
    lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
  }

  void addTiles(const char* caption, const std::vector<std::string>& ids) {
    if (ids.empty()) return;
    ui::sectionLabel(list, caption);
    lv_obj_t* flow = ui::row(list, 8);
    lv_obj_set_flex_flow(flow, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(flow, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(flow, 8, 0);
    for (const std::string& id : ids) {
      const GameInfo* game = GameRegistration::find(id);
      lv_obj_t* tile = ui::iconButton(flow, game->icon, ui::ButtonLook::Secondary, [this, game] { open(*game); }, 88);
      lv_obj_set_style_radius(tile, layout::radius, 0);
    }
  }

  void open(const GameInfo& game) { app().show<GameDetailPage>(records, game); }

  GameRecords& records;
  lv_obj_t* list = nullptr;
};

class GamesApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    show<GamesPage>(records);
    if (const GameInfo* game = GameRegistration::find(arguments.text)) show<GameDetailPage>(records, *game);
  }

  // Also called right before the watch switches off.
  void saveState(JsonObject) const override { records.keepRunningSession(); }

 private:
  GameRecords records{system()};
};

const AppRegistration registration({"games", "Games", icons::gamepad, 18, [] { return std::make_unique<GamesApp>(); }});

}  // namespace

}  // namespace cyborg
