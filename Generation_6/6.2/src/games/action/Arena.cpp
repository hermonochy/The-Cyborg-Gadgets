#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int tile = 40;

// Four battlegrounds: # wall, ~ water that stops feet but not shots, T a crate that breaks.
constexpr const char* builtInMaps =
    "########################\n#......................#\n#......................#\n#...##..........##.....#\n#...#............#..T..#\n#..........##..........#\n#....T.....##..........#\n#......................#\n"
    "#..##..............##..#\n#......................#\n#.........T..T.........#\n#...#............#.....#\n#...##..........##.....#\n#......................#\n#......................#\n########################\n---\n"
    "########################\n#......~~~~~~~~........#\n#......~~~~~~~~........#\n#..T.....~~~~......T...#\n#......................#\n#...###........###.....#\n#...#............#.....#\n#..........TT..........#\n"
    "#..........TT..........#\n#...#............#.....#\n#...###........###.....#\n#......................#\n#..T.....~~~~......T...#\n#......~~~~~~~~........#\n#......~~~~~~~~........#\n########################\n---\n"
    "########################\n#.....#........#.......#\n#.....#........#.......#\n#.....T........T.......#\n#.....#........#.......#\n###T###........###T#####\n#......................#\n#..........##..........#\n"
    "#..........##..........#\n#......................#\n###T###........###T#####\n#.....#........#.......#\n#.....T........T.......#\n#.....#........#.......#\n#.....#........#.......#\n########################\n---\n"
    "########################\n#......................#\n#..#..#..#....#..#..#..#\n#......................#\n#..#..#..~~~~~~..#..#..#\n#........~~~~~~........#\n#..#..#..........#..#..#\n#.........T..T.........#\n"
    "#.........T..T.........#\n#..#..#..........#..#..#\n#........~~~~~~........#\n#..#..#..~~~~~~..#..#..#\n#......................#\n#..#..#..#....#..#..#..#\n#......................#\n########################\n";

enum class Weapon : uint8_t { Pistol, Scatter, Rapid, Rocket };
struct WeaponInfo {
  const char* name;
  float interval, speed, spread;
  int pellets, damage, ammunition;
  uint16_t color;
};
constexpr WeaponInfo weapons[] = {{"Pistol", 0.34f, 430, 0.03f, 1, 2, 0, paint::yellow}, {"Scatter", 0.62f, 400, 0.24f, 6, 2, 40, paint::orange},
                                  {"Rapid", 0.1f, 480, 0.09f, 1, 1, 160, paint::cyan}, {"Rocket", 0.95f, 300, 0.01f, 1, 9, 18, paint::red}};

enum class Foe : uint8_t { Grunt, Runner, Gunner, Brute };
struct FoeInfo {
  int health, points, damage;
  float speed, radius;
  uint16_t color;
};
constexpr FoeInfo foeInfos[] = {{4, 10, 8, 62, 13, paint::green}, {2, 15, 6, 118, 10, paint::pink}, {5, 25, 10, 52, 13, paint::violet}, {22, 60, 20, 40, 21, paint::orange}};

class ArenaGame : public Game {
 public:
  void start() override {
    maps.clear();
    const std::string text = asset("maps.txt", builtInMaps);
    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find("---", at);
      const TileMap parsed = TileMap::fromText(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
      if (parsed.width() >= 10 && parsed.height() >= 10) maps.push_back(parsed);
      if (end == std::string::npos) break;
      at = text.find('\n', end);
      if (at == std::string::npos) break;
      ++at;
    }
    health = 100;
    weapon = Weapon::Pistol;
    ammunition = 0;
    sector = wave = 0;
    combo = 0;
    audio().startTune(tunes::chase);
    enterSector();
  }

