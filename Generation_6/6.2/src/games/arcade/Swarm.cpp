#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int columns = 8, rows = 5, stepX = 38, stepY = 32, pixel = 2;
constexpr float cannonY = 436;

const std::vector<Sprite::Color> bodyColors = {{'o', paint::white}};

// Three kinds with two poses each: dart, beetle and jellyfish.
const std::vector<const char*> shapes[3][2] = {
    {{"....o..o....", "...oo..oo...", "..oooooooo..", ".oo.o..o.oo.", "..oooooooo..", "....oooo....", "...o....o...", "..o......o.."},
     {"....o..o....", "...oo..oo...", "..oooooooo..", ".oo.o..o.oo.", "..oooooooo..", "....oooo....", "....o..o....", "....o..o...."}},
    {{"o..oooooo..o", ".oooooooooo.", "..oo.oo.oo..", "oooooooooooo", ".oooo..oooo.", "o..oooooo..o", "....o..o....", "...o....o..."},
     {"...oooooo...", "oooooooooooo", "..oo.oo.oo..", ".oooooooooo.", "ooooo..ooooo", "...oooooo...", "....o..o....", ".....oo....."}},
    {{"...oooooo...", "..oooooooo..", ".ooo.oo.ooo.", ".oooooooooo.", "..oooooooo..", "..o.o..o.o..", ".o..o..o..o.", ".o...oo...o."},
     {"...oooooo...", "..oooooooo..", ".ooo.oo.ooo.", ".oooooooooo.", "..oooooooo..", "..o.o..o.o..", "...oo..oo...", "..o..oo..o.."}}};

class SwarmGame : public Game {
 public:
  void start() override {
    for (int kind = 0; kind < 3; ++kind) {
      static constexpr uint16_t colors[] = {paint::pink, paint::cyan, paint::green};
      for (int pose = 0; pose < 2; ++pose) sprites[kind][pose] = Sprite::fromText(shapes[kind][pose], bodyColors).tinted(colors[kind]);
    }
    lives = 3;
    wave = 0;
    cannon = width() / 2.0f;
    particles.clear();
    nextWave();
  }

  void update(float dt) override {
    particles.update(dt, 120);
    time += dt;
    if (touch().isDown) cannon = mix(cannon, touch().position.x, easing(dt, 0.02f));
    cannon = std::clamp(cannon, 40.0f, width() - 40.0f);
    if (stunLeft > 0) {
      stunLeft -= dt;
      return;
    }
    if (touch().isDown && (reload -= dt) <= 0 && !shots.isFull()) {
      reload = 0.42f;
      shots.add({cannon, cannonY - 14});
      audio().play(sounds::shot);
    }
    if (!touch().isDown) reload = std::max(0.0f, reload - dt);
    march(dt);
    for (Vec2& shot : shots) shot.y -= 460 * dt, strike(shot);
    shots.removeIf([](const Vec2& shot) { return shot.y < 40; });
    for (Bomb& bomb : bombs) {
      bomb.position.y += (130 + 10 * static_cast<float>(std::min(wave, 12)) + (bomb.kind == 2 ? 60 : 0)) * dt;
      if (bomb.kind == 1) bomb.position.x += std::sin(time * 7) * 70 * dt;
      if (chew(bomb.position, 5)) bomb.position.y = 9999;
      if (std::fabs(bomb.position.y - cannonY) < 10 && std::fabs(bomb.position.x - cannon) < 19) hurt(), bomb.position.y = 9999;
    }
    bombs.removeIf([this](const Bomb& bomb) { return bomb.position.y > cannonY + 20 && bomb.position.y <= height() + 9999; });
    moveVisitor(dt);
    if (alive == 0) {
      addScore(100);
      audio().play(sounds::win);
      nextWave();
    }
  }

