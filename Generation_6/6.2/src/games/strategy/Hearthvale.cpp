#include "CommandBar.h"
#include "SettlementModel.h"

namespace cyborg {

namespace {

constexpr int tile = 32, charter = 120;
constexpr Vec2 corner{13, 68};
const char* const seasonNames[] = {"Spring", "Summer", "Autumn", "Winter"};
constexpr uint16_t goodColors[] = {rgb(0xE8B04A), rgb(0xA8703C), rgb(0x9AA5AE), rgb(0x5BB7D9), rgb(0xFFE14A)};

class HearthvaleGame : public Game {
 public:
  using Kind = SettlementModel::Kind;
  using Ground = SettlementModel::Ground;

  void start() override {
    static constexpr float hardness[] = {0.7f, 1, 1.35f};
    model.create(random().next() % 100000 + 1, hardness[option("skill")]);
    isEndless = option("goal") == 1;
    selectedX = selectedY = -1;
    isChoosing = false;
    speed.reset();
    clock = 0;
    lines.clear();
    say("Six settlers need food and wood");
  }

  void update(float dt) override {
    clock += dt;
    lineLeft = std::max(0.0f, lineLeft - dt);
    describeButtons();
    handleTouch();
    // Time stands still while the player chooses what to build.
    for (int step = 0; step < speed.steps() && !isChoosing; ++step) model.step(dt);
    for (std::string& text : model.news) lines.push_back(std::move(text));
    model.news.clear();
    if (lineLeft <= 0 && !lines.empty()) say(lines.front()), lines.erase(lines.begin());
    countScore();
    if (model.people <= 0) {
      audio().play(sounds::lose);
      finish("The village is deserted in year " + std::to_string(model.year()));
    } else if (!isEndless && model.people >= charter) {
      addScore(std::max(0, 3000 - static_cast<int>(model.seconds)));
      audio().play(sounds::win);
      finish("Your village becomes a town!");
    }
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x10201A));
    drawLand(painter);
    for (const auto& building : model.buildings) drawBuilding(painter, building);
    drawPeople(painter);
    if (model.season() == SettlementModel::Season::Winter) {
      for (int flake = 0; flake < 40; ++flake) {
        const float x = std::fmod(static_cast<float>(flake * 97 % 384) + 12 * std::sin(clock + static_cast<float>(flake)) + 384, 384.0f), y = std::fmod(static_cast<float>(flake * 53) + clock * (18 + static_cast<float>(flake % 7) * 4), 320.0f);
        painter.fillBox(static_cast<int>(corner.x + x), static_cast<int>(corner.y + y), 2, 2, paint::white);
      }
    }
    if (selectedX >= 0) painter.drawBox(static_cast<int>(corner.x) + selectedX * tile, static_cast<int>(corner.y) + selectedY * tile, tile, tile, paint::white, 2);
    drawPanel(painter);
    if (isChoosing) drawChoices(painter);
    if (model.question.id >= 0 && !isChoosing) drawQuestion(painter);
  }

  std::string statusLine() const override { return std::to_string(model.people) + " people in the " + seasonNames[static_cast<int>(model.season())] + " of year " + std::to_string(model.year()); }

  void save(JsonObject state) const override {
    state["map"] = model.mapSeed;
    state["difficulty"] = model.difficulty;
    state["seconds"] = model.seconds;
    state["people"].add(model.people), state["people"].add(model.mostPeople);
    state["happiness"] = model.happiness;
    state["health"] = model.health;
    state["tax"] = model.tax;
    state["land"] = model.land;
    state["endless"] = isEndless;
    for (const float amount : model.stock) state["stock"].add(amount);
    for (const auto& building : model.buildings) {
      const JsonArray item = state["buildings"].add<JsonArray>();
      item.add(building.x), item.add(building.y), item.add(static_cast<int>(building.kind)), item.add(building.level), item.add(building.progress);
    }
  }