  void update(float dt) override {
    clock += dt;
    particles.update(dt);
    shake = std::max(0.0f, shake - dt * 3);
    messageLeft = std::max(0.0f, messageLeft - dt);
    dashLeft = std::max(0.0f, dashLeft - dt);
    dashReady = std::min(1.0f, dashReady + dt / 1.6f);
    comboLeft -= dt;
    if (comboLeft < 0) combo = 0;
    moveHero(dt);
    aimAndShoot(dt);
    moveShots(dt);
    moveFoes(dt);
    takeItems();
    foes.removeIf([](const Enemy& foe) { return foe.health <= 0; });
    if (foes.isEmpty() && toSpawn == 0 && (waveIn -= dt) <= 0) nextWave();
    if (toSpawn > 0 && (spawnIn -= dt) <= 0) spawnFoe();
    const Vec2 view = {static_cast<float>(width()), static_cast<float>(height())};
    const Vec2 goal = hero - view / 2;
    camera = {std::clamp(goal.x, 0.0f, std::max(0.0f, map.width() * tile - view.x)), std::clamp(goal.y, -40.0f, std::max(0.0f, map.height() * tile - view.y + 40))};
  }

  void draw(Painter& painter) override {
    static constexpr uint32_t floors[][2] = {{0x141C22, 0x33434F}, {0x16231B, 0x3C5B45}, {0x231A16, 0x5E4639}, {0x1A1626, 0x463C66}};
    const auto& look = floors[static_cast<size_t>(sector) % 4];
    painter.clear(rgb(look[0]));
    const Vec2 view = camera + Vec2{random().between(-6, 6), random().between(-6, 6)} * shake;
    const int offsetX = static_cast<int>(std::floor(view.x)), offsetY = static_cast<int>(std::floor(view.y));
    for (int y = offsetY / tile - 1; y <= (offsetY + height()) / tile; ++y) {
      for (int x = offsetX / tile - 1; x <= (offsetX + width()) / tile; ++x) {
        const int px = x * tile - offsetX, py = y * tile - offsetY;
        switch (map.at(x, y, ' ')) {
          case '#':
            painter.fillBox(px, py, tile, tile, rgb(look[1]));
            painter.fillBox(px, py, tile, 4, mixColors(rgb(look[1]), paint::white, 7));
            break;
          case '~':
            painter.fillBox(px, py, tile, tile, rgb(0x12466B));
            painter.fillBox(px + 6 + static_cast<int>(6 * std::sin(clock * 2 + static_cast<float>(x + y))), py + 18, 18, 2, paint::blue);
            break;
          case 'T':
            painter.fillBox(px + 3, py + 3, tile - 6, tile - 6, paint::brown);
            painter.drawBox(px + 3, py + 3, tile - 6, tile - 6, paint::sand, 3);
            break;
          case '.':
            if ((x * 5 + y * 3) % 7 == 0) painter.fillBox(px + 18, py + 18, 3, 3, rgb(look[1]));
            break;
          default:
            break;
        }
      }
    }
    for (const Item& item : items) drawItem(painter, item, item.at - view);
    for (const Enemy& foe : foes) drawFoe(painter, foe, foe.at - view);
    for (const Shot& shot : shots) painter.fillCircle(shot.at.x - view.x, shot.at.y - view.y, shot.isRocket ? 6 : shot.isHostile ? 5 : 3.5f, shot.color);
    const Vec2 at = hero - view;
    if (hurtLeft <= 0 || std::fmod(hurtLeft, 0.14f) > 0.06f) {
      painter.line(at, at + Vec2::fromAngle(aim, 24), paint::fog, 6);
      painter.fillCircle(at.x, at.y, 13, dashLeft > 0 ? paint::white : paint::cyan);
      painter.fillCircle(at.x, at.y, 7, rgb(0x0B3540));
    }
    particles.draw(painter, view);
    stick.draw(painter, paint::steel);
    painter.fillRounded(125, 462, 160, 12, 6, paint::slate);
    painter.fillRounded(125, 462, std::max(12, 160 * health / 100), 12, 6, health > 35 ? paint::green : paint::red);
    painter.fillBox(145, 480, static_cast<int>(120 * dashReady), 4, dashReady >= 1 ? paint::cyan : paint::steel);
    const WeaponInfo& info = weapons[static_cast<int>(weapon)];
    painter.text(205, 432, weapon == Weapon::Pistol ? info.name : std::string(info.name) + " " + std::to_string(ammunition), fonts::caption, info.color, Align::Center);
    if (messageLeft > 0) painter.text(width() / 2, 100, message, fonts::title, paint::white, Align::Center);
    if (combo > 2) painter.text(width() / 2, 60, "x" + std::to_string(1 + combo / 5), fonts::body, paint::amber, Align::Center);
    drawHud(painter, std::to_string(score()), "wave " + std::to_string(wave), paint::fog);
  }

