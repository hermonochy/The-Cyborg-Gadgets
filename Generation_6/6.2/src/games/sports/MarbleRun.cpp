#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int tile = 34, columns = 11, rows = 12;
constexpr Vec2 corner{18, 50};
constexpr float ballRadius = 11, holeRadius = 14;

// # wall, O hole, S start, E goal, c coin, i ice, > < ^ v conveyor, k key, D door that all keys of the board open.
constexpr const char* builtInLevels =
    "###########\n#S..#....c#\n#...#.....#\n#...#..#..#\n#.......O.#\n####..#####\n#c........#\n#..O......#\n#....###..#\n#....#c...#\n#....#...E#\n###########\n---\n"
    "###########\n#S....O..c#\n###.......#\n#c....###.#\n#..O..#...#\n#.....#.O.#\n#.#####...#\n#.....#..##\n#.O...#...#\n#....c#.O.#\n#..O....E.#\n###########\n---\n"
    "###########\n#S..iiii.c#\n#...iiii..#\n#O.#####.O#\n#..#c..#..#\n#..#.O.#..#\n#..#...#..#\n#..##.##..#\n#O.......O#\n#..iiiii..#\n#c.iiEii..#\n###########\n---\n"
    "###########\n#S.>>>>..c#\n#..>>>>...#\n#####O##..#\n#c........#\n#..<<<<...#\n#.O<<<<.O.#\n#..#####..#\n#..v...#..#\n#..v.O.#.c#\n#..v....E.#\n###########\n---\n"
    "###########\n#S..#c.O.k#\n#...#.....#\n#.O.##.#..#\n#......#..#\n#..O...#O.#\n####D####.#\n#.....O...#\n#.O.....#.#\n#...O..c#.#\n#E....O.#c#\n###########\n---\n"
    "###########\n#S.O...O.c#\n#.....O...#\n#O.O....O.#\n#....O....#\n#.O....O.O#\n#...O.....#\n#O.....O..#\n#..O.O...O#\n#.....c.O.#\n#cO..O...E#\n###########\n---\n"
    "###########\n#S.ii#kiiO#\n#..ii#iiii#\n#O.ii#iiii#\n#..ii.iiii#\n#..ii#..O.#\n#D#########\n#...>>>>..#\n#.O.>>>>O.#\n#........c#\n#c..O...E.#\n###########\n---\n"
    "###########\n#S....^..k#\n###.O.^...#\n#k..#.^.O.#\n#.O.#.#...#\n#...#.###.#\n#.#...#c..#\n#.###D#.O.#\n#.O...#...#\n#c....#.O.#\n#..O.E#...#\n###########\n";

