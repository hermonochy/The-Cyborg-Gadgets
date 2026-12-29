#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int textureSize = 32, textureCount = 6;
constexpr float fieldOfView = 0.72f;  // Half the width of the view at distance one.

// # brick, H hull plates, R rock, T terminal; D door, L door that needs the key, K key, E exit; S start, looking right;
// g guard, d drone, b brute; h health, a ammunition, s scatter gun, p plasma gun.
constexpr const char* builtInMaps =
    "####################\n#S....#......#.....#\n#.....#..g...D..h..#\n#.....D......#.....#\n#.....#......#######\n####D##..a...#.....#\n#......#####D#..g..#\n#..g...#.....#.....#\n#......D..g..D.....#\n#..h...#.....#..a..#\n"
    "########..s..###D###\n#......#.....#.....#\n#..g...###D###..g..#\n#......D.....D.....#\n#..a...#..h..#....E#\n####################\n---\n"
    "HHHHHHHHHHHHHHHHHHHHHH\nHS...H........H......H\nH....D..d..d..D..a...H\nH....H........H......H\nHHDHHHHHHDHHHHHHHDHHHH\nH.......H..H.........H\nH..g....H..H...g..g..H\nH.......D..D.........H\nH..h....H..H....s....H\nHHHHDHHHH..HHHHHDHHHHH\n"
    "H......H....H........H\nH..K...H.dd.H...h....H\nH...g..H....H....g...H\nH......D....D........H\nHHHHHHHHHLHHHHHHHHHHHH\nH...a....g......g....H\nH..T..T..........h..EH\nHHHHHHHHHHHHHHHHHHHHHH\n---\n"
    "RRRRRRRRRRRRRRRRRRRRRRRR\nRS......RRRRR.....RRRRRR\nR.......RRR....d...RRRRR\nR...a...D....RRR....RRRR\nRRR....RRR..RRRRR...h.RR\nRRRR..RRRR..RRRRRR....RR\nRRR....RRR...g.....d...R\nRR..g...RRRR.......RRR.R\n"
    "RR......RRRRRR..RRRRRR.R\nRRR.h..RRR..p...RRRRR..R\nRRRR..RRRR......RRRR..RR\nRRR...RRRRRRD.RRRRR..RRR\nRR..g....RRR...b..R..RRR\nRR...........g....D..RRR\nRRRR....RRRR......R.a.RR\nRRRRRRRRRRRRRRREERRRRRRR\n---\n"
    "HHHHHHHHHHHHHHHHHHHHHHHH\nHS.....H......H........H\nH......D..g...D...d..h.H\nH......H......H........H\nHHH.HHHHH.HHHHHHH.HHHHHH\nH..................d...H\nH.a..T..g...T...g..T...H\nH......................H\nHHHHDHHHHHHHDHHHHHHDHHHH\n"
    "H.......H.......H......H\nH..b....H..K.b..H...p..H\nH.......H.......H......H\nH.h.....HHHHHHHHH......H\nHHHHLHHHHHHHHHHHHHHDHHHH\nH.....g.....b.....g....H\nH..a...............a..EH\nHHHHHHHHHHHHHHHHHHHHHHHH\n---\n"
    "TTTTTTTTTTTTTTTTTTTTTTTT\nTS.........T...........T\nT....T.....D...d...d...T\nT..........T...........T\nTT..TTTTTTTTTTT.TTTTTTTT\nT........T......T......T\nT..h..g..T..b...D..aa..T\nT........D......T..p...T\n"
    "TTTTDTTTTT......TTTTTTTT\nT.......TTTTDTTTTT.....T\nT.d...d.T.......TT.....T\nT.......D..b.b..D...h..T\nT..s....T.......TT.....T\nTTTTDTTTTTTTDTTTTTTDTTTT\nT..........bb.........ET\nT..h...g........g...a.ET\nTTTTTTTTTTTTTTTTTTTTTTTT\n";

enum class Weapon : uint8_t { Pistol, Scatter, Plasma };
struct WeaponInfo {
  const char* name;
  float interval;
  int cost, pellets, damage;
  float spread;
};
constexpr WeaponInfo weapons[] = {{"Pistol", 0.34f, 1, 1, 6, 0.01f}, {"Scatter", 0.8f, 3, 6, 5, 0.09f}, {"Plasma", 0.14f, 1, 1, 5, 0.03f}};

enum class Foe : uint8_t { Guard, Drone, Brute };
struct FoeInfo {
  int health, damage, points;
  float speed, size, reload, range;
};
constexpr FoeInfo foeInfos[] = {{16, 7, 50, 1.1f, 0.8f, 1.6f, 7}, {9, 5, 40, 1.9f, 0.5f, 1.3f, 6}, {55, 16, 150, 0.8f, 1.05f, 2.1f, 8}};

