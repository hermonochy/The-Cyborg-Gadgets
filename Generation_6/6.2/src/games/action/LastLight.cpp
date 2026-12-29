#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float worldSize = 1600, tileSize = 80, nightSeconds = 75, dawnSeconds = 22;

enum class Beast : uint8_t { Shambler, Bat, Spitter, Hulk };
struct BeastInfo {
  float health, speed, radius, damage;
  int scrap;
  uint16_t color;
};
constexpr BeastInfo beasts[] = {{6, 40, 12, 9, 1, rgb(0x6FA36B)}, {3, 92, 9, 6, 1, paint::violet}, {8, 34, 13, 8, 2, paint::orange}, {45, 28, 24, 22, 6, rgb(0xB04A5A)}};

struct Upgrade {
  const char* name;
  const char* effect;
  int limit;
};
enum UpgradeId { Damage, Rate, Range, Pierce, Boots, Vigour, Regrowth, Magnet, Orbit, Lamp, upgradeCount };
constexpr Upgrade upgrades[upgradeCount] = {{"Heavier bolts", "+35% damage", 8},  {"Quick hands", "+20% fire rate", 8}, {"Long barrel", "+20% range", 4},  {"Sharp bolts", "go through one more", 4},
                                            {"Light boots", "+12% speed", 5},     {"Vigour", "+25 health", 6},          {"Regrowth", "+0.6 health a second", 5}, {"Magnet", "+40% reach", 4},
                                            {"Guardian blade", "one more blade", 4}, {"Bright lamp", "burns what comes close", 5}};

// Hold out through the nights. Trees and rocks give wood and stone for barricades and turrets; fallen beasts leave
// scrap that pays for upgrades.
class LastLightGame : public Game {
 public:
  void start() override {
    world.seed(random().next());
    hero = {worldSize / 2, worldSize / 2};
    health = 100;
    elapsed = 0;
    night = 0;
    isNight = false;
    phaseLeft = 18;
    wood = 0;
    stone = 0;
    scrap = 0;
    nextUpgradeAt = 12;
    kills = 0;
    std::fill(std::begin(levels), std::end(levels), 0);
    choosing = false;
    foes.clear();
    bolts.clear();
    spit.clear();
    drops.clear();
    buildings.clear();
    particles.clear();
    nodes.clear();
    const GameRandom layout = world;
    for (int index = 0; index < 70; ++index) {
      const Vec2 at = {world.between(60, worldSize - 60), world.between(60, worldSize - 60)};
      if (distance(at, hero) > 110) nodes.add({at, world.chance(0.6f) ? 't' : 'r', 4, 0});
    }
    (void)layout;
    audio().startTune(tunes::drift);
  }

  void update(float dt) override {
    if (choosing) return chooseUpgrade();
    clock += dt;
    elapsed += dt;
    setScore(static_cast<int>(elapsed) + kills * 2 + night * 50);
    particles.update(dt);
    hurtLeft = std::max(0.0f, hurtLeft - dt);
    health = std::min(maximumHealth(), health + 0.6f * static_cast<float>(levels[Regrowth]) * dt);
    changePhase(dt);
    walk(dt);
    shoot(dt);
    moveBolts(dt);
    moveFoes(dt);
    runBuildings(dt);
    collect(dt);
    foes.removeIf([](const Foe& foe) { return foe.health <= 0; });
    if (scrap >= nextUpgradeAt) offerUpgrades();
  }

  void draw(Painter& painter) override {
    const Vec2 view = {std::clamp(hero.x - width() / 2.0f, 0.0f, worldSize - width()), std::clamp(hero.y - height() / 2.0f, 0.0f, worldSize - height())};
    drawGround(painter, view);
    for (const Node& node : nodes) drawNode(painter, node, node.at - view);
    for (const Building& building : buildings) drawBuilding(painter, building, building.at - view);
    for (const Drop& drop : drops) painter.fillCircle(drop.at.x - view.x, drop.at.y - view.y, 4, drop.isBig ? paint::amber : paint::cyan);
    for (const Foe& foe : foes) drawFoe(painter, foe, foe.at - view);
    for (const Bolt& bolt : bolts) painter.line(bolt.at - view, bolt.at - view - bolt.way.normalized() * 10, paint::yellow, 3);
    for (const Bolt& drop : spit) painter.fillCircle(drop.at.x - view.x, drop.at.y - view.y, 5, paint::green);
    const Vec2 at = hero - view;
    for (int blade = 0; blade < levels[Orbit]; ++blade) {
      const Vec2 tip = at + bladeOffset(blade);
      painter.fillTriangle(tip + Vec2{-7, -7}, tip + Vec2{7, -3}, tip + Vec2{0, 8}, paint::white);
    }
    if (hurtLeft <= 0 || std::fmod(hurtLeft, 0.14f) > 0.06f) {
      painter.fillCircle(at.x, at.y, 12, paint::blue);
      painter.fillCircle(at.x, at.y - 3, 7, paint::sand);
      painter.line(at, at + Vec2::fromAngle(aim, 19), paint::fog, 4);
    }
    particles.draw(painter, view);
    if (darkness() > 0) darken(painter, at);
    stick.draw(painter, paint::steel);
    drawPanel(painter);
    if (choosing) drawChoice(painter);
  }