  std::string statusLine() const override { return "Sector " + std::to_string(sector + 1) + ", wave " + std::to_string(wave) + ", score " + std::to_string(score()); }

 private:
  struct Shot {
    Vec2 at, way;
    int damage = 1;
    float left = 1;
    bool isHostile = false, isRocket = false;
    uint16_t color = 0;
  };
  struct Enemy {
    Vec2 at, way;
    Foe kind = Foe::Grunt;
    int health = 1;
    float reload = 1, think = 0, flash = 0;
  };
  struct Item {
    Vec2 at;
    char kind = 'h';
    float left = 14;
    bool isTaken = false;
  };

  static bool blocksFeet(char kind) { return kind == '#' || kind == 'T' || kind == '~'; }
  static bool blocksShots(char kind) { return kind == '#' || kind == 'T'; }
  char tileAt(Vec2 at) const { return map.at(static_cast<int>(std::floor(at.x / tile)), static_cast<int>(std::floor(at.y / tile))); }

  void enterSector() {
    if (maps.empty()) return finish("The map file has no maps");
    map = maps[static_cast<size_t>(sector) % maps.size()];
    hero = freeSpot({map.width() * tile / 2.0f, map.height() * tile / 2.0f});
    foes.clear();
    shots.clear();
    items.clear();
    toSpawn = 0;
    waveIn = 1.2f;
    message = "Sector " + std::to_string(sector + 1);
    messageLeft = 1.8f;
  }

  Vec2 freeSpot(Vec2 near) {
    for (int tries = 0; tries < 300; ++tries) {
      const float reach = 20.0f + static_cast<float>(tries) * 2;
      const Vec2 at = near + Vec2{random().between(-reach, reach), random().between(-reach, reach)};
      const Vec2 middle = {(std::floor(at.x / tile) + 0.5f) * tile, (std::floor(at.y / tile) + 0.5f) * tile};
      if (!blocksFeet(tileAt(middle))) return middle;
    }
    return near;
  }

  void nextWave() {
    ++wave;
    if (wave > 1 && (wave - 1) % 4 == 0) {
      ++sector;
      addScore(200);
      health = std::min(100, health + 30);
      audio().play(sounds::win);
      enterSector();
    }
    toSpawn = 5 + wave * 2;
    toSpawn = std::min(toSpawn, 34);
    spawnIn = 0.4f;
    waveIn = 1.5f;
  }

  void spawnFoe() {
    if (foes.isFull()) return;
    spawnIn = std::max(0.18f, 0.7f - 0.03f * static_cast<float>(wave));
    // At some distance, so that nobody appears on top of the hero.
    Vec2 at = hero;
    for (int tries = 0; tries < 60 && distance(at, hero) < 230; ++tries) at = freeSpot({random().between(60, map.width() * tile - 60.0f), random().between(60, map.height() * tile - 60.0f)});
    const int dice = random().below(std::min(100, 40 + wave * 8));
    const Foe kind = dice < 42 ? Foe::Grunt : dice < 64 ? Foe::Runner : dice < 88 ? Foe::Gunner : Foe::Brute;
    const float strength = 1 + 0.06f * static_cast<float>(wave);
    foes.add({at, {}, kind, static_cast<int>(static_cast<float>(foeInfos[static_cast<int>(kind)].health) * strength), random().between(0.8f, 2), 0, 0});
    particles.burst(random(), at, foeInfos[static_cast<int>(kind)].color, 10, 80);
    --toSpawn;
  }

  void moveHero(float dt) {
    hurtLeft = std::max(0.0f, hurtLeft - dt);
    stick.update(touch(), {0, 0, static_cast<float>(width()), static_cast<float>(height())});
    Vec2 way = stick.value();
    if (option("control") == 1) way = Vec2{tilt().steer(), -tilt().pull()}.limited(1);
    if (way.length() > 0.15f) heading = way.normalized();
    if (touch().tapped && dashReady >= 1) {
      dashReady = 0;
      dashLeft = 0.17f;
      audio().play({Wave::Noise, 3000, 800, 0.15f, 0.3f});
    }
    const Vec2 speed = dashLeft > 0 ? heading * 560 : way * 165;
    Box box = {hero.x - 11, hero.y - 11, 22, 22};
    map.move(box, speed * dt, tile, blocksFeet);
    hero = box.center();
    if (dashLeft > 0) particles.add(hero, {}, paint::cyan, 0.25f, 9);
  }

