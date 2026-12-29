#include <deque>

#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int tile = 34, mapWidth = 44, mapHeight = 44, lastDepth = 12;

enum class Monster : uint8_t { Rat, Skeleton, Archer, Slime, Wraith, Warden };
struct MonsterInfo {
  const char* name;
  int health, damage, experience, firstDepth;
  float speed, radius, reach;
  uint16_t color;
};
constexpr MonsterInfo monsters[] = {{"rat", 6, 3, 4, 1, 92, 9, 20, rgb(0x9C7B5B)},      {"skeleton", 14, 6, 9, 1, 58, 12, 26, paint::white},
                                    {"archer", 11, 5, 11, 3, 50, 12, 190, paint::sand},  {"slime", 24, 7, 12, 4, 40, 15, 24, paint::green},
                                    {"wraith", 20, 9, 18, 6, 74, 12, 24, paint::violet}, {"warden", 90, 15, 80, 1, 48, 20, 32, paint::red}};

enum class Slot : uint8_t { Weapon, Armour, Ring };
struct Gear {
  int power = 0;    // Zero means none.
  int quality = 0;  // 0 plain, 1 fine, 2 rare
};
const char* const qualityNames[] = {"Plain", "Fine", "Rare"};
constexpr uint16_t qualityColors[] = {paint::fog, paint::cyan, paint::amber};

class DungeonGame : public Game {
 public:
  void start() override {
    level = 1;
    experience = 0;
    strength = 5;
    vitality = 5;
    agility = 5;
    unspent = 0;
    gold = 0;
    potions = 2;
    weapon = {3, 0};
    armour = {1, 0};
    ring = {0, 0};
    depth = 1;
    seed = random().next();
    health = maximumHealth();
    log = "";
    audio().startTune(tunes::march);
    makeSprites();
    enterFloor();
  }

  void update(float dt) override {
    if (isLevelling) return chooseAttribute();
    clock += dt;
    particles.update(dt);
    logLeft = std::max(0.0f, logLeft - dt);
    hurtLeft = std::max(0.0f, hurtLeft - dt);
    swingLeft = std::max(0.0f, swingLeft - dt);
    dashLeft = std::max(0.0f, dashLeft - dt);
    dashReady = std::min(1.0f, dashReady + dt / 2.2f);
    walk(dt);
    fight(dt);
    moveMonsters(dt);
    moveArrows(dt);
    touchFloor();
    look();
    foes.removeIf([](const Foe& foe) { return foe.health <= 0; });
  }

  void draw(Painter& painter) override {
    painter.clear(paint::black);
    const Vec2 view = {hero.x - width() / 2.0f, hero.y - height() / 2.0f + 10};
    const int offsetX = static_cast<int>(std::floor(view.x)), offsetY = static_cast<int>(std::floor(view.y));
    for (int y = offsetY / tile - 1; y <= (offsetY + height()) / tile; ++y) {
      for (int x = offsetX / tile - 1; x <= (offsetX + width()) / tile; ++x) drawTile(painter, x, y, x * tile - offsetX, y * tile - offsetY);
    }
    for (const Item& item : items) {
      if (isSeen(item.at)) drawItem(painter, item, item.at - view);
    }
    for (const Foe& foe : foes) {
      if (isSeen(foe.at)) drawFoe(painter, foe, foe.at - view);
    }
    for (const Arrow& arrow : arrows) painter.line(arrow.at - view, arrow.at - view - arrow.way.normalized() * 12, arrow.isMagic ? paint::violet : paint::sand, 3);
    drawHero(painter, hero - view);
    particles.draw(painter, view);
    stick.draw(painter, paint::steel);
    drawPanel(painter);
    drawMiniature(painter);
    if (isLevelling) drawAttributes(painter);
  }

  std::string statusLine() const override {
    return "Level " + std::to_string(level) + " on floor " + std::to_string(depth) + ". Weapon " + std::to_string(weapon.power) + ", armour " + std::to_string(armour.power) + ", ring " + std::to_string(ring.power);
  }

  void save(JsonObject target) const override {
    target["seed"] = seed;
    target["depth"] = depth;
    target["level"] = level;
    target["experience"] = experience;
    target["attributes"].add(strength), target["attributes"].add(vitality), target["attributes"].add(agility), target["attributes"].add(unspent);
    target["gold"] = gold;
    target["potions"] = potions;
    target["health"] = health;
    target["x"] = hero.x;
    target["y"] = hero.y;
    target["score"] = score();
    for (const Gear& gear : {weapon, armour, ring}) target["gear"].add(gear.power), target["gear"].add(gear.quality);
    std::string seen;  // Four tiles per hexadecimal digit.
    for (int index = 0; index < mapWidth * mapHeight; index += 4) {
      int digit = 0;
      for (int bit = 0; bit < 4; ++bit) digit |= explored[static_cast<size_t>(index + bit)] << bit;
      seen += "0123456789ABCDEF"[digit];
    }
    target["seen"] = seen;
    for (const Foe& foe : foes) {
      const JsonArray item = target["foes"].add<JsonArray>();
      item.add(static_cast<int>(foe.kind)), item.add(static_cast<int>(foe.at.x)), item.add(static_cast<int>(foe.at.y)), item.add(foe.health);
    }
    for (const Item& thing : items) {
      const JsonArray item = target["items"].add<JsonArray>();
      item.add(static_cast<int>(thing.at.x)), item.add(static_cast<int>(thing.at.y)), item.add(std::string(1, thing.kind)), item.add(thing.gear.power), item.add(thing.gear.quality);
    }
  }