  bool load(JsonObjectConst state) override {
    if (!state["people"].is<JsonArrayConst>() || state["stock"].size() != SettlementModel::goodCount) return false;
    model.create(state["map"] | 1u, std::clamp(state["difficulty"] | 1.0f, 0.5f, 2.0f));
    model.seconds = std::max(0.0f, state["seconds"] | 0.0f);
    model.people = std::clamp(state["people"][0] | 1, 1, 2000);
    model.mostPeople = std::max(model.people, state["people"][1] | 1);
    model.happiness = std::clamp(state["happiness"] | 0.6f, 0.0f, 1.0f);
    model.health = std::clamp(state["health"] | 0.8f, 0.0f, 1.0f);
    model.tax = std::clamp(state["tax"] | 1, 0, 2);
    model.land = std::clamp(state["land"] | 1, 1, 4);
    isEndless = state["endless"] | false;
    for (int good = 0; good < SettlementModel::goodCount; ++good) model.stock[static_cast<size_t>(good)] = std::max(0.0f, state["stock"][good] | 0.0f);
    model.buildings.clear();
    for (const JsonArrayConst item : state["buildings"].as<JsonArrayConst>()) {
      SettlementModel::Building building;
      building.x = item[0] | -1;
      building.y = item[1] | -1;
      building.kind = static_cast<Kind>(std::clamp(item[2] | 1, 1, SettlementModel::kindCount - 1));
      building.level = std::clamp(item[3] | 1, 1, 3);
      building.progress = std::clamp(item[4] | 1.0f, 0.0f, 1.0f);
      if (building.x >= 0 && building.y >= 0 && building.x < SettlementModel::columns && building.y < SettlementModel::rows && model.buildingAt(building.x, building.y) < 0) model.buildings.push_back(building);
    }
    countScore();
    speed.pause();
    say("Paused. Tap the speed to go on");
    return true;
  }

 private:
  enum Command { None, ChangeSpeed, ChangeTax, BuyLand, Improve, Remove, FirstAnswer, SecondAnswer };

  static Box choiceBox(int index) { return {22 + 122 * static_cast<float>(index % 3), 74 + 78 * static_cast<float>(index / 3), 120, 76}; }

  void describeButtons() {
    bar.clear();
    if (isChoosing) return;
    if (model.question.id >= 0) {
      bar.add({{40, 262, 162, 44}, model.question.answers[0], paint::green, FirstAnswer});
      bar.add({{208, 262, 162, 44}, model.question.answers[1], paint::amber, SecondAnswer});
      return;
    }
    constexpr float y = 426, tall = 42;
    bar.add({{306, y, 78, tall}, speed.label(), paint::amber, ChangeSpeed, true, speed.icon()});
    const int index = selectedX >= 0 ? model.buildingAt(selectedX, selectedY) : -1;
    if (index >= 0) {
      const auto& building = model.buildings[static_cast<size_t>(index)];
      const bool canImprove = building.isDone() && building.level < 3;
      bar.add({{26, y, 150, tall}, building.level < 3 ? "Improve" : "Best", paint::green, Improve, canImprove && model.canPay(model.costOf(building.kind, building.level + 1))});
      bar.add({{180, y, 122, tall}, "Remove", paint::red, Remove, model.buildings.size() > 1});
    } else {
      static constexpr const char* taxes[] = {"Low tax", "Fair tax", "High tax"};
      bar.add({{26, y, 122, tall}, taxes[model.tax], paint::cyan, ChangeTax});
      bar.add({{152, y, 150, tall}, model.land < 4 ? "Land " + std::to_string(static_cast<int>(model.landCost())) : "All land", paint::yellow, BuyLand, model.land < 4 && model.stock[4] >= model.landCost()});
    }
  }

