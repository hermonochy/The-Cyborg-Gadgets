#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int tile = 32;
constexpr float gravity = 1500, runSpeed = 165, jumpSpeed = -560;

// The worlds, 14 tiles high. # ground, = platform that can be jumped through, ^ spikes, o gem, C checkpoint, E exit,
// S start, B a springboard, w a walker, h a hopper, f a flyer, M a platform that moves sideways, L lava.
constexpr const char* builtInLevels =
    "..............................................................................................................\n"
    "..............................................................................................................\n"
    "..............................................................................................................\n"
    "..............................................................................................................\n"
    "............................................................o.o...............................................\n"
    "...................................o.......................=====..............................................\n"
    "..................................===...........o.o......................o.o.o................................\n"
    "................o.o............................=====..............=====.........................o.o...........\n"
    "...............=====.........===............................===.........======..................===...........\n"
    "........o..............................o.....................................................===..............\n"
    ".......###........w........###........###...........w...........w......C..........w...h......................E\n"
    ".S....#####..............#####.......#####...^^...........^^...............................^^.......w........#\n"
    "##############..####################..###############..##############..###########################..##########\n"
    "##############..####################..###############..##############..###########################..##########\n"
    "---\n"
    "..............................................................................................................\n"
    "..............................................................................................................\n"
    "................................................o.o.o.........................................................\n"
    "...............................................=======...................................o.o..................\n"
    ".......................................................................................=======................\n"
    "..........................f.................o............f..................f.................................\n"
    "....................===........===.........===..............===....M..................................o.......\n"
    "..............o............................................................===....o.......f...........==......\n"
    ".............===...................===.................===.....................=====.===......................\n"
    "...................................................C................................................===.......\n"
    "........##.................................B......###.................................................E.......\n"
    ".S.....####......h..............h.........###.....###..............h........C...........B...........####......\n"
    "###########..#########..##############LLL####LLLLL###LLLL....LLLL############LLLLLLLL#######..############LLLL\n"
    "###########..#########..##############LLL####LLLLL###LLLL....LLLL############LLLLLLLL#######..############LLLL\n"
    "---\n"
    "##############################################################################################################\n"
    "#............................................................................................................#\n"
    "#............................................................................................................#\n"
    "#..........................o.o.o.....................................o.......................................#\n"
    "#.........................=======...............f...................===.................o.o.o................#\n"
    "#....................===..............................o..........................M......=====......f.........#\n"
    "#..............===..............o.........===.......=====.......===...........................===............#\n"
    "#.........===..................====..................................f...........................o...........#\n"
    "#......o......................................===....................................................===.....#\n"
    "#.....===.............f.............M.....................###...............................................E#\n"
    "#..................................................C.....#####.....h....C..........h..............w......h..##\n"
    "#S.........w......^^^......w.....................####...#######.........^^......##......^^^.....#####....^..##\n"
    "########################LLLLLL########LLLLLLLLLL#####LLL##########LLL###############LLL#######LL##############\n"
    "########################LLLLLL########LLLLLLLLLL#####LLL##########LLL###############LLL#######LL##############\n"
    "---\n"
    "..............................................................................................................\n"
    "...........................................................................o.o................................\n"
    ".........................................................................======...............................\n"
    "....................................................o.o.o....................................o................\n"
    "...................................................=======........f.............f............===...............\n"
    "..............................f.....................................................................f.........\n"
    "................===....===..........===......===.............===.....===......M.......===.......===...........\n"
    "..........o.................................................................................................E.\n"
    ".........===........................................o.....................................................====\n"
    "..................................................C...............................C...........................\n"
    "......B........h.........h........w....B.........###.....h..........w............###.....w......h.....B.......\n"
    ".S...###....######...########....####..###..^....###...#####..^^..######...B.....###...######..#####..###.....\n"
    "##########LL######LLL########LLLL####LL###LL#####LLLLL#######################LLLL###LLL######LL#####LL###LLLLL\n"
    "##########LL######LLL########LLLL####LL###LL#####LLLLL#######################LLLL###LLL######LL#####LL###LLLLL\n";

class ClimberGame : public Game {
 public:
  void start() override {
    makeSprites();
    levels.clear();
    std::string text = asset("levels.txt", builtInLevels);
    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find("---", at);
      const TileMap map = TileMap::fromText(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
      if (map.width() > 10 && map.height() > 3) levels.push_back(map);
      at = end == std::string::npos ? text.size() : text.find('\n', end) + 1;
      if (at == 0) break;
    }
    lives = 5;
    level = 0;
    gems = 0;
    audio().startTune(tunes::march);
    loadLevel();
  }

