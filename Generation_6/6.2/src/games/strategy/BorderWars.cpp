#include "CommandBar.h"
#include "TerritoryModel.h"

namespace cyborg {

namespace {

constexpr int cell = 8;
constexpr Vec2 mapCorner{21, 60};
constexpr uint16_t realmColors[] = {rgb(0x2AA7D8), rgb(0xD9534F), rgb(0x4FAE5B), rgb(0xD69A2D), rgb(0x9168C9)};
const char* const doctrineNames[] = {"Balance", "Assault", "Defence", "Economy"};
const char* const landNames[] = {"plains", "hills", "forest", "city"};

class BorderGame : public Game {
 public:
  using Doctrine = TerritoryModel::Doctrine;
  using Land = TerritoryModel::Land;

  void start() override {
    static constexpr float skills[] = {0.55f, 1, 1.6f};
    model.create(random().next() % 100000 + 1, 2 + option("realms"), true, skills[option("skill")]);
    selected = model.realms[0].capital;
    speed.reset();
    clock = 0;
    headlines.clear();
    say("Tap your land, then a neighbour to march there");
  }

  void update(float dt) override {
    clock += dt;
    headlineLeft = std::max(0.0f, headlineLeft - dt);
    describeButtons();
    handleTouch();
    for (int step = 0; step < speed.steps(); ++step) model.step(dt);
    for (std::string& text : model.news) headlines.push_back(std::move(text));
    model.news.clear();
    if (headlineLeft <= 0 && !headlines.empty()) say(headlines.front()), headlines.erase(headlines.begin());
    if (selected >= 0 && wasOwn && !isOwn(selected)) selected = -1;
    const int winner = model.winner();
    if (!model.realms[0].isAlive || (winner > 0)) {
      setScore(static_cast<int>(model.seconds / 2));
      audio().play(sounds::lose);
      finish(winner > 0 ? model.realms[static_cast<size_t>(winner)].name + " rules the continent" : "Your realm has fallen");
    } else if (winner == 0) {
      setScore(static_cast<int>(1500 + std::max(0.0f, 1800 - model.seconds) * model.skill * (0.6f + 0.2f * static_cast<float>(model.realms.size()))));
      audio().play(sounds::win);
      finish("The continent is yours");
    }
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x0B2233));
    drawMap(painter);
    for (size_t index = 0; index < model.provinces.size(); ++index) drawOrder(painter, static_cast<int>(index));
    for (size_t index = 0; index < model.provinces.size(); ++index) drawLabel(painter, static_cast<int>(index));
    drawPanel(painter);
  }

  std::string statusLine() const override { return std::to_string(model.provincesOf(0)) + " of " + std::to_string(model.provinces.size()) + " provinces after " + std::to_string(static_cast<int>(model.seconds / 60)) + " minutes"; }

  void save(JsonObject state) const override {
    state["map"] = model.mapSeed;
    state["seconds"] = model.seconds;
    state["skill"] = model.skill;
    for (const auto& province : model.provinces) {
      const JsonArray item = state["provinces"].add<JsonArray>();
      item.add(province.owner), item.add(province.troops), item.add(province.walls), item.add(province.works), item.add(province.order), item.add(province.unrest);
    }
    for (const auto& realm : model.realms) {
      const JsonArray item = state["realms"].add<JsonArray>();
      item.add(realm.capital), item.add(realm.gold), item.add(static_cast<int>(realm.doctrine)), item.add(realm.isAlive), item.add(realm.boldness);
    }
  }