  std::string statusLine() const override { return "Night " + std::to_string(night) + ", " + std::to_string(kills) + " beasts"; }

  void save(JsonObject target) const override {
    target["time"] = elapsed;
    target["night"] = night;
    target["isNight"] = isNight;
    target["left"] = phaseLeft;
    target["health"] = health;
    target["x"] = hero.x;
    target["y"] = hero.y;
    target["wood"] = wood;
    target["stone"] = stone;
    target["scrap"] = scrap;
    target["next"] = nextUpgradeAt;
    target["kills"] = kills;
    for (const int level : levels) target["levels"].add(level);
    for (const Node& node : nodes) {
      const JsonArray item = target["nodes"].add<JsonArray>();
      item.add(static_cast<int>(node.at.x)), item.add(static_cast<int>(node.at.y)), item.add(node.kind == 't'), item.add(node.left);
    }
    for (const Building& building : buildings) {
      const JsonArray item = target["buildings"].add<JsonArray>();
      item.add(static_cast<int>(building.at.x)), item.add(static_cast<int>(building.at.y)), item.add(building.isTurret), item.add(static_cast<int>(building.health));
    }
  }

  bool load(JsonObjectConst saved) override {
    if (!saved["levels"].is<JsonArrayConst>() || !saved["nodes"].is<JsonArrayConst>()) return false;
    elapsed = std::max(0.0f, saved["time"] | 0.0f);
    night = std::clamp(saved["night"] | 0, 0, 1000);
    isNight = saved["isNight"] | false;
    phaseLeft = std::clamp(saved["left"] | 10.0f, 0.0f, nightSeconds);
    hero = {std::clamp(saved["x"] | 800.0f, 20.0f, worldSize - 20), std::clamp(saved["y"] | 800.0f, 20.0f, worldSize - 20)};
    wood = std::max(0, saved["wood"] | 0);
    stone = std::max(0, saved["stone"] | 0);
    scrap = std::max(0, saved["scrap"] | 0);
    nextUpgradeAt = std::max(12, saved["next"] | 12);
    kills = std::max(0, saved["kills"] | 0);
    for (int index = 0; index < upgradeCount; ++index) levels[index] = std::clamp(saved["levels"][index] | 0, 0, upgrades[index].limit);
    health = std::clamp(saved["health"] | 100.0f, 1.0f, maximumHealth());
    nodes.clear();
    for (const JsonArrayConst item : saved["nodes"].as<JsonArrayConst>()) nodes.add({{item[0] | 0.0f, item[1] | 0.0f}, (item[2] | true) ? 't' : 'r', std::clamp(item[3] | 1, 1, 4), 0});
    buildings.clear();
    for (const JsonArrayConst item : saved["buildings"].as<JsonArrayConst>()) buildings.add({{item[0] | 0.0f, item[1] | 0.0f}, item[2] | false, item[3] | 50.0f, 0, 0});
    setScore(static_cast<int>(elapsed) + kills * 2 + night * 50);
    return true;
  }

 private:
  struct Foe {
    Vec2 at, way;
    Beast kind = Beast::Shambler;
    float health = 1, think = 0, flash = 0, reload = 1, burn = 0;
  };
  struct Bolt {
    Vec2 at, way;
    float left = 0, damage = 0;
    int pierces = 0;
    uint16_t lastHit = 0xFFFF;
  };
  struct Node {
    Vec2 at;
    char kind = 't';
    int left = 4;
    float shake = 0;
  };
  struct Building {
    Vec2 at;
    bool isTurret = false;
    float health = 100, reload = 0, aim = 0;
  };
  struct Drop {
    Vec2 at;
    bool isBig = false;
  };