  bool load(JsonObjectConst saved) override {
    if (!saved["seen"].is<const char*>() || !saved["gear"].is<JsonArrayConst>()) return false;
    seed = saved["seed"] | 1u;
    depth = std::clamp(saved["depth"] | 1, 1, lastDepth);
    level = std::clamp(saved["level"] | 1, 1, 99);
    experience = std::max(0, saved["experience"] | 0);
    strength = std::clamp(saved["attributes"][0] | 5, 1, 99);
    vitality = std::clamp(saved["attributes"][1] | 5, 1, 99);
    agility = std::clamp(saved["attributes"][2] | 5, 1, 99);
    unspent = std::clamp(saved["attributes"][3] | 0, 0, 99);
    gold = std::max(0, saved["gold"] | 0);
    potions = std::clamp(saved["potions"] | 0, 0, 9);
    setScore(saved["score"] | 0);
    Gear* const slots[] = {&weapon, &armour, &ring};
    for (int index = 0; index < 3; ++index) *slots[index] = {std::clamp(saved["gear"][index * 2] | 0, 0, 200), std::clamp(saved["gear"][index * 2 + 1] | 0, 0, 2)};
    enterFloor();  // The seed builds the same floor again.
    const Vec2 at = {saved["x"] | hero.x, saved["y"] | hero.y};
    if (!isSolid(tileAt(at))) hero = at;
    health = std::clamp(saved["health"] | 1, 1, maximumHealth());
    const std::string seen = saved["seen"] | "";
    for (size_t index = 0; index < seen.size() * 4 && index < explored.size(); ++index) {
      const char digit = seen[index / 4];
      explored[index] = ((digit <= '9' ? digit - '0' : digit - 'A' + 10) >> (index % 4)) & 1;
    }
    foes.clear();
    for (const JsonArrayConst item : saved["foes"].as<JsonArrayConst>()) {
      const int kind = std::clamp(item[0] | 0, 0, 5);
      foes.add({{item[1] | 0.0f, item[2] | 0.0f}, {}, static_cast<Monster>(kind), std::max(1, item[3] | 1)});
    }
    items.clear();
    for (const JsonArrayConst item : saved["items"].as<JsonArrayConst>()) {
      items.add({{item[0] | 0.0f, item[1] | 0.0f}, (item[2] | "g")[0], {std::clamp(item[3] | 0, 0, 200), std::clamp(item[4] | 0, 0, 2)}});
    }
    return true;
  }

 private:
  struct Foe {
    Vec2 at, way;
    Monster kind = Monster::Rat;
    int health = 1;
    float reload = 0.5f, think = 0, flash = 0;
    bool isAwake = false;
    bool canSee = false;
  };
  struct Arrow {
    Vec2 at, way;
    int damage = 1;
    float left = 2;
    bool isMagic = false;
  };
  struct Item {
    Vec2 at;
    char kind = 'g';  // g gold, p potion, w weapon, a armour, r ring
    Gear gear;
    bool isTaken = false;
  };
  struct Room {
    int x, y, width, height;
    Vec2 middle() const { return {(x + width / 2.0f) * tile, (y + height / 2.0f) * tile}; }
  };

  static bool isSolid(char kind) { return kind == '#' || kind == ' '; }
  char tileAt(Vec2 at) const { return map.at(static_cast<int>(std::floor(at.x / tile)), static_cast<int>(std::floor(at.y / tile)), ' '); }
  int maximumHealth() const { return 20 + vitality * 5 + level * 2; }
  int attackPower() const { return weapon.power + strength / 2 + ring.power / 2; }
  int nextLevelAt() const { return 14 * level + 6 * level * level; }

  // ---- Floors ----