  bool load(JsonObjectConst state) override {
    const JsonArrayConst realms = state["realms"], provinces = state["provinces"];
    if (realms.size() < 2 || realms.size() > TerritoryModel::mostRealms) return false;
    model.create(state["map"] | 1u, static_cast<int>(realms.size()), true, std::clamp(state["skill"] | 1.0f, 0.3f, 3.0f));
    if (provinces.size() != model.provinces.size()) return false;
    model.seconds = state["seconds"] | 0.0f;
    const int count = static_cast<int>(provinces.size());
    size_t index = 0;
    for (const JsonArrayConst item : provinces) {
      auto& province = model.provinces[index++];
      province.owner = std::clamp(item[0] | -1, -1, static_cast<int>(realms.size()) - 1);
      province.troops = std::clamp(item[1] | 0.0f, 0.0f, 1000.0f);
      province.walls = std::clamp(item[2] | 0.0f, 0.0f, 3.0f);
      province.works = std::clamp(item[3] | 0.0f, 0.0f, 3.0f);
      province.order = std::clamp(item[4] | -1, -1, count - 1);
      if (std::find(province.neighbours.begin(), province.neighbours.end(), province.order) == province.neighbours.end()) province.order = -1;
      province.unrest = std::max(0.0f, item[5] | 0.0f);
    }
    index = 0;
    for (const JsonArrayConst item : realms) {
      auto& realm = model.realms[index++];
      realm.capital = std::clamp(item[0] | 0, 0, count - 1);
      realm.gold = item[1] | 0.0f;
      realm.doctrine = static_cast<Doctrine>(std::clamp(item[2] | 0, 0, 3));
      realm.isAlive = item[3] | true;
      realm.boldness = std::clamp(item[4] | 1.0f, 0.5f, 2.0f);
    }
    selected = -1;
    speed.pause();
    say("Paused. Tap the speed to go on");
    return true;
  }

 private:
  enum Command { None, BuildWall, BuildWorks, ChangeDoctrine, ChangeSpeed };

  static Vec2 onMap(Vec2 at) { return at * static_cast<float>(cell) + mapCorner; }
  bool isOwn(int province) const { return province >= 0 && model.provinces[static_cast<size_t>(province)].owner == 0; }

  void describeButtons() {
    bar.clear();
    constexpr float y = 430, tall = 42;
    bar.add({{306, y, 76, tall}, speed.label(), paint::amber, ChangeSpeed, true, speed.icon()});
    const auto& realm = model.realms[0];
    bar.add({{196, y, 108, tall}, realm.changing > 0 ? std::to_string(static_cast<int>(realm.changing) + 1) + " s" : doctrineNames[static_cast<int>(realm.doctrine)], paint::cyan, ChangeDoctrine, realm.changing <= 0});
    if (!isOwn(selected)) return;
    const auto& province = model.provinces[static_cast<size_t>(selected)];
    for (const bool isWall : {true, false}) {
      const float level = isWall ? province.walls : province.works, cost = model.buildCost(selected, isWall);
      bar.add({{isWall ? 28.0f : 112.0f, y, 82, tall}, level >= 3 ? "Max" : shortNumber(cost), paint::green, isWall ? BuildWall : BuildWorks, level < 3 && realm.gold >= cost && province.unrest <= 0, isWall ? icons::shield : icons::coins});
    }
  }

  void handleTouch() {
    const GameTouch& finger = touch();
    const int command = bar.update(finger);
    if (command > 0) {
      audio().play(sounds::tick);
      if (command == ChangeSpeed) speed.next();
      if (command == BuildWall || command == BuildWorks) model.build(selected, command == BuildWall);
      if (command == ChangeDoctrine) model.setDoctrine(0, static_cast<Doctrine>((static_cast<int>(model.realms[0].doctrine) + 1) % 4));
      return;
    }
    if (command < 0 || !finger.released) return;
    // Tapping and dragging mean the same: from one province to a neighbour.
    const int from = provinceNear(finger.start), to = provinceNear(finger.position);
    if (!finger.tapped) {
      if (isOwn(from) && to >= 0 && to != from) order(from, to);
      return;
    }
    if (isOwn(selected) && to >= 0 && to != selected && model.setOrder(selected, to)) return ordered();
    selected = to == selected ? -1 : to;
    wasOwn = isOwn(selected);
  }

  void order(int from, int to) {
    selected = from;
    wasOwn = true;
    model.setOrder(from, to) ? ordered() : say("Troops march to neighbours only");
  }
  void ordered() { audio().play({Wave::Triangle, 300, 600, 0.1f, 0.3f}); }