  float maximumHealth() const { return 100 + 25 * static_cast<float>(levels[Vigour]); }
  float darkness() const {
    if (isNight) return std::min(1.0f, (nightSeconds - phaseLeft) / 4);
    return night > 0 ? std::max(0.0f, 1 - (dawnSeconds - phaseLeft) / 3) : std::max(0.0f, 1 - phaseLeft / 6) * 0.6f;
  }
  Vec2 bladeOffset(int blade) const { return Vec2::fromAngle(clock * 2.8f + static_cast<float>(blade) * 2 * pi / static_cast<float>(levels[Orbit]), 52); }

  void changePhase(float dt) {
    phaseLeft -= dt;
    if (isNight && (spawnIn -= dt) <= 0) {
      spawnIn = std::max(0.16f, 1.15f * std::pow(0.88f, static_cast<float>(night))) * (phaseLeft < nightSeconds * 0.4f ? 0.7f : 1);
      spawn();
    }
    if (phaseLeft > 0) return;
    isNight = !isNight;
    if (isNight) {
      ++night;
      phaseLeft = nightSeconds;
      spawnIn = 1;
      audio().startTune(tunes::chase);
    } else {
      phaseLeft = dawnSeconds;
      audio().startTune(tunes::drift);
      audio().play(sounds::win);
      health = std::min(maximumHealth(), health + 25);
      for (Foe& foe : foes) foe.burn = 1;  // Daylight is not good for them.
      for (int index = 0; index < 8; ++index) nodes.add({{random().between(60, worldSize - 60), random().between(60, worldSize - 60)}, random().chance(0.6f) ? 't' : 'r', 4, 0});
    }
  }

  void spawn() {
    if (foes.isFull()) return;
    const int dice = random().below(std::min(100, 45 + night * 11));
    const Beast kind = dice < 50 ? Beast::Shambler : dice < 74 ? Beast::Bat : dice < 91 ? Beast::Spitter : Beast::Hulk;
    const Vec2 at = hero + Vec2::fromAngle(random().between(-pi, pi), 330);
    const float strength = 1 + 0.16f * static_cast<float>(night - 1);
    foes.add({{std::clamp(at.x, 10.0f, worldSize - 10), std::clamp(at.y, 10.0f, worldSize - 10)}, {}, kind, beasts[static_cast<int>(kind)].health * strength, 0, 0, 2, 0});
  }

  void walk(float dt) {
    // A tap on the lower corners builds, everything else is the joystick.
    if (touch().tapped) {
      if (touch().start.y > 400 && touch().start.x < 170 && wood >= 6) return build(false);
      if (touch().start.y > 400 && touch().start.x > 240 && wood >= 4 && stone >= 8) return build(true);
    }
    stick.update(touch(), {0, 0, static_cast<float>(width()), static_cast<float>(height())});
    Vec2 way = stick.value();
    if (option("control") == 1) way = Vec2{tilt().steer(), -tilt().pull()}.limited(1);
    if (way.length() > 0.2f) heading = way.normalized();
    hero += way * (118 * (1 + 0.12f * static_cast<float>(levels[Boots])) * dt);
    hero = {std::clamp(hero.x, 14.0f, worldSize - 14), std::clamp(hero.y, 14.0f, worldSize - 14)};
    for (Node& node : nodes) {
      node.shake = std::max(0.0f, node.shake - dt);
      const Vec2 apart = hero - node.at;
      const float gap = apart.length();
      if (gap < 28 && gap > 0.01f) hero = node.at + apart / gap * 28;
      // Standing next to a tree or rock harvests it.
      if (gap < 38 && node.shake <= 0) {
        node.shake = 0.42f;
        --node.left;
        node.kind == 't' ? ++wood : ++stone;
        audio().play({Wave::Noise, node.kind == 't' ? 900.0f : 2600.0f, 400, 0.07f, 0.35f});
        particles.burst(random(), node.at, node.kind == 't' ? paint::brown : paint::fog, 5, 90, 0.3f);
      }
    }
    nodes.removeIf([](const Node& node) { return node.left <= 0; });
    for (const Building& building : buildings) {
      const Vec2 apart = hero - building.at;
      const float gap = apart.length();
      if (gap < 26 && gap > 0.01f) hero = building.at + apart / gap * 26;
    }
  }