  void update(float dt) override {
    clock += dt;
    particles.update(dt, 500);
    movePlatforms(dt);
    if (deadLeft > 0) {
      if ((deadLeft -= dt) > 0) return;
      if (lives == 0) return finish("Out of lives on level " + std::to_string(level + 1));
      respawn();
    }
    control(dt);
    moveHero(dt);
    if (isOver() || deadLeft > 0) return;
    moveFoes(dt);
    touchTiles();
    const float wantedX = hero.x + hero.width / 2 - width() / 2.0f + facing * 50;
    camera.x = std::clamp(mix(camera.x, wantedX, easing(dt, 0.12f)), 0.0f, std::max(0.0f, static_cast<float>(map.width() * tile - width())));
    camera.y = static_cast<float>(map.height() * tile - height());
  }

  void draw(Painter& painter) override {
    static constexpr uint32_t skies[][2] = {{0x10264A, 0x4F88B8}, {0x2A1240, 0xC06070}, {0x0A0A14, 0x2A2436}, {0x0C2B2B, 0x4A9A7A}};
    const auto& sky = skies[static_cast<size_t>(level) % 4];
    painter.gradient(0, height(), rgb(sky[0]), rgb(sky[1]));
    for (int layer = 0; layer < 2; ++layer) {
      const float drift = camera.x * (layer == 0 ? 0.15f : 0.35f);
      for (int index = static_cast<int>(drift / 130) - 1; index < static_cast<int>(drift / 130) + 6; ++index) {
        const float x = static_cast<float>(index) * 130 - drift, tall = 130 + 60 * std::sin(static_cast<float>(index) * 2.3f + layer) - 40 * layer;
        painter.fillTriangle({x - 90, static_cast<float>(height())}, {x + 65, height() - tall - 60}, {x + 220, static_cast<float>(height())},
                             mixColors(rgb(sky[0]), rgb(sky[1]), layer == 0 ? 20 : 12));
      }
    }
    const int firstColumn = static_cast<int>(camera.x) / tile, offsetX = static_cast<int>(camera.x), offsetY = static_cast<int>(camera.y);
    for (int y = 0; y < map.height(); ++y) {
      for (int x = firstColumn; x <= firstColumn + width() / tile + 1; ++x) drawTile(painter, map.at(x, y, '.'), x, y, x * tile - offsetX, y * tile - offsetY);
    }
    for (const Lift& lift : lifts) {
      painter.fillRounded(static_cast<int>(lift.x) - offsetX, lift.y - offsetY, liftWidth, 12, 5, paint::sand);
      painter.fillRounded(static_cast<int>(lift.x) - offsetX + 3, lift.y - offsetY + 5, liftWidth - 6, 5, 2, paint::brown);
    }
    for (const Foe& foe : foes) {
      if (!foe.isAlive) continue;
      const Sprite& look = foe.kind == 'w' ? walker : foe.kind == 'h' ? hopper : flyer;
      painter.sprite(look, static_cast<int>(foe.box.x) - offsetX - 2, static_cast<int>(foe.box.y) - offsetY - 2 + (foe.kind == 'f' && static_cast<int>(clock * 8) % 2 ? 2 : 0), 2, foe.way > 0);
    }
    if (deadLeft <= 0 && (safeLeft <= 0 || std::fmod(safeLeft, 0.2f) > 0.08f)) {
      const int step = std::fabs(speed.x) < 20 || !isGrounded ? (isGrounded ? 0 : 1) : static_cast<int>(clock * 11) % 2 + 1;
      painter.sprite(heroPoses[step], static_cast<int>(hero.x) - offsetX - 3, static_cast<int>(hero.y) - offsetY - 2, 2, facing < 0);
    }
    particles.draw(painter, camera);
    drawControls(painter);
    if (messageLeft > 0) painter.text(width() / 2, 110, "Level " + std::to_string(level + 1), fonts::title, paint::white, Align::Center);
    drawHud(painter, std::to_string(gems) + (gems == 1 ? " gem" : " gems"), std::to_string(lives) + " lives", paint::white);
  }

  std::string statusLine() const override { return "Level " + std::to_string(level + 1) + " of " + std::to_string(levels.size()) + ", score " + std::to_string(score()); }