class StationGame : public Game {
 public:
  void start() override {
    makeTextures();
    makeSprites();
    maps.clear();
    const std::string text = asset("maps.txt", builtInMaps);
    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find("---", at);
      const TileMap parsed = TileMap::fromText(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
      if (parsed.width() > 4 && parsed.height() > 4) maps.push_back(parsed);
      if (end == std::string::npos) break;
      at = text.find('\n', end);
      if (at == std::string::npos) break;
      ++at;
    }
    depths.assign(static_cast<size_t>(width()), 0);
    health = 100;
    ammunition = 30;
    hasScatter = hasPlasma = false;
    weapon = Weapon::Pistol;
    deck = 0;
    enterDeck();
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    flash = std::max(0.0f, flash - dt * 6);
    pain = std::max(0.0f, pain - dt * 1.6f);
    // The guns recharge a little by themselves, so that nobody is left without a chance.
    if (ammunition < 6 && (recharge += dt) > 1.5f) recharge = 0, ++ammunition;
    steer(dt);
    if ((reload -= dt) <= 0 && wantsFire) shoot();
    wantsFire = false;
    for (Door& door : doors) moveDoor(door, dt);
    for (Enemy& foe : foes) moveFoe(foe, dt);
    for (Bolt& bolt : bolts) moveBolt(bolt, dt);
    bolts.removeIf([](const Bolt& bolt) { return bolt.left <= 0; });
    foes.removeIf([](const Enemy& foe) { return foe.health <= 0 && foe.dyingFor > 0.45f; });
    pickUp();
  }

  void draw(Painter& painter) override {
    drawWorld(painter);
    drawThings(painter);
    drawWeapon(painter);
    if (pain > 0) painter.tintBox(0, 0, width(), height(), paint::red, static_cast<int>(pain * 14));
    drawPanel(painter);
  }

  std::string statusLine() const override { return "Deck " + std::to_string(deck + 1) + " of " + std::to_string(maps.size()) + ", score " + std::to_string(score()); }

  void save(JsonObject target) const override {
    target["deck"] = deck;
    target["health"] = std::max(health, 25);
    target["ammunition"] = std::max(ammunition, 20);
    target["scatter"] = hasScatter;
    target["plasma"] = hasPlasma;
    target["score"] = deckScore;
  }

  // A saved game goes on at the start of its deck.
  bool load(JsonObjectConst saved) override {
    const int wanted = saved["deck"] | -1;
    if (wanted < 0 || wanted >= static_cast<int>(maps.size())) return false;
    deck = wanted;
    health = std::clamp(saved["health"] | 100, 1, 100);
    ammunition = std::clamp(saved["ammunition"] | 30, 0, 200);
    hasScatter = saved["scatter"] | false;
    hasPlasma = saved["plasma"] | false;
    setScore(saved["score"] | 0);
    enterDeck();
    return true;
  }

 private:
  struct Door {
    int x = 0, y = 0;
    float open = 0, stays = 0;
    bool needsKey = false;
  };
  struct Enemy {
    Vec2 at;
    Foe kind = Foe::Guard;
    int health = 1;
    float reload = 1, think = 0, hurt = 0, dyingFor = 0;
    Vec2 way;
    bool isAwake = false, canShoot = false;
  };
  struct Bolt {
    Vec2 at, way;
    int damage = 5;
    float left = 4;
    bool isOwn = false;
  };
  struct Thing {
    Vec2 at;
    char kind = 'h';
    bool isTaken = false;
  };

  static bool isWallKind(char kind) { return kind == '#' || kind == 'H' || kind == 'R' || kind == 'T' || kind == 'E'; }
  const Door* doorAt(int x, int y) const {
    for (const Door& door : doors) {
      if (door.x == x && door.y == y) return &door;
    }
    return nullptr;
  }
  bool blocks(int x, int y) const {
    const char kind = map.at(x, y, '#');
    if (isWallKind(kind)) return true;
    if (kind != 'D' && kind != 'L') return false;
    const Door* door = doorAt(x, y);
    return door && door->open < 0.75f;
  }
  bool isBlocked(Vec2 at, float radius) const {
    for (const float dx : {-radius, radius}) {
      for (const float dy : {-radius, radius}) {
        if (blocks(static_cast<int>(std::floor(at.x + dx)), static_cast<int>(std::floor(at.y + dy)))) return true;
      }
    }
    return false;
  }
  void slide(Vec2& at, Vec2 way, float radius) const {
    if (!isBlocked({at.x + way.x, at.y}, radius)) at.x += way.x;
    if (!isBlocked({at.x, at.y + way.y}, radius)) at.y += way.y;
  }

