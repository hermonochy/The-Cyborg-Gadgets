#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float gravity = 1900, jumpSpeed = -640, runnerX = 120, runnerWidth = 22, standing = 46, sliding = 24;

enum class Thing : uint8_t { Crate, Drone, Vent, Coin };

class RoofRunnerGame : public Game {
 public:
  void start() override {
    travelled = 0;
    roofs.clear();
    things.clear();
    particles.clear();
    roofs.add({-50, 800, 300});
    feet = 300;
    climb = 0;
    jumpsLeft = 2;
    slideLeft = 0;
    coins = 0;
    skyline = random().next();
    while (lastEnd() < width() + 600) addRoof();
    audio().startTune(tunes::chase);
  }

  void update(float dt) override {
    const float speed = currentSpeed();
    travelled += speed * dt;
    stride += speed * dt * 0.045f;
    particles.update(dt, 300);
    setScore(static_cast<int>(travelled / 20) + coins * 10);

    const Roof* below = roofUnder(runnerX);
    const bool isGrounded = below && feet >= below->top - 1 && climb >= 0;
    if (isGrounded) jumpsLeft = 2;
    if (touch().swipe == Swipe::Down) {
      slideLeft = 0.6f;
      if (!isGrounded) climb = std::max(climb, 500.0f);  // Drops quickly out of a jump.
    } else if (touch().pressed && jumpsLeft > 0) {
      wantsJump = 0.1f;
    }
    if (wantsJump > 0) {
      wantsJump -= dt;
      // A swipe down begins with a touch too, so the jump waits a moment to see what it becomes.
      if (touch().swipe == Swipe::Down || touch().position.y - touch().start.y > 14) {
        wantsJump = 0;
      } else if (wantsJump <= 0.045f) {
        jump();
      }
    }
    if (isRising && !touch().isDown && climb < -260) climb = -260;  // Letting go early makes a small jump.
    if (climb >= 0) isRising = false;
    slideLeft = std::max(0.0f, slideLeft - dt);
    climb += gravity * dt;
    const float before = feet;
    feet += climb * dt;
    below = roofUnder(runnerX);
    if (below && climb >= 0 && before <= below->top + 6 && feet >= below->top) {
      if (climb > 500) {
        for (int index = 0; index < 5; ++index) particles.add({runnerX, below->top}, {random().between(-120, 40), random().between(-90, -10)}, paint::fog, 0.35f, 3);
      }
      feet = below->top;
      climb = 0;
    } else if (below && feet > below->top + 8) {
      return crash("Ran into a wall");
    }
    if (feet > height() + 60) return crash("Fell between the roofs");

    for (Roof& roof : roofs) roof.x -= speed * dt;
    for (Item& item : things) {
      item.at.x -= speed * dt * (item.kind == Thing::Drone ? 1.25f : 1);
      touchThing(item);
    }
    roofs.removeIf([](const Roof& roof) { return roof.x + roof.length < -60; });
    things.removeIf([](const Item& item) { return item.isGone || item.at.x < -40; });
    while (lastEnd() < width() + 600) addRoof();
  }

  void draw(Painter& painter) override {
    painter.gradient(0, 260, rgb(0x1A1033), rgb(0xD0573F));
    painter.gradient(260, 150, rgb(0xD0573F), rgb(0xF2A65A));
    painter.fillCircle(380, 210, 44, rgb(0xFFD9A0));
    for (int layer = 0; layer < 2; ++layer) {
      const float drift = travelled * (layer == 0 ? 0.08f : 0.25f);
      const int spacing = layer == 0 ? 46 : 70, first = static_cast<int>(drift) / spacing;
      for (int index = first; index <= first + width() / spacing + 1; ++index) {
        const uint32_t dice = (static_cast<uint32_t>(index) * 2654435761u ^ skyline) >> 16;
        const int tall = (layer == 0 ? 110 : 80) + static_cast<int>(dice % 110), x = index * spacing - static_cast<int>(drift);
        painter.fillBox(x, height() - tall - (layer == 0 ? 60 : 0), spacing - 4, tall + 60, layer == 0 ? rgb(0x7A3B4E) : rgb(0x45264A));
      }
    }
    for (const Roof& roof : roofs) {
      const int x = static_cast<int>(roof.x), y = static_cast<int>(roof.top), length = static_cast<int>(roof.length);
      painter.fillBox(x, y, length, height() - y, rgb(0x14101F));
      painter.fillBox(x - 4, y, length + 8, 8, rgb(0x2E2740));
      for (int row = y + 28; row < height(); row += 34) {
        for (int column = 16; column < length - 14; column += 38) {
          const bool isLit = ((column * 7 + row * 3 + length) / 13) % 4 == 0;
          painter.fillBox(x + column, row, 14, 18, isLit ? rgb(0xF2C14E) : rgb(0x221B33));
        }
      }
    }
    for (const Item& item : things) drawThing(painter, item);
    particles.draw(painter);
    drawRunner(painter);
    drawHud(painter, std::to_string(static_cast<int>(travelled / 20)) + " m", std::to_string(coins) + " c", paint::white);
  }

