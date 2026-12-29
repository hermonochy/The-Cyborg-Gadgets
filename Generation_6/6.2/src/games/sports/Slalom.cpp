#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float pixelsPerMetre = 9;

class SlalomGame : public Game {
 public:
  void start() override {
    slope = option("slope");
    GameRandom dice(option("run") == 0 ? 4711u + static_cast<uint32_t>(slope) : random().next());
    static constexpr int counts[] = {24, 30, 36};
    static constexpr float gaps[] = {27, 26, 25}, asides[] = {5.0f, 6.2f, 7.0f};
    gates.clear();
    trees.clear();
    float y = 45, side = dice.chance(0.5f) ? 1.0f : -1.0f;
    for (int number = 0; number < counts[slope]; ++number) {
      gates.push_back({{side * dice.between(asides[slope] * 0.55f, asides[slope]), y}, dice.between(6.0f, 7.2f), number % 2 == 0});
      y += gaps[slope] * dice.between(0.85f, 1.2f);
      if (!dice.chance(0.12f)) side = -side;
    }
    finishAt = y + 12;
    for (float at = 0; at < finishAt + 40; at += 5.5f) {
      for (const float edge : {-1.0f, 1.0f}) {
        if (dice.chance(0.8f)) trees.push_back({edge * dice.between(15.5f, 23), at + dice.between(-2, 2), dice.between(0.8f, 1.3f)});
      }
      // A few in the middle of the run, away from the ideal line
      if (dice.chance(0.13f * static_cast<float>(slope)) && at > 60 && at < finishAt - 25) {
        const Vec3 tree = {dice.between(-12, 12), at, 0.9f};
        if (std::none_of(gates.begin(), gates.end(), [&](const Gate& gate) { return std::fabs(gate.at.y - at) < 14 && std::fabs(gate.at.x - tree.x) < 9; })) trees.push_back(tree);
      }
    }
    skier = {0, 0};
    speed = {};
    direction = 0;
    clock = 0;
    penalty = 0;
    missed = 0;
    nextGate = 0;
    countdown = 3.2f;
    fallenFor = 0;
    messageLeft = 0;
    tracks.fill({});
    particles.clear();
  }

