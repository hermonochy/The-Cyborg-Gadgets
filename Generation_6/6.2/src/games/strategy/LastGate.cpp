#include <deque>

#include "CommandBar.h"

namespace cyborg {

namespace {

constexpr int tile = 34;
constexpr Vec2 corner{18, 56};

// S is where the enemies come from, # the way, E the gate to defend. Towers stand on dots; r is rock, ~ water, t trees.
constexpr const char* builtInMaps =
    "Green Valley\n"
    "S####......\n....#..###.\n.t..#..#.#.\n....#..#.#.\n....####.#.\nr........#.\n..########.\n..#....~~..\n..#...t~~..\n..########E\n---\n"
    "Two Roads\n"
    "S####.####S\n....#.#....\n.t..#.#..t.\n....###....\nr....#....r\n..####.....\n..#...~~~..\n..#...~~~..\n..#######..\n........##E\n---\n"
    "The Spiral\n"
    "S##########\n..........#\n.########.#\n.#......#.#\n.#.####.#.#\n.#.#..#.#.#\n.#.#.E#.#.#\n.#.#....#.#\n.#.######.#\n.##########\n---\n"
    "Marshland\n"
    "~~~S....~~~\n~..#..t...~\n...#####...\n.t.....#..r\n..~~~..#...\n..~~~###...\n.....#..~~.\nS#####..~~.\n.....#.....\n~~...#####E\n";

enum class Kind : uint8_t { Bolt, Cannon, Frost, Spark, Ballista };
struct TowerType {
  const char* name;
  const char* effect;
  const char* icon;
  int cost;
  float damage, interval, range;  // Range in tiles
  uint16_t color;
};
const TowerType towerTypes[] = {{"Bolt", "quick, one target", icons::target, 50, 6, 0.38f, 2.6f, paint::cyan},
                                {"Cannon", "hits groups, not flyers", icons::bomb, 90, 20, 1.3f, 2.8f, paint::orange},
                                {"Frost", "slows everything near", icons::droplet, 70, 3, 0.8f, 2.2f, paint::blue},
                                {"Spark", "jumps to three targets", icons::bolt, 130, 15, 0.95f, 2.5f, paint::violet},
                                {"Ballista", "far and strong, pierces armour", icons::bow, 110, 48, 2.0f, 4.4f, paint::amber}};

enum class Foe : uint8_t { Runner, Soldier, Brute, Flyer, Healer, Boss };
struct FoeType {
  float health, speed;  // Tiles per second
  int armour, reward, worth;
  float radius;
  uint16_t color;
};
constexpr FoeType foeTypes[] = {{16, 1.9f, 0, 4, 8, 7, paint::yellow}, {34, 1.05f, 0, 5, 12, 8, paint::red},   {110, 0.68f, 4, 12, 34, 11, paint::brown},
                                {30, 1.35f, 0, 7, 17, 8, paint::pink}, {60, 0.95f, 0, 10, 26, 9, paint::green}, {900, 0.5f, 6, 90, 260, 15, paint::violet}};

struct MapText {
  std::string name;
  TileMap tiles;
};

class GateGame : public Game {
 public:
  void start() override {
    maps = parse(asset("maps.txt", builtInMaps));
    if (maps.empty()) maps = parse(builtInMaps);
    begin(option("map") % static_cast<int>(maps.size()));
    static constexpr int money[] = {260, 200, 160}, allowed[] = {25, 20, 12};
    gold = money[option("skill")];
    lives = allowed[option("skill")];
    say("Tap a free place to build");
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    describeButtons();
    handleTouch();
    for (int step = 0; step < speed.steps() && !isOver(); ++step) advance(dt);
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x18301F));
    drawMap(painter);
    for (const Tower& tower : towers) drawTower(painter, tower);
    if (selectedX >= 0) drawSelection(painter);
    for (const Enemy& foe : foes) drawFoe(painter, foe);
    for (const Shot& shot : shots) drawShot(painter, shot);
    particles.draw(painter);
    drawPanel(painter);
  }

  std::string statusLine() const override { return "Wave " + std::to_string(wave) + ", " + std::to_string(lives) + " lives, " + std::to_string(gold) + " gold"; }