  std::string statusLine() const override { return std::to_string(static_cast<int>(travelled / 20)) + " m, " + std::to_string(coins) + " coins"; }

 private:
  struct Roof {
    float x = 0, length = 0, top = 0;
  };
  struct Item {
    Vec2 at;  // Bottom centre.
    Thing kind = Thing::Crate;
    bool isGone = false;
  };

  float currentSpeed() const { return std::min(560.0f, 235 + travelled * 0.012f); }
  float lastEnd() const { return roofs.isEmpty() ? 0 : roofs[roofs.size() - 1].x + roofs[roofs.size() - 1].length; }
  const Roof* roofUnder(float x) const {
    for (const Roof& roof : roofs) {
      if (x + runnerWidth / 2 > roof.x && x - runnerWidth / 2 < roof.x + roof.length) return &roof;
    }
    return nullptr;
  }

  void addRoof() {
    const Roof last = roofs[roofs.size() - 1];
    const float speed = currentSpeed();
    // A single jump covers about 0.67 s of running, so these gaps can always be cleared.
    const float gap = speed * random().between(0.22f, 0.46f), rise = random().between(-60, 75);
    Roof next = {last.x + last.length + gap, speed * random().between(1.5f, 3.2f), std::clamp(last.top + rise, 210.0f, 350.0f)};
    roofs.add(next);
    float at = next.x + speed * 0.55f;
    while (at < next.x + next.length - speed * 0.4f) {
      const float dice = random().unit();
      if (dice < 0.36f) {
        things.add({{at, next.top}, Thing::Crate});
      } else if (dice < 0.52f && travelled > 3000) {
        things.add({{at + 200, next.top - 34}, Thing::Drone});
      } else if (dice < 0.64f) {
        things.add({{at, next.top}, Thing::Vent});
      } else if (dice < 0.9f) {
        const float high = random().chance(0.5f) ? 20.0f : 92.0f;
        for (int index = 0; index < 4; ++index) things.add({{at + static_cast<float>(index) * 26, next.top - high}, Thing::Coin});
      }
      at += speed * random().between(0.6f, 1.05f);
    }
  }

  void jump() {
    wantsJump = 0;
    if (jumpsLeft == 0) return;
    climb = jumpsLeft == 2 ? jumpSpeed : jumpSpeed * 0.85f;
    --jumpsLeft;
    isRising = true;
    slideLeft = 0;
    audio().play(sounds::jump);
  }

  Box body() const {
    const float tall = slideLeft > 0 ? sliding : standing;
    return {runnerX - runnerWidth / 2 + 3, feet - tall + 2, runnerWidth - 6, tall - 4};
  }

  void touchThing(Item& item) {
    const Box self = body();
    switch (item.kind) {
      case Thing::Coin:
        if (!circleTouchesBox(item.at, 13, self)) return;
        item.isGone = true;
        ++coins;
        audio().play(sounds::coin);
        return;
      case Thing::Crate:
        if (self.overlaps({item.at.x - 14, item.at.y - 28, 28, 28})) crash("Tripped over a crate");
        return;
      case Thing::Vent:  // Hangs low: slide under it or jump over it.
        if (self.overlaps({item.at.x - 12, item.at.y - 78, 24, 46})) crash("Hit a pipe");
        return;
      case Thing::Drone:
        if (circleTouchesBox(item.at, 11, self)) crash("Hit by a drone");
        return;
    }
  }

