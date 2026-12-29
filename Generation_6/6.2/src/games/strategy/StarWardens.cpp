#include "CommandBar.h"
#include "GalaxyModel.h"

namespace cyborg {

namespace {

constexpr uint16_t empireColors[] = {paint::cyan, paint::red, paint::green, paint::amber, paint::violet};
const char* const characterNames[] = {"conquerors", "settlers", "guardians", "diplomats"};
constexpr int cell = 6, cellsAcross = 61, cellsDown = 55;
constexpr Vec2 mapCorner{22, 62};

class GalaxyGame : public Game {
 public:
  using Relation = GalaxyModel::Relation;
  using Focus = GalaxyModel::Focus;

  void start() override {
    static constexpr int counts[] = {15, 22, 30};
    static constexpr float skills[] = {0.6f, 1, 1.5f};
    isWatching = option("role") == 1;
    model.create(random().next(), counts[option("size")], 2 + option("empires"), !isWatching, skills[option("skill")]);
    selected = isWatching ? -1 : model.empires[0].capital;
    share = 1;
    speed.reset();
    clock = 0;
    headlines.clear();
    say(isWatching ? "Watching" : "Tap a star, then where to send ships");
    mapRegions();
  }

  void update(float dt) override {
    clock += dt;
    headlineLeft = std::max(0.0f, headlineLeft - dt);
    describeButtons();
    handleTouch();
    for (int step = 0; step < speed.steps(); ++step) model.step(dt);
    for (std::string& text : model.news) headlines.push_back(std::move(text));
    model.news.clear();
    if (headlineLeft <= 0 && !headlines.empty()) {
      headline = headlines.front();
      headlines.erase(headlines.begin());
      headlineLeft = headlines.size() > 2 ? 1.4f : 2.6f;
    }
    if (selected >= 0 && model.stars[static_cast<size_t>(selected)].owner != 0 && wasOwn) selected = -1, wasOwn = false;
    decide();
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x05070D));
    drawRegions(painter);
    if (isSending()) painter.line(onMap(selectedStar().at), touch().position, paint::white, 2);
    for (const GalaxyModel::Fleet& fleet : model.fleets) drawFleet(painter, fleet);
    for (size_t index = 0; index < model.stars.size(); ++index) drawStar(painter, static_cast<int>(index));
    drawPanel(painter);
  }

  std::string statusLine() const override { return std::to_string(model.starsOf(0)) + " of " + std::to_string(model.stars.size()) + " stars after " + std::to_string(static_cast<int>(model.seconds / 60)) + " minutes"; }

  void save(JsonObject state) const override {
    state["seconds"] = model.seconds;
    state["skill"] = model.skill;
    state["watching"] = isWatching;
    for (const auto& star : model.stars) {
      const JsonArray item = state["stars"].add<JsonArray>();
      item.add(star.at.x), item.add(star.at.y), item.add(star.name), item.add(star.size), item.add(star.owner), item.add(star.ships), item.add(star.level), item.add(static_cast<int>(star.focus)), item.add(star.loyalty), item.add(star.attacker), item.add(star.attackers);
    }
    for (const auto& fleet : model.fleets) {
      const JsonArray item = state["fleets"].add<JsonArray>();
      item.add(fleet.owner), item.add(fleet.from), item.add(fleet.to), item.add(fleet.ships), item.add(fleet.travelled);
    }
    for (const auto& empire : model.empires) {
      const JsonObject item = state["empires"].add<JsonObject>();
      item["name"] = empire.name;
      item["kind"] = static_cast<int>(empire.character);
      item["credits"] = empire.credits;
      item["capital"] = empire.capital;
      item["alive"] = empire.isAlive;
      for (size_t other = 0; other < model.empires.size(); ++other) item["relations"].add(static_cast<int>(empire.relations[other])), item["trust"].add(empire.trust[other]);
    }
  }