  void save(JsonObject target) const override {
    target["level"] = level;
    target["lives"] = lives;
    target["gems"] = gems;
    target["score"] = score();
    target["x"] = checkpoint.x;
    target["y"] = checkpoint.y;
  }

  bool load(JsonObjectConst saved) override {
    const int wanted = saved["level"] | -1;
    if (wanted < 0 || wanted >= static_cast<int>(levels.size())) return false;
    level = wanted;
    lives = std::clamp(saved["lives"] | 1, 1, 99);
    gems = std::max(0, saved["gems"] | 0);
    setScore(saved["score"] | 0);
    loadLevel();
    checkpoint = {saved["x"] | checkpoint.x, saved["y"] | checkpoint.y};
    respawn();
    return true;
  }

 private:
  static constexpr int liftWidth = 84;
  struct Foe {
    Box box;
    char kind = 'w';
    float way = -1, climb = 0, wait = 0, homeY = 0;
    bool isAlive = true;
  };
  struct Lift {
    float x = 0, from = 0, to = 0, way = 1;
    int y = 0;
  };

  static bool isSolid(char kind) { return kind == '#'; }

  void makeSprites() {
    const std::vector<Sprite::Color> colors = {{'k', rgb(0x14202B)}, {'b', paint::blue}, {'c', paint::cyan}, {'s', paint::sand}, {'r', paint::red}, {'w', paint::white}, {'g', paint::green},
                                               {'y', paint::yellow}, {'v', paint::violet}, {'d', rgb(0x3B2A66)}, {'o', paint::orange}, {'n', paint::brown}};
    const std::vector<const char*> top = {"...rrrr....", "..rrrrrr...", "..rrrrrrrr.", "...ssks....", "..sssssss..", "...ssss....", "...cccc....", "..cccccc...", ".sccccccs..", ".s.cccc.s.."};
    const auto pose = [&](std::vector<const char*> legs) {
      std::vector<const char*> all = top;
      all.insert(all.end(), legs.begin(), legs.end());
      return Sprite::fromText(all, colors);
    };
    heroPoses[0] = pose({"...bbbb....", "...b..b....", "...b..b....", "...nn.nn..."});
    heroPoses[1] = pose({"...bbbb....", "..bb..bb...", ".bb....bb..", ".nn....nn.."});
    heroPoses[2] = pose({"...bbbb....", "....bb.....", "...bbb.....", "...nnn....."});
    walker = Sprite::fromText({"...gggggg...", "..gggggggg..", ".gwwggggwwg.", ".gwkggggkwg.", "gggggggggggg", "ggkkkkkkkkgg", ".gggggggggg.", "..kk....kk.."}, colors);
    hopper = Sprite::fromText({".v........v.", ".vv......vv.", "..vvvvvvvv..", ".vwwvvvvwwv.", ".vwkvvvvkwv.", "..vvvvvvvv..", ".dvvvvvvvvd.", "dd..d..d..dd"}, colors);
    flyer = Sprite::fromText({"o....oo....o", "oo..oooo..oo", ".oooowwoooo.", "..ooowkooo..", "...oooooo...", "....oyyo....", ".....yy....."}, colors);
  }

  void loadLevel() {
    if (levels.empty()) return finish("The level file has no levels");
    map = levels[static_cast<size_t>(level)];
    foes.clear();
    lifts.clear();
    messageLeft = 2;
    checkpoint = {tile * 1.0f, 0};
    for (int y = 0; y < map.height(); ++y) {
      for (int x = 0; x < map.width(); ++x) {
        const char kind = map.at(x, y);
        const Vec2 corner = {static_cast<float>(x * tile), static_cast<float>(y * tile)};
        if (kind == 'S') checkpoint = corner;
        if (kind == 'w' || kind == 'h' || kind == 'f') foes.push_back({{corner.x + 6, corner.y + (kind == 'f' ? 6 : 17), 20, kind == 'f' ? 14.0f : 15.0f}, kind, -1, 0, 0, corner.y});
        if (kind == 'M') lifts.push_back({corner.x, corner.x - 100, corner.x + 100, 1, y * tile});
        if (kind == 'S' || kind == 'w' || kind == 'h' || kind == 'f' || kind == 'M') map.set(x, y, '.');
      }
    }
    respawn();
    camera.x = std::max(0.0f, hero.x - 100);
  }

  void respawn() {
    hero = {checkpoint.x + 7, checkpoint.y + tile - 26.0f, 18, 26};
    speed = {};
    facing = 1;
    safeLeft = 1.5f;
    deadLeft = 0;
    hasDoubleJump = false;
  }