  void drawThing(Painter& painter, const Item& item) const {
    const int x = static_cast<int>(item.at.x), y = static_cast<int>(item.at.y);
    switch (item.kind) {
      case Thing::Coin:
        painter.fillCircle(item.at.x, item.at.y, 9, paint::amber);
        painter.fillCircle(item.at.x, item.at.y, 5, paint::yellow);
        break;
      case Thing::Crate:
        painter.fillBox(x - 14, y - 28, 28, 28, paint::brown);
        painter.drawBox(x - 14, y - 28, 28, 28, paint::sand, 2);
        painter.line(x - 12.0f, y - 26.0f, x + 12.0f, y - 2.0f, paint::sand, 2);
        break;
      case Thing::Vent:
        painter.fillBox(x - 12, y - 78, 24, 46, paint::steel);
        painter.fillBox(x - 14, y - 78, 28, 6, paint::fog);
        painter.fillBox(x - 14, y - 38, 28, 6, paint::red);
        painter.fillBox(x - 3, 0, 6, y - 78, rgb(0x2B2438));
        break;
      case Thing::Drone:
        painter.fillCircle(item.at.x, item.at.y, 11, paint::red);
        painter.fillCircle(item.at.x - 4, item.at.y, 4, paint::white);
        painter.fillBox(x - 17, y - 14, 34, 3, paint::fog);
        break;
    }
  }

  void drawRunner(Painter& painter) const {
    const uint16_t suit = paint::cyan, dark = rgb(0x0B2A33);
    const Vec2 hip = {runnerX, feet - (slideLeft > 0 ? 9.0f : 20.0f)};
    if (slideLeft > 0) {
      painter.line(hip, hip + Vec2{20, 5}, dark, 7);
      painter.line(hip, hip + Vec2{-14, -9}, suit, 10);
      painter.fillCircle(hip.x - 20, hip.y - 12, 7, paint::sand);
      return;
    }
    const bool isAirborne = climb != 0;
    const float swing = isAirborne ? 0.9f : std::sin(stride) * 0.95f;
    const auto leg = [&](float turn) {
      const Vec2 knee = hip + Vec2{std::sin(turn) * 11, std::cos(turn) * 11};
      const float bend = turn - (isAirborne ? 1.1f : 0.5f + 0.4f * std::cos(stride + turn));
      painter.line(hip, knee, dark, 6);
      painter.line(knee, knee + Vec2{std::sin(bend) * 11, std::cos(bend) * 11}, dark, 5);
    };
    leg(swing);
    leg(-swing);
    const Vec2 neck = hip + Vec2{5, -18};
    painter.line(hip, neck, suit, 10);
    painter.line(neck + Vec2{0, 3}, neck + Vec2{std::sin(-swing) * 13, 11}, paint::sand, 4);
    painter.fillCircle(neck.x + 3, neck.y - 7, 7, paint::sand);
    painter.line(neck + Vec2{-3, -11}, neck + Vec2{-16, -8 + 3 * std::sin(stride)}, paint::red, 3);
  }

  void crash(const char* reason) {
    if (isOver()) return;
    audio().stopTune();
    audio().play(sounds::hurt);
    finish(reason);
  }

  float travelled = 0, feet = 0, climb = 0, slideLeft = 0, stride = 0, wantsJump = 0;
  int jumpsLeft = 2, coins = 0;
  bool isRising = false;
  uint32_t skyline = 0;
  Pool<Roof, 8> roofs;
  Pool<Item, 48> things;
  Particles particles;
};

const GameRegistration registration({"runner", "Roof Runner", icons::run, GameCategory::Arcade, 80,
                                     "Run across the roofs at sunset. The city never ends, but your run will.",
                                     "Hold the watch sideways. Tap to jump; hold longer to jump higher, and tap again in the air for a second jump. Swipe down to slide "
                                     "under pipes or to drop out of a jump. A coin counts as much as ten metres.",
                                     ScoreKind::Points, {true}, false, false, {}, [] { return std::make_unique<RoofRunnerGame>(); }});

}  // namespace

}  // namespace cyborg