  bool load(JsonObjectConst state) override {
    const JsonArrayConst stars = state["stars"], empires = state["empires"];
    if (stars.size() < 2 || stars.size() > 64 || empires.size() < 2 || empires.size() > GalaxyModel::mostEmpires) return false;
    const int count = static_cast<int>(stars.size()), rivals = static_cast<int>(empires.size());
    model.stars.clear();
    model.fleets.clear();
    model.empires.clear();
    model.offer = {};
    model.seconds = state["seconds"] | 0.0f;
    model.skill = std::clamp(state["skill"] | 1.0f, 0.3f, 3.0f);
    isWatching = state["watching"] | false;
    for (const JsonArrayConst item : stars) {
      GalaxyModel::Star star;
      star.at = {item[0] | 0.0f, item[1] | 0.0f};
      star.name = item[2] | "";
      star.size = std::clamp(item[3] | 1.0f, 0.3f, 3.0f);
      star.owner = std::clamp(item[4] | -1, -1, rivals - 1);
      star.ships = std::max(0.0f, item[5] | 0.0f);
      star.level = std::clamp(item[6] | 1, 1, 5);
      star.focus = (item[7] | 0) == 1 ? Focus::Credits : Focus::Ships;
      star.loyalty = std::clamp(item[8] | 1.0f, 0.0f, 1.0f);
      star.attacker = std::clamp(item[9] | -1, -1, rivals - 1);
      star.attackers = std::max(0.0f, item[10] | 0.0f);
      model.stars.push_back(star);
    }
    for (const JsonArrayConst item : state["fleets"].as<JsonArrayConst>()) {
      GalaxyModel::Fleet fleet;
      fleet.owner = std::clamp(item[0] | 0, 0, rivals - 1);
      fleet.from = std::clamp(item[1] | 0, 0, count - 1);
      fleet.to = std::clamp(item[2] | 0, 0, count - 1);
      fleet.ships = std::max(0.0f, item[3] | 0.0f);
      fleet.travelled = std::max(0.0f, item[4] | 0.0f);
      fleet.distance = std::max(1.0f, distance(model.stars[static_cast<size_t>(fleet.from)].at, model.stars[static_cast<size_t>(fleet.to)].at));
      model.fleets.push_back(fleet);
    }
    for (const JsonObjectConst item : empires) {
      GalaxyModel::Empire empire;
      empire.name = item["name"] | "";
      empire.character = static_cast<GalaxyModel::Character>(std::clamp(item["kind"] | 0, 0, 3));
      empire.credits = std::max(0.0f, item["credits"] | 0.0f);
      empire.capital = std::clamp(item["capital"] | 0, 0, count - 1);
      empire.isAlive = item["alive"] | true;
      empire.isPlayed = model.empires.empty() && !isWatching;
      for (int other = 0; other < rivals; ++other) {
        empire.relations[static_cast<size_t>(other)] = static_cast<Relation>(std::clamp(item["relations"][other] | 0, 0, 2));
        empire.trust[static_cast<size_t>(other)] = std::clamp(item["trust"][other] | 0.0f, -1.0f, 1.0f);
      }
      model.empires.push_back(empire);
    }
    selected = -1;
    headlines.clear();
    speed.pause();
    mapRegions();
    say("Paused. Tap the speed to go on");
    return true;
  }

 private:
  enum Command { None, ChangeFocus, Upgrade, ChangeShare, ChangeSpeed, MakePeace, MakeAlliance, MakeWar, Accept, Decline };

  static Vec2 onMap(Vec2 at) { return at + mapCorner; }
  const GalaxyModel::Star& selectedStar() const { return model.stars[static_cast<size_t>(selected)]; }
  bool isOwn(int star) const { return !isWatching && star >= 0 && model.stars[static_cast<size_t>(star)].owner == 0; }
  bool isSending() const { return isOwn(selected) && isDragging && touch().isDown; }

  int starAt(Vec2 point) const {
    int best = -1;
    float nearest = 26;
    for (size_t index = 0; index < model.stars.size(); ++index) {
      const float away = distance(onMap(model.stars[index].at), point);
      if (away < nearest) nearest = away, best = static_cast<int>(index);
    }
    return best;
  }