  void handleTouch() {
    const GameTouch& finger = touch();
    if (isChoosing) {
      if (!finger.tapped) return;
      for (int index = 0; index < SettlementModel::kindCount - 1; ++index) {
        if (!choiceBox(index).contains(finger.start)) continue;
        if (model.build(static_cast<Kind>(index + 1), selectedX, selectedY)) {
          audio().play(sounds::bounce);
          isChoosing = false;
          selectedX = selectedY = -1;
        }
        return;
      }
      isChoosing = false;
      selectedX = selectedY = -1;
      return;
    }
    const int command = bar.update(finger);
    if (command > 0) return act(command);
    if (command < 0 || !finger.tapped || model.question.id >= 0) return;
    const Vec2 at = (finger.start - corner) / tile;
    const int x = static_cast<int>(std::floor(at.x)), y = static_cast<int>(std::floor(at.y));
    if (x < 0 || y < 0 || x >= SettlementModel::columns || y >= SettlementModel::rows || (x == selectedX && y == selectedY)) {
      selectedX = selectedY = -1;
      return;
    }
    if (!model.isOpen(x, y)) return say("This land is not yours yet");
    selectedX = x;
    selectedY = y;
    if (model.buildingAt(x, y) >= 0) return;
    const Ground ground = model.ground[static_cast<size_t>(y * SettlementModel::columns + x)];
    if (ground == Ground::Water || ground == Ground::Rock) {
      say(ground == Ground::Water ? "Water: a fisher can live beside it" : "Rock: a quarry can stand beside it");
      selectedX = selectedY = -1;
      return;
    }
    isChoosing = true;
  }

  void act(int command) {
    audio().play(sounds::tick);
    const int index = selectedX >= 0 ? model.buildingAt(selectedX, selectedY) : -1;
    if (command == ChangeSpeed) speed.next();
    if (command == ChangeTax) model.tax = (model.tax + 1) % 3;
    if (command == BuyLand && model.buyLand()) audio().play(sounds::powerUp);
    if (command == Improve && index >= 0 && model.improve(index)) audio().play(sounds::powerUp);
    if (command == Remove && index >= 0) model.remove(index), selectedX = selectedY = -1;
    if (command == FirstAnswer) model.answer(0);
    if (command == SecondAnswer) model.answer(1);
  }

  void countScore() { setScore(model.mostPeople * 10 + (model.year() - 1) * 20); }

  void say(std::string text) {
    line = std::move(text);
    lineLeft = 3;
  }

  // ---- Drawing ----

  void drawLand(Painter& painter) const {
    static constexpr uint32_t grasses[] = {0x5DA24C, 0x4F9443, 0x9A9443, 0xDCE6EA};
    const int season = static_cast<int>(model.season()), next = (season + 1) % 4;
    const int share = static_cast<int>(std::max(0.0f, model.seasonShare() - 0.8f) * 5 * 32);
    const uint16_t grass = mixColors(rgb(grasses[season]), rgb(grasses[next]), share);
    for (int y = 0; y < SettlementModel::rows; ++y) {
      for (int x = 0; x < SettlementModel::columns; ++x) {
        const int px = static_cast<int>(corner.x) + x * tile, py = static_cast<int>(corner.y) + y * tile;
        const Ground ground = model.ground[static_cast<size_t>(y * SettlementModel::columns + x)];
        uint16_t color = (x + y) % 2 ? grass : mixColors(grass, 0, 2);
        if (ground == Ground::Water) color = season == 3 ? rgb(0x7FB1CC) : rgb(0x2E77AE);
        if (ground == Ground::Fertile) color = mixColors(color, rgb(0x7A4F2A), 13);
        painter.fillBox(px, py, tile, tile, color);
        if (ground == Ground::Fertile && model.buildingAt(x, y) < 0) painter.fillBox(px + 8, py + 10, 3, 3, rgb(0x6B4423)), painter.fillBox(px + 20, py + 20, 3, 3, rgb(0x6B4423));
        if (ground == Ground::Water) painter.fillBox(px + 5 + static_cast<int>(3 * std::sin(clock * 1.5f + static_cast<float>(x * 2 + y))), py + 10 + (x * 5 + y * 7) % 12, 12, 2, rgb(0x78B4DA));
        if (ground == Ground::Forest) {
          for (int tree = 0; tree < 3; ++tree) {
            const float tx = static_cast<float>(px + 8 + tree * 8), ty = static_cast<float>(py + 27 - tree % 2 * 6);
            painter.fillTriangle({tx - 7, ty}, {tx + 7, ty}, {tx, ty - 18}, season == 3 ? rgb(0x4B7D68) : tree % 2 ? rgb(0x2A6E3B) : rgb(0x235F33));
          }
        }
        if (ground == Ground::Rock) {
          painter.fillTriangle({px + 3.0f, py + 28.0f}, {px + 29.0f, py + 28.0f}, {px + 14.0f, py + 6.0f}, rgb(0x78828B));
          painter.fillTriangle({px + 14.0f, py + 6.0f}, {px + 29.0f, py + 28.0f}, {px + 17.0f, py + 28.0f}, rgb(0x5B646C));
        }
        if (!model.isOpen(x, y)) painter.tintBox(px, py, tile, tile, rgb(0x10201A), 17);
      }
    }
  }