  // The left side of the screen is a slider for walking; anything to the right of it jumps. With a single finger, the
  // hero keeps walking the way he was going while the other thumb jumps.
  void control(float dt) {
    messageLeft = std::max(0.0f, messageLeft - dt);
    safeLeft = std::max(0.0f, safeLeft - dt);
    float goal = 0;
    if (option("control") == 1) {
      goal = tilt().steer() * runSpeed * 1.3f;
      if (touch().pressed) wantsJump = 0.12f;
    } else {
      const bool isOnPad = touch().isDown && touch().start.x < padEnd && touch().start.y > 250;
      if (isOnPad) {
        walking = touch().position.x < padMiddle - 8 ? -1.0f : touch().position.x > padMiddle + 8 ? 1.0f : walking;
        sincePad = 0;
      } else {
        sincePad += dt;
        // Letting go stops the hero, but only after the finger had time to reach the jump side.
        if (sincePad > 0.28f && !(touch().isDown && sincePad < 1.2f)) walking = 0;
        if (touch().pressed) wantsJump = 0.12f;
      }
      goal = walking * runSpeed;
    }
    goal = std::clamp(goal, -runSpeed, runSpeed);
    speed.x = approach(speed.x, goal, (isGrounded ? 1100 : 750) * dt);
    if (std::fabs(speed.x) > 15) facing = speed.x > 0 ? 1.0f : -1.0f;
    coyote = isGrounded ? 0.1f : std::max(0.0f, coyote - dt);
    wantsJump = std::max(0.0f, wantsJump - dt);
    if (wantsJump > 0 && coyote > 0) {
      leap(jumpSpeed);
      hasDoubleJump = true;
    } else if (wantsJump > 0 && hasDoubleJump && speed.y > -200) {
      leap(jumpSpeed * 0.85f);
      hasDoubleJump = false;
    }
    const bool holdsJump = touch().isDown && (option("control") == 1 || touch().start.x >= padEnd || touch().start.y <= 250);
    if (speed.y < -230 && !holdsJump && !isSprung) speed.y = -230;
    if (speed.y >= 0) isSprung = false;
  }

  void leap(float strength) {
    speed.y = strength;
    wantsJump = coyote = 0;
    isGrounded = false;
    audio().play(sounds::jump);
  }

  void moveHero(float dt) {
    speed.y = std::min(speed.y + gravity * dt, 780.0f);
    const float feetBefore = hero.y + hero.height;
    const TileMap::Contact contact = map.move(hero, speed * dt, tile, isSolid);
    if (contact.left || contact.right) speed.x = 0;
    if (contact.top) speed.y = 0;
    isGrounded = contact.bottom;
    if (contact.bottom) speed.y = 0;
    if (speed.y >= 0) {
      // Thin platforms only stop someone who comes from above.
      const float feet = hero.y + hero.height;
      const int row = static_cast<int>(feet) / tile;
      const float edge = static_cast<float>(row * tile);
      if (feetBefore <= edge + 1 && feet >= edge) {
        for (int x = static_cast<int>(hero.x) / tile; x <= static_cast<int>(hero.x + hero.width) / tile; ++x) {
          if (map.at(x, row, '.') == '=') land(edge);
        }
      }
      for (const Lift& lift : lifts) {
        if (feetBefore <= lift.y + 3 && feet >= lift.y && hero.x + hero.width > lift.x && hero.x < lift.x + liftWidth) {
          land(static_cast<float>(lift.y));
          hero.x += lift.way * liftSpeed * dt;
        }
      }
    }
    hero.x = std::clamp(hero.x, 0.0f, static_cast<float>(map.width() * tile) - hero.width);
    if (hero.y > map.height() * tile) die();
  }

  void land(float edge) {
    hero.y = edge - hero.height;
    speed.y = 0;
    isGrounded = true;
  }

  void movePlatforms(float dt) {
    for (Lift& lift : lifts) {
      lift.x += lift.way * liftSpeed * dt;
      if (lift.x > lift.to) lift.way = -1;
      if (lift.x < lift.from) lift.way = 1;
    }
  }