  void describeButtons() {
    bar.clear();
    static constexpr const char* shares[] = {"25%", "50%", "75%", "All"};
    const float y = 430, tall = 42;
    bar.add({{300, y, 82, tall}, speed.label(), paint::amber, ChangeSpeed, true, speed.icon()});
    if (model.offer.from >= 0 && !isWatching) {
      bar.add({{28, y, 132, tall}, "Accept", paint::green, Accept});
      bar.add({{164, y, 132, tall}, "Decline", paint::red, Decline});
      return;
    }
    if (isWatching || selected < 0) return;
    const GalaxyModel::Star& star = selectedStar();
    if (isOwn(selected)) {
      const float cost = model.upgradeCost(selected);
      bar.add({{28, y, 84, tall}, star.focus == Focus::Ships ? "Ships" : "Trade", star.focus == Focus::Ships ? paint::cyan : paint::amber, ChangeFocus});
      bar.add({{116, y, 94, tall}, star.level < 5 ? "+ " + shortNumber(cost) : "Max", paint::green, Upgrade, star.level < 5 && model.empires[0].credits >= cost});
      bar.add({{214, y, 82, tall}, shares[share], paint::white, ChangeShare});
    } else if (star.owner > 0) {
      const Relation relation = model.relation(0, star.owner);
      if (relation == Relation::War) bar.add({{28, y, 268, tall}, "Offer peace", paint::green, MakePeace});
      if (relation == Relation::Peace) bar.add({{28, y, 160, tall}, "Offer alliance", paint::cyan, MakeAlliance});
      if (relation != Relation::War) bar.add({{relation == Relation::Peace ? 192.0f : 28.0f, y, 104, tall}, "Break up", paint::red, MakeWar});
    }
  }

  void handleTouch() {
    const GameTouch& finger = touch();
    const int command = bar.update(finger);
    if (command != 0) return act(command);
    if (finger.pressed) isDragging = false;
    if (finger.isDown && !isDragging && distance(finger.position, finger.start) > 18) {
      const int from = starAt(finger.start);
      if (isOwn(from)) selected = from, wasOwn = true, isDragging = true;
    }
    if (finger.released && isDragging) {
      isDragging = false;
      const int to = starAt(finger.position);
      if (to >= 0 && to != selected) send(to);
      return;
    }
    if (!finger.tapped || finger.start.y > 402) return;
    const int star = starAt(finger.start);
    if (isOwn(selected) && star >= 0 && star != selected) return send(star);
    selected = star == selected ? -1 : star;
    wasOwn = isOwn(selected);
  }

  void send(int to) {
    static constexpr float shares[] = {0.25f, 0.5f, 0.75f, 1};
    const GalaxyModel::Star& goal = model.stars[static_cast<size_t>(to)];
    if (goal.owner > 0 && model.relation(0, goal.owner) == Relation::Peace) return say("You are at peace with " + model.empires[static_cast<size_t>(goal.owner)].name);
    if (model.send(selected, to, shares[share])) audio().play({Wave::Triangle, 300, 700, 0.12f, 0.3f});
  }

  void act(int command) {
    audio().play(sounds::tick);
    const int other = selected >= 0 ? selectedStar().owner : -1;
    switch (command) {
      case ChangeFocus:
        model.stars[static_cast<size_t>(selected)].focus = selectedStar().focus == Focus::Ships ? Focus::Credits : Focus::Ships;
        break;
      case Upgrade:
        if (model.upgrade(selected)) audio().play(sounds::powerUp);
        break;
      case ChangeShare:
        share = (share + 1) % 4;
        break;
      case ChangeSpeed:
        speed.next();
        break;
      case MakePeace:
      case MakeAlliance:
        if (!model.propose(0, other, command == MakePeace ? Relation::Peace : Relation::Alliance)) say(model.empires[static_cast<size_t>(other)].name + " refuse");
        break;
      case MakeWar:
        model.declareWar(0, other);
        break;
      case Accept:
      case Decline:
        model.answerOffer(command == Accept);
        break;
      default:
        break;
    }
  }

  void decide() {
    const int winner = model.winner();
    if (isWatching) {
      if (winner >= 0) finish(model.empires[static_cast<size_t>(winner)].name + " rule the galaxy");
      return;
    }
    if (!model.empires[0].isAlive) {
      setScore(static_cast<int>(model.seconds / 2));
      audio().play(sounds::lose);
      return finish("Your empire has fallen");
    }
    if (winner < 0) return;
    if (winner != 0 && model.relation(0, winner) != Relation::Alliance) {
      setScore(static_cast<int>(model.seconds / 2));
      audio().play(sounds::lose);
      return finish(model.empires[static_cast<size_t>(winner)].name + " rule the galaxy");
    }
    setScore(static_cast<int>((winner == 0 ? 2000 : 1200) + std::max(0.0f, 2400 - model.seconds) * model.skill));
    audio().play(sounds::win);
    finish(winner == 0 ? "The galaxy is yours" : "Your alliance rules the galaxy");
  }

