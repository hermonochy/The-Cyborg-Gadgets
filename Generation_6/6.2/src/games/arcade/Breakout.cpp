#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int columns = 11, brickWidth = 32, brickHeight = 16, left = 29, top = 64;
constexpr float paddleY = 432, ballRadius = 6;

// One level per block of lines. Digits are ordinary bricks in six colours, H takes two hits, X explodes and # never breaks.
constexpr const char* builtInLevels =
    "...........\n11111111111\n22222222222\n33333333333\n44444444444\n55555555555\n"
    "\n"
    ".1.1.1.1.1.\n2.2.2.2.2.2\n.3.3.X.3.3.\n4.4.4.4.4.4\n.5.5.5.5.5.\n6.6.6.6.6.6\n"
    "\n"
    "HHHHHHHHHHH\n1.........1\n1.2222222.1\n1.2.XXX.2.1\n1.2222222.1\n1.........1\n33333333333\n"
    "\n"
    ".....5.....\n....555....\n...55X55...\n..5555555..\n.HHHHHHHHH.\n..4444444..\n...44X44...\n....444....\n"
    "\n"
    "1.2.3.4.5.6\n1.2.3.4.5.6\n#.#.#.#.#.#\n1.2.3.4.5.6\n1.2.3.4.5.6\nH.H.H.H.H.H\n"
    "\n"
    "..66...66..\n.6666.6666.\n66666X66666\n.666666666.\n..6666666..\n...66H66...\n....HHH....\n.....H.....\n"
    "\n"
    "#1111X1111#\n#2222.2222#\n#3333.3333#\n#4444.4444#\n#5555X5555#\n###HHHHH###\n"
    "\n"
    "X.X.X.X.X.X\nHHHHHHHHHHH\n12345654321\nHHHHHHHHHHH\n65432123456\nHHHHHHHHHHH\nX.X.X.X.X.X\n";

enum class Gift : uint8_t { Wide, Balls, Slow, Laser, Life };