  void enterDeck() {
    if (maps.empty()) return finish("The map file has no maps");
    map = maps[static_cast<size_t>(deck)];
    doors.clear();
    foes.clear();
    bolts.clear();
    things.clear();
    hasKey = false;
    hero = {1.5f, 1.5f};
    angle = 0;
    deckScore = score();
    for (int y = 0; y < map.height(); ++y) {
      for (int x = 0; x < map.width(); ++x) {
        const char kind = map.at(x, y);
        const Vec2 middle = {x + 0.5f, y + 0.5f};
        if (kind == 'D' || kind == 'L') doors.push_back({x, y, 0, 0, kind == 'L'});
        if (kind == 'S') hero = middle;
        if (kind == 'g' || kind == 'd' || kind == 'b') {
          const Foe type = kind == 'g' ? Foe::Guard : kind == 'd' ? Foe::Drone : Foe::Brute;
          foes.add({middle, type, foeInfos[static_cast<int>(type)].health + 2 * deck, 1, 0, 0, 0, {}, false});
        }
        if (std::string("hasKp").find(kind) != std::string::npos) things.add({middle, kind});
        if (!isWallKind(kind) && kind != 'D' && kind != 'L') map.set(x, y, '.');
      }
    }
    say("Deck " + std::to_string(deck + 1));
  }

  // The left part of the screen is a stick: up and down walk, sideways turns. The right part fires while it is held,
  // and sliding there turns as well. Tilting can take over the turning.
  void steer(float dt) {
    const auto w = static_cast<float>(width()), h = static_cast<float>(height());
    stick.update(touch(), {0, 0, w * 0.62f, h});
    const Vec2 way = stick.value();
    float turn = std::copysign(way.x * way.x, way.x) * 2.6f;
    const bool isOnTrigger = touch().isDown && touch().start.x >= w * 0.62f;
    if (isOnTrigger) {
      turn += touch().moved.x / dt * 0.011f;
      wantsFire = true;
    }
    if (touch().tapped && touch().start.x < w * 0.62f) wantsFire = true;
    if (touch().tapped && touch().start.y > h - 45 && touch().start.x > w * 0.3f && touch().start.x < w * 0.62f) {
      changeWeapon();
      wantsFire = false;
    }
    if (option("control") == 1) turn += tilt().steer() * 2.8f;
    angle = wrapAngle(angle + turn * dt);
    const Vec2 forward = Vec2::fromAngle(angle);
    const Vec2 step = forward * (-way.y * 2.7f * dt);
    walked += step.length();
    slide(hero, step, 0.22f);
    // Doors open for whoever comes close.
    for (Door& door : doors) {
      if (distance({door.x + 0.5f, door.y + 0.5f}, hero) > 1.35f) continue;
      if (door.needsKey && !hasKey) {
        if (messageLeft <= 0) say("Find the key card");
        continue;
      }
      if (door.stays <= 0) audio().play({Wave::Noise, 500, 900, 0.3f, 0.3f});
      door.stays = 2.5f;
    }
    const int x = static_cast<int>(hero.x + forward.x * 0.75f), y = static_cast<int>(hero.y + forward.y * 0.75f);
    if (map.at(x, y) == 'E') leaveDeck();
  }

  void leaveDeck() {
    addScore(300);
    audio().play(sounds::win);
    if (++deck >= static_cast<int>(maps.size())) {
      addScore(health * 5);
      return finish("The station is yours again!");
    }
    health = std::min(100, health + 20);
    enterDeck();
  }

  void changeWeapon() {
    do {
      weapon = static_cast<Weapon>((static_cast<int>(weapon) + 1) % 3);
    } while ((weapon == Weapon::Scatter && !hasScatter) || (weapon == Weapon::Plasma && !hasPlasma));
    audio().play(sounds::tick);
  }

  void shoot() {
    const WeaponInfo& info = weapons[static_cast<int>(weapon)];
    if (ammunition < info.cost) {
      reload = 0.4f;
      audio().play({Wave::Square, 160, 120, 0.05f, 0.3f});
      if (messageLeft <= 0) say("No ammunition");
      return;
    }
    ammunition -= info.cost;
    reload = info.interval;
    flash = 1;
    audio().play(weapon == Weapon::Plasma ? Sound{Wave::Saw, 1300, 500, 0.12f, 0.35f} : Sound{Wave::Noise, weapon == Weapon::Scatter ? 1500.0f : 2600.0f, 300, 0.2f, 0.6f});
    // A little help with aiming: the shot leans towards an enemy close to the middle of the view.
    float aim = angle, best = 0.14f;
    for (const Enemy& foe : foes) {
      const float off = wrapAngle((foe.at - hero).angle() - angle);
      if (foe.health > 0 && std::fabs(off) < best && sees(hero, foe.at)) best = std::fabs(off), aim = angle + off;
    }
    if (weapon == Weapon::Plasma) {
      bolts.add({hero + Vec2::fromAngle(aim, 0.3f), Vec2::fromAngle(aim, 9), info.damage, 2.5f, true});
    } else {
      for (int pellet = 0; pellet < info.pellets; ++pellet) hitAlong(aim + random().between(-info.spread, info.spread), info.damage);
    }
    for (Enemy& foe : foes) {
      if (distance(foe.at, hero) < 7) foe.isAwake = true;  // They heard that.
    }
  }