  void build(bool isTurret) {
    if (buildings.isFull()) return;
    wood -= isTurret ? 4 : 6;
    stone -= isTurret ? 8 : 0;
    buildings.add({hero + heading * 38, isTurret, isTurret ? 90.0f : 150.0f, 0, 0});
    audio().play({Wave::Square, 220, 330, 0.12f, 0.4f});
  }

  size_t nearestFoe(Vec2 from, float reach) const {
    size_t found = foes.size();
    for (size_t index = 0; index < foes.size(); ++index) {
      const float away = distance(foes[index].at, from);
      if (foes[index].health > 0 && away < reach) reach = away, found = index;
    }
    return found;
  }

  void shoot(float dt) {
    const size_t target = nearestFoe(hero, 190 * (1 + 0.2f * static_cast<float>(levels[Range])));
    if (target == foes.size()) {
      aim = heading.angle();
      return;
    }
    aim = (foes[target].at - hero).angle();
    if ((reload -= dt) > 0) return;
    reload = 0.55f / (1 + 0.2f * static_cast<float>(levels[Rate]));
    fire(hero, aim, 3 * (1 + 0.35f * static_cast<float>(levels[Damage])), levels[Pierce]);
    audio().play({Wave::Triangle, 700, 300, 0.07f, 0.25f});
  }

  void fire(Vec2 from, float angle, float damage, int pierces) { bolts.add({from + Vec2::fromAngle(angle, 16), Vec2::fromAngle(angle, 420), 0.6f + 0.1f * static_cast<float>(levels[Range]), damage, pierces, 0xFFFF}); }

  void hit(Foe& foe, float damage) {
    if (foe.health <= 0) return;
    foe.health -= damage;
    foe.flash = 0.07f;
    if (foe.health > 0) return;
    const BeastInfo& info = beasts[static_cast<int>(foe.kind)];
    ++kills;
    particles.burst(random(), foe.at, info.color, 9, 120);
    audio().play({Wave::Noise, 1400, 300, 0.09f, 0.3f});
    if (info.scrap >= 5) drops.add({foe.at, true});
    for (int piece = 0; piece < std::min(info.scrap, 2) && info.scrap < 5; ++piece) drops.add({foe.at + Vec2{random().between(-8, 8), random().between(-8, 8)}, false});
  }

  void moveBolts(float dt) {
    grid.clear();
    for (size_t index = 0; index < foes.size(); ++index) grid.add(foes[index].at, static_cast<uint16_t>(index));
    for (Bolt& bolt : bolts) {
      bolt.at += bolt.way * dt;
      bolt.left -= dt;
      grid.nearby(bolt.at, 26, [&](uint16_t index) {
        Foe& foe = foes[index];
        if (bolt.left <= 0 || foe.health <= 0 || index == bolt.lastHit || !circlesTouch(bolt.at, 4, foe.at, beasts[static_cast<int>(foe.kind)].radius)) return;
        hit(foe, bolt.damage);
        bolt.lastHit = index;
        if (--bolt.pierces < 0) bolt.left = 0;
      });
    }
    bolts.removeIf([](const Bolt& bolt) { return bolt.left <= 0; });
    for (Bolt& drop : spit) {
      drop.at += drop.way * dt;
      drop.left -= dt;
      if (circlesTouch(drop.at, 5, hero, 11)) drop.left = 0, hurt(8);
    }
    spit.removeIf([](const Bolt& drop) { return drop.left <= 0; });
  }