  void aimAndShoot(float dt) {
    reload -= dt;
    const Enemy* target = nullptr;
    float nearest = 330;
    for (const Enemy& foe : foes) {
      const float away = distance(foe.at, hero);
      if (away < nearest && sees(hero, foe.at)) nearest = away, target = &foe;
    }
    if (!target) {
      if (heading.length() > 0.5f) aim = heading.angle();
      return;
    }
    const WeaponInfo& info = weapons[static_cast<int>(weapon)];
    // Aims where the target will be.
    aim = (target->at + target->way * (nearest / info.speed) - hero).angle();
    if (reload > 0) return;
    reload = info.interval;
    for (int pellet = 0; pellet < info.pellets; ++pellet) {
      const float turn = aim + random().between(-info.spread, info.spread);
      shots.add({hero + Vec2::fromAngle(aim, 22), Vec2::fromAngle(turn, info.speed), info.damage, 0.85f, false, weapon == Weapon::Rocket, info.color});
    }
    audio().play(weapon == Weapon::Rocket ? sounds::laser : weapon == Weapon::Scatter ? Sound{Wave::Noise, 2000, 500, 0.12f, 0.4f} : Sound{Wave::Square, 1000, 420, 0.05f, 0.14f});
    if (weapon != Weapon::Pistol && --ammunition <= 0) weapon = Weapon::Pistol;
  }

  bool sees(Vec2 from, Vec2 to) const {
    const float away = distance(from, to);
    const Vec2 step = (to - from).normalized() * 14;
    Vec2 at = from;
    for (float done = 0; done < away; done += 14, at += step) {
      if (blocksShots(tileAt(at))) return false;
    }
    return true;
  }

  void moveShots(float dt) {
    for (Shot& shot : shots) {
      shot.at += shot.way * dt;
      shot.left -= dt;
      if (shot.isRocket) particles.add(shot.at, {}, paint::fog, 0.3f, 4);
      const int x = static_cast<int>(std::floor(shot.at.x / tile)), y = static_cast<int>(std::floor(shot.at.y / tile));
      if (blocksShots(map.at(x, y))) {
        if (map.at(x, y) == 'T' && !shot.isHostile) breakCrate(x, y);
        shot.left = 0;
        particles.burst(random(), shot.at, shot.color, 3, 70, 0.2f);
      }
      if (shot.isHostile) {
        if (shot.left > 0 && circlesTouch(shot.at, 5, hero, 12)) {
          shot.left = 0;
          hurt(9);
        }
      } else {
        for (Enemy& foe : foes) {
          if (shot.left <= 0 || foe.health <= 0 || !circlesTouch(shot.at, 4, foe.at, foeInfos[static_cast<int>(foe.kind)].radius)) continue;
          shot.left = 0;
          if (!shot.isRocket) strike(foe, shot.damage);
        }
      }
      if (shot.left <= 0 && shot.isRocket) explode(shot.at);
    }
    shots.removeIf([](const Shot& shot) { return shot.left <= 0; });
  }

  void explode(Vec2 at) {
    particles.burst(random(), at, paint::orange, 26, 230, 0.6f);
    audio().play(sounds::explosion);
    shake = 1;
    for (Enemy& foe : foes) {
      if (foe.health > 0 && distance(foe.at, at) < 75) strike(foe, 9);
    }
  }

  void strike(Enemy& foe, int damage) {
    foe.health -= damage;
    foe.flash = 0.08f;
    if (foe.health > 0) return;
    const FoeInfo& info = foeInfos[static_cast<int>(foe.kind)];
    ++combo;
    comboLeft = 2.5f;
    addScore(info.points * (1 + combo / 5));
    particles.burst(random(), foe.at, info.color, foe.kind == Foe::Brute ? 30 : 14, 170, 0.7f);
    audio().play(foe.kind == Foe::Brute ? sounds::explosion : sounds::hit);
    if (random().chance(foe.kind == Foe::Brute ? 0.8f : 0.14f)) items.add({foe.at, "hsra"[random().below(4)]});
  }

