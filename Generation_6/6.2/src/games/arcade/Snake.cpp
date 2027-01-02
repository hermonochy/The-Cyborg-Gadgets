#include <deque>

#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int columns = 18, rows = 20, cell = 20, left = 25, top = 50;

struct Cell {
  int x = 0, y = 0;
  bool operator==(const Cell& other) const { return x == other.x && y == other.y; }
};

class SnakeGame : public Game {
 public:
  void start() override {
    arena = option("arena");
    walls = TileMap(columns, rows, ' ');
    if (arena == 2) {
      for (const Cell corner : {Cell{4, 4}, Cell{13, 4}, Cell{4, 15}, Cell{13, 15}}) {
        for (int step = -1; step <= 1; ++step) walls.set(corner.x + step, corner.y, '#'), walls.set(corner.x, corner.y + step, '#');
      }
    } else if (arena == 3) {
      for (int x = 3; x < columns - 3; ++x) {
        if (x != 8 && x != 9) walls.set(x, 6, '#'), walls.set(x, 13, '#');
      }
    }
    snake.clear();
    for (int index = 0; index < 4; ++index) snake.push_back({columns / 2 - index, rows / 2});
    dropped = snake.back();
    heading = wanted = {1, 0};
    baseInterval = option("speed") == 0 ? 0.24f : option("speed") == 1 ? 0.17f : 0.115f;
    sinceStep = 0;
    growing = 0;
    bonusLeft = 0;
    eaten = 0;
    particles.clear();
    placeFood();
  }

  void update(float dt) override {
    readControls();
    particles.update(dt);
    if (bonusLeft > 0) bonusLeft -= dt;
    sinceStep += dt;
    if (sinceStep < interval()) return;
    sinceStep -= interval();
    move();
  }