class MarbleGame : public Game {
 public:
  void start() override {
    levels.clear();
    const std::string text = asset("levels.txt", builtInLevels);
    for (size_t at = 0; at < text.size();) {
      const size_t end = text.find("---", at);
      TileMap map = TileMap::fromText(text.substr(at, end == std::string::npos ? std::string::npos : end - at));
      int x, y;
      if (map.width() == columns && map.height() == rows && map.find('S', x, y) && map.find('E', x, y)) levels.push_back(std::move(map));
      if (end == std::string::npos) break;
      at = text.find('\n', end);
      if (at == std::string::npos) break;
      ++at;
    }
    if (levels.empty()) return finish("The level file has no levels");
    level = 0;
    falls = 0;
    clock = 0;
    openLevel();
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    particles.update(dt);
    if (fallingFor > 0) {
      ball = mix(ball, fallingInto, easing(dt, 0.05f));
      if ((fallingFor -= dt) <= 0) ball = startAt, speed = {};
      return;
    }
    levelClock += dt;
    Vec2 lean = {tilt().steer(), -tilt().pull()};
    if (option("control") == 1) {
      stick.update(touch(), {0, 0, static_cast<float>(width()), static_cast<float>(height())});
      lean = stick.value();
    }
    // Rolling without slipping turns five sevenths of the pull into speed.
    leaning = mix(leaning, lean.limited(1), easing(dt, 0.04f));
    const char below = tileAt(ball);
    speed += leaning * (880 * dt);
    speed *= 1 - (below == 'i' ? 0.12f : 0.75f) * dt;
    if (below == '>') speed.x += 420 * dt;
    if (below == '<') speed.x -= 420 * dt;
    if (below == '^') speed.y -= 420 * dt;
    if (below == 'v') speed.y += 420 * dt;
    speed = speed.limited(640);
    roll(dt);
    touchThings();
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x1A120C));
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) drawTile(painter, x, y);
    }
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) drawWall(painter, x, y);
    }
    particles.draw(painter);
    drawBall(painter);
    stick.draw(painter, paint::fog);
    drawHud(painter, "Level " + std::to_string(level + 1) + "/" + std::to_string(levels.size()), std::to_string(score()), paint::white);
    char text[24];
    std::snprintf(text, sizeof(text), "%.1f s", static_cast<double>(levelClock));
    painter.text(width() / 2, 466, messageLeft > 0 ? message : text, fonts::caption, messageLeft > 0 ? paint::yellow : paint::sand, Align::Center);
  }

  std::string statusLine() const override { return "Level " + std::to_string(level + 1) + ", " + std::to_string(falls) + " falls"; }

  void save(JsonObject state) const override {
    state["level"] = level;
    state["falls"] = falls;
    state["score"] = levelScore;
  }
  bool load(JsonObjectConst state) override {
    const int wanted = state["level"] | -1;
    if (wanted < 0 || wanted >= static_cast<int>(levels.size())) return false;
    level = wanted;
    falls = std::max(0, state["falls"] | 0);
    setScore(state["score"] | 0);
    openLevel();
    return true;
  }

 private:
  static bool isWall(char kind) { return kind == '#' || kind == 'D'; }
  char tileAt(Vec2 at) const { return map.at(static_cast<int>(std::floor((at.x - corner.x) / tile)), static_cast<int>(std::floor((at.y - corner.y) / tile))); }
  static Vec2 middleOf(int x, int y) { return corner + Vec2{(static_cast<float>(x) + 0.5f) * tile, (static_cast<float>(y) + 0.5f) * tile}; }

  void openLevel() {
    map = levels[static_cast<size_t>(level)];
    int x = 1, y = 1;
    map.find('S', x, y);
    startAt = ball = middleOf(x, y);
    speed = leaning = {};
    levelClock = 0;
    fallingFor = 0;
    levelScore = score();
    message = "Level " + std::to_string(level + 1);
    messageLeft = 1.6f;
  }

  // In steps shorter than the marble's radius, against the nearest point of each wall around it
  void roll(float dt) {
    const int pieces = std::max(1, static_cast<int>(std::ceil(speed.length() * dt / (ballRadius * 0.5f))));
    for (int piece = 0; piece < pieces; ++piece) {
      ball += speed * (dt / static_cast<float>(pieces));
      turned += speed * (dt / static_cast<float>(pieces) / ballRadius);
      const int cx = static_cast<int>(std::floor((ball.x - corner.x) / tile)), cy = static_cast<int>(std::floor((ball.y - corner.y) / tile));
      for (int y = cy - 1; y <= cy + 1; ++y) {
        for (int x = cx - 1; x <= cx + 1; ++x) {
          if (!isWall(map.at(x, y))) continue;
          const Box wall = {corner.x + static_cast<float>(x) * tile, corner.y + static_cast<float>(y) * tile, tile, tile};
          const Vec2 nearest = {std::clamp(ball.x, wall.x, wall.x + wall.width), std::clamp(ball.y, wall.y, wall.y + wall.height)}, out = ball - nearest;
          const float away = out.length();
          if (away >= ballRadius || away <= 0) continue;
          const Vec2 normal = out / away;
          ball = nearest + normal * ballRadius;
          const float into = speed.dot(normal);
          if (into >= 0) continue;
          speed -= normal * (into * 1.42f);
          if (into < -70) audio().play({Wave::Triangle, 700, 500, 0.04f, std::min(0.6f, -into / 500)});
        }
      }
    }
  }

  void touchThings() {
    const int cx = static_cast<int>(std::floor((ball.x - corner.x) / tile)), cy = static_cast<int>(std::floor((ball.y - corner.y) / tile));
    for (int y = cy - 1; y <= cy + 1; ++y) {
      for (int x = cx - 1; x <= cx + 1; ++x) {
        const char kind = map.at(x, y);
        const Vec2 middle = middleOf(x, y), way = middle - ball;
        const float away = way.length();
        if (kind == 'O' && away < holeRadius) {
          if (away > holeRadius * 0.62f) {  // The edge pulls the marble in.
            speed += way.normalized() * 14;
            continue;
          }
          ++falls;
          addScore(-25);
          if (score() < 0) setScore(0);
          fallingInto = middle;
          fallingFor = 0.7f;
          audio().play({Wave::Triangle, 500, 90, 0.5f, 0.6f});
          return;
        }
        if ((kind == 'c' || kind == 'k') && away < ballRadius + 9) {
          map.set(x, y, '.');
          addScore(kind == 'c' ? 50 : 20);
          particles.burst(random(), middle, paint::amber, 12, 110, 0.4f);
          audio().play(kind == 'c' ? sounds::coin : sounds::powerUp);
          int keyX, keyY, doorX, doorY;
          if (kind == 'k' && !map.find('k', keyX, keyY)) {
            while (map.find('D', doorX, doorY)) map.set(doorX, doorY, '.');
            message = "The door is open";
            messageLeft = 2;
          }
        }
        if (kind == 'E' && away < 12) return win();
      }
    }
  }

  void win() {
    addScore(200 + std::max(0, 400 - static_cast<int>(levelClock * 8)));
    audio().play(sounds::win);
    if (++level < static_cast<int>(levels.size())) return openLevel();
    --level;
    finish("All levels in " + std::to_string(static_cast<int>(clock)) + " s with " + std::to_string(falls) + " falls");
  }

  // ---- Drawing ----

  void drawTile(Painter& painter, int x, int y) const {
    const char kind = map.at(x, y);
    if (isWall(kind)) return;
    const int px = static_cast<int>(corner.x) + x * tile, py = static_cast<int>(corner.y) + y * tile;
    painter.fillBox(px, py, tile, tile, (x + y) % 2 ? rgb(0xC89B63) : rgb(0xC0925A));
    painter.fillBox(px, py + (x * 7 + y * 11) % 30, tile, 1, rgb(0xAF8450));
    const Vec2 middle = middleOf(x, y);
    if (kind == 'i') painter.fillBox(px, py, tile, tile, (x + y) % 2 ? rgb(0xB9E0EE) : rgb(0xAAD6E8)), painter.line(px + 7.0f, py + 24.0f, px + 20.0f, py + 8.0f, paint::white, 1);
    if (kind == 'O') painter.fillCircle(middle.x, middle.y, holeRadius + 2, rgb(0x7A5530)), painter.fillCircle(middle.x, middle.y, holeRadius, rgb(0x0A0705));
    if (kind == 'S') painter.drawCircle(middle.x, middle.y, 13, rgb(0x8A6236), 2);
    if (kind == 'E') {
      painter.fillCircle(middle.x, middle.y, 15, rgb(0x1F7A45));
      painter.fillCircle(middle.x, middle.y, 11 + 2 * std::sin(clock * 4), paint::green);
      painter.fillCircle(middle.x, middle.y, 6, rgb(0x0E3B22));
    }
    if (kind == '>' || kind == '<' || kind == '^' || kind == 'v') {
      const Vec2 way = kind == '>' ? Vec2{1, 0} : kind == '<' ? Vec2{-1, 0} : kind == '^' ? Vec2{0, -1} : Vec2{0, 1}, side = way.perpendicular();
      painter.fillBox(px, py, tile, tile, rgb(0x4A5563));
      const float shift = std::fmod(clock * 30, 17.0f) - 8;
      for (const float at : {shift - 8, shift + 9}) {
        const Vec2 tip = middle + way * (at + 4);
        if (std::fabs(at) < 12) painter.line(tip, tip - way * 7 + side * 7, paint::amber, 2), painter.line(tip, tip - way * 7 - side * 7, paint::amber, 2);
      }
    }
    if (kind == 'c') painter.fillCircle(middle.x, middle.y, 8, paint::amber), painter.fillCircle(middle.x, middle.y, 8 * std::fabs(std::sin(clock * 2.5f + static_cast<float>(x))), paint::yellow);
    if (kind == 'k') {
      painter.drawCircle(middle.x - 5, middle.y, 6, paint::violet, 3);
      painter.fillBox(static_cast<int>(middle.x), static_cast<int>(middle.y) - 1, 12, 3, paint::violet);
      painter.fillBox(static_cast<int>(middle.x) + 8, static_cast<int>(middle.y), 3, 6, paint::violet);
    }
  }

  void drawWall(Painter& painter, int x, int y) const {
    const char kind = map.at(x, y);
    if (!isWall(kind)) return;
    const int px = static_cast<int>(corner.x) + x * tile, py = static_cast<int>(corner.y) + y * tile;
    const uint16_t color = kind == 'D' ? paint::violet : rgb(0x6B4322);
    if (!isWall(map.at(x, y + 1))) painter.fillBox(px, py + tile, tile, 6, rgb(0x7D5A34));  // Shadow
    painter.fillBox(px, py, tile, tile, color);
    if (!isWall(map.at(x, y - 1))) painter.fillBox(px, py, tile, 3, mixColors(color, paint::white, 9));
    if (!isWall(map.at(x - 1, y))) painter.fillBox(px, py, 3, tile, mixColors(color, paint::white, 5));
    if (!isWall(map.at(x + 1, y))) painter.fillBox(px + tile - 3, py, 3, tile, shade(color, 0.7f));
    if (!isWall(map.at(x, y + 1))) painter.fillBox(px, py + tile - 3, tile, 3, shade(color, 0.6f));
  }

  void drawBall(Painter& painter) const {
    const float size = fallingFor > 0 ? ballRadius * std::max(0.1f, fallingFor / 0.7f) : ballRadius;
    painter.fillCircle(ball.x + 4 + leaning.x * 3, ball.y + 5 + leaning.y * 3, size, rgb(0x6E4D2A));
    painter.fillCircle(ball.x, ball.y, size, rgb(0x2C7FB8));
    // A band that turns shows how the marble rolls.
    const float across = std::sin(turned.x), down = std::sin(turned.y);
    if (std::cos(turned.x) > 0) painter.fillCircle(ball.x + across * size * 0.6f, ball.y + down * size * 0.4f, size * 0.32f, paint::cyan);
    if (std::cos(turned.y) > 0) painter.fillCircle(ball.x - across * size * 0.4f, ball.y + down * size * 0.6f, size * 0.28f, rgb(0x174A70));
    painter.fillCircle(ball.x - size * 0.35f, ball.y - size * 0.4f, size * 0.25f, paint::white);
  }

  std::vector<TileMap> levels;
  TileMap map;
  VirtualStick stick{60};
  Particles particles;
  Vec2 ball, speed, leaning, turned, startAt, fallingInto;
  int level = 0, falls = 0, levelScore = 0;
  float clock = 0, levelClock = 0, fallingFor = 0, messageLeft = 0;
  std::string message;
};

const GameRegistration registration({"marble", "Marble Run", icons::marble, GameCategory::Sports, 20, "Tilt the watch and roll a marble past holes, ice and conveyors to the green goal.",
                                     "Hold the watch flat or at an angle that is comfortable; that becomes the neutral position. Tilt it to let the marble roll. Holes send it back to the start. Collect coins for points, and "
                                     "all keys to open the violet doors. Ice hardly slows the marble, and conveyors carry it along. If you prefer, drag to tilt the board with a finger: see the settings.",
                                     ScoreKind::Points, {}, true, true, {{"control", "Control", {"Tilt", "Drag"}}}, [] { return std::make_unique<MarbleGame>(); }});

}  // namespace

}  // namespace cyborg