  void breakCrate(int x, int y) {
    map.set(x, y, '.');
    const Vec2 middle = {(x + 0.5f) * tile, (y + 0.5f) * tile};
    particles.burst(random(), middle, paint::brown, 14, 130);
    audio().play(sounds::hit);
    items.add({middle, "hhsra"[random().below(5)]});
  }

  void moveFoes(float dt) {
    grid.clear();
    for (size_t index = 0; index < foes.size(); ++index) grid.add(foes[index].at, static_cast<uint16_t>(index));
    for (size_t index = 0; index < foes.size(); ++index) {
      Enemy& foe = foes[index];
      const FoeInfo& info = foeInfos[static_cast<int>(foe.kind)];
      foe.flash = std::max(0.0f, foe.flash - dt);
      const Vec2 toHero = hero - foe.at;
      const float away = toHero.length();
      const bool seesHero = away < 420 && sees(foe.at, hero);
      if ((foe.think -= dt) <= 0) {
        foe.think = random().between(0.25f, 0.6f);
        Vec2 way = toHero.normalized();
        if (!seesHero) way = wayAround(foe.at);
        if (foe.kind == Foe::Gunner && seesHero && away < 190) way = way.perpendicular() * (random().chance(0.5f) ? 1.0f : -1.0f);
        if (foe.kind == Foe::Runner) way = way.rotated(random().between(-0.6f, 0.6f));
        foe.way = way * info.speed * (1 + 0.02f * static_cast<float>(wave));
      }
      Vec2 push;
      grid.nearby(foe.at, info.radius * 2, [&](uint16_t other) {
        if (other == index) return;
        const Vec2 apart = foe.at - foes[other].at;
        const float gap = apart.length(), wanted = info.radius + foeInfos[static_cast<int>(foes[other].kind)].radius;
        if (gap < wanted && gap > 0.01f) push += apart * ((wanted - gap) / gap * 6);
      });
      const float half = std::min(info.radius, 16.0f);
      Box box = {foe.at.x - half, foe.at.y - half, 2 * half, 2 * half};
      const TileMap::Contact contact = map.move(box, (foe.way + push) * dt, tile, blocksFeet);
      foe.at = box.center();
      if (contact.left || contact.right || contact.top || contact.bottom) foe.think = std::min(foe.think, 0.12f);
      if (foe.kind == Foe::Gunner && seesHero && (foe.reload -= dt) <= 0) {
        foe.reload = random().between(1.2f, 2.2f);
        shots.add({foe.at, toHero.normalized() * 205, 1, 2.4f, true, false, paint::red});
        audio().play({Wave::Saw, 500, 300, 0.07f, 0.15f});
      }
      if (circlesTouch(foe.at, info.radius, hero, 12)) hurt(info.damage);
    }
  }