  void hitAlong(float direction, int damage) {
    const Vec2 ray = Vec2::fromAngle(direction);
    Enemy* struck = nullptr;
    float nearest = 20;
    for (Enemy& foe : foes) {
      const Vec2 way = foe.at - hero;
      const float along = way.dot(ray), aside = std::fabs(way.cross(ray));
      if (foe.health > 0 && along > 0 && along < nearest && aside < foeInfos[static_cast<int>(foe.kind)].size * 0.38f && sees(hero, foe.at)) nearest = along, struck = &foe;
    }
    if (struck) wound(*struck, damage);
  }

  void wound(Enemy& foe, int damage) {
    foe.health -= damage;
    foe.hurt = 0.12f;
    foe.isAwake = true;
    audio().play(sounds::hit);
    if (foe.health > 0) return;
    addScore(foeInfos[static_cast<int>(foe.kind)].points);
    audio().play(foe.kind == Foe::Guard ? sounds::hurt : sounds::explosion);
    if (random().chance(0.35f)) things.add({foe.at, random().chance(0.6f) ? 'a' : 'h'});
  }

  bool sees(Vec2 from, Vec2 to) const {
    const float away = distance(from, to);
    const Vec2 step = (to - from).normalized() * 0.2f;
    Vec2 at = from;
    for (float done = 0; done < away; done += 0.2f, at += step) {
      if (blocks(static_cast<int>(at.x), static_cast<int>(at.y))) return false;
    }
    return true;
  }

  void moveDoor(Door& door, float dt) {
    door.stays = std::max(0.0f, door.stays - dt);
    const bool isInTheWay = distance(hero, {door.x + 0.5f, door.y + 0.5f}) < 0.8f;
    door.open = approach(door.open, door.stays > 0 || (isInTheWay && door.open > 0) ? 1.0f : 0.0f, dt * 2.4f);
  }

  void moveFoe(Enemy& foe, float dt) {
    foe.hurt = std::max(0.0f, foe.hurt - dt);
    if (foe.health <= 0) {
      foe.dyingFor += dt;
      return;
    }
    const FoeInfo& info = foeInfos[static_cast<int>(foe.kind)];
    const Vec2 toHero = hero - foe.at;
    const float away = toHero.length();
    if (away > 14) return;
    if ((foe.think -= dt) <= 0) {
      foe.think = random().between(0.25f, 0.7f);
      const bool canSee = sees(foe.at, hero);
      if (canSee && away < 9) foe.isAwake = true;
      if (!foe.isAwake) return;
      foe.way = toHero.normalized().rotated(canSee ? random().between(-0.7f, 0.7f) : random().between(-1.4f, 1.4f)) * info.speed;
      if (canSee && away < 2.2f && foe.kind != Foe::Brute) foe.way = foe.way * -0.6f;
      foe.canShoot = canSee;
    }
    slide(foe.at, foe.way * dt, 0.28f);
    if (!foe.isAwake || !foe.canShoot || away > info.range || (foe.reload -= dt) > 0) return;
    foe.reload = info.reload * random().between(0.8f, 1.3f);
    bolts.add({foe.at + toHero.normalized() * 0.35f, toHero.normalized().rotated(random().between(-0.07f, 0.07f)) * (foe.kind == Foe::Brute ? 3.6f : 4.6f), info.damage, 4, false});
    audio().play({Wave::Saw, 700, 250, 0.15f, std::clamp(0.5f - away * 0.05f, 0.1f, 0.4f)});
  }

  void moveBolt(Bolt& bolt, float dt) {
    bolt.at += bolt.way * dt;
    bolt.left -= dt;
    if (blocks(static_cast<int>(bolt.at.x), static_cast<int>(bolt.at.y))) bolt.left = 0;
    if (bolt.isOwn) {
      for (Enemy& foe : foes) {
        if (bolt.left <= 0 || foe.health <= 0 || !circlesTouch(bolt.at, 0.1f, foe.at, 0.32f)) continue;
        bolt.left = 0;
        wound(foe, bolt.damage);
      }
    } else if (circlesTouch(bolt.at, 0.1f, hero, 0.25f)) {
      bolt.left = 0;
      health -= bolt.damage;
      pain = 1;
      audio().play(sounds::hurt);
      if (health > 0) return;
      health = 0;
      finish("Lost on deck " + std::to_string(deck + 1));
    }
  }