class BreakoutGame : public Game {
 public:
  void start() override {
    levels.clear();
    std::string block, text = asset("levels.txt", builtInLevels) + "\n\n";
    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find('\n', at);
      const std::string line = text.substr(at, end - at);
      at = end == std::string::npos ? text.size() : end + 1;
      if (line.empty() || line == "\r") {
        if (!block.empty()) levels.push_back(TileMap::fromText(block));
        block.clear();
      } else {
        block += line + "\n";
      }
    }
    lives = 3;
    level = 0;
    paddle = width() / 2.0f;
    loadLevel();
  }

  void update(float dt) override {
    if (touch().isDown) paddle = mix(paddle, touch().position.x, easing(dt, 0.012f));
    paddle = std::clamp(paddle, paddleWidth() / 2 + 12, width() - paddleWidth() / 2 - 12);
    particles.update(dt, 200);
    wideLeft = std::max(0.0f, wideLeft - dt);
    slowLeft = std::max(0.0f, slowLeft - dt);
    laserLeft = std::max(0.0f, laserLeft - dt);
    if (isHeld) {
      balls[0].position = {paddle, paddleY - 14};
      if (touch().tapped || (touch().released && touch().heldFor > 0.3f)) launch();
      return;
    }
    if (laserLeft > 0 && (sinceShot += dt) > 0.28f) {
      sinceShot = 0;
      for (const float side : {-1.0f, 1.0f}) shots.add({paddle + side * paddleWidth() * 0.4f, paddleY - 8});
      audio().play({Wave::Square, 1400, 500, 0.07f, 0.12f});
    }
    for (Vec2& shot : shots) {
      shot.y -= 420 * dt;
      if (hitBrickAt(shot)) shot.y = -100;
    }
    shots.removeIf([](const Vec2& shot) { return shot.y < 40; });
    for (Ball& ball : balls) moveBall(ball, dt);
    balls.removeIf([this](const Ball& ball) { return ball.position.y > height() + 10; });
    for (Falling& gift : gifts) {
      gift.position.y += 110 * dt;
      if (std::fabs(gift.position.y - paddleY) < 14 && std::fabs(gift.position.x - paddle) < paddleWidth() / 2 + 12) {
        take(gift.kind);
        gift.position.y = 9999;
      }
    }
    gifts.removeIf([this](const Falling& gift) { return gift.position.y > height(); });
    if (breakable == 0) {
      addScore(100 * (level + 1));
      audio().play(sounds::win);
      ++level;
      loadLevel();
    } else if (balls.isEmpty()) {
      audio().play(sounds::lose);
      if (--lives == 0) return finish("No balls left");
      hold();
    }
  }

  void draw(Painter& painter) override {
    static constexpr uint16_t colors[] = {paint::red, paint::orange, paint::yellow, paint::green, paint::cyan, paint::violet};
    painter.clear(paint::night);
    for (int y = 0; y < bricks.height(); ++y) {
      for (int x = 0; x < columns; ++x) {
        const char kind = bricks.at(x, y);
        if (kind == ' ' || kind == '.') continue;
        const int px = left + x * brickWidth, py = top + y * brickHeight;
        uint16_t color = paint::steel;
        if (kind >= '1' && kind <= '6') color = colors[kind - '1'];
        if (kind == 'H') color = paint::fog;
        if (kind == 'h') color = paint::steel;
        if (kind == 'X') color = paint::amber;
        painter.fillBox(px + 1, py + 1, brickWidth - 2, brickHeight - 2, color);
        painter.fillBox(px + 1, py + 1, brickWidth - 2, 2, mixColors(color, paint::white, 14));
        if (kind == '#') painter.drawBox(px + 4, py + 4, brickWidth - 8, brickHeight - 8, paint::black);
        if (kind == 'X') painter.fillCircle(px + brickWidth / 2.0f, py + brickHeight / 2.0f, 4, paint::red);
      }
    }
    static constexpr const char* letters[] = {"W", "B", "S", "L", "+"};
    static constexpr uint16_t giftColors[] = {paint::cyan, paint::violet, paint::green, paint::red, paint::pink};
    for (const Falling& gift : gifts) {
      const int kind = static_cast<int>(gift.kind);
      painter.fillRounded(static_cast<int>(gift.position.x) - 17, static_cast<int>(gift.position.y) - 12, 34, 24, 12, giftColors[kind]);
      painter.text(static_cast<int>(gift.position.x), static_cast<int>(gift.position.y) - 13, letters[kind], fonts::caption, paint::black, Align::Center);
    }
    for (const Vec2& shot : shots) painter.fillBox(static_cast<int>(shot.x) - 1, static_cast<int>(shot.y), 3, 12, paint::red);
    painter.fillRounded(static_cast<int>(paddle - paddleWidth() / 2), static_cast<int>(paddleY), static_cast<int>(paddleWidth()), 11, 5, laserLeft > 0 ? paint::red : paint::cyan);
    for (const Ball& ball : balls) painter.fillCircle(ball.position.x, ball.position.y, ballRadius, paint::white);
    particles.draw(painter);
    if (isHeld) painter.text(width() / 2, 320, "Level " + std::to_string(level + 1), fonts::title, paint::white, Align::Center);
    if (isHeld) painter.text(width() / 2, 360, "tap to serve", fonts::caption, paint::fog, Align::Center);
    drawHud(painter, std::to_string(score()), std::string(static_cast<size_t>(lives), '*'), paint::fog);
  }

  std::string statusLine() const override { return "Level " + std::to_string(level + 1) + ", score " + std::to_string(score()); }

  void save(JsonObject target) const override {
    target["level"] = level;
    target["lives"] = lives;
    target["score"] = score();
    target["bricks"] = bricks.text();
  }

  bool load(JsonObjectConst saved) override {
    level = std::max(0, saved["level"] | 0);
    lives = std::clamp(saved["lives"] | 3, 1, 9);
    setScore(saved["score"] | 0);
    loadLevel();
    const std::string left = saved["bricks"] | "";
    if (left.size() != bricks.text().size()) return true;  // Another set of levels: begin this one afresh.
    for (size_t index = 0; index < left.size(); ++index) bricks.set(static_cast<int>(index) % columns, static_cast<int>(index) / columns, left[index]);
    countBricks();
    return breakable > 0;
  }

 private:
  struct Ball {
    Vec2 position, velocity;
  };
  struct Falling {
    Vec2 position;
    Gift kind = Gift::Wide;
  };

  float paddleWidth() const { return wideLeft > 0 ? 116 : 76; }
  float speed() const { return (option("speed") == 0 ? 230.0f : option("speed") == 1 ? 285.0f : 350.0f) * (1 + 0.05f * std::min(level, 10)) * (slowLeft > 0 ? 0.65f : 1); }

  void loadLevel() {
    if (levels.empty()) return finish("The level file has no levels");
    const TileMap& source = levels[static_cast<size_t>(level) % levels.size()];
    bricks = TileMap(columns, std::min(16, source.height()), ' ');
    for (int y = 0; y < bricks.height(); ++y) {
      for (int x = 0; x < columns; ++x) {
        const char kind = source.at(x, y, ' ');
        bricks.set(x, y, (kind >= '1' && kind <= '6') || kind == 'H' || kind == 'h' || kind == 'X' || kind == '#' ? kind : ' ');
      }
    }
    countBricks();
    gifts.clear();
    shots.clear();
    wideLeft = slowLeft = laserLeft = 0;
    hold();
  }

  void countBricks() {
    breakable = 0;
    for (const char kind : bricks.text()) breakable += kind != ' ' && kind != '#';
  }

  void hold() {
    balls.clear();
    balls.add({{paddle, paddleY - 14}, {}});
    isHeld = true;
  }

  void launch() {
    isHeld = false;
    balls[0].velocity = Vec2::fromAngle(-pi / 2 + random().between(-0.4f, 0.4f), speed());
    audio().play(sounds::bounce);
  }

  void moveBall(Ball& ball, float dt) {
    ball.velocity = ball.velocity.normalized() * speed();
    const int pieces = 1 + static_cast<int>(speed() * dt / ballRadius);
    for (int piece = 0; piece < pieces; ++piece) {
      const float part = dt / pieces;
      // One axis at a time tells which side of a brick was hit.
      ball.position.x += ball.velocity.x * part;
      if (ball.position.x < ballRadius + 6 || ball.position.x > width() - ballRadius - 6) {
        ball.velocity.x = std::copysign(ball.velocity.x, ball.position.x < 100 ? 1.0f : -1.0f);
        audio().play(sounds::tick);
      } else if (hitBrickAt(ball.position + Vec2{std::copysign(ballRadius, ball.velocity.x), 0})) {
        ball.velocity.x = -ball.velocity.x;
        ball.position.x += ball.velocity.x * part;
      }
      ball.position.y += ball.velocity.y * part;
      if (ball.position.y < 48 && ball.velocity.y < 0) {
        ball.velocity.y = -ball.velocity.y;
        audio().play(sounds::tick);
      } else if (hitBrickAt(ball.position + Vec2{0, std::copysign(ballRadius, ball.velocity.y)})) {
        ball.velocity.y = -ball.velocity.y;
        ball.position.y += ball.velocity.y * part;
      }
      if (ball.velocity.y > 0 && circleTouchesBox(ball.position, ballRadius, {paddle - paddleWidth() / 2, paddleY, paddleWidth(), 11})) {
        const float offset = std::clamp((ball.position.x - paddle) / (paddleWidth() / 2), -1.0f, 1.0f);
        ball.velocity = Vec2::fromAngle(-pi / 2 + offset * 1.05f, speed());
        audio().play(sounds::bounce);
      }
    }
    // A ball that only flies sideways would never come back.
    if (std::fabs(ball.velocity.y) < speed() * 0.12f) ball.velocity.y = std::copysign(speed() * 0.2f, ball.velocity.y == 0 ? 1.0f : ball.velocity.y);
  }

  bool hitBrickAt(Vec2 point) {
    const int x = static_cast<int>(std::floor((point.x - left) / brickWidth)), y = static_cast<int>(std::floor((point.y - top) / brickHeight));
    if (bricks.at(x, y, ' ') == ' ') return false;
    strike(x, y);
    return true;
  }

  void strike(int x, int y) {
    const char kind = bricks.at(x, y, ' ');
    if (kind == ' ') return;
    const Vec2 center = {left + (x + 0.5f) * brickWidth, top + (y + 0.5f) * brickHeight};
    if (kind == '#') return audio().play({Wave::Square, 1800, 1700, 0.03f, 0.15f});
    if (kind == 'H') {
      bricks.set(x, y, 'h');
      audio().play({Wave::Square, 300, 280, 0.05f, 0.3f});
      return;
    }
    bricks.set(x, y, ' ');
    --breakable;
    addScore(kind == 'h' ? 25 : 10);
    audio().play({Wave::Square, 520.0f + 40 * static_cast<float>(bricks.height() - y), 700, 0.05f, 0.25f});
    particles.burst(random(), center, paint::amber, kind == 'X' ? 20 : 6, kind == 'X' ? 180 : 90);
    if (random().chance(0.13f)) gifts.add({center, static_cast<Gift>(random().below(random().chance(0.3f) ? 5 : 4))});
    if (kind != 'X') return;
    audio().play(sounds::explosion);
    for (int dy = -1; dy <= 1; ++dy) {
      for (int dx = -1; dx <= 1; ++dx) strike(x + dx, y + dy);
    }
  }

  void take(Gift kind) {
    audio().play(sounds::powerUp);
    addScore(20);
    switch (kind) {
      case Gift::Wide:
        wideLeft = 15;
        break;
      case Gift::Slow:
        slowLeft = 12;
        break;
      case Gift::Laser:
        laserLeft = 9;
        break;
      case Gift::Life:
        lives = std::min(lives + 1, 5);
        break;
      case Gift::Balls: {
        const size_t present = balls.size();
        for (size_t index = 0; index < present; ++index) {
          for (const float turn : {-0.35f, 0.35f}) balls.add({balls[index].position, balls[index].velocity.rotated(turn)});
        }
        break;
      }
    }
  }

  std::vector<TileMap> levels;
  TileMap bricks;
  Pool<Ball, 12> balls;
  Pool<Falling, 8> gifts;
  Pool<Vec2, 24> shots;
  Particles particles;
  int level = 0, lives = 3, breakable = 0;
  float paddle = 0, wideLeft = 0, slowLeft = 0, laserLeft = 0, sinceShot = 0;
  bool isHeld = true;
};

const GameRegistration registration({"breakout", "Brickfall", icons::wall, GameCategory::Arcade, 30,
                                     "Clear eight walls of bricks with ball and bat. Then they come back faster.",
                                     "Slide a finger to move the bat and tap to serve. Grey bricks take two hits, orange ones blow up their neighbours and dark ones never "
                                     "break. Catch the falling capsules: W wide bat, B more balls, S slow, L laser, + an extra ball.",
                                     ScoreKind::Points, {}, false, true, {{"speed", "Ball speed", {"Slow", "Normal", "Fast"}, 1}},
                                     [] { return std::make_unique<BreakoutGame>(); }});

}  // namespace

}  // namespace cyborg
