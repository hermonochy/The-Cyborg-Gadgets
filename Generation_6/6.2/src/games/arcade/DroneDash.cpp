#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float gravity = 1150, kick = -365, droneX = 110, droneRadius = 14, gateWidth = 54;
constexpr float ground = 452;

class DroneDashGame : public Game {
 public:
  void start() override {
    altitude = 230;
    climb = 0;
    travelled = 0;
    passed = 0;
    isWaiting = true;
    gates.clear();
    particles.clear();
    lastMiddle = 230;
    nextGateAt = 420;
    for (Vec2& star : stars) star = {random().between(0, 410), random().between(50, ground - 60)};
  }

  void update(float dt) override {
    particles.update(dt);
    time += dt;
    if (isWaiting) {
      altitude = 230 + std::sin(time * 3) * 8;
      if (!touch().pressed) return;
      isWaiting = false;
    }
    if (touch().pressed) {
      climb = kick;
      audio().play({Wave::Triangle, 300, 520, 0.09f, 0.35f});
      for (int index = 0; index < 3; ++index) particles.add({droneX, altitude + 10}, {random().between(-60, 0), random().between(60, 160)}, paint::cyan, 0.3f, 3);
    }
    climb += gravity * dt;
    altitude += climb * dt;
    travelled += speed() * dt;
    if (altitude < 44) {
      altitude = 44;
      climb = 0;
    }
    if (travelled >= nextGateAt) addGate();
    for (Gate& gate : gates) {
      gate.x -= speed() * dt;
      gate.middle += std::cos(time * 1.7f + gate.phase) * gate.sway * dt;
      if (!gate.isPassed && gate.x + gateWidth / 2 < droneX) {
        gate.isPassed = true;
        ++passed;
        addScore(1);
        audio().play(sounds::coin);
      }
      const float upper = gate.middle - gate.gap / 2, lower = gate.middle + gate.gap / 2;
      const Vec2 drone = {droneX, altitude};
      if (circleTouchesBox(drone, droneRadius, {gate.x - gateWidth / 2, 0, gateWidth, upper}) ||
          circleTouchesBox(drone, droneRadius, {gate.x - gateWidth / 2, lower, gateWidth, ground - lower})) {
        crash();
      }
    }
    gates.removeIf([](const Gate& gate) { return gate.x < -gateWidth; });
    if (altitude + droneRadius > ground) crash();
  }

  void draw(Painter& painter) override {
    painter.gradient(0, static_cast<int>(ground), rgb(0x0B1230), rgb(0x3A2A63));
    for (const Vec2& star : stars) painter.dot(static_cast<int>(star.x - travelled * 0.05f + 4100) % 410, static_cast<int>(star.y), paint::fog);
    // Two rows of buildings move at different speeds and give the scene its depth.
    for (int layer = 0; layer < 2; ++layer) {
      const float drift = travelled * (layer == 0 ? 0.2f : 0.45f);
      const uint16_t color = layer == 0 ? rgb(0x2A2250) : rgb(0x1C173A);
      const int first = static_cast<int>(drift / 58);
      for (int index = first; index < first + 9; ++index) {
        const int tall = 60 + ((index * 7919 + layer * 131) % 97) * (layer == 0 ? 2 : 1), x = static_cast<int>(index * 58 - drift);
        painter.fillBox(x, static_cast<int>(ground) - tall, 50, tall, color);
        for (int row = 0; row < tall / 22; ++row) {
          if ((index * 31 + row * 17) % 3 == 0) painter.fillBox(x + 10 + (row % 3) * 11, static_cast<int>(ground) - tall + 10 + row * 22, 5, 7, shade(paint::amber, layer == 0 ? 0.35f : 0.6f));
        }
      }
    }
    for (const Gate& gate : gates) {
      const int x = static_cast<int>(gate.x - gateWidth / 2), upper = static_cast<int>(gate.middle - gate.gap / 2), lower = static_cast<int>(gate.middle + gate.gap / 2);
      const uint16_t color = gate.sway > 0 ? paint::pink : paint::green;
      for (const auto& [from, to] : {std::pair{0, upper}, std::pair{lower, static_cast<int>(ground)}}) {
        painter.fillBox(x, from, static_cast<int>(gateWidth), to - from, shade(color, 0.55f));
        painter.fillBox(x + 6, from, 8, to - from, shade(color, 0.8f));
      }
      painter.fillBox(x - 5, upper - 18, static_cast<int>(gateWidth) + 10, 18, color);
      painter.fillBox(x - 5, lower, static_cast<int>(gateWidth) + 10, 18, color);
    }
    painter.fillBox(0, static_cast<int>(ground), width(), height() - static_cast<int>(ground), rgb(0x120E26));
    painter.fillBox(0, static_cast<int>(ground), width(), 3, paint::violet);
    particles.draw(painter);
    const Vec2 center = {droneX, altitude};
    const float lean = std::clamp(climb * 0.0009f, -0.35f, 0.45f);
    const Vec2 along = Vec2::fromAngle(lean, 20), up = along.normalized().perpendicular() * -8;
    painter.line(center - along + up, center + along + up, paint::fog, 3);
    for (const Vec2& arm : {center - along + up, center + along + up}) {
      const float blade = 10 * std::cos(time * 55);
      painter.line(arm.x - blade, arm.y - 4, arm.x + blade, arm.y - 4, paint::white, 2);
    }
    painter.fillCircle(center.x, center.y, 11, paint::cyan);
    painter.fillCircle(center.x + 5, center.y - 1, 4, paint::black);
    painter.text(width() / 2, 60, std::to_string(passed), fonts::numberLarge, paint::white, Align::Center);
    if (isWaiting) painter.text(width() / 2, 330, "tap to fly", fonts::title, paint::white, Align::Center);
  }

 private:
  struct Gate {
    float x = 0, middle = 0, gap = 0, sway = 0, phase = 0;
    bool isPassed = false;
  };

  float speed() const { return std::min(260.0f, 145 + static_cast<float>(passed) * 2.2f); }

  void addGate() {
    // Never further from the last one than the drone can climb or fall on the way.
    const float reach = 130;
    const float gap = std::max(118.0f, 172 - static_cast<float>(passed) * 1.4f);
    lastMiddle = std::clamp(lastMiddle + random().between(-reach, reach), 60 + gap / 2, ground - 30 - gap / 2);
    const bool sways = passed >= 12 && random().chance(0.35f);
    gates.add({static_cast<float>(width()) + gateWidth, lastMiddle, gap, sways ? 45.0f : 0.0f, random().between(0, 6), false});
    nextGateAt = travelled + std::max(175.0f, 235 - static_cast<float>(passed));
  }

  void crash() {
    if (isOver()) return;
    audio().play(sounds::explosion);
    finish(passed == 0 ? "Crashed" : "Crashed after " + std::to_string(passed) + (passed == 1 ? " gate" : " gates"));
  }

  float altitude = 0, climb = 0, travelled = 0, nextGateAt = 0, lastMiddle = 0, time = 0;
  int passed = 0;
  bool isWaiting = true;
  Pool<Gate, 6> gates;
  Particles particles;
  Vec2 stars[40];
};

const GameRegistration registration({"drone", "Drone Dash", icons::feather, GameCategory::Arcade, 40,
                                     "Keep a small drone in the air and thread it through the city's gates.",
                                     "Each tap gives the drone a push upwards; gravity does the rest. Gates get narrower and come faster, and pink ones move up and down.",
                                     ScoreKind::Points, {}, false, false, {}, [] { return std::make_unique<DroneDashGame>(); }});

}  // namespace

}  // namespace cyborg