  // Follows the open neighbour tile that lies closest to the hero. The maps are open enough for that.
  Vec2 wayAround(Vec2 from) {
    static constexpr int steps[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    const int x = static_cast<int>(from.x / tile), y = static_cast<int>(from.y / tile);
    Vec2 best;
    float least = 1e9f;
    for (const auto& step : steps) {
      if (blocksFeet(map.at(x + step[0], y + step[1])) || blocksFeet(map.at(x + step[0], y)) || blocksFeet(map.at(x, y + step[1]))) continue;
      const Vec2 middle = {(x + step[0] + 0.5f) * tile, (y + step[1] + 0.5f) * tile};
      const float cost = distance(middle, hero) + random().between(0, 60);
      if (cost < least) least = cost, best = (middle - from).normalized();
    }
    return best;
  }

  void takeItems() {
    for (Item& item : items) {
      item.left -= stepTime();
      if (!circlesTouch(item.at, 14, hero, 14)) continue;
      item.isTaken = true;
      audio().play(sounds::powerUp);
      if (item.kind == 'h') health = std::min(100, health + 25);
      if (item.kind == 's') take(Weapon::Scatter);
      if (item.kind == 'r') take(Weapon::Rapid);
      if (item.kind == 'a') take(Weapon::Rocket);
    }
    items.removeIf([](const Item& item) { return item.isTaken || item.left < 0; });
  }
  float stepTime() const { return 1 / 60.0f; }

  void take(Weapon chosen) {
    const int amount = weapons[static_cast<int>(chosen)].ammunition;
    ammunition = weapon == chosen ? ammunition + amount : amount;
    weapon = chosen;
  }

  void hurt(int damage) {
    if (hurtLeft > 0 || dashLeft > 0 || isOver()) return;
    health -= damage;
    hurtLeft = 0.7f;
    shake = 0.8f;
    combo = 0;
    audio().play(sounds::hurt);
    if (health > 0) return;
    health = 0;
    audio().stopTune();
    particles.burst(random(), hero, paint::cyan, 40, 220, 1);
    finish("Overwhelmed in wave " + std::to_string(wave));
  }

  static void drawItem(Painter& painter, const Item& item, Vec2 at) {
    if (item.left < 3 && std::fmod(item.left, 0.3f) < 0.12f) return;
    const uint16_t color = item.kind == 'h' ? paint::green : item.kind == 's' ? paint::orange : item.kind == 'r' ? paint::cyan : paint::red;
    painter.fillRounded(static_cast<int>(at.x) - 13, static_cast<int>(at.y) - 13, 26, 26, 7, color);
    if (item.kind == 'h') {
      painter.fillBox(static_cast<int>(at.x) - 2, static_cast<int>(at.y) - 8, 5, 17, paint::black);
      painter.fillBox(static_cast<int>(at.x) - 8, static_cast<int>(at.y) - 2, 17, 5, paint::black);
    } else {
      painter.text(static_cast<int>(at.x), static_cast<int>(at.y) - 13, item.kind == 's' ? "S" : item.kind == 'r' ? "R" : "X", fonts::caption, paint::black, Align::Center);
    }
  }

  void drawFoe(Painter& painter, const Enemy& foe, Vec2 at) const {
    const FoeInfo& info = foeInfos[static_cast<int>(foe.kind)];
    const uint16_t color = foe.flash > 0 ? paint::white : info.color;
    const float turn = (hero - foe.at).angle();
    if (foe.kind == Foe::Runner) {
      painter.fillTriangle(at + Vec2::fromAngle(turn, 14), at + Vec2::fromAngle(turn + 2.4f, 12), at + Vec2::fromAngle(turn - 2.4f, 12), color);
    } else {
      painter.fillCircle(at.x, at.y, info.radius, color);
      if (foe.kind == Foe::Gunner) painter.line(at, at + Vec2::fromAngle(turn, 21), paint::fog, 5);
      if (foe.kind == Foe::Brute) painter.drawCircle(at.x, at.y, info.radius, shade(info.color, 0.5f), 5);
    }
    for (const float side : {-0.5f, 0.5f}) {
      const Vec2 eye = at + Vec2::fromAngle(turn + side, info.radius * 0.6f);
      painter.fillCircle(eye.x, eye.y, info.radius * 0.18f + 0.8f, paint::black);
    }
  }

  std::vector<TileMap> maps;
  TileMap map;
  SpatialGrid grid{1000, 700, 48};
  Vec2 hero, heading{1, 0}, camera;
  VirtualStick stick{46};
  Pool<Enemy, 40> foes;
  Pool<Shot, 80> shots;
  Pool<Item, 12> items;
  Particles particles;
  Weapon weapon = Weapon::Pistol;
  std::string message;
  int health = 100, ammunition = 0, sector = 0, wave = 0, toSpawn = 0, combo = 0;
  float aim = 0, reload = 0, waveIn = 0, spawnIn = 0, hurtLeft = 0, dashLeft = 0, dashReady = 1, comboLeft = 0, shake = 0, messageLeft = 0, clock = 0;
};

const GameRegistration registration({"arena", "Arena", icons::swords, GameCategory::Action, 20,
                                     "Four battlegrounds, four weapons and far too many enemies. How many waves can you stand?",
                                     "Drag anywhere to walk. The nearest enemy in sight is aimed at and shot by itself, so your job is to stay on the move. A quick tap dashes in the "
                                     "direction you walk, through enemies and shots; the thin bar shows when the next dash is ready. Break crates for weapons and health. Kills in quick "
                                     "succession multiply your points.",
                                     ScoreKind::Points, {}, true, false, {{"control", "Walking", {"Drag", "Tilt"}}}, [] { return std::make_unique<ArenaGame>(); }});

}  // namespace

}  // namespace cyborg