  void moveFoes(float dt) {
    for (size_t index = 0; index < foes.size(); ++index) {
      Foe& foe = foes[index];
      const BeastInfo& info = beasts[static_cast<int>(foe.kind)];
      foe.flash = std::max(0.0f, foe.flash - dt);
      if (foe.burn > 0) hit(foe, 5 * dt);
      const Vec2 toHero = hero - foe.at;
      const float away = toHero.length();
      Vec2 way = toHero.normalized() * info.speed;
      if (foe.kind == Beast::Bat) way = way.rotated(std::sin(clock * 4 + static_cast<float>(index)) * 0.9f);
      if (foe.kind == Beast::Spitter && away < 150) {
        way = way * -0.4f;
        if ((foe.reload -= dt) <= 0) {
          foe.reload = 2.2f;
          spit.add({foe.at, toHero.normalized() * 150, 1.8f, 0, 0, 0});
        }
      }
      grid.nearby(foe.at, 26, [&](uint16_t other) {
        if (other == index || foes[other].health <= 0) return;
        const Vec2 apart = foe.at - foes[other].at;
        const float gap = apart.length(), wanted = info.radius + beasts[static_cast<int>(foes[other].kind)].radius;
        if (gap < wanted && gap > 0.01f) way += apart * ((wanted - gap) / gap * 5);
      });
      foe.at += way * dt;
      for (Building& building : buildings) {
        const Vec2 apart = foe.at - building.at;
        const float gap = apart.length(), wanted = info.radius + 15;
        if (gap >= wanted || gap < 0.01f) continue;
        foe.at = building.at + apart / gap * wanted;
        building.health -= info.damage * dt;
      }
      for (int blade = 0; blade < levels[Orbit]; ++blade) {
        if (circlesTouch(hero + bladeOffset(blade), 9, foe.at, info.radius)) hit(foe, 14 * dt * (1 + 0.35f * static_cast<float>(levels[Damage])));
      }
      if (levels[Lamp] > 0 && away < 55 + 12 * static_cast<float>(levels[Lamp])) hit(foe, 2.2f * static_cast<float>(levels[Lamp]) * dt);
      if (foe.health > 0 && circlesTouch(foe.at, info.radius, hero, 10)) hurt(info.damage);
    }
  }

  void runBuildings(float dt) {
    for (Building& building : buildings) {
      if (!building.isTurret) continue;
      const size_t target = nearestFoe(building.at, 200);
      if (target == foes.size()) continue;
      building.aim = (foes[target].at - building.at).angle();
      if ((building.reload -= dt) > 0) continue;
      building.reload = 0.8f;
      fire(building.at, building.aim, 3 + 0.8f * static_cast<float>(night), 0);
    }
    buildings.removeIf([](const Building& building) { return building.health <= 0; });
  }

  void collect(float dt) {
    const float reach = 48 * (1 + 0.4f * static_cast<float>(levels[Magnet]));
    for (Drop& drop : drops) {
      const Vec2 way = hero - drop.at;
      const float away = way.length();
      if (away < reach) drop.at += way.normalized() * 260 * dt;
      if (away > 14) continue;
      scrap += drop.isBig ? 6 : 1;
      drop.at.x = -1000;
      audio().play({Wave::Square, 1200, 1500, 0.03f, 0.12f});
    }
    drops.removeIf([](const Drop& drop) { return drop.at.x < -500; });
  }

  void hurt(float damage) {
    if (hurtLeft > 0 || isOver()) return;
    health -= damage;
    hurtLeft = 0.6f;
    audio().play(sounds::hurt);
    if (health > 0) return;
    health = 0;
    audio().stopTune();
    const int seconds = static_cast<int>(elapsed);
    finish("You lasted " + std::to_string(seconds / 60) + " min " + std::to_string(seconds % 60) + " s");
  }

  // ---- Upgrades ----

  void offerUpgrades() {
    scrap -= nextUpgradeAt;
    nextUpgradeAt = static_cast<int>(static_cast<float>(nextUpgradeAt) * 1.22f) + 3;
    int found = 0;
    for (int tries = 0; tries < 200 && found < 3; ++tries) {
      const int candidate = random().below(upgradeCount);
      const bool isKnown = std::find(offered, offered + found, candidate) != offered + found;
      if (levels[candidate] < upgrades[candidate].limit && !isKnown) offered[found++] = candidate;
    }
    offerCount = found;
    choosing = found > 0;
    if (choosing) audio().play(sounds::powerUp);
  }

  Box choiceBox(int index) const { return {55, 150.0f + 82 * static_cast<float>(index), 300, 72}; }

  void chooseUpgrade() {
    if (!touch().tapped) return;
    for (int index = 0; index < offerCount; ++index) {
      if (!choiceBox(index).contains(touch().position)) continue;
      ++levels[offered[index]];
      if (offered[index] == Vigour) health += 25;
      choosing = false;
      audio().play(sounds::coin);
    }
  }