  void pickUp() {
    for (Thing& thing : things) {
      if (!circlesTouch(thing.at, 0.2f, hero, 0.35f)) continue;
      if (thing.kind == 'h' && health >= 100) continue;
      thing.isTaken = true;
      audio().play(sounds::coin);
      addScore(10);
      if (thing.kind == 'h') health = std::min(100, health + 30), say("Health");
      if (thing.kind == 'a') ammunition = std::min(200, ammunition + 20), say("Ammunition");
      if (thing.kind == 'K') hasKey = true, say("Key card");
      if (thing.kind == 's') hasScatter = true, weapon = Weapon::Scatter, ammunition = std::min(200, ammunition + 18), say("Scatter gun");
      if (thing.kind == 'p') hasPlasma = true, weapon = Weapon::Plasma, ammunition = std::min(200, ammunition + 40), say("Plasma gun");
    }
    things.removeIf([](const Thing& thing) { return thing.isTaken; });
  }

  void say(std::string text) {
    message = std::move(text);
    messageLeft = 1.8f;
  }

  // ---- Drawing ----

  void makeTextures() {
    textures.assign(static_cast<size_t>(textureCount * textureSize * textureSize), 0);
    GameRandom noise(77);
    for (int kind = 0; kind < textureCount; ++kind) {
      for (int y = 0; y < textureSize; ++y) {
        for (int x = 0; x < textureSize; ++x) {
          uint16_t color = 0;
          const float grain = noise.between(0.82f, 1.0f);
          if (kind == 0) {  // Brick
            const int row = y / 8, shift = row % 2 * 8;
            color = y % 8 == 0 || (x + shift) % 16 == 0 ? rgb(0x4A3A34) : shade(rgb(0xA05A42), grain);
          } else if (kind == 1) {  // Hull plates
            const bool isEdge = x % 16 == 0 || y % 16 == 0, isRivet = (x % 16 == 3 || x % 16 == 13) && (y % 16 == 3 || y % 16 == 13);
            color = isEdge ? rgb(0x2A3640) : isRivet ? rgb(0xB9C6CF) : shade(rgb(0x6C7F8D), grain);
          } else if (kind == 2) {  // Rock
            const float wave = std::sin(x * 0.7f + std::sin(y * 0.5f) * 2) * 0.12f;
            color = shade(rgb(0x7A6A58), grain * (0.82f + wave));
          } else if (kind == 3) {  // Terminal
            const bool isScreen = x > 5 && x < 26 && y > 5 && y < 18;
            color = isScreen ? (y % 3 == 0 && (x * 7 + y * 5) % 11 < 7 ? paint::green : rgb(0x06240F)) : y > 21 && y < 25 && x % 6 < 3 ? paint::amber : shade(rgb(0x44546A), grain);
          } else if (kind == 4) {  // Door
            color = x < 2 || x > 29 || y < 2 ? rgb(0x30241A) : y % 8 == 7 ? rgb(0x6B4A1F) : x > 12 && x < 19 && y > 12 && y < 20 ? paint::cyan : shade(rgb(0xC98A3A), grain);
          } else {  // Exit
            color = (x / 4 + y / 4) % 2 ? shade(paint::green, grain) : rgb(0x0E3B22);
          }
          textures[static_cast<size_t>((kind * textureSize + x) * textureSize + y)] = color;  // By columns, the way walls are drawn.
        }
      }
    }
  }