  void moveFoes(float dt) {
    for (Foe& foe : foes) {
      if (!foe.isAlive || std::fabs(foe.box.x - hero.x) > width()) continue;  // Asleep until the hero comes near.
      if (foe.kind == 'f') {
        foe.box.x += foe.way * 70 * dt;
        foe.box.y = foe.homeY + 6 + std::sin(clock * 2.4f + foe.homeY) * 26;
        const int ahead = static_cast<int>(foe.box.x + (foe.way > 0 ? 24 : -4)) / tile;
        foe.wait += dt;
        if (foe.wait > 2.4f || map.at(ahead, static_cast<int>(foe.box.y) / tile) == '#') foe.way = -foe.way, foe.wait = 0;
      } else {
        foe.climb += gravity * dt;
        const bool mayWalk = foe.kind == 'w' || foe.climb < -20 || foe.climb > 60;
        const TileMap::Contact contact = map.move(foe.box, {mayWalk ? foe.way * (foe.kind == 'w' ? 48 : 90) * dt : 0, foe.climb * dt}, tile, isSolid);
        if (contact.bottom) {
          foe.climb = 0;
          const int ahead = static_cast<int>(foe.box.x + (foe.way > 0 ? foe.box.width + 2 : -2)) / tile, below = static_cast<int>(foe.box.y + foe.box.height + 4) / tile;
          if (map.at(ahead, below, '#') != '#') foe.way = -foe.way;  // Turns back at an edge.
          if (foe.kind == 'h' && (foe.wait += dt) > 0.7f) {
            foe.wait = 0;
            foe.climb = -430;
            foe.way = hero.x > foe.box.x ? 1.0f : -1.0f;
          }
        }
        if (contact.left || contact.right) foe.way = contact.left ? 1.0f : -1.0f;
        if (foe.box.y > map.height() * tile) foe.isAlive = false;
      }
      if (!foe.isAlive || !foe.box.overlaps(hero)) continue;
      if (speed.y > 60 && hero.y + hero.height < foe.box.y + 14) {
        foe.isAlive = false;
        speed.y = -380;
        isSprung = true;
        hasDoubleJump = true;
        addScore(50);
        particles.burst(random(), foe.box.center(), foe.kind == 'w' ? paint::green : foe.kind == 'h' ? paint::violet : paint::orange, 14, 160);
        audio().play(sounds::hit);
      } else if (safeLeft <= 0) {
        return die();
      }
    }
  }

  void touchTiles() {
    for (int y = static_cast<int>(hero.y + 4) / tile; y <= static_cast<int>(hero.y + hero.height - 2) / tile; ++y) {
      for (int x = static_cast<int>(hero.x + 2) / tile; x <= static_cast<int>(hero.x + hero.width - 2) / tile; ++x) {
        const Vec2 middle = {(x + 0.5f) * tile, (y + 0.5f) * tile};
        switch (map.at(x, y, '.')) {
          case 'o':
            map.set(x, y, '.');
            addScore(10);
            if (++gems % 30 == 0) ++lives, audio().play(sounds::win);
            audio().play(sounds::coin);
            particles.burst(random(), middle, paint::yellow, 8, 90, 0.35f);
            break;
          case '^':
            if (hero.y + hero.height > y * tile + 14 && safeLeft <= 0) return die();
            break;
          case 'L':
            if (hero.y + hero.height > y * tile + 8) return die();
            break;
          case 'B':
            if (speed.y > 0 && hero.y + hero.height > y * tile + 16) {
              speed.y = -860;
              isSprung = true;
              hasDoubleJump = true;
              audio().play({Wave::Triangle, 200, 900, 0.2f, 0.5f});
            }
            break;
          case 'C':
            map.set(x, y, 'c');
            checkpoint = {static_cast<float>(x * tile), static_cast<float>(y * tile)};
            addScore(20);
            audio().play(sounds::powerUp);
            break;
          case 'E':
            return completeLevel();
          default:
            break;
        }
      }
    }
  }

  void completeLevel() {
    addScore(200);
    audio().play(sounds::win);
    if (++level == static_cast<int>(levels.size())) {
      addScore(lives * 100);
      audio().stopTune();
      return finish("Every level climbed!");
    }
    loadLevel();
  }

  void die() {
    if (deadLeft > 0) return;
    --lives;
    deadLeft = 1.1f;
    particles.burst(random(), hero.center(), paint::red, 26, 200, 0.9f);
    audio().play(sounds::lose);
  }