  static void drawHouseShape(Painter& painter, int px, int py, uint16_t wall, uint16_t roof, int tall = 10) {
    painter.fillBox(px + 6, py + 28 - tall, 20, tall, wall);
    painter.fillTriangle({px + 3.0f, py + 28.0f - tall}, {px + 29.0f, py + 28.0f - tall}, {px + 16.0f, py + 16.0f - tall}, roof);
    painter.fillBox(px + 14, py + 21, 5, 7, rgb(0x5A3A22));
  }

  void drawBuilding(Painter& painter, const SettlementModel::Building& building) const {
    const int px = static_cast<int>(corner.x) + building.x * tile, py = static_cast<int>(corner.y) + building.y * tile;
    if (!building.isDone()) {
      painter.drawBox(px + 5, py + 8, 22, 18, rgb(0xB98A52), 2);
      painter.line(px + 5.0f, py + 25.0f, px + 27.0f, py + 8.0f, rgb(0xB98A52), 2);
      painter.fillBox(px + 4, py + 28, static_cast<int>(24 * building.progress), 2, paint::yellow);
      return;
    }
    const bool isWinter = model.season() == SettlementModel::Season::Winter;
    const uint16_t snow = rgb(0xEDF3F7), wall = rgb(0xE6D6B8);
    switch (building.kind) {
      case Kind::House:
        drawHouseShape(painter, px, py, wall, isWinter ? snow : rgb(0xB24A34), 8 + building.level * 2);
        if (isWinter || std::fmod(clock + static_cast<float>(building.x), 4.0f) < 2) painter.fillCircle(px + 23.0f, py + 6 - std::fmod(clock * 4, 6.0f), 2, paint::fog);
        break;
      case Kind::Farm: {
        const bool isRipe = model.season() == SettlementModel::Season::Autumn;
        painter.fillBox(px + 2, py + 2, 28, 28, isWinter ? rgb(0xC4CDD2) : rgb(0x7A4F2A));
        for (int row = 0; row < 4; ++row) painter.fillBox(px + 4, py + 5 + row * 7, 24, 3, isWinter ? rgb(0xA8B2B8) : isRipe ? rgb(0xE8C24A) : rgb(0x74B548));
        break;
      }
      case Kind::Fisher:
        drawHouseShape(painter, px, py, rgb(0x9FB9C6), isWinter ? snow : rgb(0x3D6F8E));
        painter.line(px + 24.0f, py + 27.0f, px + 31.0f, py + 10.0f, rgb(0x5A3A22), 1);
        break;
      case Kind::Woodcutter:
        drawHouseShape(painter, px, py, rgb(0xA8703C), isWinter ? snow : rgb(0x5B7D3A));
        for (int log = 0; log < 3; ++log) painter.fillCircle(px + 6.0f + static_cast<float>(log) * 5, py + 28.0f, 3, rgb(0xC58B52));
        break;
      case Kind::Quarry:
        painter.fillCircle(px + 16.0f, py + 18.0f, 13, rgb(0x5B646C));
        painter.fillCircle(px + 16.0f, py + 19.0f, 9, rgb(0x3E454B));
        painter.fillBox(px + 18, py + 8, 9, 7, rgb(0xB9C2C9));
        break;
      case Kind::Workshop:
        drawHouseShape(painter, px, py, rgb(0x8D8378), isWinter ? snow : rgb(0x4C5560), 12);
        painter.fillBox(px + 21, py + 3, 5, 11, rgb(0x5B646C));
        if (building.workers > 0) painter.fillCircle(px + 23.0f, py + 1 - std::fmod(clock * 5, 6.0f), 3, paint::steel);
        break;
      case Kind::Market:
        painter.fillBox(px + 4, py + 16, 24, 12, rgb(0xA8703C));
        for (int stripe = 0; stripe < 6; ++stripe) painter.fillBox(px + 3 + stripe * 5, py + 7, 5, 9, stripe % 2 ? paint::white : paint::red);
        break;
      case Kind::Granary:
        painter.fillCircle(px + 16.0f, py + 13.0f, 10, isWinter ? snow : rgb(0xC98A3A));
        painter.fillBox(px + 6, py + 13, 20, 15, rgb(0xD9B88A));
        painter.fillBox(px + 13, py + 19, 7, 9, rgb(0x5A3A22));
        break;
      case Kind::Healer:
        drawHouseShape(painter, px, py, paint::white, isWinter ? snow : rgb(0x3F9A78));
        painter.fillBox(px + 14, py + 7, 4, 8, paint::red);
        painter.fillBox(px + 12, py + 9, 8, 4, paint::red);
        break;
      case Kind::School:
        drawHouseShape(painter, px, py, rgb(0xD9A05B), isWinter ? snow : rgb(0x5A4B8A), 12);
        painter.fillBox(px + 15, py + 1, 2, 6, paint::fog);
        painter.fillBox(px + 17, py + 1, 7, 4, paint::cyan);
        break;
      case Kind::Tavern:
        drawHouseShape(painter, px, py, rgb(0xC98A5A), isWinter ? snow : rgb(0x8A3A52), 11);
        painter.fillBox(px + 22, py + 17, 7, 6, paint::amber);
        break;
      default:
        painter.fillBox(px + 10, py + 9, 12, 20, rgb(0x8C949B));
        painter.fillBox(px + 7, py + 5, 18, 6, rgb(0x6B737A));
        painter.fillBox(px + 14, py + 14, 4, 5, rgb(0x20262C));
        break;
    }
    for (int dot = 1; dot < building.level; ++dot) painter.fillBox(px + 2 + (dot - 1) * 6, py + 1, 5, 3, paint::yellow);
    if (building.isBurning) {
      for (int flame = 0; flame < 4; ++flame) painter.fillCircle(px + 7.0f + static_cast<float>(flame) * 6, py + 16 + 5 * std::sin(clock * 11 + static_cast<float>(flame) * 2), 5, flame % 2 ? paint::orange : paint::yellow);
    } else if (building.workers == 0 && SettlementModel::infoOf(building.kind).workers > 0 && !(building.kind == Kind::Farm && isWinter) && std::fmod(clock, 1.6f) < 0.8f) {
      painter.text(px + 25, py + 1, "z", fonts::tiny, paint::white, Align::Center);  // Nobody to work here
    }
  }

