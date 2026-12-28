#include <algorithm>
#include <deque>

#include "../AppKit.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "score";
constexpr size_t mostPlayers = 12;
constexpr size_t undoDepth = 100;
constexpr int mostPoints = 999999;

struct Player {
  std::string name;
  int points = 0;
};

struct Game {
  std::vector<Player> players = {{"Home", 0}, {"Away", 0}};
  int step = 1;
};

class ScorePage : public Page {
 public:
  std::string title() const override { return "Score"; }

  void build() override {
    load();
    list = ui::scrollColumn(content());
    undoButton = addAction(icons::undo, [this] { undo(); });
    addAction(icons::more, [this] { showMenu(); });
    rebuild();
  }

 private:
  void rebuild() {
    lv_obj_clean(list);
    readings.clear();
    for (size_t index = 0; index < game.players.size(); ++index) addPlayer(index);
    if (game.players.size() < mostPlayers) {
      lv_obj_set_width(ui::button(list, "Add player", ui::ButtonLook::Secondary, [this] { addNew(); }, icons::plus), LV_PCT(100));
    }
    update();
  }

  void addPlayer(size_t index) {
    lv_obj_t* card = ui::card(list);
    lv_obj_t* heading = ui::row(card);
    lv_obj_add_flag(heading, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_t* name = ui::label(heading, game.players[index].name, fonts::body, colors::muted);
    ui::grow(name);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts::body));
    ui::label(heading, icons::edit, fonts::iconSmall, colors::faint);
    ui::onClick(heading, [this, index] { editPlayer(index); });
    lv_obj_t* controls = ui::row(card);
    ui::iconButton(controls, icons::minus, ui::ButtonLook::Secondary, [this, index] { add(index, -game.step); }, 72);
    lv_obj_t* points = ui::label(controls, "", fonts::numberLarge);
    ui::grow(points);
    lv_obj_set_style_text_align(points, LV_TEXT_ALIGN_CENTER, 0);
    ui::onClick(points, [this, index] {
      ui::dialogs::enterNumber(game.players[index].name, {static_cast<double>(game.players[index].points), -mostPoints, mostPoints, 0, ""}, [this, index](double points) {
        remember();
        game.players[index].points = static_cast<int>(points);
        changed();
      });
    });
    ui::iconButton(controls, icons::plus, ui::ButtonLook::Primary, [this, index] { add(index, game.step); }, 72);
    readings.push_back(points);
  }

  void add(size_t index, int points) {
    remember();
    Player& player = game.players[index];
    player.points = std::clamp(player.points + points, -mostPoints, mostPoints);
    changed();
  }

  void addNew() {
    ui::dialogs::TextOptions options;
    options.initial = "Player " + std::to_string(game.players.size() + 1);
    options.longest = 24;
    ui::dialogs::enterText("Name", options, [this](const std::string& name) {
      remember();
      game.players.push_back({name.empty() ? "Player" : name, 0});
      changed();
      rebuild();
    });
  }

  void editPlayer(size_t index) {
    ui::dialogs::choose(game.players[index].name,
                        {{icons::edit, "Rename", [this, index] {
                            ui::dialogs::TextOptions options;
                            options.initial = game.players[index].name;
                            options.longest = 24;
                            ui::dialogs::enterText("Name", options, [this, index](const std::string& name) {
                              if (name.empty()) return;
                              remember();
                              game.players[index].name = name;
                              changed();
                              rebuild();
                            });
                          }},
                         {icons::trash, "Remove", [this, index] {
                            remember();
                            game.players.erase(game.players.begin() + static_cast<long>(index));
                            changed();
                            rebuild();
                          }, true}});
  }

  void showMenu() {
    ui::dialogs::choose("Score", {{icons::plus, "Points per tap: " + std::to_string(game.step), [this] {
                                     ui::dialogs::enterNumber("Points per tap", {static_cast<double>(game.step), 1, 1000, 0, ""}, [this](double step) {
                                       game.step = static_cast<int>(step);
                                       changed();
                                     });
                                   }},
                                  {icons::swap, "Highest first", [this] {
                                     remember();
                                     std::stable_sort(game.players.begin(), game.players.end(), [](const Player& a, const Player& b) { return a.points > b.points; });
                                     changed();
                                     rebuild();
                                   }},
                                  {icons::restart, "Set all to zero", [this] {
                                     remember();
                                     for (Player& player : game.players) player.points = 0;
                                     changed();
                                   }}});
  }

  void remember() {
    earlier.push_back(game.players);
    if (earlier.size() > undoDepth) earlier.pop_front();
  }

  void undo() {
    if (earlier.empty()) return;
    game.players = std::move(earlier.back());
    earlier.pop_back();
    changed();
    rebuild();
  }

  void changed() {
    update();
    JsonDocument document(LargeJsonAllocator::instance());
    document["step"] = game.step;
    document["players"].to<JsonArray>();
    for (const Player& player : game.players) {
      const JsonObject item = document["players"].add<JsonObject>();
      item["name"] = player.name;
      item["points"] = player.points;
    }
    system().store.save(storeName, document);
  }

  void update() {
    for (size_t index = 0; index < readings.size() && index < game.players.size(); ++index) {
      const std::string text = std::to_string(game.players[index].points);
      lv_obj_set_style_text_font(readings[index], text.size() > 5 ? fonts::number : fonts::numberLarge, 0);
      ui::setText(readings[index], text);
    }
    ui::setEnabled(undoButton, !earlier.empty());
  }

  void load() {
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().store.load(storeName, document)) return;
    game.step = std::clamp(document["step"] | 1, 1, 1000);
    game.players.clear();
    for (const JsonObjectConst item : document["players"].as<JsonArrayConst>()) {
      if (game.players.size() < mostPlayers) game.players.push_back({item["name"] | "Player", item["points"] | 0});
    }
  }

  Game game;
  std::deque<std::vector<Player>> earlier;
  lv_obj_t* list = nullptr;
  lv_obj_t* undoButton = nullptr;
  std::vector<lv_obj_t*> readings;
};

class ScoreApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<ScorePage>(); }
};

const AppRegistration registration({"score", "Score", icons::score, 40, [] { return std::make_unique<ScoreApp>(); }});

}  // namespace

}  // namespace cyborg