  void say(std::string text) {
    headline = std::move(text);
    headlineLeft = 3;
  }

  // ---- Drawing ----

  // Each patch of space belongs to the nearest star, unless it is far from all of them.
  void mapRegions() {
    for (int y = 0; y < cellsDown; ++y) {
      for (int x = 0; x < cellsAcross; ++x) {
        const Vec2 at = {(static_cast<float>(x) + 0.5f) * cell, (static_cast<float>(y) + 0.5f) * cell};
        int8_t nearest = -1;
        float best = 46;
        for (size_t index = 0; index < model.stars.size(); ++index) {
          const float away = distance(model.stars[index].at, at);
          if (away < best) best = away, nearest = static_cast<int8_t>(index);
        }
        regions[static_cast<size_t>(y * cellsAcross + x)] = nearest;
      }
    }
  }

  static uint16_t colorOf(int owner) { return owner < 0 ? paint::steel : empireColors[owner]; }

  void drawRegions(Painter& painter) const {
    for (int y = 0; y < cellsDown; ++y) {
      for (int x = 0; x < cellsAcross; ++x) {
        const int star = regions[static_cast<size_t>(y * cellsAcross + x)];
        const int px = static_cast<int>(mapCorner.x) + x * cell, py = static_cast<int>(mapCorner.y) + y * cell;
        if (star < 0) {
          if ((x * 31 + y * 17) % 23 == 0) painter.dot(px + 2, py + 3, paint::steel);
          continue;
        }
        const int owner = model.stars[static_cast<size_t>(star)].owner;
        if (owner >= 0) painter.fillBox(px, py, cell, cell, shade(empireColors[owner], star == selected ? 0.3f : 0.17f));
      }
    }
  }

  void drawStar(Painter& painter, int index) const {
    const GalaxyModel::Star& star = model.stars[static_cast<size_t>(index)];
    const Vec2 at = onMap(star.at);
    const float radius = 6 + star.size * 3;
    const uint16_t color = colorOf(star.owner);
    if (star.owner >= 0 && model.empires[static_cast<size_t>(star.owner)].capital == index) painter.drawCircle(at.x, at.y, radius + 4, color, 1);
    if (index == selected) painter.drawCircle(at.x, at.y, radius + 7, paint::white, 2);
    painter.fillCircle(at.x, at.y, radius, color);
    painter.fillCircle(at.x - 1.5f, at.y - 1.5f, radius * 0.5f, mixColors(color, paint::white, 18));
    for (int dot = 0; dot < star.level; ++dot) painter.fillBox(static_cast<int>(at.x) - star.level * 3 + dot * 6 + 1, static_cast<int>(at.y - radius) - 6, 4, 3, star.focus == Focus::Credits ? paint::amber : color);
    painter.text(static_cast<int>(at.x), static_cast<int>(at.y + radius) + (index == selected ? 7 : 0), std::to_string(static_cast<int>(star.ships)), fonts::tiny, paint::white, Align::Center);
    if (star.attackers > 0) {
      for (int spark = 0; spark < 4; ++spark) {
        const float turn = clock * 7 + static_cast<float>(spark) * 1.6f;
        painter.fillCircle(at.x + std::cos(turn) * (radius + 5), at.y + std::sin(turn * 1.3f) * (radius + 5), 2, spark % 2 ? paint::yellow : colorOf(star.attacker));
      }
      painter.text(static_cast<int>(at.x + radius) + 5, static_cast<int>(at.y) - 8, std::to_string(static_cast<int>(star.attackers)), fonts::tiny, colorOf(star.attacker));
    } else if (star.owner >= 0 && star.loyalty < 0.35f && std::fmod(clock, 0.8f) < 0.5f) {
      painter.text(static_cast<int>(at.x + radius) + 6, static_cast<int>(at.y) - 14, "!", fonts::caption, paint::red);
    }
  }