  // A few villagers walk between the buildings.
  void drawPeople(Painter& painter) const {
    if (model.buildings.empty()) return;
    const int shown = std::min(16, model.people);
    for (int number = 0; number < shown; ++number) {
      const float trip = clock * 0.16f + static_cast<float>(number) * 0.37f;
      const auto leg = static_cast<uint32_t>(trip);
      const auto stop = [&](uint32_t step) {
        GameRandom dice(step * 7919u + static_cast<uint32_t>(number) * 104729u + 1);
        dice.next();
        const auto& building = model.buildings[static_cast<size_t>(dice.below(static_cast<int>(model.buildings.size())))];
        return corner + Vec2{(static_cast<float>(building.x) + 0.5f) * tile, (static_cast<float>(building.y) + 0.9f) * tile};
      };
      const Vec2 at = mix(stop(leg), stop(leg + 1), smoothStep(trip - static_cast<float>(leg)));
      painter.fillBox(static_cast<int>(at.x) - 1, static_cast<int>(at.y) - 5, 4, 5, number % 3 == 0 ? paint::red : number % 3 == 1 ? paint::blue : paint::violet);
      painter.fillBox(static_cast<int>(at.x) - 1, static_cast<int>(at.y) - 8, 3, 3, paint::sand);
    }
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, std::to_string(model.people) + "/" + std::to_string(model.housing()) + " people", std::string(seasonNames[static_cast<int>(model.season())]) + " " + std::to_string(model.year()), paint::white);
    for (int good = 0; good < SettlementModel::goodCount; ++good) {
      const int x = 50 + good * 64;
      const float amount = model.stock[static_cast<size_t>(good)];
      const bool isLow = (good == 0 && amount < static_cast<float>(model.people) * 1.5f) || (good == 1 && model.season() == SettlementModel::Season::Winter && amount < 12);
      painter.fillCircle(static_cast<float>(x), 56, 6, goodColors[good]);
      painter.text(x + 10, 45, std::to_string(static_cast<int>(amount)), fonts::caption, isLow ? paint::red : paint::white);
    }
    std::string text = lineLeft > 0 ? line : "";
    uint16_t color = paint::yellow;
    const int index = selectedX >= 0 ? model.buildingAt(selectedX, selectedY) : -1;
    if (index >= 0) {
      const auto& building = model.buildings[static_cast<size_t>(index)];
      const auto& info = SettlementModel::infoOf(building.kind);
      text = std::string(info.name) + " " + std::to_string(building.level) + ": " + info.effect;
      if (info.workers > 0) text += ", " + std::to_string(building.workers) + "/" + std::to_string(info.workers);
      if (building.level < 3 && building.isDone()) {
        text = std::string(info.name) + (info.workers > 0 ? " " + std::to_string(building.workers) + "/" + std::to_string(info.workers) : "") + ". Better:";
        drawCost(painter, 40 + Painter::textWidth(text, fonts::caption) + 12, 394, model.costOf(building.kind, building.level + 1));
        painter.text(40, 394, text, fonts::caption, paint::white);
        bar.draw(painter);
        return;
      }
      color = paint::white;
    }
    if (!text.empty()) {
      painter.text(width() / 2, 394, text, fonts::caption, color, Align::Center);
    } else {
      const auto gauge = [&](int x, const char* name, float value) {
        painter.text(x, 394, name, fonts::caption, paint::fog);
        const int left = x + Painter::textWidth(name, fonts::caption) + 8;
        painter.fillRounded(left, 402, 70, 9, 4, paint::slate);
        painter.fillRounded(left, 402, std::max(8, static_cast<int>(70 * value)), 9, 4, value > 0.55f ? paint::green : value > 0.35f ? paint::amber : paint::red);
      };
      gauge(48, "Mood", model.happiness);
      gauge(214, "Health", model.health);
    }
    bar.draw(painter);
  }

  void drawCost(Painter& painter, int x, int y, const std::array<float, SettlementModel::goodCount>& cost) const {
    for (int good = 0; good < SettlementModel::goodCount; ++good) {
      if (cost[static_cast<size_t>(good)] <= 0) continue;
      const std::string text = std::to_string(static_cast<int>(cost[static_cast<size_t>(good)]));
      painter.fillCircle(static_cast<float>(x) + 4, static_cast<float>(y) + 12, 4, goodColors[good]);
      painter.text(x + 11, y, text, fonts::caption, model.stock[static_cast<size_t>(good)] >= cost[static_cast<size_t>(good)] ? paint::white : paint::red);
      x += 17 + Painter::textWidth(text, fonts::caption);
    }
  }

  void drawChoices(Painter& painter) const {
    painter.tintBox(0, 66, width(), 326, paint::black, 24);
    for (int index = 0; index < SettlementModel::kindCount - 1; ++index) {
      const Kind kind = static_cast<Kind>(index + 1);
      const auto& info = SettlementModel::infoOf(kind);
      const Box box = choiceBox(index);
      const int x = static_cast<int>(box.x), y = static_cast<int>(box.y);
      const bool isKnown = model.mostPeople >= info.needsPeople, isPossible = model.canBuild(kind, selectedX, selectedY), canPay = model.canPay(model.costOf(kind, 1));
      painter.fillRounded(x + 2, y + 2, 116, 72, 12, isPossible && canPay ? rgb(0x24485A) : rgb(0x161F27));
      painter.text(x + 60, y + 5, info.name, fonts::caption, isPossible ? paint::white : paint::steel, Align::Center);
      if (!isKnown) {
        painter.text(x + 60, y + 38, "at " + std::to_string(info.needsPeople) + " people", fonts::tiny, paint::steel, Align::Center);
      } else if (!isPossible) {
        painter.text(x + 60, y + 38, kind == Kind::Fisher ? "needs water" : kind == Kind::Quarry ? "needs rock" : kind == Kind::Woodcutter ? "needs forest" : "not here", fonts::tiny, paint::steel, Align::Center);
      } else {
        drawCost(painter, x + 10, y + 27, model.costOf(kind, 1));
        painter.text(x + 60, y + 53, info.effect, fonts::tiny, paint::fog, Align::Center);
      }
    }
  }

  void drawQuestion(Painter& painter) const {
    painter.fillRounded(28, 150, 354, 168, 22, rgb(0x15222E));
    // Break the text where the line is full.
    std::string rest = model.question.text, row;
    int y = 172;
    while (!rest.empty()) {
      const size_t space = rest.find(' ');
      const std::string word = rest.substr(0, space);
      if (!row.empty() && Painter::textWidth(row + " " + word, fonts::body) > 316) {
        painter.text(width() / 2, y, row, fonts::body, paint::white, Align::Center);
        row.clear();
        y += 32;
      }
      row += (row.empty() ? "" : " ") + word;
      rest = space == std::string::npos ? "" : rest.substr(space + 1);
    }
    painter.text(width() / 2, y, row, fonts::body, paint::white, Align::Center);
    painter.fillBox(60, 246, static_cast<int>(290 * std::max(0.0f, model.question.left) / 28), 3, paint::amber);
    bar.draw(painter);
  }

  SettlementModel model;
  CommandBar bar;
  SimulationSpeed speed;
  std::vector<std::string> lines;
  std::string line;
  float lineLeft = 0, clock = 0;
  int selectedX = -1, selectedY = -1;
  bool isChoosing = false, isEndless = false;
};

const GameRegistration registration({"village", "Hearthvale", icons::trees, GameCategory::Strategy, 40, "Lead six settlers through the seasons until their village becomes a town.",
                                     "Tap a free place to build there; time waits while you choose. People find work by themselves, food first. Farms rest in winter, when wood keeps the houses warm, so fill the stores in "
                                     "time. New people come when there are free homes, food and a good mood. Workshops make tools from wood and stone, and markets turn tools into gold for more land. Tap a building to "
                                     "improve it. Taxes bring gold but spoil the mood. Watchtowers help against raids and fire. With 120 people the village becomes a town.",
                                     ScoreKind::Points, {}, false, true, {{"skill", "Difficulty", {"Easy", "Normal", "Hard"}, 1}, {"goal", "Goal", {"A town of 120", "No end"}}}, [] { return std::make_unique<HearthvaleGame>(); }});

}  // namespace

}  // namespace cyborg