  void drawChoice(Painter& painter) const {
    painter.tintBox(0, 0, width(), height(), paint::black, 20);
    painter.text(width() / 2, 104, "Choose an upgrade", fonts::body, paint::white, Align::Center);
    for (int index = 0; index < offerCount; ++index) {
      const Box box = choiceBox(index);
      const Upgrade& upgrade = upgrades[offered[index]];
      painter.fillRounded(static_cast<int>(box.x), static_cast<int>(box.y), static_cast<int>(box.width), static_cast<int>(box.height), 16, paint::slate);
      painter.text(static_cast<int>(box.x) + 18, static_cast<int>(box.y) + 8, upgrade.name, fonts::body, paint::cyan);
      painter.text(static_cast<int>(box.x) + 18, static_cast<int>(box.y) + 40, upgrade.effect, fonts::caption, paint::fog);
      painter.text(static_cast<int>(box.x) + 284, static_cast<int>(box.y) + 8, std::to_string(levels[offered[index]]) + "/" + std::to_string(upgrade.limit), fonts::caption, paint::steel, Align::Right);
    }
  }

  // ---- Drawing ----

  void drawGround(Painter& painter, Vec2 view) const {
    painter.clear(rgb(0x1E3A24));
    const int firstX = static_cast<int>(view.x / tileSize), firstY = static_cast<int>(view.y / tileSize);
    for (int y = firstY; y <= firstY + 7; ++y) {
      for (int x = firstX; x <= firstX + 6; ++x) {
        const uint32_t dice = (static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u) >> 4;
        const int px = static_cast<int>(static_cast<float>(x) * tileSize - view.x) + static_cast<int>(dice % 50), py = static_cast<int>(static_cast<float>(y) * tileSize - view.y) + static_cast<int>(dice / 50 % 50);
        painter.fillBox(px, py, 3, 7, rgb(0x2F5636));
        painter.fillBox(px + 5, py + 2, 3, 6, rgb(0x2F5636));
        if (dice % 7 == 0) painter.fillCircle(static_cast<float>(px + 20), static_cast<float>(py + 14), 3, rgb(0xC9B458));
      }
    }
  }

  static void drawNode(Painter& painter, const Node& node, Vec2 at) {
    if (at.x < -40 || at.y < -60 || at.x > 450 || at.y > 540) return;
    if (node.shake > 0.3f) at.x += 3;
    if (node.kind == 't') {
      painter.fillBox(static_cast<int>(at.x) - 4, static_cast<int>(at.y) - 6, 8, 18, paint::brown);
      painter.fillTriangle(at + Vec2{0, -52}, at + Vec2{-24, 0}, at + Vec2{24, 0}, rgb(0x2C7A46));
      painter.fillTriangle(at + Vec2{0, -60}, at + Vec2{-17, -22}, at + Vec2{17, -22}, rgb(0x379458));
    } else {
      const Vec2 corners[] = {at + Vec2{-18, 9}, at + Vec2{-13, -9}, at + Vec2{3, -16}, at + Vec2{17, -4}, at + Vec2{16, 10}};
      painter.fillPolygon(corners, 5, paint::steel);
      painter.fillTriangle(at + Vec2{-13, -9}, at + Vec2{3, -16}, at + Vec2{2, 0}, paint::fog);
    }
  }

  static void drawBuilding(Painter& painter, const Building& building, Vec2 at) {
    if (building.isTurret) {
      painter.fillCircle(at.x, at.y, 15, paint::steel);
      painter.line(at, at + Vec2::fromAngle(building.aim, 22), paint::fog, 6);
      painter.fillCircle(at.x, at.y, 7, building.health > 40 ? paint::cyan : paint::red);
    } else {
      painter.fillRounded(static_cast<int>(at.x) - 15, static_cast<int>(at.y) - 15, 30, 30, 5, building.health > 60 ? paint::brown : rgb(0x5A3D28));
      painter.line(at + Vec2{-12, -12}, at + Vec2{12, 12}, paint::sand, 3);
      painter.line(at + Vec2{12, -12}, at + Vec2{-12, 12}, paint::sand, 3);
    }
  }