  void drawFleet(Painter& painter, const GalaxyModel::Fleet& fleet) const {
    const Vec2 from = onMap(model.stars[static_cast<size_t>(fleet.from)].at), to = onMap(model.stars[static_cast<size_t>(fleet.to)].at);
    const Vec2 at = mix(from, to, std::min(1.0f, fleet.travelled / fleet.distance)), way = (to - from).normalized(), side = way.perpendicular();
    const float size = std::min(9.0f, 4 + std::sqrt(fleet.ships) * 0.6f);
    painter.line(at, at - way * std::min(24.0f, fleet.travelled), shade(empireColors[fleet.owner], 0.45f), 1);
    painter.fillTriangle(at + way * size, at - way * size + side * size * 0.7f, at - way * size - side * size * 0.7f, empireColors[fleet.owner]);
    painter.text(static_cast<int>(at.x + side.x * 12), static_cast<int>(at.y + side.y * 12) - 8, std::to_string(static_cast<int>(fleet.ships)), fonts::tiny, empireColors[fleet.owner], Align::Center);
  }

  void drawPanel(Painter& painter) const {
    if (!isWatching) {
      drawHud(painter, shortNumber(model.empires[0].credits) + " Cr", std::to_string(model.starsOf(0)) + "/" + std::to_string(model.stars.size()), paint::white);
    } else {
      drawHud(painter, "Watching", std::to_string(static_cast<int>(model.seconds / 60)) + " min", paint::fog);
    }
    // How the powers compare
    float total = 0;
    for (size_t number = 0; number < model.empires.size(); ++number) total += model.strength(static_cast<int>(number)) + 1;
    int left = 70;
    for (size_t number = 0; number < model.empires.size(); ++number) {
      const int wide = static_cast<int>(270 * (model.strength(static_cast<int>(number)) + 1) / total);
      painter.fillBox(left, 52, wide, 5, empireColors[number]);
      left += wide;
    }
    std::string text = headlineLeft > 0 ? headline : "";
    uint16_t color = paint::yellow;
    if (model.offer.from >= 0 && !isWatching) {
      text = model.empires[static_cast<size_t>(model.offer.from)].name + (model.offer.relation == Relation::Peace ? " offer peace" : " offer an alliance");
      color = empireColors[model.offer.from];
    } else if (headlineLeft <= 0 && selected >= 0) {
      const GalaxyModel::Star& star = selectedStar();
      color = colorOf(star.owner);
      if (isOwn(selected)) {
        text = star.name + ", level " + std::to_string(star.level) + ", loyal " + std::to_string(static_cast<int>(star.loyalty * 100)) + "%";
      } else if (star.owner >= 0) {
        const GalaxyModel::Empire& empire = model.empires[static_cast<size_t>(star.owner)];
        static constexpr const char* relations[] = {"at war", "at peace", "allied"};
        text = empire.name + ", " + characterNames[static_cast<int>(empire.character)] + (isWatching ? "" : std::string(", ") + relations[static_cast<int>(model.relation(0, star.owner))]);
      } else {
        text = star.name + ", free world, " + std::to_string(static_cast<int>(star.ships)) + " ships";
      }
    }
    painter.text(width() / 2, 400, text, fonts::caption, color, Align::Center);
    bar.draw(painter);
  }

  GalaxyModel model;
  CommandBar bar;
  SimulationSpeed speed;
  std::array<int8_t, cellsAcross * cellsDown> regions{};
  std::vector<std::string> headlines;
  std::string headline;
  float headlineLeft = 0, clock = 0;
  int selected = -1, share = 1;
  bool isWatching = false, isDragging = false, wasOwn = false;
};

const GameRegistration registration({"galaxy", "Star Wardens", icons::planet, GameCategory::Strategy, 10, "Conquer a galaxy in real time, with fleets, trade, treaties and rebellions.",
                                     "Tap one of your stars, then the star to send ships to, or drag from one to the other. The percentage sets how many go. Each star builds ships or earns credits: tap Ships or Trade "
                                     "to change it. Credits buy higher levels, which yield more and defend better. Tap an empty place first and then a foreign star to offer peace or an alliance; every empire has its own "
                                     "character and remembers broken treaties. Worlds far from the capital of a large empire may rebel: a red mark warns you, and ships there calm them. Hold four fifths of all stars, or be "
                                     "left with allies only, to win. The button at the bottom right changes the speed.",
                                     ScoreKind::Points, {}, false, true,
                                     {{"size", "Galaxy", {"Small", "Medium", "Large"}, 1}, {"empires", "Opponents", {"One", "Two", "Three", "Four"}, 1}, {"skill", "Their skill", {"Easy", "Normal", "Hard"}, 1}, {"role", "Role", {"Take part", "Only watch"}}},
                                     [] { return std::make_unique<GalaxyGame>(); }});

}  // namespace

}  // namespace cyborg