  void makeSprites() {
    const std::vector<Sprite::Color> colors = {{'k', rgb(0x15191E)}, {'s', paint::sand}, {'b', rgb(0x3D5A80)}, {'d', rgb(0x263A55)}, {'r', paint::red}, {'g', paint::steel}, {'w', paint::white}, {'y', paint::yellow},
                                               {'v', rgb(0x7A3FA0)}, {'u', rgb(0x4F2670)}, {'c', paint::cyan}, {'n', paint::green}, {'o', paint::orange}, {'h', rgb(0x8A97A3)}};
    looks[0] = Sprite::fromText({"....kkkk....", "...kssssk...", "...ssssss...", "...skssks...", "...ssssss...", "....ssss....", "..bbbbbbbb..", ".bbbbbbbbbb.", ".bb.bbbb.bb.", ".ss.bbbbgggg", "....bbbbgg..", "....dddd....", "....dddd....",
                                 "...dd..dd...", "...dd..dd...", "...dd..dd...", "..kkk..kkk.."}, colors);
    looks[1] = Sprite::fromText({"hh........hh", ".hhh....hhh.", "...gggggg...", "..gggggggg..", ".gggrrrrggg.", ".ggrryyrrgg.", ".ggrryyrrgg.", ".gggrrrrggg.", "..gggggggg..", "...gg..gg...", "...g....g..."}, colors);
    looks[2] = Sprite::fromText({"..vv....vv..", ".vvvvvvvvvv.", ".vvyvvvvyvv.", ".vvvvvvvvvv.", "..vwkwkwkv..", "..vvvvvvvv..", "vvvvvvvvvvvv", "vvvuvvvvuvvv", "vv.uvvvvu.vv", "vv.uvvvvu.vv", "oo.uuuuuu.oo", "oo.uuuuuu.oo", "...uu..uu...",
                                 "..uuu..uuu..", "..uu....uu..", ".kkk....kkk."}, colors);
    symbols[0] = Sprite::fromText({"wwwwwwww", "wwwrrwww", "wwwrrwww", "wrrrrrrw", "wrrrrrrw", "wwwrrwww", "wwwrrwww", "wwwwwwww"}, colors);
    symbols[1] = Sprite::fromText({"........", "nnnnnnnn", "nyynyynn", "nyynyynn", "nyynyynn", "nyynyynn", "nnnnnnnn", "dddddddd"}, colors);
    symbols[2] = Sprite::fromText({"cccccccc", "cyyccccc", "cyycwwwc", "cccccccc", "cwwwwwwc", "cccccccc"}, colors);
    symbols[3] = Sprite::fromText({"............", "gggggggggggg", "gggggggggggg", "....oo..ooo.", "........ooo.", ".........oo."}, colors);
    symbols[4] = Sprite::fromText({"............", ".gggggggggg.", "cccccccccccg", ".gggggggggg.", "...gg...ggg.", ".........gg."}, colors);
  }

  void drawWorld(Painter& painter) {
    const int w = width(), h = height(), horizon = h / 2 + static_cast<int>(std::sin(walked * 5) * 1.5f);
    painter.gradient(0, horizon, rgb(0x0A0D12), rgb(0x1E2833));
    painter.gradient(horizon, h - horizon, rgb(0x1A1510), rgb(0x4A3D30));
    const Vec2 forward = Vec2::fromAngle(angle), plane = forward.perpendicular() * fieldOfView;
    for (int column = 0; column < w; ++column) {
      const float across = 2 * (static_cast<float>(column) + 0.5f) / static_cast<float>(w) - 1;
      const Vec2 ray = forward + plane * across;
      int x = static_cast<int>(hero.x), y = static_cast<int>(hero.y);
      const Vec2 delta = {std::fabs(1 / (ray.x == 0 ? 1e-6f : ray.x)), std::fabs(1 / (ray.y == 0 ? 1e-6f : ray.y))};
      const int stepX = ray.x < 0 ? -1 : 1, stepY = ray.y < 0 ? -1 : 1;
      Vec2 next = {(ray.x < 0 ? hero.x - x : x + 1 - hero.x) * delta.x, (ray.y < 0 ? hero.y - y : y + 1 - hero.y) * delta.y};
      float away = 0;
      bool isSide = false;
      int texture = 0;
      float along = 0;
      for (int guard = 0; guard < 64; ++guard) {
        isSide = next.x > next.y;
        if (isSide) {
          away = next.y;
          next.y += delta.y;
          y += stepY;
        } else {
          away = next.x;
          next.x += delta.x;
          x += stepX;
        }
        const char kind = map.at(x, y, '#');
        if (kind == '.') continue;
        along = isSide ? hero.x + away * ray.x : hero.y + away * ray.y;
        along -= std::floor(along);
        if (kind == 'D' || kind == 'L') {
          const Door* door = doorAt(x, y);
          if (door && along < door->open) continue;  // Slid aside.
          along -= door ? door->open : 0;
          texture = 4;
          break;
        }
        texture = kind == '#' ? 0 : kind == 'H' ? 1 : kind == 'R' ? 2 : kind == 'T' ? 3 : 5;
        break;
      }
      away = std::max(away, 0.05f);
      depths[static_cast<size_t>(column)] = away;
      const float tall = static_cast<float>(h) / away * 0.86f;
      const int top = static_cast<int>(static_cast<float>(horizon) - tall / 2), bottom = static_cast<int>(static_cast<float>(horizon) + tall / 2);
      const uint16_t* source = &textures[static_cast<size_t>((texture * textureSize + std::min(textureSize - 1, static_cast<int>(along * textureSize))) * textureSize)];
      const float light = std::clamp(1.15f / (1 + away * 0.16f), 0.18f, 1.0f) * (isSide ? 0.78f : 1) + flash * 0.12f;
      const int share = static_cast<int>(std::min(1.0f, light) * 32);
      const int first = std::max(0, top), last = std::min(h, bottom);
      const auto stride = static_cast<uint32_t>(static_cast<float>(textureSize) * 65536 / std::max(1.0f, tall));
      uint32_t position = static_cast<uint32_t>(std::max(0.0f, static_cast<float>(first) - (static_cast<float>(horizon) - tall / 2))) * stride;
      uint16_t* target = painter.row(first) + column;
      for (int line = first; line < last; ++line, position += stride, target += w) *target = mixColors(0, source[std::min<uint32_t>(position >> 16, textureSize - 1)], share);
    }
  }