  void drawFoe(Painter& painter, const Foe& foe, Vec2 at) const {
    if (at.x < -40 || at.y < -40 || at.x > 450 || at.y > 540) return;
    const BeastInfo& info = beasts[static_cast<int>(foe.kind)];
    const uint16_t color = foe.flash > 0 ? paint::white : foe.burn > 0 ? paint::orange : info.color;
    if (foe.kind == Beast::Bat) {
      const float flap = 7 * std::sin(clock * 16 + foe.at.x);
      painter.fillTriangle(at, at + Vec2{-18, -flap}, at + Vec2{-5, 6}, color);
      painter.fillTriangle(at, at + Vec2{18, -flap}, at + Vec2{5, 6}, color);
    }
    painter.fillCircle(at.x, at.y, foe.kind == Beast::Bat ? 6 : info.radius, color);
    const Vec2 look = (hero - foe.at).normalized() * (info.radius * 0.4f);
    for (const float side : {-0.35f, 0.35f}) painter.fillCircle(at.x + look.x + side * info.radius, at.y + look.y, 2 + info.radius * 0.06f, foe.kind == Beast::Hulk ? paint::yellow : paint::red);
  }

  // Everything outside the lamp's light fades in blocks of eight pixels, which is quick and looks like dithering.
  void darken(Painter& painter, Vec2 light) const {
    constexpr int block = 8;
    const float reach = 150 + 14 * static_cast<float>(levels[Lamp]) + 4 * std::sin(clock * 5);
    const int deepest = static_cast<int>(26 * darkness());
    for (int y = 0; y < painter.height(); y += block) {
      for (int x = 0; x < painter.width(); x += block) {
        const float away = std::hypot(static_cast<float>(x + block / 2) - light.x, static_cast<float>(y + block / 2) - light.y);
        const int share = std::min(deepest, static_cast<int>((away - reach) * 0.24f) + ((x / block + y / block) & 1));
        if (share > 0) painter.tintBox(x, y, block, block, rgb(0x03060F), share);
      }
    }
  }

  void drawPanel(Painter& painter) const {
    painter.fillRounded(125, 40, 160, 10, 5, paint::slate);
    painter.fillRounded(125, 40, std::max(10, static_cast<int>(160 * health / maximumHealth())), 10, 5, health > 35 ? paint::green : paint::red);
    painter.fillBox(135, 54, static_cast<int>(140 * std::min(1.0f, static_cast<float>(scrap) / static_cast<float>(nextUpgradeAt))), 4, paint::cyan);
    const std::string phase = isNight ? "Night " + std::to_string(night) : night == 0 ? "Dusk" : "Dawn";
    drawHud(painter, phase, std::to_string(static_cast<int>(phaseLeft)) + " s", isNight ? paint::violet : paint::amber);
    painter.text(100, 420, "Wall", fonts::caption, wood >= 6 ? paint::white : paint::steel, Align::Center);
    painter.text(100, 442, std::to_string(wood) + "/6 w", fonts::caption, wood >= 6 ? paint::green : paint::steel, Align::Center);
    const bool canTurret = wood >= 4 && stone >= 8;
    painter.text(308, 420, "Turret", fonts::caption, canTurret ? paint::white : paint::steel, Align::Center);
    painter.text(308, 442, std::to_string(stone) + "/8 s", fonts::caption, canTurret ? paint::green : paint::steel, Align::Center);
  }

  GameRandom world;
  SpatialGrid grid{worldSize, worldSize, 64};
  VirtualStick stick{46};
  Vec2 hero, heading{1, 0};
  float health = 100, elapsed = 0, phaseLeft = 0, spawnIn = 0, aim = 0, reload = 0, hurtLeft = 0, clock = 0;
  int night = 0, wood = 0, stone = 0, scrap = 0, nextUpgradeAt = 12, kills = 0, levels[upgradeCount] = {}, offered[3] = {}, offerCount = 0;
  bool isNight = false, choosing = false;
  Pool<Foe, 120> foes;
  Pool<Bolt, 80> bolts;
  Pool<Bolt, 24> spit;
  Pool<Node, 110> nodes;
  Pool<Building, 24> buildings;
  Pool<Drop, 120> drops;
  Particles particles;
};

const GameRegistration registration({"lastlight", "Last Light", icons::flame, GameCategory::Action, 30,
                                     "Gather, build and hold out in a dark forest. Each night brings more of them.",
                                     "Drag to walk; you shoot by yourself. Stand next to trees and rocks to gather wood and stone. Tap Wall or Turret at the bottom to build in front of "
                                     "you. Beasts leave scrap, and enough of it lets you choose an upgrade. A night lasts 75 seconds; use the short dawn to gather and repair.",
                                     ScoreKind::Points, {}, true, true, {{"control", "Walking", {"Drag", "Tilt"}}}, [] { return std::make_unique<LastLightGame>(); }});

}  // namespace

}  // namespace cyborg