  void draw(Painter& painter) override {
    painter.clear(paint::black);
    painter.fillBox(0, 454, width(), 2, paint::forest);
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) {
        if (!isAlive[y][x]) continue;
        const Vec2 at = placeOf(x, y);
        painter.sprite(sprites[kindOf(y)][pose], static_cast<int>(at.x) - 12, static_cast<int>(at.y) - 8, pixel);
      }
    }
    for (int index = 0; index < 4; ++index) {
      for (int y = 0; y < shieldHeight; ++y) {
        for (int x = 0; x < shieldWidth; ++x) {
          if (shields[index][y] >> x & 1) painter.fillBox(static_cast<int>(shieldLeft(index)) + x * 4, shieldTop + y * 4, 4, 4, paint::forest);
        }
      }
    }
    if (visitorWay != 0) {
      painter.fillRounded(static_cast<int>(visitor) - 18, 62, 36, 10, 5, paint::red);
      painter.fillRounded(static_cast<int>(visitor) - 9, 55, 18, 10, 5, paint::orange);
    }
    for (const Vec2& shot : shots) painter.fillBox(static_cast<int>(shot.x) - 1, static_cast<int>(shot.y), 3, 12, paint::yellow);
    for (const Bomb& bomb : bombs) {
      const int x = static_cast<int>(bomb.position.x), y = static_cast<int>(bomb.position.y);
      if (bomb.kind == 0) painter.fillBox(x - 1, y - 6, 3, 12, paint::white);
      if (bomb.kind == 1) painter.fillCircle(static_cast<float>(x), static_cast<float>(y), 5, paint::violet);
      if (bomb.kind == 2) painter.fillTriangle({x - 5.0f, y - 7.0f}, {x + 5.0f, y - 7.0f}, {x + 0.0f, y + 7.0f}, paint::orange);
    }
    if (stunLeft <= 0 || std::fmod(stunLeft, 0.2f) > 0.1f) {
      painter.fillRounded(static_cast<int>(cannon) - 19, static_cast<int>(cannonY) - 2, 38, 13, 4, paint::cyan);
      painter.fillBox(static_cast<int>(cannon) - 3, static_cast<int>(cannonY) - 12, 6, 12, paint::cyan);
    }
    particles.draw(painter);
    drawHud(painter, std::to_string(score()), std::string(static_cast<size_t>(lives), '*'), paint::fog);
  }

  std::string statusLine() const override { return "Wave " + std::to_string(wave) + ", score " + std::to_string(score()); }

 private:
  static constexpr int shieldWidth = 12, shieldHeight = 9, shieldTop = 372;
  struct Bomb {
    Vec2 position;
    int kind = 0;
  };

  static int kindOf(int row) { return row == 0 ? 0 : row < 3 ? 1 : 2; }
  static float shieldLeft(int index) { return 41.0f + 93 * static_cast<float>(index); }
  Vec2 placeOf(int x, int y) const { return {originX + x * stepX, originY + y * stepY}; }

  void nextWave() {
    ++wave;
    alive = columns * rows;
    for (auto& row : isAlive) std::fill(std::begin(row), std::end(row), true);
    originX = 60;
    originY = 96 + static_cast<float>(std::min(wave - 1, 6)) * 14;
    way = 1;
    pose = 0;
    sinceMarch = 0;
    shots.clear();
    bombs.clear();
    visitorWay = 0;
    visitorIn = 14;
    for (auto& shield : shields) {
      for (int y = 0; y < shieldHeight; ++y) {
        const int inset = y < 2 ? 2 - y : 0;
        shield[y] = static_cast<uint16_t>(((1 << (shieldWidth - 2 * inset)) - 1) << inset);
        if (y > 5) shield[y] &= static_cast<uint16_t>(~(0x3F << 3));
      }
    }
  }

  // The fewer are left, the faster they come.
  void march(float dt) {
    const float interval = std::max(0.045f, (0.12f + 0.55f * static_cast<float>(alive) / (columns * rows)) * std::pow(0.93f, static_cast<float>(wave - 1)));
    if ((sinceMarch += dt) < interval) return;
    sinceMarch = 0;
    pose = 1 - pose;
    static constexpr float notes[] = {110, 98, 87, 82};
    audio().play({Wave::Square, notes[beat = (beat + 1) % 4], 60, 0.07f, 0.3f});
    float lowest = 1e6f, highest = -1e6f, bottom = 0;
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) {
        if (!isAlive[y][x]) continue;
        const Vec2 at = placeOf(x, y);
        lowest = std::min(lowest, at.x);
        highest = std::max(highest, at.x);
        bottom = std::max(bottom, at.y);
      }
    }
    if ((way > 0 && highest + 8 > width() - 26) || (way < 0 && lowest - 8 < 26)) {
      way = -way;
      originY += 14;
      if (bottom + 14 > cannonY - 26) return finish("The swarm has landed");
    } else {
      originX += way * 8;
    }
    if (random().chance(0.3f + 0.02f * static_cast<float>(wave))) drop();
  }

  void drop() {
    // From the lowest one of a column, preferably above the cannon.
    int column = random().below(columns);
    if (random().chance(0.4f)) column = std::clamp(static_cast<int>(std::lround((cannon - originX) / stepX)), 0, columns - 1);
    for (int y = rows - 1; y >= 0; --y) {
      if (!isAlive[y][column]) continue;
      bombs.add({placeOf(column, y) + Vec2{0, 12}, 2 - kindOf(y)});
      return;
    }
  }

  void strike(Vec2& shot) {
    if (chew(shot, 4)) {
      shot.y = -100;
      return;
    }
    if (visitorWay != 0 && shot.y < 76 && shot.y > 50 && std::fabs(shot.x - visitor) < 20) {
      addScore(50 * random().whole(1, 6));
      particles.burst(random(), {visitor, 64}, paint::red, 26, 150, 0.8f);
      audio().play(sounds::powerUp);
      visitorWay = 0;
      visitorIn = random().between(12, 24);
      shot.y = -100;
      return;
    }
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) {
        const Vec2 at = placeOf(x, y);
        if (!isAlive[y][x] || std::fabs(shot.x - at.x) > 14 || std::fabs(shot.y - at.y) > 11) continue;
        static constexpr int values[] = {30, 20, 10};
        static constexpr uint16_t colors[] = {paint::pink, paint::cyan, paint::green};
        isAlive[y][x] = false;
        --alive;
        addScore(values[kindOf(y)]);
        particles.burst(random(), at, colors[kindOf(y)], 12, 120);
        audio().play(sounds::hit);
        shot.y = -100;
        return;
      }
    }
  }

  // Bites a piece out of the shields. True when something was there.
  bool chew(Vec2 at, int size) {
    const int y = static_cast<int>(at.y - shieldTop) / 4;
    if (at.y < shieldTop || y >= shieldHeight) return false;
    for (int index = 0; index < 4; ++index) {
      const int x = static_cast<int>(std::floor((at.x - shieldLeft(index)) / 4));
      if (x < 0 || x >= shieldWidth || !(shields[index][y] >> x & 1)) continue;
      for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -size / 2; dx <= size / 2; ++dx) {
          if (y + dy < 0 || y + dy >= shieldHeight || x + dx < 0 || x + dx >= shieldWidth || random().chance(0.25f)) continue;
          shields[index][y + dy] &= static_cast<uint16_t>(~(1 << (x + dx)));
        }
      }
      shields[index][y] &= static_cast<uint16_t>(~(1 << x));
      return true;
    }
    return false;
  }

  void moveVisitor(float dt) {
    if (visitorWay == 0) {
      if ((visitorIn -= dt) > 0) return;
      visitorWay = random().chance(0.5f) ? 1 : -1;
      visitor = visitorWay > 0 ? -20.0f : width() + 20.0f;
      return;
    }
    visitor += static_cast<float>(visitorWay) * 95 * dt;
    if (visitor < -30 || visitor > width() + 30) {
      visitorWay = 0;
      visitorIn = random().between(12, 24);
    }
  }

  void hurt() {
    particles.burst(random(), {cannon, cannonY}, paint::cyan, 36, 190, 1);
    audio().play(sounds::explosion);
    if (--lives == 0) return finish("Overrun in wave " + std::to_string(wave));
    stunLeft = 1.6f;
    bombs.clear();
  }

  Sprite sprites[3][2];
  bool isAlive[rows][columns] = {};
  uint16_t shields[4][shieldHeight] = {};
  int alive = 0, wave = 0, lives = 3, pose = 0, beat = 0, visitorWay = 0;
  float originX = 0, originY = 0, way = 1, sinceMarch = 0, cannon = 0, reload = 0, stunLeft = 0, visitor = 0, visitorIn = 0, time = 0;
  Pool<Vec2, 3> shots;
  Pool<Bomb, 10> bombs;
  Particles particles;
};

const GameRegistration registration({"swarm", "Swarm", icons::alien, GameCategory::Arcade, 60,
                                     "Rows of invaders march down on you. Hold them off for as many waves as you can.",
                                     "Slide a finger to move the cannon; it fires while you touch the screen. The green shields wear away from both sides. Three kinds of "
                                     "invaders drop different bombs, and the red visitor at the top is worth up to 300 points.",
                                     ScoreKind::Points, {}, false, false, {}, [] { return std::make_unique<SwarmGame>(); }});

}  // namespace

}  // namespace cyborg