  void save(JsonObject state) const override {
    state["map"] = mapIndex;
    state["wave"] = isFighting ? wave - 1 : wave;  // A wave that is under way starts again.
    state["gold"] = isFighting ? goldBefore : gold;
    state["lives"] = isFighting ? livesBefore : lives;
    state["score"] = isFighting ? scoreBefore : score();
    for (const Tower& tower : towers) {
      const JsonArray item = state["towers"].add<JsonArray>();
      item.add(tower.x), item.add(tower.y), item.add(static_cast<int>(tower.kind)), item.add(tower.level);
    }
  }

  bool load(JsonObjectConst state) override {
    const int index = state["map"] | -1;
    if (index < 0 || index >= static_cast<int>(maps.size())) return false;
    begin(index);
    wave = std::max(0, state["wave"] | 0);
    gold = std::max(0, state["gold"] | 0);
    lives = std::max(1, state["lives"] | 1);
    setScore(state["score"] | 0);
    for (const JsonArrayConst item : state["towers"].as<JsonArrayConst>()) {
      const int x = item[0] | -1, y = item[1] | -1;
      if (!canBuildAt(x, y) || towers.isFull()) continue;
      towers.add({x, y, static_cast<Kind>(std::clamp(item[2] | 0, 0, 4)), std::clamp(item[3] | 1, 1, 3)});
    }
    return true;
  }

  static std::vector<MapText> parse(const std::string& text) {
    std::vector<MapText> result;
    for (size_t at = 0; at < text.size();) {
      const size_t middle = text.find('\n', at), end = text.find("---", at);
      if (middle == std::string::npos) break;
      MapText map;
      map.name = text.substr(at, middle - at);
      while (!map.name.empty() && map.name.back() == '\r') map.name.pop_back();
      map.tiles = TileMap::fromText(text.substr(middle + 1, end == std::string::npos ? std::string::npos : end - middle - 1));
      int x, y;
      if (map.tiles.width() == 11 && map.tiles.height() == 10 && map.tiles.find('S', x, y) && map.tiles.find('E', x, y)) result.push_back(std::move(map));
      if (end == std::string::npos) break;
      at = text.find('\n', end);
      if (at == std::string::npos) break;
      ++at;
    }
    return result;
  }

 private:
  enum Command { None, NextWave, ChangeSpeed, UpgradeTower, SellTower, Close, BuildFirst = 20 };

  struct Tower {
    int x = 0, y = 0;
    Kind kind = Kind::Bolt;
    int level = 1;
    float reload = 0, aim = 0, flash = 0;
    Vec2 at() const { return {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f}; }
  };
  struct Enemy {
    Vec2 at;
    Foe kind = Foe::Runner;
    float health = 1, full = 1, slowed = 0, travelled = 0, heals = 2;
    int route = 0;
    size_t next = 1;   // The point of the route it walks to
    float aside = 0;   // So that they do not all walk on one line
  };
  struct Shot {
    Vec2 at, goal;
    Kind kind = Kind::Bolt;
    float left = 0.2f;
    float damage = 0;
    int target = -1;
  };
  struct Arrival {
    float after;
    Foe kind;
    int route;
  };

  void begin(int index) {
    mapIndex = index;
    map = maps[static_cast<size_t>(index)].tiles;
    findRoutes();
    towers.clear();
    foes.clear();
    shots.clear();
    particles.clear();
    arrivals.clear();
    wave = 0;
    isFighting = false;
    selectedX = selectedY = -1;
    speed.reset();
    setScore(0);
  }