  // Pictures that always face the player, hidden column by column where a wall is closer.
  void billboard(Painter& painter, const Sprite& picture, Vec2 at, float size, float lift, bool isWhite) {
    const Vec2 way = at - hero, forward = Vec2::fromAngle(angle), side = forward.perpendicular();
    const float away = way.dot(forward);
    if (away < 0.25f) return;
    const float tall = static_cast<float>(height()) / away * 0.86f * size, broad = tall * static_cast<float>(picture.width) / static_cast<float>(picture.height);
    const float middle = static_cast<float>(width()) / 2 * (1 + way.dot(side) / away / fieldOfView);
    const float floorLine = static_cast<float>(height()) / 2 + static_cast<float>(height()) / away * 0.43f - tall * lift;
    const int left = std::max(0, static_cast<int>(middle - broad / 2)), right = std::min(width(), static_cast<int>(middle + broad / 2));
    const int top = std::max(0, static_cast<int>(floorLine - tall)), bottom = std::min(height(), static_cast<int>(floorLine));
    const int share = static_cast<int>(std::clamp(1.15f / (1 + away * 0.16f), 0.2f, 1.0f) * 32);
    for (int column = left; column < right; ++column) {
      if (depths[static_cast<size_t>(column)] < away) continue;
      const int u = std::min(picture.width - 1, static_cast<int>((static_cast<float>(column) - (middle - broad / 2)) / broad * static_cast<float>(picture.width)));
      for (int line = top; line < bottom; ++line) {
        const int v = std::min(picture.height - 1, static_cast<int>((static_cast<float>(line) - (floorLine - tall)) / tall * static_cast<float>(picture.height)));
        const uint16_t pixel = picture.pixels[static_cast<size_t>(std::max(0, v) * picture.width + std::max(0, u))];
        if (pixel != Sprite::transparent) painter.row(line)[column] = isWhite ? paint::white : mixColors(0, pixel, share);
      }
    }
  }