  void drawTile(Painter& painter, char kind, int x, int y, int px, int py) const {
    static constexpr uint32_t grounds[][2] = {{0x5B3A24, 0x3FA35B}, {0x3A2346, 0xB65C8C}, {0x2B2E3A, 0x5C6478}, {0x24403A, 0x58C08A}};
    const auto& ground = grounds[static_cast<size_t>(level) % 4];
    switch (kind) {
      case '#':
        painter.fillBox(px, py, tile, tile, rgb(ground[0]));
        if ((x * 7 + y * 13) % 5 == 0) painter.fillBox(px + 8, py + 14, 8, 5, mixColors(rgb(ground[0]), paint::black, 8));
        if (map.at(x, y - 1, '.') != '#') painter.fillBox(px, py, tile, 7, rgb(ground[1]));
        break;
      case '=':
        painter.fillRounded(px, py, tile, 10, 3, paint::brown);
        painter.fillBox(px, py, tile, 3, paint::sand);
        break;
      case '^':
        for (int spike = 0; spike < 4; ++spike) {
          painter.fillTriangle({px + spike * 8.0f, py + 32.0f}, {px + spike * 8.0f + 4, py + 14.0f}, {px + spike * 8.0f + 8, py + 32.0f}, paint::fog);
        }
        break;
      case 'L': {
        const int swell = map.at(x, y - 1, '.') == 'L' ? 0 : 6 + static_cast<int>(3 * std::sin(clock * 3 + static_cast<float>(x)));
        painter.fillBox(px, py + swell, tile, tile - swell, paint::orange);
        if (swell > 0) painter.fillBox(px, py + swell, tile, 4, paint::yellow);
        break;
      }
      case 'o': {
        const float turn = std::fabs(std::sin(clock * 3 + static_cast<float>(x)));
        const Vec2 middle = {px + 16.0f, py + 16.0f};
        const Vec2 corners[] = {middle + Vec2{0, -10}, middle + Vec2{2 + 6 * turn, 0}, middle + Vec2{0, 10}, middle - Vec2{2 + 6 * turn, 0}};
        painter.fillPolygon(corners, 4, paint::yellow);
        break;
      }
      case 'B':
        painter.fillBox(px + 4, py + 26, 24, 6, paint::steel);
        painter.fillRounded(px + 2, py + 18, 28, 7, 3, paint::pink);
        break;
      case 'C':
      case 'c':
        painter.fillBox(px + 8, py - 20, 4, 52, paint::fog);
        painter.fillTriangle({px + 12.0f, py - 20.0f}, {px + 34.0f, py - 11.0f}, {px + 12.0f, py - 2.0f}, kind == 'c' ? paint::green : paint::red);
        break;
      case 'E':
        painter.fillRounded(px - 2, py - 32, 38, 64, 16, paint::violet);
        painter.fillRounded(px + 4, py - 26, 26, 58, 11, mixColors(paint::cyan, paint::white, static_cast<int>(16 + 14 * std::sin(clock * 5))));
        break;
      default:
        break;
    }
  }

  void drawControls(Painter& painter) const {
    if (option("control") == 1 || clock > 12) return;  // Only a reminder.
    painter.text(static_cast<int>(padMiddle), 390, "< walk >", fonts::caption, paint::white, Align::Center);
    painter.text(320, 390, "jump", fonts::caption, paint::white, Align::Center);
  }

  static constexpr float padEnd = 205, padMiddle = 105, liftSpeed = 55;

  std::vector<TileMap> levels;
  TileMap map;
  std::vector<Foe> foes;
  std::vector<Lift> lifts;
  Particles particles;
  Sprite heroPoses[3], walker, hopper, flyer;
  Box hero;
  Vec2 speed, camera, checkpoint;
  float facing = 1, walking = 0, sincePad = 1, wantsJump = 0, coyote = 0, safeLeft = 0, deadLeft = 0, clock = 0, messageLeft = 0;
  bool isGrounded = false, hasDoubleJump = false, isSprung = false;
  int lives = 5, level = 0, gems = 0;
};

const GameRegistration registration({"climber", "Gem Climber", icons::mountain, GameCategory::Action, 10,
                                     "Run, jump and collect gems through four worlds full of spikes, lava and grumpy creatures.",
                                     "The lower left half of the screen walks: touch left or right of its middle. A touch anywhere else jumps; keep it there to jump higher, and "
                                     "tap again in the air for a second jump. The hero keeps walking for a moment while your finger moves over to jump. Land on creatures to get "
                                     "rid of them. Flags save your place, and thirty gems are worth a life. You can also walk by tilting the watch; choose that in the settings.",
                                     ScoreKind::Points, {}, true, true, {{"control", "Walking", {"Touch", "Tilt"}}}, [] { return std::make_unique<ClimberGame>(); }});

}  // namespace

}  // namespace cyborg