  // From each entrance along the road to the gate, by the shortest way
  void findRoutes() {
    routes.clear();
    int goalX = 0, goalY = 0;
    map.find('E', goalX, goalY);
    for (int start = 0; start < map.width() * map.height(); ++start) {
      const int sx = start % map.width(), sy = start / map.width();
      if (map.at(sx, sy) != 'S') continue;
      std::vector<int> from(static_cast<size_t>(map.width() * map.height()), -1);
      std::deque<int> open = {start};
      from[static_cast<size_t>(start)] = start;
      while (!open.empty()) {
        const int here = open.front(), x = here % map.width(), y = here / map.width();
        open.pop_front();
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
          const char kind = map.at(x + dx, y + dy, '.');
          const int next = (y + dy) * map.width() + x + dx;
          if ((kind != '#' && kind != 'E') || from[static_cast<size_t>(next)] >= 0) continue;
          from[static_cast<size_t>(next)] = here;
          open.push_back(next);
        }
      }
      int cell = goalY * map.width() + goalX;
      if (from[static_cast<size_t>(cell)] < 0) continue;
      std::vector<Vec2> route;
      for (; cell != start; cell = from[static_cast<size_t>(cell)]) route.push_back({static_cast<float>(cell % map.width()) + 0.5f, static_cast<float>(cell / map.width()) + 0.5f});
      route.push_back({static_cast<float>(sx) + 0.5f, static_cast<float>(sy) + 0.5f});
      std::reverse(route.begin(), route.end());
      routes.push_back(std::move(route));
    }
    if (routes.empty()) finish("The map has no way to the gate");
  }

  bool canBuildAt(int x, int y) const {
    if (map.at(x, y) != '.') return false;
    return towerAt(x, y) < 0;
  }
  int towerAt(int x, int y) const {
    for (size_t index = 0; index < towers.size(); ++index) {
      if (towers[index].x == x && towers[index].y == y) return static_cast<int>(index);
    }
    return -1;
  }
  static int costOf(Kind kind, int level) { return static_cast<int>(static_cast<float>(towerTypes[static_cast<int>(kind)].cost) * (level == 1 ? 1 : level == 2 ? 0.9f : 1.6f)); }
  static float damageOf(const Tower& tower) { return towerTypes[static_cast<int>(tower.kind)].damage * (tower.level == 1 ? 1 : tower.level == 2 ? 1.8f : 3.2f); }
  static float rangeOf(const Tower& tower) { return towerTypes[static_cast<int>(tower.kind)].range + 0.35f * static_cast<float>(tower.level - 1); }

  // ---- Waves ----

  void startWave() {
    if (isFighting && (!arrivals.empty() || foes.size() > 6)) return;
    if (!isFighting) goldBefore = gold, livesBefore = lives, scoreBefore = score();
    ++wave;
    isFighting = true;
    float budget = 30 + 13 * static_cast<float>(wave) + std::pow(static_cast<float>(wave), 1.95f) * 1.9f;
    float after = 0;
    if (wave % 10 == 0) {
      for (int boss = 0; boss < wave / 10; ++boss) arrivals.push_back({3.0f + 6 * static_cast<float>(boss), Foe::Boss, random().below(static_cast<int>(routes.size()))});
      budget *= 0.6f;
    }
    // Every wave has a main kind and some others mixed in.
    const auto pick = [this] {
      while (true) {
        const Foe kind = static_cast<Foe>(random().below(5));
        static constexpr int first[] = {2, 1, 5, 4, 7};
        if (wave >= first[static_cast<int>(kind)]) return kind;
      }
    };
    const Foe main = pick();
    while (budget > 0 && arrivals.size() < 120) {
      const Foe kind = random().chance(0.65f) ? main : pick();
      const int group = kind == Foe::Runner ? 3 : 1;
      for (int number = 0; number < group; ++number) {
        arrivals.push_back({after, kind, random().below(static_cast<int>(routes.size()))});
        after += kind == Foe::Runner ? 0.35f : std::max(0.45f, 1.1f - 0.015f * static_cast<float>(wave));
        budget -= static_cast<float>(foeTypes[static_cast<int>(kind)].worth);
      }
    }
    std::sort(arrivals.begin(), arrivals.end(), [](const Arrival& a, const Arrival& b) { return a.after > b.after; });
    waveClock = 0;
    say("Wave " + std::to_string(wave));
    audio().play({Wave::Triangle, 220, 330, 0.5f, 0.5f});
  }

  float toughness() const { return (1 + 0.085f * static_cast<float>(wave) + 0.0052f * static_cast<float>(wave * wave)) * (option("skill") == 0 ? 0.8f : option("skill") == 1 ? 1 : 1.25f); }

  void advance(float dt) {
    if (isFighting) {
      waveClock += dt;
      while (!arrivals.empty() && arrivals.back().after <= waveClock && !foes.isFull()) {
        const Arrival next = arrivals.back();
        arrivals.pop_back();
        Enemy foe;
        foe.kind = next.kind;
        foe.route = next.route;
        foe.at = routes[static_cast<size_t>(next.route)].front();
        foe.full = foe.health = foeTypes[static_cast<int>(next.kind)].health * toughness();
        foe.aside = random().between(-0.22f, 0.22f);
        foes.add(foe);
      }
    }
    for (Enemy& foe : foes) walk(foe, dt);
    for (Tower& tower : towers) work(tower, dt);
    for (Shot& shot : shots) fly(shot, dt);
    shots.removeIf([](const Shot& shot) { return shot.left <= 0; });
    foes.removeIf([this](const Enemy& foe) { return foe.health <= 0 || hasLeft(foe); });
    particles.update(dt);
    if (lives <= 0) {
      audio().play(sounds::lose);
      return finish("The gate fell in wave " + std::to_string(wave));
    }
    if (!isFighting || !arrivals.empty() || !foes.isEmpty()) return;
    isFighting = false;
    const int bonus = 20 + 4 * wave;
    gold += bonus;
    addScore(wave * 20);
    say("Wave " + std::to_string(wave) + " beaten: +" + std::to_string(bonus) + " gold");
    audio().play(sounds::win);
    static constexpr int lengths[] = {20, 40, 100000};
    if (wave < lengths[option("length")]) return;
    addScore(lives * 100 + 1000);
    finish("The gate held through " + std::to_string(wave) + " waves!");
  }

  bool hasLeft(const Enemy& foe) const { return foe.next > routes[static_cast<size_t>(foe.route)].size(); }

  void walk(Enemy& foe, float dt) {
    if (foe.health <= 0) return;
    const FoeType& type = foeTypes[static_cast<int>(foe.kind)];
    const std::vector<Vec2>& route = routes[static_cast<size_t>(foe.route)];
    foe.slowed = std::max(0.0f, foe.slowed - dt);
    float step = type.speed * (foe.slowed > 0 ? 0.5f : 1) * dt;
    foe.travelled += step;
    if (foe.kind == Foe::Healer && (foe.heals -= dt) <= 0) {
      foe.heals = 1.6f;
      for (Enemy& other : foes) {
        if (&other != &foe && other.health > 0 && distance(other.at, foe.at) < 1.7f) other.health = std::min(other.full, other.health + other.full * 0.10f);
      }
      particles.burst(random(), onMap(foe.at), paint::green, 5, 40, 0.4f);
    }
    if (foe.kind == Foe::Flyer) foe.next = std::max(foe.next, route.size() - 1);  // Straight to the gate
    while (step > 0 && foe.next < route.size()) {
      Vec2 goal = route[foe.next];
      if (foe.next + 1 < route.size()) {
        const Vec2 along = (route[foe.next] - route[foe.next - 1]);
        goal += along.perpendicular() * foe.aside;
      }
      const Vec2 way = goal - foe.at;
      const float length = way.length();
      if (length > step) {
        foe.at += way * (step / length);
        break;
      }
      foe.at = goal;
      step -= length;
      ++foe.next;
    }
    if (foe.next < route.size()) return;
    foe.next = route.size() + 1;
    lives -= foe.kind == Foe::Boss ? 8 : foe.kind == Foe::Brute ? 2 : 1;
    lives = std::max(0, lives);
    audio().play(sounds::hurt);
    particles.burst(random(), onMap(foe.at), paint::red, 20, 120);
  }

  // ---- Towers ----

  void work(Tower& tower, float dt) {
    tower.flash = std::max(0.0f, tower.flash - dt * 5);
    if ((tower.reload -= dt) > 0) return;
    const TowerType& type = towerTypes[static_cast<int>(tower.kind)];
    const float range = rangeOf(tower), damage = damageOf(tower);
    const Vec2 at = tower.at();
    if (tower.kind == Kind::Frost) {
      bool hasHit = false;
      for (Enemy& foe : foes) {
        if (foe.health <= 0 || distance(foe.at, at) > range) continue;
        hasHit = true;
        foe.slowed = 1.1f + 0.35f * static_cast<float>(tower.level);
        wound(foe, damage, false);
      }
      if (!hasHit) return;
      tower.reload = type.interval;
      tower.flash = 1;
      return;
    }
    // The one that has come furthest; the ballista takes the strongest.
    int best = -1;
    float value = -1;
    for (size_t index = 0; index < foes.size(); ++index) {
      const Enemy& foe = foes[index];
      if (foe.health <= 0 || distance(foe.at, at) > range || (tower.kind == Kind::Cannon && foe.kind == Foe::Flyer)) continue;
      const float worth = tower.kind == Kind::Ballista ? foe.health : foe.travelled + (foe.kind == Foe::Flyer ? 6.0f : 0.0f);
      if (worth > value) value = worth, best = static_cast<int>(index);
    }
    if (best < 0) return;
    tower.reload = type.interval;
    tower.flash = 1;
    Enemy& target = foes[static_cast<size_t>(best)];
    tower.aim = (target.at - at).angle();
    if (tower.kind == Kind::Bolt || tower.kind == Kind::Ballista) {
      wound(target, damage, tower.kind == Kind::Ballista);
      shots.add({at, target.at, tower.kind, 0.09f});
      audio().play(tower.kind == Kind::Bolt ? Sound{Wave::Square, 1400, 700, 0.03f, 0.10f} : Sound{Wave::Triangle, 300, 900, 0.09f, 0.3f});
    } else if (tower.kind == Kind::Cannon) {
      // Aims at where the target will be when the ball lands.
      shots.add({at, target.at, tower.kind, 0.32f, damage});
      audio().play({Wave::Noise, 700, 150, 0.16f, 0.35f});
    } else {
      Vec2 from = at;
      float strength = damage;
      std::array<int, 3> hit = {-1, -1, -1};
      int current = best;
      for (size_t jump = 0; jump < hit.size() && current >= 0; ++jump) {
        hit[jump] = current;
        Enemy& foe = foes[static_cast<size_t>(current)];
        shots.add({from, foe.at, tower.kind, 0.13f});
        wound(foe, strength, false);
        strength *= 0.75f;
        from = foe.at;
        current = -1;
        float nearest = 1.8f;
        for (size_t index = 0; index < foes.size(); ++index) {
          const float away = distance(foes[index].at, from);
          if (foes[index].health > 0 && away < nearest && std::find(hit.begin(), hit.end(), static_cast<int>(index)) == hit.end()) nearest = away, current = static_cast<int>(index);
        }
      }
      audio().play({Wave::Saw, 1900, 900, 0.07f, 0.18f});
    }
  }

  void fly(Shot& shot, float dt) {
    shot.left -= dt;
    if (shot.kind != Kind::Cannon || shot.left > 0) return;
    for (Enemy& foe : foes) {
      const float away = distance(foe.at, shot.goal);
      if (foe.health > 0 && foe.kind != Foe::Flyer && away < 1.05f) wound(foe, shot.damage * (away < 0.5f ? 1 : 0.6f), false);
    }
    particles.burst(random(), onMap(shot.goal), paint::orange, 9, 90, 0.35f);
  }

  void wound(Enemy& foe, float damage, bool pierces) {
    foe.health -= std::max(damage * 0.2f, damage - (pierces ? 0 : static_cast<float>(foeTypes[static_cast<int>(foe.kind)].armour)));
    if (foe.health > 0) return;
    const FoeType& type = foeTypes[static_cast<int>(foe.kind)];
    gold += type.reward;
    addScore(type.reward);
    particles.burst(random(), onMap(foe.at), type.color, 10, 80, 0.4f);
    audio().play({Wave::Noise, 1800, 500, 0.06f, 0.2f});
  }

  // ---- The player ----

  void describeButtons() {
    bar.clear();
    constexpr float y = 432, tall = 42;
    if (selectedX >= 0) {
      const int index = towerAt(selectedX, selectedY);
      if (index >= 0) {
        const Tower& tower = towers[static_cast<size_t>(index)];
        const int cost = costOf(tower.kind, tower.level + 1);
        bar.add({{28, y, 132, tall}, tower.level < 3 ? "Improve " + std::to_string(cost) : "Best", paint::green, UpgradeTower, tower.level < 3 && gold >= cost});
        bar.add({{164, y, 118, tall}, "Sell " + std::to_string(worthOf(tower)), paint::amber, SellTower});
        bar.add({{286, y, 96, tall}, "Close", paint::fog, Close});
      } else {
        for (int kind = 0; kind < 5; ++kind) {
          const TowerType& type = towerTypes[kind];
          bar.add({{26 + 72 * static_cast<float>(kind), y, 70, tall}, std::to_string(type.cost), type.color, BuildFirst + kind, gold >= type.cost, type.icon});
        }
      }
      return;
    }
    const bool canCall = !isFighting || (arrivals.empty() && foes.size() <= 6);
    bar.add({{28, y, 236, tall}, isFighting ? "Next wave early" : "Start wave " + std::to_string(wave + 1), paint::green, NextWave, canCall});
    bar.add({{268, y, 114, tall}, speed.label(), paint::amber, ChangeSpeed, true, speed.icon()});
  }

  static int worthOf(const Tower& tower) {
    int spent = 0;
    for (int level = 1; level <= tower.level; ++level) spent += costOf(tower.kind, level);
    return spent * 7 / 10;
  }

  void handleTouch() {
    const GameTouch& finger = touch();
    const int command = bar.update(finger);
    if (command != 0) {
      if (command > 0) act(command);
      return;
    }
    if (!finger.tapped) return;
    const Vec2 at = (finger.start - corner) / tile;
    const int x = static_cast<int>(std::floor(at.x)), y = static_cast<int>(std::floor(at.y));
    const bool isPlace = canBuildAt(x, y) || towerAt(x, y) >= 0;
    if (!isPlace || (x == selectedX && y == selectedY)) {
      selectedX = selectedY = -1;
    } else {
      selectedX = x;
      selectedY = y;
    }
  }

  void act(int command) {
    audio().play(sounds::tick);
    const int index = selectedX >= 0 ? towerAt(selectedX, selectedY) : -1;
    if (command == NextWave) startWave();
    if (command == ChangeSpeed) speed.next();
    if (command == Close) selectedX = selectedY = -1;
    if (command == UpgradeTower && index >= 0) {
      Tower& tower = towers[static_cast<size_t>(index)];
      gold -= costOf(tower.kind, tower.level + 1);
      ++tower.level;
      audio().play(sounds::powerUp);
    }
    if (command == SellTower && index >= 0) {
      gold += worthOf(towers[static_cast<size_t>(index)]);
      towers.removeIf([this](const Tower& tower) { return tower.x == selectedX && tower.y == selectedY; });
      selectedX = selectedY = -1;
    }
    if (command >= BuildFirst) build(static_cast<Kind>(command - BuildFirst), selectedX, selectedY);
  }

  bool build(Kind kind, int x, int y) {
    const int cost = costOf(kind, 1);
    if (!canBuildAt(x, y) || gold < cost || towers.isFull()) return false;
    gold -= cost;
    towers.add({x, y, kind, 1});
    audio().play(sounds::bounce);
    return true;
  }

  void say(std::string text) {
    message = std::move(text);
    messageLeft = 2.4f;
  }

  // ---- Drawing ----

  static Vec2 onMap(Vec2 at) { return at * tile + corner; }

  void drawMap(Painter& painter) const {
    for (int y = 0; y < map.height(); ++y) {
      for (int x = 0; x < map.width(); ++x) {
        const int px = static_cast<int>(corner.x) + x * tile, py = static_cast<int>(corner.y) + y * tile;
        const char kind = map.at(x, y);
        const bool isWay = kind == '#' || kind == 'S' || kind == 'E';
        painter.fillBox(px, py, tile, tile, isWay ? rgb(0xA98B5C) : kind == '~' ? rgb(0x2A6A98) : (x + y) % 2 ? rgb(0x3E7D45) : rgb(0x3A7641));
        if (isWay && (x * 5 + y * 3) % 4 == 0) painter.fillBox(px + 8, py + 19, 8, 3, rgb(0x93774C));
        if (kind == '~') painter.fillBox(px + 6 + (x * 7 + y * 5) % 12, py + 14 + static_cast<int>(3 * std::sin(clock * 2 + static_cast<float>(x))), 12, 2, rgb(0x5FA6D0));
        if (kind == 'r') painter.fillCircle(px + 17.0f, py + 19.0f, 12, rgb(0x6E7378)), painter.fillCircle(px + 13.0f, py + 15.0f, 7, rgb(0x8C9298));
        if (kind == 't') painter.fillCircle(px + 17.0f, py + 17.0f, 13, rgb(0x1F5A3A)), painter.fillCircle(px + 13.0f, py + 13.0f, 8, rgb(0x2F7D4C));
        if (kind == 'S') painter.fillCircle(px + 17.0f, py + 17.0f, 13, rgb(0x2A1238)), painter.drawCircle(px + 17.0f, py + 17.0f, 13 + std::sin(clock * 4), paint::violet, 2);
        if (kind == 'E') {
          painter.fillBox(px + 3, py + 8, 28, 24, rgb(0x59636D));
          for (int tower = 0; tower < 3; ++tower) painter.fillBox(px + 3 + tower * 11, py + 3, 6, 6, rgb(0x59636D));
          painter.fillBox(px + 11, py + 16, 12, 16, rgb(0x5B3A1E));
        }
      }
    }
  }

  void drawTower(Painter& painter, const Tower& tower) const {
    const TowerType& type = towerTypes[static_cast<int>(tower.kind)];
    const Vec2 at = onMap(tower.at());
    painter.fillCircle(at.x, at.y + 2, 14, rgb(0x20262C));
    painter.fillCircle(at.x, at.y, 13, rgb(0x5A6570));
    const Vec2 way = Vec2::fromAngle(tower.aim), side = way.perpendicular();
    switch (tower.kind) {
      case Kind::Frost:
        painter.fillCircle(at.x, at.y, 7 + tower.flash * 2, type.color);
        if (tower.flash > 0) painter.drawCircle(at.x, at.y, rangeOf(tower) * tile * (1 - tower.flash * 0.6f), mixColors(type.color, paint::white, 12), 1);
        break;
      case Kind::Spark:
        painter.fillCircle(at.x, at.y, 6, type.color);
        painter.drawCircle(at.x, at.y, 9, mixColors(type.color, paint::white, static_cast<int>(tower.flash * 28)), 2);
        break;
      case Kind::Ballista:
        painter.line(at - way * 8, at + way * 13, type.color, 3);
        painter.line(at + side * 10 + way * 3, at - side * 10 + way * 3, type.color, 3);
        break;
      default:
        painter.line(at, at + way * (13 - tower.flash * 3), type.color, tower.kind == Kind::Cannon ? 9 : 5);
        painter.fillCircle(at.x, at.y, tower.kind == Kind::Cannon ? 8 : 6, type.color);
        break;
    }
    for (int dot = 0; dot < tower.level; ++dot) painter.fillBox(static_cast<int>(at.x) - 9 + dot * 7, static_cast<int>(at.y) + 11, 5, 3, paint::yellow);
  }

  void drawSelection(Painter& painter) const {
    const Vec2 at = onMap({static_cast<float>(selectedX) + 0.5f, static_cast<float>(selectedY) + 0.5f});
    const int index = towerAt(selectedX, selectedY);
    painter.drawBox(static_cast<int>(at.x) - 17, static_cast<int>(at.y) - 17, 34, 34, paint::white, 2);
    if (index >= 0) painter.drawCircle(at.x, at.y, rangeOf(towers[static_cast<size_t>(index)]) * tile, paint::white, 1);
  }

  void drawFoe(Painter& painter, const Enemy& foe) const {
    if (foe.health <= 0) return;
    const FoeType& type = foeTypes[static_cast<int>(foe.kind)];
    Vec2 at = onMap(foe.at);
    const float bob = std::sin(clock * 9 + foe.aside * 30);
    if (foe.kind == Foe::Flyer) {
      painter.fillCircle(at.x + 5, at.y + 9, 5, rgb(0x274A2B));
      at.y -= 7;
      painter.fillTriangle({at.x, at.y}, {at.x - 14, at.y - 5 * bob}, {at.x - 5, at.y + 6}, type.color);
      painter.fillTriangle({at.x, at.y}, {at.x + 14, at.y - 5 * bob}, {at.x + 5, at.y + 6}, type.color);
    }
    painter.fillCircle(at.x, at.y + 1, type.radius + 1, paint::night);
    painter.fillCircle(at.x, at.y + bob, type.radius, foe.slowed > 0 ? mixColors(type.color, paint::blue, 16) : type.color);
    painter.fillCircle(at.x - type.radius * 0.35f, at.y - 2 + bob, 2, paint::white);
    painter.fillCircle(at.x + type.radius * 0.35f, at.y - 2 + bob, 2, paint::white);
    if (foe.kind == Foe::Healer) painter.fillBox(static_cast<int>(at.x) - 1, static_cast<int>(at.y) + 1, 3, 7, paint::white), painter.fillBox(static_cast<int>(at.x) - 3, static_cast<int>(at.y) + 3, 7, 3, paint::white);
    if (foe.kind == Foe::Brute || foe.kind == Foe::Boss) painter.drawCircle(at.x, at.y + bob, type.radius, paint::steel, 3);
    if (foe.health < foe.full) {
      const int wide = foe.kind == Foe::Boss ? 34 : 20;
      painter.fillBox(static_cast<int>(at.x) - wide / 2, static_cast<int>(at.y - type.radius) - 6, wide, 3, paint::night);
      painter.fillBox(static_cast<int>(at.x) - wide / 2, static_cast<int>(at.y - type.radius) - 6, static_cast<int>(static_cast<float>(wide) * foe.health / foe.full), 3, paint::green);
    }
  }

  void drawShot(Painter& painter, const Shot& shot) const {
    const Vec2 from = onMap(shot.at), to = onMap(shot.goal);
    if (shot.kind == Kind::Cannon) {
      const float share = 1 - shot.left / 0.32f;
      const Vec2 at = mix(from, to, share) - Vec2{0, 26 * share * (1 - share) * 2};
      painter.fillCircle(at.x, at.y, 4, paint::night);
      return;
    }
    if (shot.kind != Kind::Spark) return painter.line(from, to, towerTypes[static_cast<int>(shot.kind)].color, shot.kind == Kind::Ballista ? 3 : 1);
    const Vec2 side = (to - from).normalized().perpendicular();
    Vec2 before = from;
    for (int piece = 1; piece <= 4; ++piece) {
      const Vec2 next = mix(from, to, static_cast<float>(piece) / 4) + side * (piece < 4 ? 5 * std::sin(clock * 90 + static_cast<float>(piece) * 2.4f) : 0);
      painter.line(before, next, paint::white, 2);
      before = next;
    }
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, std::to_string(gold) + " gold", std::to_string(lives) + " lives", paint::white);
    std::string line = messageLeft > 0 ? message : maps[static_cast<size_t>(mapIndex)].name + ", wave " + std::to_string(wave);
    uint16_t color = messageLeft > 0 ? paint::yellow : paint::fog;
    const int index = selectedX >= 0 ? towerAt(selectedX, selectedY) : -1;
    if (index >= 0) {
      const Tower& tower = towers[static_cast<size_t>(index)];
      line = std::string(towerTypes[static_cast<int>(tower.kind)].name) + ": " + towerTypes[static_cast<int>(tower.kind)].effect;
      color = towerTypes[static_cast<int>(tower.kind)].color;
    } else if (selectedX >= 0) {
      const int shown = static_cast<int>(clock / 2) % 5;  // Introduces one after the other.
      line = std::string(towerTypes[shown].name) + ": " + towerTypes[shown].effect;
      color = towerTypes[shown].color;
    }
    painter.text(width() / 2, 403, line, fonts::caption, color, Align::Center);
    bar.draw(painter);
  }

  std::vector<MapText> maps;
  TileMap map;
  std::vector<std::vector<Vec2>> routes;
  std::vector<Arrival> arrivals;  // The next one is the last.
  Pool<Tower, 80> towers;
  Pool<Enemy, 90> foes;
  Pool<Shot, 60> shots;
  Particles particles;
  CommandBar bar;
  SimulationSpeed speed;
  int mapIndex = 0, wave = 0, gold = 0, lives = 0, selectedX = -1, selectedY = -1;
  int goldBefore = 0, livesBefore = 0, scoreBefore = 0;
  float clock = 0, waveClock = 0, messageLeft = 0;
  bool isFighting = false;
  std::string message;
};

const GameRegistration registration({"gate", "Last Gate", icons::tower, GameCategory::Strategy, 30, "Build towers along the road and hold the gate against wave after wave.",
                                     "Tap a free place and choose a tower: Bolt is quick, Cannon hits groups, Frost slows, Spark jumps from one to the next, and Ballista reaches far and pierces armour. Tap a tower to improve "
                                     "or sell it. Start each wave yourself; calling the next one early saves time. Flyers go straight to the gate, healers mend the others, and every tenth wave brings a "
                                     "boss. The game is saved between waves.",
                                     ScoreKind::Points, {}, false, true,
                                     {{"map", "Map", {"Green Valley", "Two Roads", "The Spiral", "Marshland"}}, {"skill", "Difficulty", {"Easy", "Normal", "Hard"}, 1}, {"length", "Length", {"20 waves", "40 waves", "Endless"}}},
                                     [] { return std::make_unique<GateGame>(); }, "map"});

}  // namespace

}  // namespace cyborg