  void drawThings(Painter& painter) {
    struct Entry {
      float away;
      int kind, index;
    };
    Pool<Entry, 160> order;
    const auto awayOf = [this](Vec2 at) { return distance(at, hero); };
    for (size_t index = 0; index < things.size(); ++index) order.add({awayOf(things[index].at), 0, static_cast<int>(index)});
    for (size_t index = 0; index < foes.size(); ++index) order.add({awayOf(foes[index].at), 1, static_cast<int>(index)});
    for (size_t index = 0; index < bolts.size(); ++index) order.add({awayOf(bolts[index].at), 2, static_cast<int>(index)});
    std::sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.away > b.away; });
    for (const Entry& entry : order) {
      if (entry.kind == 0) {
        const Thing& thing = things[static_cast<size_t>(entry.index)];
        const int icon = thing.kind == 'h' ? 0 : thing.kind == 'a' ? 1 : thing.kind == 'K' ? 2 : thing.kind == 's' ? 3 : 4;
        billboard(painter, symbols[icon], thing.at, 0.28f, 0.1f + 0.08f * std::sin(clock * 3), false);
      } else if (entry.kind == 1) {
        const Enemy& foe = foes[static_cast<size_t>(entry.index)];
        const float size = foeInfos[static_cast<int>(foe.kind)].size, shrink = foe.health > 0 ? 1 : std::max(0.1f, 1 - foe.dyingFor * 2.2f);
        const float lift = foe.kind == Foe::Drone ? 0.8f + 0.15f * std::sin(clock * 4 + foe.at.x) : 0.02f * std::fabs(std::sin(clock * 6 + foe.at.x));
        billboard(painter, looks[static_cast<int>(foe.kind)], foe.at, size * shrink, lift, foe.hurt > 0);
      } else {
        const Bolt& bolt = bolts[static_cast<size_t>(entry.index)];
        const Vec2 way = bolt.at - hero, forward = Vec2::fromAngle(angle);
        const float away = way.dot(forward);
        if (away < 0.2f) continue;
        const float x = static_cast<float>(width()) / 2 * (1 + way.dot(forward.perpendicular()) / away / fieldOfView);
        const int column = static_cast<int>(x);
        if (column < 0 || column >= width() || depths[static_cast<size_t>(column)] < away) continue;
        const float radius = std::min(30.0f, 11 / away);
        painter.fillCircle(x, height() * 0.53f, radius, bolt.isOwn ? paint::cyan : paint::orange);
        painter.fillCircle(x, height() * 0.53f, radius * 0.5f, paint::white);
      }
    }
  }

  void drawWeapon(Painter& painter) const {
    const int sway = static_cast<int>(std::sin(walked * 2.5f) * 4), kick = static_cast<int>(flash * 6), x = width() / 2 + sway + 8, y = height() - 34 + kick;
    if (flash > 0.4f) {
      painter.fillCircle(static_cast<float>(x), static_cast<float>(y) - 8, 9 + 6 * flash, weapon == Weapon::Plasma ? paint::cyan : paint::yellow);
      painter.fillCircle(static_cast<float>(x), static_cast<float>(y) - 8, 5, paint::white);
    }
    if (weapon == Weapon::Pistol) {
      painter.fillBox(x - 4, y - 4, 9, 40, rgb(0x55626D));
      painter.fillBox(x - 2, y - 4, 5, 40, rgb(0x8A97A3));
      painter.fillBox(x - 7, y + 14, 15, 24, rgb(0x2D353C));
    } else if (weapon == Weapon::Scatter) {
      painter.fillBox(x - 7, y - 6, 6, 44, rgb(0x6D7A85));
      painter.fillBox(x + 1, y - 6, 6, 44, rgb(0x6D7A85));
      painter.fillBox(x - 9, y + 10, 18, 28, paint::brown);
    } else {
      painter.fillBox(x - 8, y - 2, 16, 40, rgb(0x3B4652));
      painter.fillBox(x - 5, y - 6, 10, 26, paint::cyan);
      painter.fillBox(x - 2, y - 6, 4, 26, paint::white);
    }
    painter.fillBox(width() / 2 - 1, height() / 2 - 4, 2, 3, paint::white);
    painter.fillBox(width() / 2 - 1, height() / 2 + 2, 2, 3, paint::white);
    painter.fillBox(width() / 2 - 5, height() / 2 - 1, 3, 2, paint::white);
    painter.fillBox(width() / 2 + 3, height() / 2 - 1, 3, 2, paint::white);
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, std::to_string(score()), "deck " + std::to_string(deck + 1), paint::fog);
    painter.text(48, height() - 26, "+" + std::to_string(health), fonts::caption, health > 30 ? paint::green : paint::red, Align::Left);
    painter.text(width() - 48, height() - 26, std::to_string(ammunition), fonts::caption, paint::yellow, Align::Right);
    if (hasKey) painter.sprite(symbols[2], width() - 40, 44, 2);
    if (messageLeft > 0) painter.text(width() / 2, 40, message, fonts::caption, paint::white, Align::Center);
    stick.draw(painter, paint::fog);
  }

  std::vector<TileMap> maps;
  TileMap map;
  std::vector<uint16_t> textures;
  std::vector<float> depths;  // Distance to the wall in each column.
  std::vector<Door> doors;
  Sprite looks[3], symbols[5];
  VirtualStick stick{26};
  Vec2 hero;
  float angle = 0, walked = 0, reload = 0, flash = 0, pain = 0, clock = 0, messageLeft = 0, recharge = 0;
  int health = 100, ammunition = 30, deck = 0, deckScore = 0;
  Weapon weapon = Weapon::Pistol;
  bool hasScatter = false, hasPlasma = false, hasKey = false, wantsFire = false;
  std::string message;
  Pool<Enemy, 32> foes;
  Pool<Bolt, 40> bolts;
  Pool<Thing, 48> things;
};

const GameRegistration registration({"station", "Station Zero", icons::target, GameCategory::Action, 40,
                                     "A space station has been taken over. Clear its five decks, seen through your own eyes.",
                                     "Hold the watch sideways. Drag on the left to walk and turn. Hold the right side to fire; sliding there turns too. A tap on the left also fires. Tap the "
                                     "weapon at the bottom to change it. Doors open by themselves, but some need a key card. The green chequered wall leads to the next deck. In the settings, tilting the "
                                     "watch can do the turning.",
                                     ScoreKind::Points, {true, 2}, true, true, {{"control", "Turning", {"Drag", "Drag and tilt"}}}, [] { return std::make_unique<StationGame>(); }});

}  // namespace

}  // namespace cyborg