  void update(float dt) override {
    messageLeft = std::max(0.0f, messageLeft - dt);
    particles.update(dt);
    if (countdown > 0) {
      const int before = static_cast<int>(std::ceil(countdown));
      countdown -= dt;
      const int now = static_cast<int>(std::ceil(countdown));
      if (now != before && now < 3) audio().play(now > 0 ? sounds::tick : Sound{Wave::Square, 1320, 1320, 0.3f, 0.4f});
      if (countdown > 0) return;
    }
    clock += dt;
    if (fallenFor > 0) {
      fallenFor -= dt;
      speed *= 1 - 5 * dt;
      skier += speed * dt;
      return;
    }
    steer(dt);
    ski(dt);
    const int trail = static_cast<int>(clock * 30) % static_cast<int>(tracks.size());
    tracks[static_cast<size_t>(trail)] = skier;
    passGates();
    hitTrees();
    audio().setTone(Wave::Noise, 500 + speed.length() * 45, std::min(0.28f, 0.03f + edging * 0.02f + speed.length() * 0.004f));
    if (skier.y < finishAt) return;
    audio().setTone(Wave::Noise, 500, 0);
    audio().play(sounds::win);
    setScore(static_cast<int>((clock + penalty) * 1000));
    finish(missed == 0 ? "A clean run" : std::to_string(missed) + (missed == 1 ? " gate" : " gates") + " missed: +" + std::to_string(static_cast<int>(penalty)) + " s");
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0xE9F1F6));
    const Vec2 view = camera();
    // The piste is a little darker than the deep snow beside it.
    const int left = static_cast<int>(onScreen({-14.5f, 0}, view).x), right = static_cast<int>(onScreen({14.5f, 0}, view).x);
    painter.fillBox(left, 0, right - left, height(), rgb(0xDCE8F0));
    for (int line = -2; line < 20; ++line) {
      const float y = std::floor(skier.y / 6) * 6 + static_cast<float>(line) * 6 - 24;
      const Vec2 at = onScreen({0, y}, view);
      painter.fillBox(left, static_cast<int>(at.y), right - left, 1, rgb(0xCBDCE7));
    }
    for (size_t index = 1; index < tracks.size(); ++index) {
      const Vec2 a = tracks[index - 1], b = tracks[index];
      if (a.y <= 0 || b.y <= 0 || distance(a, b) > 4) continue;
      for (const float ski : {-0.25f, 0.25f}) painter.line(onScreen(a + Vec2{ski, 0}, view), onScreen(b + Vec2{ski, 0}, view), rgb(0xB3C9D8), 2);
    }
    for (size_t index = 0; index < gates.size(); ++index) drawGate(painter, gates[index], static_cast<int>(index), view);
    const Vec2 goal = onScreen({0, finishAt}, view);
    for (int piece = 0; piece < 24; ++piece) painter.fillBox(left + piece * (right - left) / 24, static_cast<int>(goal.y) + (piece % 2) * 6, (right - left) / 24 + 1, 6, piece % 2 ? paint::black : paint::red);
    particles.draw(painter, {-onScreen({}, view).x, -onScreen({}, view).y});
    drawSkier(painter, onScreen(skier, view));
    for (const Vec3& tree : trees) drawTree(painter, onScreen({tree.x, tree.y}, view), tree.z);
    drawPanel(painter);
  }

  void onPause() override { audio().setTone(Wave::Noise, 500, 0); }
  std::string statusLine() const override { return "Gate " + std::to_string(nextGate) + " of " + std::to_string(gates.size()) + ", " + std::to_string(missed) + " missed"; }

 private:
  struct Gate {
    Vec2 at;
    float width;
    bool isRed;
    int result = 0;  // 1 passed, -1 missed
  };

  // Metres; y points down the hill.
  void steer(float dt) {
    float wanted = 0;
    if (option("control") == 0) {
      wanted = tilt().steer();
      isTucked = touch().isDown;
    } else {
      if (touch().isDown) wanted = std::clamp((touch().position.x - touch().start.x) / 75, -1.0f, 1.0f);
      isTucked = touch().isDown && touch().position.y - touch().start.y > 45;
    }
    // Skis turn towards an angle across the hill; faster when they are lightly loaded.
    direction = approach(direction, wanted * 1.25f, 3.1f * dt);
  }

  void ski(float dt) {
    static constexpr float steepness[] = {0.26f, 0.34f, 0.42f};
    const Vec2 ahead = {std::sin(direction), std::cos(direction)}, side = {ahead.y, -ahead.x};
    float along = speed.dot(ahead), across = speed.dot(side);
    along += 9.81f * steepness[slope] * ahead.y * dt;
    along -= along * std::fabs(along) * (isTucked ? 0.0042f : 0.0078f) * dt + 0.35f * dt;
    // The edges hold the turn: they turn sideways speed into spray and a little loss of speed.
    const float hold = 17 * dt, lost = std::min(std::fabs(across), hold);
    edging = std::fabs(across);
    across = approach(across, 0, hold);
    along = std::max(0.0f, along + lost * 0.55f - lost * 0.12f);
    if (std::fabs(skier.x) > 14.5f) along -= along * 1.6f * dt;  // Deep snow
    speed = ahead * along + side * across;
    skier += speed * dt;
    if (std::fabs(skier.x) > 24) skier.x = std::copysign(24.0f, skier.x), speed.x = 0;
    if (edging > 1.2f && random().chance(0.6f)) particles.add(skier * pixelsPerMetre, side * (across > 0 ? 60.0f : -60.0f) + Vec2{random().between(-25, 25), random().between(-25, 25)}, paint::white, 0.35f, 3);
  }

  void passGates() {
    while (nextGate < static_cast<int>(gates.size()) && skier.y > gates[static_cast<size_t>(nextGate)].at.y) {
      Gate& gate = gates[static_cast<size_t>(nextGate++)];
      const bool isThrough = std::fabs(skier.x - gate.at.x) < gate.width / 2;
      gate.result = isThrough ? 1 : -1;
      if (isThrough) {
        audio().play({Wave::Triangle, 800, 1000, 0.05f, 0.35f});
        continue;
      }
      ++missed;
      penalty += 3;
      message = "Missed: +3 s";
      messageLeft = 1.2f;
      audio().play(sounds::hurt);
    }
  }

  void hitTrees() {
    for (const Vec3& tree : trees) {
      if (std::fabs(tree.y - skier.y) > 1 || std::fabs(tree.x - skier.x) > 0.75f || speed.length() < 2) continue;
      speed = {-speed.x * 0.4f + (skier.x > tree.x ? 2.0f : -2.0f), speed.y * 0.1f};
      skier.x += skier.x > tree.x ? 0.8f : -0.8f;
      fallenFor = 1.4f;
      direction = 0;
      message = "Ouch!";
      messageLeft = 1.2f;
      particles.burst(random(), skier * pixelsPerMetre, paint::white, 24, 130, 0.7f);
      audio().play(sounds::explosion);
      return;
    }
  }

  // ---- Drawing ----

  Vec2 camera() const { return {skier.x * 0.75f, skier.y + 9 + speed.y * 0.35f}; }
  Vec2 onScreen(Vec2 at, Vec2 view) const { return Vec2{static_cast<float>(width()) / 2, static_cast<float>(height()) * 0.46f} + (at - view) * pixelsPerMetre; }

  void drawGate(Painter& painter, const Gate& gate, int index, Vec2 view) const {
    const uint16_t color = gate.result > 0 ? paint::green : gate.result < 0 ? paint::steel : gate.isRed ? rgb(0xD92B3A) : rgb(0x1F5FD0);
    const Vec2 a = onScreen(gate.at - Vec2{gate.width / 2, 0}, view), b = onScreen(gate.at + Vec2{gate.width / 2, 0}, view);
    if (a.y < -30 || a.y > height() + 30) return;
    if (index == nextGate) painter.line(a, b, mixColors(color, paint::white, 16), 2);
    for (const Vec2& pole : {a, b}) {
      painter.line(pole.x + 3, pole.y + 2, pole.x + 12, pole.y + 9, rgb(0xB3C9D8), 3);
      painter.fillBox(static_cast<int>(pole.x) - 2, static_cast<int>(pole.y) - 26, 4, 28, color);
      const float way = pole.x == a.x ? -1.0f : 1.0f;
      painter.fillTriangle({pole.x, pole.y - 26}, {pole.x + way * 15, pole.y - 20}, {pole.x, pole.y - 13}, color);
    }
  }

  static void drawTree(Painter& painter, Vec2 at, float size) {
    if (at.y < -10 || at.y > 580 || at.x < -40 || at.x > 450) return;
    painter.fillCircle(at.x + 8, at.y + 4, 13 * size, rgb(0xC3D5E1));
    painter.fillBox(static_cast<int>(at.x) - 3, static_cast<int>(at.y) - 6, 6, 9, rgb(0x5B4028));
    for (int layer = 0; layer < 3; ++layer) {
      const float base = at.y - (4 + 12 * static_cast<float>(layer)) * size, half = (17 - 4 * static_cast<float>(layer)) * size;
      painter.fillTriangle({at.x - half, base}, {at.x + half, base}, {at.x, base - 20 * size}, rgb(0x21603C));
      painter.fillTriangle({at.x - half * 0.45f, base - 11 * size}, {at.x + half * 0.45f, base - 11 * size}, {at.x, base - 20 * size}, paint::white);
    }
  }

  void drawSkier(Painter& painter, Vec2 at) const {
    const Vec2 ahead = {std::sin(direction), std::cos(direction)}, side = {ahead.y, -ahead.x};
    painter.fillCircle(at.x + 6, at.y + 6, 8, rgb(0xB3C9D8));
    if (fallenFor > 0) {
      painter.line(at + Vec2{-14, 6}, at + Vec2{10, -10}, rgb(0x22303C), 3);
      painter.line(at + Vec2{-8, -12}, at + Vec2{13, 9}, rgb(0x22303C), 3);
      painter.fillCircle(at.x, at.y, 8, paint::orange);
      return;
    }
    for (const float ski : {-3.5f, 3.5f}) painter.line(at + side * ski - ahead * 13, at + side * ski + ahead * 15, rgb(0x22303C), 3);
    const float lean = std::clamp(direction * 6, -7.0f, 7.0f);
    const Vec2 body = at - Vec2{lean * 0.5f, isTucked ? 4.0f : 9.0f};
    painter.line(at, body, rgb(0x1F3C70), 9);
    painter.fillCircle(body.x, body.y, 7, paint::orange);
    painter.line(body + side * 6, body + side * 13 - ahead * 9, rgb(0x55606A), 2);
    painter.line(body - side * 6, body - side * 13 - ahead * 9, rgb(0x55606A), 2);
    painter.fillCircle(body.x - lean * 0.4f, body.y - (isTucked ? 4.0f : 9.0f), 5, paint::cyan);
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, formatScore(ScoreKind::Time, static_cast<int>((clock + penalty) * 1000)), std::to_string(nextGate) + "/" + std::to_string(gates.size()), rgb(0x1B2733));
    painter.text(width() / 2, height() - 42, std::to_string(static_cast<int>(speed.length() * 3.6f)) + " km/h", fonts::caption, rgb(0x1B2733), Align::Center);
    if (countdown > 0) painter.text(width() / 2, 110, std::to_string(static_cast<int>(std::ceil(std::min(3.0f, countdown)))), fonts::numberLarge, rgb(0x1F5FD0), Align::Center);
    if (messageLeft > 0) painter.text(width() / 2, 70, message, fonts::title, paint::red, Align::Center);
  }

  std::vector<Gate> gates;
  std::vector<Vec3> trees;  // z is the size.
  std::array<Vec2, 60> tracks{};
  Particles particles;
  Vec2 skier, speed;
  int slope = 0, nextGate = 0, missed = 0;
  float direction = 0, clock = 0, penalty = 0, countdown = 0, fallenFor = 0, messageLeft = 0, finishAt = 0, edging = 0;
  bool isTucked = false;
  std::string message;
};

const GameRegistration registration({"slalom", "Slalom", icons::mountain, GameCategory::Sports, 30, "Ski down three slopes through every gate, against the clock.",
                                     "Tilt the watch left and right to turn the skis. Touch the screen to crouch, which is faster but only pays off when you go straight. Wide turns keep more speed than hard ones. Each missed gate "
                                     "costs three seconds. In the settings you can steer by dragging instead; drag down to crouch.",
                                     ScoreKind::Time, {}, true, false, {{"slope", "Slope", {"Gentle", "Steep", "Very steep"}}, {"control", "Steering", {"Tilt", "Drag"}}, {"run", "Course", {"Always the same", "New each time"}}},
                                     [] { return std::make_unique<SlalomGame>(); }, "slope"});

}  // namespace

}  // namespace cyborg