  int provinceNear(Vec2 point) const {
    const Vec2 at = (point - mapCorner) / static_cast<float>(cell);
    if (at.x < 0 || at.y < 0) return -1;
    return model.provinceAt(static_cast<int>(at.x), static_cast<int>(at.y));
  }

  void say(std::string text) {
    headline = std::move(text);
    headlineLeft = 2.6f;
  }

  // ---- Drawing ----

  void drawMap(Painter& painter) const {
    for (int y = 0; y < TerritoryModel::rows; ++y) {
      for (int x = 0; x < TerritoryModel::columns; ++x) {
        const int here = model.provinceAt(x, y), px = static_cast<int>(mapCorner.x) + x * cell, py = static_cast<int>(mapCorner.y) + y * cell;
        if (here < 0) {
          const bool isShore = model.provinceAt(x - 1, y) >= 0 || model.provinceAt(x + 1, y) >= 0 || model.provinceAt(x, y - 1) >= 0 || model.provinceAt(x, y + 1) >= 0;
          if (isShore) painter.fillBox(px, py, cell, cell, rgb(0x123550));
          continue;
        }
        const auto& province = model.provinces[static_cast<size_t>(here)];
        const uint16_t base = province.owner < 0 ? rgb(0x6A7078) : realmColors[province.owner];
        float light = province.owner < 0 ? 0.62f : 0.72f;
        if (here == selected) light = 1;
        if (province.unrest > 0 && (x + y) % 2) light *= 0.65f;
        const uint16_t color = shade(base, light);
        painter.fillBox(px, py, cell, cell, color);
        if (province.land == Land::Forest && (x * 7 + y * 5) % 6 == 0) painter.fillTriangle({px + 1.0f, py + 7.0f}, {px + 7.0f, py + 7.0f}, {px + 4.0f, py + 1.0f}, shade(base, light * 0.6f));
        if (province.land == Land::Hills && (x * 5 + y * 3) % 5 == 0) painter.line(px + 1.0f, py + 6.0f, px + 4.0f, py + 2.0f, shade(base, light * 0.6f)), painter.line(px + 4.0f, py + 2.0f, px + 7.0f, py + 6.0f, shade(base, light * 0.6f));
        const int right = model.provinceAt(x + 1, y), below = model.provinceAt(x, y + 1);
        const auto edge = [&](int other) { return other < 0 || model.provinces[static_cast<size_t>(other)].owner != province.owner ? paint::night : shade(base, 0.45f); };
        if (right != here) painter.fillBox(px + cell - 1, py, right >= 0 && model.provinces[static_cast<size_t>(right)].owner == province.owner ? 1 : 2, cell, edge(right));
        if (below != here) painter.fillBox(px, py + cell - 1, cell, below >= 0 && model.provinces[static_cast<size_t>(below)].owner == province.owner ? 1 : 2, edge(below));
      }
    }
  }

  void drawOrder(Painter& painter, int index) const {
    const auto& province = model.provinces[static_cast<size_t>(index)];
    if (province.order < 0) return;
    const auto& goal = model.provinces[static_cast<size_t>(province.order)];
    const Vec2 from = onMap(province.center), to = onMap(goal.center), way = (to - from).normalized(), side = way.perpendicular();
    const bool isAttack = goal.owner != province.owner;
    const uint16_t color = province.owner == 0 ? (isAttack ? paint::yellow : paint::white) : mixColors(realmColors[province.owner], paint::white, 14);
    const Vec2 start = from + way * 13, end = to - way * 13;
    painter.line(start, end, isAttack ? color : shade(color, 0.7f), province.owner == 0 ? 3 : 2);
    // Moving dots show that troops are on their way.
    const float length = distance(start, end), step = std::fmod(clock * 26, 16.0f);
    for (float at = step; at < length; at += 16) painter.fillCircle(start.x + way.x * at, start.y + way.y * at, 2, paint::white);
    painter.fillTriangle(end + way * 5, end - way * 5 + side * 5, end - way * 5 - side * 5, color);
  }