  void enterFloor() {
    GameRandom builder(seed + static_cast<uint32_t>(depth) * 7919u);
    map = TileMap(mapWidth, mapHeight, ' ');
    explored.assign(static_cast<size_t>(mapWidth * mapHeight), false);
    foes.clear();
    items.clear();
    arrows.clear();
    particles.clear();
    std::vector<Room> rooms;
    for (int tries = 0; tries < 300 && rooms.size() < 13; ++tries) {
      const Room room = {builder.whole(2, mapWidth - 12), builder.whole(2, mapHeight - 11), builder.whole(5, 9), builder.whole(5, 8)};
      const bool isFree = std::none_of(rooms.begin(), rooms.end(), [&room](const Room& other) {
        return room.x < other.x + other.width + 2 && other.x < room.x + room.width + 2 && room.y < other.y + other.height + 2 && other.y < room.y + room.height + 2;
      });
      if (!isFree) continue;
      for (int y = room.y; y < room.y + room.height; ++y) {
        for (int x = room.x; x < room.x + room.width; ++x) map.set(x, y, '.');
      }
      rooms.push_back(room);
    }
    // Each room is joined to its nearest earlier one, plus a few detours so that there is more than one way round.
    for (size_t index = 1; index < rooms.size(); ++index) {
      size_t nearest = 0;
      for (size_t other = 0; other < index; ++other) {
        if (distance(rooms[other].middle(), rooms[index].middle()) < distance(rooms[nearest].middle(), rooms[index].middle())) nearest = other;
      }
      dig(rooms[index], rooms[nearest], builder.chance(0.5f));
      if (index > 3 && builder.chance(0.3f)) dig(rooms[index], rooms[static_cast<size_t>(builder.below(static_cast<int>(index)))], builder.chance(0.5f));
    }
    for (int y = 1; y < mapHeight - 1; ++y) {
      for (int x = 1; x < mapWidth - 1; ++x) {
        if (map.at(x, y) != ' ') continue;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            if (map.at(x + dx, y + dy) != ' ' && map.at(x + dx, y + dy) != '#') map.set(x, y, '#');
          }
        }
      }
    }
    // The stairs lie as far from the entrance as the floor allows.
    hero = rooms.front().middle();
    size_t farthest = rooms.size() - 1;
    for (size_t index = 1; index < rooms.size(); ++index) {
      if (distance(rooms[index].middle(), hero) > distance(rooms[farthest].middle(), hero)) farthest = index;
    }
    const Vec2 exit = rooms[farthest].middle();
    map.set(static_cast<int>(exit.x) / tile, static_cast<int>(exit.y) / tile, '>');
    for (size_t index = 1; index < rooms.size(); ++index) fillRoom(rooms[index], builder, index == farthest);
    if (rooms.size() > 2) map.set(static_cast<int>(rooms[rooms.size() / 2].middle().x) / tile, static_cast<int>(rooms[rooms.size() / 2].middle().y) / tile - 1, 'F');
    say("Floor " + std::to_string(depth));
    look();
  }

  void dig(const Room& from, const Room& to, bool isHorizontalFirst) {
    int x = from.x + from.width / 2, y = from.y + from.height / 2;
    const int goalX = to.x + to.width / 2, goalY = to.y + to.height / 2;
    const auto carve = [&] {
      if (map.at(x, y) == ' ') map.set(x, y, '.');
      if (map.at(x + 1, y) == ' ') map.set(x + 1, y, '.');
      if (map.at(x, y + 1) == ' ') map.set(x, y + 1, '.');
    };
    for (int leg = 0; leg < 2; ++leg) {
      const bool isHorizontal = (leg == 0) == isHorizontalFirst;
      while (isHorizontal ? x != goalX : y != goalY) {
        isHorizontal ? x += goalX > x ? 1 : -1 : y += goalY > y ? 1 : -1;
        carve();
      }
    }
  }

  void fillRoom(const Room& room, GameRandom& builder, bool holdsStairs) {
    const auto spot = [&]() -> Vec2 { return {(room.x + 0.5f + builder.below(room.width)) * tile, (room.y + 0.5f + builder.below(room.height)) * tile}; };
    if (holdsStairs && (depth % 3 == 0 || depth == lastDepth)) foes.add({room.middle() + Vec2{0, -40}, {}, Monster::Warden, scaled(Monster::Warden)});
    const int count = builder.whole(1, 2 + std::min(depth / 2, 3));
    for (int index = 0; index < count; ++index) {
      int kind;
      do {
        kind = builder.below(5);
      } while (monsters[kind].firstDepth > depth);
      foes.add({spot(), {}, static_cast<Monster>(kind), scaled(static_cast<Monster>(kind))});
    }
    if (builder.chance(0.6f)) items.add({spot(), 'g', {builder.whole(3, 9) + depth * 3, 0}});
    if (builder.chance(0.3f)) items.add({spot(), 'p', {}});
    if (builder.chance(0.42f)) items.add(gear(spot(), builder));
  }

  int scaled(Monster kind) const { return static_cast<int>(static_cast<float>(monsters[static_cast<int>(kind)].health) * (1 + 0.24f * static_cast<float>(depth - 1))); }

  Item gear(Vec2 at, GameRandom& dice) const {
    const int quality = dice.chance(0.12f) ? 2 : dice.chance(0.32f) ? 1 : 0;
    const char kind = "war"[dice.below(3)];
    return {at, kind, {1 + depth + dice.below(3) + quality * 2, quality}};
  }

  // ---- The hero ----

  void walk(float dt) {
    if (touch().tapped) {
      if (Box{276, 410, 90, 80}.contains(touch().start)) return drink();
      if (dashReady >= 1) {
        dashReady = 0;
        dashLeft = 0.16f;
        audio().play({Wave::Noise, 2600, 700, 0.13f, 0.25f});
      }
    }
    stick.update(touch(), {0, 0, static_cast<float>(width()), static_cast<float>(height())});
    Vec2 way = stick.value();
    if (option("control") == 1) way = Vec2{tilt().steer(), -tilt().pull()}.limited(1);
    if (way.length() > 0.2f) heading = way.normalized();
    const Vec2 speed = dashLeft > 0 ? heading * 470 : way * (108 + 3 * static_cast<float>(agility));
    Box box = {hero.x - 9, hero.y - 9, 18, 18};
    map.move(box, speed * dt, tile, isSolid);
    hero = box.center();
    isWalking = way.length() > 0.2f;
  }

  void drink() {
    if (potions == 0 || health == maximumHealth()) return;
    --potions;
    health = std::min(maximumHealth(), health + 20 + maximumHealth() / 3);
    particles.burst(random(), hero, paint::red, 16, 90);
    audio().play(sounds::powerUp);
  }

  void fight(float dt) {
    if ((reload -= dt) > 0) return;
    Foe* target = nullptr;
    float nearest = 48;
    for (Foe& foe : foes) {
      const float away = distance(foe.at, hero) - monsters[static_cast<int>(foe.kind)].radius;
      if (away < nearest && sees(hero, foe.at)) nearest = away, target = &foe;
    }
    if (!target) return;
    reload = std::max(0.24f, 0.62f - 0.014f * static_cast<float>(agility));
    swingLeft = 0.16f;
    swing = (target->at - hero).angle();
    audio().play({Wave::Noise, 4000, 1800, 0.06f, 0.18f});
    // The blade sweeps through everything in front.
    for (Foe& foe : foes) {
      const Vec2 way = foe.at - hero;
      if (way.length() > 50 + monsters[static_cast<int>(foe.kind)].radius || std::fabs(wrapAngle(way.angle() - swing)) > 0.95f) continue;
      const bool isCritical = random().chance(0.05f + 0.01f * static_cast<float>(agility));
      const int damage = std::max(1, static_cast<int>(static_cast<float>(attackPower()) * random().between(0.8f, 1.25f)) * (isCritical ? 2 : 1));
      strike(foe, damage, isCritical);
      foe.at += pushed(foe, way.normalized() * 9);
    }
  }

  Vec2 pushed(const Foe& foe, Vec2 way) const {
    Box box = {foe.at.x - 9, foe.at.y - 9, 18, 18};
    map.move(box, way, tile, isSolid);
    return box.center() - foe.at;
  }

  void strike(Foe& foe, int damage, bool isCritical) {
    if (foe.health <= 0) return;
    foe.health -= damage;
    foe.flash = 0.09f;
    foe.isAwake = true;
    const MonsterInfo& info = monsters[static_cast<int>(foe.kind)];
    particles.burst(random(), foe.at, isCritical ? paint::yellow : info.color, isCritical ? 12 : 5, 110, 0.35f);
    audio().play(sounds::hit);
    if (foe.health > 0) return;
    addScore(info.experience * depth);
    experience += info.experience + depth;
    particles.burst(random(), foe.at, info.color, 18, 140, 0.7f);
    if (foe.kind == Monster::Slime && foes.size() < 40) {
      for (const float side : {-12.0f, 12.0f}) foes.add({foe.at + Vec2{side, 0}, {}, Monster::Rat, scaled(Monster::Rat)});
    }
    if (foe.kind == Monster::Warden) {
      Item prize = gear(foe.at, random());
      prize.gear.power += 3;
      prize.gear.quality = 2;
      items.add(prize);
      items.add({foe.at + Vec2{18, 0}, 'p', {}});
      say("The warden has fallen");
    } else if (random().chance(0.2f)) {
      items.add(random().chance(0.55f) ? Item{foe.at, 'g', {random().whole(1, 5) + depth, 0}} : random().chance(0.5f) ? Item{foe.at, 'p', {}} : gear(foe.at, random()));
    }
    while (experience >= nextLevelAt()) {
      experience -= nextLevelAt();
      ++level;
      ++unspent;
      health = maximumHealth();
      audio().play(sounds::win);
    }
    isLevelling = unspent > 0;
  }

  void hurt(int damage) {
    if (hurtLeft > 0 || dashLeft > 0 || isOver()) return;
    if (random().chance(0.01f * static_cast<float>(agility))) return say("Dodged");
    health -= std::max(1, damage + depth / 2 - (armour.power + ring.power / 2) / 2);
    hurtLeft = 0.45f;
    audio().play(sounds::hurt);
    particles.burst(random(), hero, paint::red, 8, 110, 0.4f);
    if (health > 0) return;
    health = 0;
    audio().stopTune();
    finish("Fell on floor " + std::to_string(depth));
  }

  // ---- Monsters ----

  bool sees(Vec2 from, Vec2 to) const {
    const float away = distance(from, to);
    const Vec2 step = (to - from).normalized() * 11;
    Vec2 at = from;
    for (float done = 0; done < away; done += 11, at += step) {
      if (isSolid(tileAt(at))) return false;
    }
    return true;
  }

  void moveMonsters(float dt) {
    for (size_t index = 0; index < foes.size(); ++index) {
      Foe& foe = foes[index];
      const MonsterInfo& info = monsters[static_cast<int>(foe.kind)];
      foe.flash = std::max(0.0f, foe.flash - dt);
      const Vec2 toHero = hero - foe.at;
      const float away = toHero.length();
      if (away > 420) continue;
      if ((foe.think -= dt) <= 0) {
        foe.think = random().between(0.2f, 0.4f);
        const bool canSee = sees(foe.at, hero);
        if (canSee && away < 230) foe.isAwake = true;
        if (!foe.isAwake) {
          foe.way = random().chance(0.3f) ? Vec2::fromAngle(random().between(-pi, pi), info.speed * 0.3f) : Vec2{};
        } else if (canSee || foe.kind == Monster::Wraith) {
          foe.way = toHero.normalized() * info.speed;
          if (foe.kind == Monster::Archer && away < 120) foe.way = foe.way * -0.8f;
          if (foe.kind == Monster::Rat) foe.way = foe.way.rotated(random().between(-0.7f, 0.7f));
        } else {
          foe.way = trail(foe.at) * info.speed;
        }
        foe.canSee = canSee;
      }
      Vec2 way = foe.way;
      for (size_t other = 0; other < foes.size(); ++other) {
        const Vec2 apart = foe.at - foes[other].at;
        if (other != index && apart.lengthSquared() < 420 && apart.lengthSquared() > 0.01f) way += apart.normalized() * 34;
      }
      const float half = std::min(info.radius, 11.0f);
      if (foe.kind == Monster::Wraith && foe.isAwake) {
        const Vec2 next = foe.at + way * dt;  // Walls are no obstacle to it.
        if (tileAt(next) != ' ') foe.at = next;
      } else {
        Box box = {foe.at.x - half, foe.at.y - half, 2 * half, 2 * half};
        map.move(box, way * dt, tile, isSolid);
        foe.at = box.center();
      }
      if (!foe.isAwake || (foe.reload -= dt) > 0 || away > info.reach + info.radius) continue;
      if (foe.kind == Monster::Archer) {
        if (!foe.canSee) continue;
        arrows.add({foe.at, toHero.normalized() * 230, info.damage, 1.6f, false});
        foe.reload = 1.7f;
        audio().play({Wave::Triangle, 600, 300, 0.06f, 0.25f});
      } else {
        hurt(info.damage);
        foe.reload = 0.9f;
        if (foe.kind == Monster::Warden) {
          for (int ray = 0; ray < 8; ++ray) arrows.add({foe.at, Vec2::fromAngle(clock + ray * pi / 4, 150), info.damage / 2, 1.5f, true});
          foe.reload = 1.8f;
        }
      }
    }
  }

  // The hero leaves a scent that monsters out of sight follow.
  Vec2 trail(Vec2 from) const {
    for (auto step = steps.rbegin(); step != steps.rend(); ++step) {
      if (distance(*step, from) < 260 && sees(from, *step)) return (*step - from).normalized();
    }
    return {};
  }

  void moveArrows(float dt) {
    for (Arrow& arrow : arrows) {
      arrow.at += arrow.way * dt;
      arrow.left -= dt;
      if (isSolid(tileAt(arrow.at))) arrow.left = 0;
      if (arrow.left > 0 && circlesTouch(arrow.at, 3, hero, 10)) arrow.left = 0, hurt(arrow.damage);
    }
    arrows.removeIf([](const Arrow& arrow) { return arrow.left <= 0; });
  }

  // ---- The floor ----

  void touchFloor() {
    if (steps.empty() || distance(steps.back(), hero) > 24) {
      steps.push_back(hero);
      if (steps.size() > 40) steps.pop_front();
    }
    const char below = tileAt(hero);
    if (below == '>') {
      const bool isGuarded = std::any_of(foes.begin(), foes.end(), [](const Foe& foe) { return foe.kind == Monster::Warden && foe.health > 0; });
      if (isGuarded) {
        if (logLeft <= 0) say("The warden guards the stairs");
      } else {
        addScore(100 * depth);
        audio().play(sounds::win);
        if (depth == lastDepth) {
          addScore(5000 + gold);
          return finish("You have reached the heart of the deep!");
        }
        ++depth;
        steps.clear();
        return enterFloor();
      }
    }
    if (below == 'F' && health < maximumHealth()) {
      map.set(static_cast<int>(hero.x) / tile, static_cast<int>(hero.y) / tile, '.');
      health = maximumHealth();
      say("The spring heals you");
      audio().play(sounds::powerUp);
    }
    for (Item& item : items) {
      if (item.isTaken || !circlesTouch(item.at, 10, hero, 12)) continue;
      take(item);
    }
    items.removeIf([](const Item& item) { return item.isTaken; });
  }

  void take(Item& item) {
    if (item.kind == 'g') {
      gold += item.gear.power;
      addScore(item.gear.power);
      item.isTaken = true;
      audio().play(sounds::coin);
      return;
    }
    if (item.kind == 'p') {
      if (potions >= 9) return;
      ++potions;
      item.isTaken = true;
      say("Potion");
      audio().play(sounds::coin);
      return;
    }
    Gear& worn = item.kind == 'w' ? weapon : item.kind == 'a' ? armour : ring;
    item.isTaken = true;
    const char* name = item.kind == 'w' ? " sword " : item.kind == 'a' ? " armour " : " ring ";
    if (item.gear.power > worn.power) {
      worn = item.gear;
      say(qualityNames[worn.quality] + std::string(name) + "+" + std::to_string(worn.power));
      audio().play(sounds::powerUp);
    } else {
      gold += item.gear.power * 2;  // Worse than what the hero wears, so it is sold.
      addScore(item.gear.power * 2);
      audio().play(sounds::coin);
    }
  }

  void look() {
    const int cx = static_cast<int>(hero.x) / tile, cy = static_cast<int>(hero.y) / tile;
    for (int y = cy - 6; y <= cy + 6; ++y) {
      for (int x = cx - 6; x <= cx + 6; ++x) {
        if (x < 0 || y < 0 || x >= mapWidth || y >= mapHeight || explored[static_cast<size_t>(y * mapWidth + x)]) continue;
        const Vec2 middle = {(x + 0.5f) * tile, (y + 0.5f) * tile};
        // A wall is seen when the way there is free up to the tile before it.
        const Vec2 before = middle + (hero - middle).normalized() * (tile * 0.95f);
        if (sees(hero, before)) explored[static_cast<size_t>(y * mapWidth + x)] = true;
      }
    }
  }

  bool isSeen(Vec2 at) const {
    const int x = static_cast<int>(at.x) / tile, y = static_cast<int>(at.y) / tile;
    return x >= 0 && y >= 0 && x < mapWidth && y < mapHeight && explored[static_cast<size_t>(y * mapWidth + x)];
  }

  void say(std::string text) {
    log = std::move(text);
    logLeft = 2.2f;
  }

  // ---- Growing ----

  Box attributeBox(int index) const { return {55, 160.0f + 82 * static_cast<float>(index), 300, 72}; }

  void chooseAttribute() {
    if (!touch().tapped) return;
    int* const values[] = {&strength, &vitality, &agility};
    for (int index = 0; index < 3; ++index) {
      if (!attributeBox(index).contains(touch().position)) continue;
      *values[index] += 2;
      health = maximumHealth();
      audio().play(sounds::coin);
      isLevelling = --unspent > 0;
      return;
    }
  }

  void drawAttributes(Painter& painter) const {
    painter.tintBox(0, 0, width(), height(), paint::black, 22);
    painter.text(width() / 2, 104, "Level " + std::to_string(level) + "! Choose:", fonts::body, paint::amber, Align::Center);
    const struct {
      const char* name;
      const char* effect;
      int value;
    } rows[] = {{"Strength", "hits harder", strength}, {"Vitality", "more health", vitality}, {"Agility", "faster, dodges, criticals", agility}};
    for (int index = 0; index < 3; ++index) {
      const Box box = attributeBox(index);
      painter.fillRounded(static_cast<int>(box.x), static_cast<int>(box.y), static_cast<int>(box.width), static_cast<int>(box.height), 16, paint::slate);
      painter.text(static_cast<int>(box.x) + 18, static_cast<int>(box.y) + 8, rows[index].name, fonts::body, paint::cyan);
      painter.text(static_cast<int>(box.x) + 18, static_cast<int>(box.y) + 40, rows[index].effect, fonts::caption, paint::fog);
      painter.text(static_cast<int>(box.x) + 282, static_cast<int>(box.y) + 8, std::to_string(rows[index].value) + " +2", fonts::caption, paint::white, Align::Right);
    }
  }

  // ---- Drawing ----

  void makeSprites() {
    const std::vector<Sprite::Color> colors = {{'k', rgb(0x101418)}, {'s', paint::sand}, {'h', paint::brown}, {'b', paint::blue}, {'c', paint::steel}, {'w', paint::white}, {'r', paint::red}, {'v', paint::violet}, {'g', paint::green}, {'n', rgb(0x9C7B5B)}, {'y', paint::yellow}};
    knight = Sprite::fromText({"...cccc...", "..cccccc..", "..cssssc..", "..sksks...", "...ssss...", "..bbbbbb..", ".sbbbbbbs.", ".s.bbbb.s.", "...bbbb...", "...k..k...", "..kk..kk.."}, colors);
    looks[0] = Sprite::fromText({"..........", "n........n", "nn.nnnnnnn", ".nnnnnknn.", "nnnnnnnnnr", ".nn.nn.nn.", ".n...n...."}, colors);
    looks[1] = Sprite::fromText({"...wwww...", "..wwwwww..", "..wkwwkw..", "...wwww...", "....ww....", "..wwwwww..", ".w.wwww.w.", ".w..ww..w.", "...w..w...", "..ww..ww.."}, colors);
    looks[2] = Sprite::fromText({"...hhhh...", "..hssssh..", "..sksksh..", "...ssss...", "..gggggg.h", ".sggggggsh", "...gggg..h", "...g..g..h", "..kk..kk.."}, colors);
    looks[3] = Sprite::fromText({"...gggg...", ".gggggggg.", ".gwkggwkg.", "gggggggggg", "gggggggggg", "gggggggggg", ".gggggggg."}, colors);
    looks[4] = Sprite::fromText({"...vvvv...", "..vvvvvv..", "..vyvvyv..", "..vvvvvv..", ".vvvvvvvv.", ".vvvvvvvv.", "..vvvvvv..", "..v.vv.v..", "...v..v..."}, colors);
    looks[5] = Sprite::fromText({"r..rrrr..r", "rrrrrrrrrr", ".rryrryrr.", ".rrrrrrrr.", "..rkkkkr..", ".rrrrrrrr.", "rrrrrrrrrr", "r.rrrrrr.r", "..rrrrrr..", "..rr..rr..", ".rrr..rrr."}, colors);
  }

  void drawTile(Painter& painter, int x, int y, int px, int py) const {
    if (x < 0 || y < 0 || x >= mapWidth || y >= mapHeight || !explored[static_cast<size_t>(y * mapWidth + x)]) return;
    static constexpr uint32_t stones[][2] = {{0x3A3F4A, 0x15181E}, {0x3D4A3A, 0x141C15}, {0x4A3630, 0x1D1512}, {0x3B3252, 0x16121F}};
    const auto& look = stones[static_cast<size_t>(depth - 1) / 3 % 4];
    // The torch reaches as far as the hero sees well.
    const float away = distance({(x + 0.5f) * tile, (y + 0.5f) * tile}, hero);
    const float light = std::clamp(1.25f - away / 230 + 0.03f * std::sin(clock * 9), 0.3f, 1.0f);
    const char kind = map.at(x, y);
    if (kind == '#') {
      painter.fillBox(px, py, tile, tile, shade(rgb(look[0]), light));
      painter.fillBox(px, py, tile, 5, shade(mixColors(rgb(look[0]), paint::white, 8), light));
      painter.fillBox(px + (y % 2 ? 8 : 20), py + 5, 2, 14, shade(rgb(look[1]), light));
      painter.fillBox(px, py + 19, tile, 2, shade(rgb(look[1]), light));
      return;
    }
    painter.fillBox(px, py, tile, tile, shade(rgb(look[1]), light));
    if ((x * 7 + y * 11) % 6 == 0) painter.fillBox(px + 9, py + 20, 6, 2, shade(rgb(look[0]), light * 0.6f));
    if (kind == '>') {
      for (int step = 0; step < 4; ++step) painter.fillBox(px + 4 + step * 3, py + 5 + step * 7, tile - 8 - step * 3, 5, shade(paint::amber, 1 - 0.2f * static_cast<float>(step)));
    }
    if (kind == 'F') {
      painter.fillCircle(px + 17.0f, py + 17.0f, 14, paint::steel);
      painter.fillCircle(px + 17.0f, py + 17.0f, 10 + std::sin(clock * 3), paint::cyan);
    }
  }

  void drawHero(Painter& painter, Vec2 at) const {
    if (hurtLeft > 0 && std::fmod(hurtLeft, 0.12f) > 0.06f) return;
    const int bob = isWalking && static_cast<int>(clock * 8) % 2 ? 1 : 0;
    if (dashLeft > 0) painter.drawCircle(at.x, at.y, 18, paint::cyan, 2);
    painter.sprite(knight, static_cast<int>(at.x) - 15, static_cast<int>(at.y) - 21 - bob, 3, heading.x < 0);
    if (swingLeft > 0) {
      const float turn = swing + (0.08f - swingLeft) * 12;
      painter.line(at + Vec2::fromAngle(turn, 14), at + Vec2::fromAngle(turn, 44), qualityColors[weapon.quality], 4);
    }
  }

  void drawFoe(Painter& painter, const Foe& foe, Vec2 at) const {
    const int kind = static_cast<int>(foe.kind), scale = foe.kind == Monster::Warden ? 4 : foe.kind == Monster::Rat ? 2 : 3;
    const Sprite& picture = looks[kind];
    const int x = static_cast<int>(at.x) - picture.width * scale / 2, y = static_cast<int>(at.y) - picture.height * scale / 2 - 4;
    foe.flash > 0 ? painter.sprite(picture.tinted(paint::white), x, y, scale, hero.x < foe.at.x) : painter.sprite(picture, x, y, scale, hero.x < foe.at.x);
    const int full = scaled(foe.kind);
    if (foe.health < full) {
      painter.fillBox(static_cast<int>(at.x) - 14, y - 6, 28, 3, paint::slate);
      painter.fillBox(static_cast<int>(at.x) - 14, y - 6, 28 * foe.health / full, 3, paint::red);
    }
  }

  void drawItem(Painter& painter, const Item& item, Vec2 at) const {
    at.y += 2 * std::sin(clock * 3 + item.at.x);
    const uint16_t color = qualityColors[item.gear.quality];
    switch (item.kind) {
      case 'g':
        painter.fillCircle(at.x, at.y, 6, paint::amber);
        painter.fillCircle(at.x + 5, at.y + 4, 5, paint::yellow);
        break;
      case 'p':
        painter.fillCircle(at.x, at.y + 3, 7, paint::red);
        painter.fillBox(static_cast<int>(at.x) - 2, static_cast<int>(at.y) - 9, 5, 7, paint::fog);
        break;
      case 'w':
        painter.line(at + Vec2{-8, 8}, at + Vec2{8, -8}, color, 4);
        painter.line(at + Vec2{-8, 1}, at + Vec2{-1, 8}, paint::brown, 3);
        break;
      case 'a':
        painter.fillRounded(static_cast<int>(at.x) - 9, static_cast<int>(at.y) - 9, 18, 18, 5, color);
        painter.fillCircle(at.x, at.y - 10, 5, paint::black);
        break;
      default:
        painter.drawCircle(at.x, at.y, 7, color, 3);
        painter.fillCircle(at.x, at.y - 7, 3, paint::pink);
        break;
    }
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, "Floor " + std::to_string(depth), std::to_string(score()), paint::fog);
    painter.fillRounded(120, 458, 150, 14, 7, paint::slate);
    painter.fillRounded(120, 458, std::max(14, 150 * health / maximumHealth()), 14, 7, health * 3 > maximumHealth() ? paint::green : paint::red);
    painter.fillBox(130, 476, 130 * experience / nextLevelAt(), 4, paint::amber);
    painter.fillBox(130, 483, static_cast<int>(130 * dashReady), 3, dashReady >= 1 ? paint::cyan : paint::steel);
    painter.drawCircle(312, 440, 25, potions > 0 ? paint::red : paint::steel, 3);
    painter.fillCircle(312, 446, 10, potions > 0 ? paint::red : paint::slate);
    painter.fillBox(309, 428, 6, 9, paint::fog);
    painter.text(342, 426, std::to_string(potions), fonts::caption, paint::white);
    if (logLeft > 0) painter.text(width() / 2, 400, log, fonts::caption, paint::white, Align::Center);
  }

  void drawMiniature(Painter& painter) const {
    constexpr int left = 58, top = 392;
    for (int y = 0; y < mapHeight; ++y) {
      for (int x = 0; x < mapWidth; ++x) {
        if (!explored[static_cast<size_t>(y * mapWidth + x)]) continue;
        const char kind = map.at(x, y);
        if (kind == '#') continue;
        painter.dot(left + x, top + y, kind == '>' ? paint::amber : kind == 'F' ? paint::cyan : paint::steel);
      }
    }
    painter.fillBox(left + static_cast<int>(hero.x) / tile - 1, top + static_cast<int>(hero.y) / tile - 1, 3, 3, paint::white);
  }

  TileMap map;
  std::vector<bool> explored;
  std::deque<Vec2> steps;
  Sprite knight, looks[6];
  VirtualStick stick{46};
  Vec2 hero, heading{1, 0};
  Gear weapon, armour, ring;
  uint32_t seed = 1;
  int depth = 1, level = 1, experience = 0, strength = 5, vitality = 5, agility = 5, unspent = 0, gold = 0, potions = 2, health = 1;
  float clock = 0, reload = 0, swingLeft = 0, swing = 0, hurtLeft = 0, dashLeft = 0, dashReady = 1, logLeft = 0;
  bool isLevelling = false, isWalking = false;
  std::string log;
  Pool<Foe, 48> foes;
  Pool<Arrow, 40> arrows;
  Pool<Item, 48> items;
  Particles particles;
};

const GameRegistration registration({"dungeon", "The Deep", icons::sword, GameCategory::Adventure, 10,
                                     "Descend twelve floors of a dungeon that is different every time. Your progress is saved.",
                                     "Drag to walk; your sword strikes whatever comes close. A quick tap dashes past danger, and the red flask at the bottom right drinks a potion. "
                                     "Better equipment is put on by itself and the rest is sold. Each level lets you improve strength, vitality or agility. Find the golden stairs; every third "
                                     "floor a warden guards them. Springs heal you once.",
                                     ScoreKind::Points, {}, true, true, {{"control", "Walking", {"Drag", "Tilt"}}}, [] { return std::make_unique<DungeonGame>(); }});

}  // namespace

}  // namespace cyborg