  void draw(Painter& painter) override {
    painter.clear(paint::black);
    painter.drawBox(left - 3, top - 3, columns * cell + 6, rows * cell + 6, arena == 0 ? paint::slate : paint::steel, 3);
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) {
        if (walls.at(x, y) == '#') painter.fillRounded(left + x * cell + 1, top + y * cell + 1, cell - 2, cell - 2, 4, paint::steel);
      }
    }
    const Vec2 apple = middleOf(food);
    painter.fillCircle(apple.x, apple.y, 8, paint::red);
    painter.fillBox(static_cast<int>(apple.x), static_cast<int>(apple.y) - 11, 2, 5, paint::green);
    if (bonusLeft > 0) {
      const Vec2 spot = middleOf(bonus);
      painter.drawCircle(spot.x, spot.y, 6 + 3 * std::sin(bonusLeft * 9), paint::yellow, 3);
    }
    // Head and tail glide between cells, so the snake moves smoothly whatever its speed.
    const float share = std::min(1.0f, sinceStep / interval());
    for (size_t index = snake.size(); index-- > 0;) {
      const Cell behind = index + 1 < snake.size() ? snake[index + 1] : dropped;
      Vec2 position = middleOf(snake[index]);
      if (index == 0 || index + 1 == snake.size()) {
        if (std::abs(behind.x - snake[index].x) + std::abs(behind.y - snake[index].y) == 1) position = mix(middleOf(behind), position, share);
      }
      const uint16_t color = mixColors(paint::cyan, paint::blue, static_cast<int>(std::min<size_t>(32, index * 2)));
      painter.fillCircle(position.x, position.y, index == 0 ? 10 : 9 - std::min(3.0f, static_cast<float>(index) / static_cast<float>(snake.size()) * 3), color);
      if (index > 0) {
        const Cell ahead = snake[index - 1];
        if (index > 1 && std::abs(ahead.x - snake[index].x) + std::abs(ahead.y - snake[index].y) == 1) {
          const Vec2 between = (middleOf(ahead) + position) / 2;
          painter.fillCircle(between.x, between.y, 7, color);
        }
        continue;
      }
      const Vec2 forward = {static_cast<float>(heading.x), static_cast<float>(heading.y)}, side = forward.perpendicular();
      for (const float eye : {-4.0f, 4.0f}) {
        const Vec2 at = position + forward * 3 + side * eye;
        painter.fillCircle(at.x, at.y, 2, paint::black);
      }
    }
    particles.draw(painter);
    drawHud(painter, std::to_string(score()), std::to_string(snake.size()) + " long", paint::fog);
  }

  std::string statusLine() const override { return "Score " + std::to_string(score()); }

 private:
  static Vec2 middleOf(Cell at) { return {left + (at.x + 0.5f) * cell, top + (at.y + 0.5f) * cell}; }
  float interval() const { return std::max(0.055f, baseInterval * std::pow(0.985f, static_cast<float>(eaten))); }

  void turnTo(Cell direction) {
    if (direction.x + heading.x != 0 || direction.y + heading.y != 0) wanted = direction;  // Never straight back.
  }

  void readControls() {
    switch (option("control")) {
      case 0:
        if (touch().swipe == Swipe::Left) turnTo({-1, 0});
        if (touch().swipe == Swipe::Right) turnTo({1, 0});
        if (touch().swipe == Swipe::Up) turnTo({0, -1});
        if (touch().swipe == Swipe::Down) turnTo({0, 1});
        break;
      case 1:
        if (touch().pressed) {
          // A tap on one side turns the snake that way, as seen by the snake.
          const bool toRight = touch().position.x > width() / 2.0f;
          turnTo(toRight ? Cell{-heading.y, heading.x} : Cell{heading.y, -heading.x});
        }
        break;
      default: {
        const Vec2 lean = tilt().lean();
        // Only a clear direction counts: halfway between two, the snake keeps its way.
        const float across = std::fabs(lean.x), along = std::fabs(lean.y);
        if (std::max(across, along) < 0.3f || std::min(across, along) > 0.75f * std::max(across, along)) break;
        turnTo(across > along ? Cell{lean.x > 0 ? 1 : -1, 0} : Cell{0, lean.y > 0 ? 1 : -1});
        break;
      }
    }
  }

  void move() {
    heading = wanted;
    Cell next = {snake.front().x + heading.x, snake.front().y + heading.y};
    if (arena == 0) {
      next = {(next.x + columns) % columns, (next.y + rows) % rows};
    }
    const bool hitsItself = std::find(snake.begin(), snake.end() - (growing > 0 ? 0 : 1), next) != snake.end() - (growing > 0 ? 0 : 1);
    if (walls.at(next.x, next.y) == '#' || hitsItself) {
      audio().play(sounds::lose);
      finish(hitsItself ? "Bit its own tail" : "Hit the wall");
      return;
    }
    dropped = snake.back();
    snake.push_front(next);
    growing > 0 ? static_cast<void>(--growing) : snake.pop_back();
    if (next == food) eat(middleOf(food), 10 * (option("speed") + 1), 1);
    if (bonusLeft > 0 && next == bonus) {
      bonusLeft = 0;
      eat(middleOf(bonus), 50 * (option("speed") + 1), 0);
    }
  }

  void eat(Vec2 where, int points, int growth) {
    addScore(points);
    growing += growth + (growth > 0 && eaten % 5 == 4 ? 1 : 0);
    audio().play(growth > 0 ? sounds::coin : sounds::powerUp);
    particles.burst(random(), where, growth > 0 ? paint::red : paint::yellow, 14, 90);
    if (growth == 0) return;
    ++eaten;
    if (eaten % 6 == 0) {
      bonus = freeCell();
      bonusLeft = 6;
    }
    placeFood();
  }

  Cell freeCell() {
    for (int tries = 0; tries < 2000; ++tries) {
      const Cell at = {random().below(columns), random().below(rows)};
      const bool isTaken = walls.at(at.x, at.y) == '#' || std::find(snake.begin(), snake.end(), at) != snake.end() || at == food;
      if (!isTaken) return at;
    }
    return {0, 0};
  }

  void placeFood() { food = freeCell(); }

  TileMap walls;
  std::deque<Cell> snake;
  Cell dropped, heading, wanted, food, bonus;
  int arena = 0, growing = 0, eaten = 0;
  float baseInterval = 0.17f, sinceStep = 0, bonusLeft = 0;
  Particles particles;
};

const GameRegistration registration({"snake", "Snake", icons::worm, GameCategory::Arcade, 10,
                                     "Eat, grow and do not bite yourself. It gets faster with every bite.",
                                     "Swipe in the direction the snake should take. In the settings you can choose taps instead, which turn it left or right, or "
                                     "steering by tilting the watch. Yellow rings are worth five times as much but vanish after a few seconds.",
                                     ScoreKind::Points, {}, true, false,
                                     {{"control", "Steering", {"Swipe", "Tap left or right", "Tilt"}},
                                      {"speed", "Speed", {"Slow", "Normal", "Fast"}, 1},
                                      {"arena", "Arena", {"Open edges", "Walls", "Blocks", "Corridors"}}},
                                     [] { return std::make_unique<SnakeGame>(); }, nullptr, {20, 0}});

}  // namespace

}  // namespace cyborg