  void drawLabel(Painter& painter, int index) const {
    const auto& province = model.provinces[static_cast<size_t>(index)];
    const Vec2 at = onMap(province.center);
    const int x = static_cast<int>(at.x), y = static_cast<int>(at.y);
    const bool isCapital = province.owner >= 0 && model.realms[static_cast<size_t>(province.owner)].capital == index;
    if (province.land == Land::City) {
      painter.fillBox(x - 11, y - 17, 22, 9, isCapital ? paint::amber : paint::fog);
      for (int tower = 0; tower < 3; ++tower) painter.fillBox(x - 11 + tower * 9, y - 21, 4, 5, isCapital ? paint::amber : paint::fog);
    }
    const std::string text = std::to_string(static_cast<int>(province.troops));
    const int wide = Painter::textWidth(text, fonts::caption);
    painter.tintBox(x - wide / 2 - 3, y - 7, wide + 6, 19, paint::black, 15);
    painter.text(x, y - 9, text, fonts::caption, paint::white, Align::Center);
    for (int wall = 0; wall < static_cast<int>(province.walls); ++wall) painter.fillBox(x - 10 + wall * 8, y + 13, 5, 4, paint::cyan);
    for (int work = 0; work < static_cast<int>(province.works); ++work) painter.fillBox(x - 10 + work * 8, y + 19, 5, 3, paint::amber);
  }

  void drawPanel(Painter& painter) const {
    const auto& realm = model.realms[0];
    char text[32];
    std::snprintf(text, sizeof(text), "%d %+.1f", static_cast<int>(realm.gold), static_cast<double>(model.income(0) - model.upkeep(0)));
    drawHud(painter, text, std::to_string(model.provincesOf(0)) + "/" + std::to_string(model.provinces.size()), realm.gold < 0 ? paint::red : paint::white);
    int left = 70;
    for (int number = -1; number < static_cast<int>(model.realms.size()); ++number) {
      const int wide = 270 * model.provincesOf(number) / static_cast<int>(model.provinces.size());
      painter.fillBox(left, 51, wide, 5, number < 0 ? paint::steel : realmColors[number]);
      left += wide;
    }
    std::string line = headlineLeft > 0 ? headline : "";
    uint16_t color = paint::yellow;
    if (headlineLeft <= 0 && selected >= 0) {
      const auto& province = model.provinces[static_cast<size_t>(selected)];
      color = province.owner < 0 ? paint::fog : mixColors(realmColors[province.owner], paint::white, 10);
      std::snprintf(text, sizeof(text), ", defence %.1f", static_cast<double>(model.defence(province)));
      line = province.name + ", " + landNames[static_cast<int>(province.land)] + text;
      if (province.unrest > 0) line = province.name + ", unrest for " + std::to_string(static_cast<int>(province.unrest) + 1) + " s";
    }
    painter.text(width() / 2, 402, line, fonts::caption, color, Align::Center);
    bar.draw(painter);
  }

  TerritoryModel model;
  CommandBar bar;
  SimulationSpeed speed;
  std::vector<std::string> headlines;
  std::string headline;
  float headlineLeft = 0, clock = 0;
  int selected = -1;
  bool wasOwn = false;
};

const GameRegistration registration({"borders", "Border Wars", icons::castle, GameCategory::Strategy, 20, "A war for a continent with borders, standing orders, fortresses and doctrines. A new map every time.",
                                     "Tap one of your provinces and then a neighbour, or drag from one to the other: troops keep marching there until you repeat the order. Into your own land they are supplies, into "
                                     "foreign land they are an attack. The shield builds walls, the coins build roads and farms; both cost gold. Hills, forests and walls help defenders; cities train most troops. Large "
                                     "armies cost upkeep, and unpaid troops desert. The doctrine favours assault, defence or economy and can change only now and then. Hold two thirds of the land to win.",
                                     ScoreKind::Points, {}, false, true, {{"realms", "Opponents", {"One", "Two", "Three", "Four"}, 1}, {"skill", "Their skill", {"Easy", "Normal", "Hard"}, 1}}, [] { return std::make_unique<BorderGame>(); }});

}  // namespace

}  // namespace cyborg
