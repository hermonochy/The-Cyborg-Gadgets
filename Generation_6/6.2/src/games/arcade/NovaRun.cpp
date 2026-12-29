#include "../framework/Game.h"

namespace cyborg {

namespace {

enum class Foe : uint8_t { Scout, Weaver, Hunter, Turret, Gunship };

struct FoeKind {
  int health, points;
  float radius, speed;
  uint16_t color;
};
constexpr FoeKind foeKinds[] = {{1, 10, 13, 130, paint::pink}, {2, 20, 14, 95, paint::violet}, {1, 30, 12, 210, paint::orange}, {4, 40, 16, 62, paint::steel}, {9, 80, 24, 48, paint::green}};

constexpr float bossEvery = 45;  // Seconds between encounters.

class NovaRunGame : public Game {
 public:
  void start() override {
    ship = {width() / 2.0f, 390};
    shields = 3;
    power = 1;
    bombs = 1;
    time = 0;
    sector = 1;
    untilFoe = 1;
    untilBoss = bossEvery;
    bossHealth = 0;
    foes.clear();
    shots.clear();
    bullets.clear();
    gifts.clear();
    particles.clear();
    for (Star& star : stars) star = {{random().between(0, 410), random().between(0, 502)}, random().between(30, 190)};
    audio().startTune(tunes::chase);
  }

  void update(float dt) override {
    time += dt;
    safeLeft = std::max(0.0f, safeLeft - dt);
    flash = std::max(0.0f, flash - dt * 2);
    particles.update(dt);
    for (Star& star : stars) {
      star.at.y += star.speed * dt;
      if (star.at.y > height()) star.at = {random().between(0, 410), 0};
    }
    // Relative movement: the finger never has to cover the ship.
    if (touch().isDown) ship += touch().moved * 1.25f;
    ship = {std::clamp(ship.x, 24.0f, width() - 24.0f), std::clamp(ship.y, 120.0f, 446.0f)};
    if (touch().tapped && bombs > 0 && touch().heldFor < 0.2f) detonate();
    if ((reload -= dt) <= 0) shoot();
    bossHealth > 0 ? moveBoss(dt) : launchFoes(dt);
    for (Shot& shot : shots) shot.at += shot.way * dt;
    for (Shot& bullet : bullets) bullet.at += bullet.way * dt;
    for (Enemy& foe : foes) moveFoe(foe, dt);
    for (Gift& gift : gifts) gift.at.y += 70 * dt;
    collide();
    const auto isGone = [this](Vec2 at) { return at.x < -40 || at.x > width() + 40 || at.y < -60 || at.y > height() + 40; };
    shots.removeIf([&](const Shot& shot) { return shot.isSpent || isGone(shot.at); });
    bullets.removeIf([&](const Shot& shot) { return shot.isSpent || isGone(shot.at); });
    foes.removeIf([&](const Enemy& foe) { return foe.health <= 0 || isGone(foe.at); });
    gifts.removeIf([&](const Gift& gift) { return gift.isTaken || isGone(gift.at); });
  }

  void draw(Painter& painter) override {
    painter.clear(flash > 0 ? shade(paint::white, flash * 0.4f) : paint::black);
    for (const Star& star : stars) painter.fillBox(static_cast<int>(star.at.x), static_cast<int>(star.at.y), star.speed > 140 ? 2 : 1, star.speed > 140 ? 5 : 2, shade(paint::white, star.speed / 260));
    for (const Enemy& foe : foes) drawFoe(painter, foe);
    if (bossHealth > 0) drawBoss(painter);
    static constexpr const char* letters[] = {"P", "S", "B"};
    static constexpr uint16_t giftColors[] = {paint::yellow, paint::cyan, paint::red};
    for (const Gift& gift : gifts) {
      painter.fillCircle(gift.at.x, gift.at.y, 15, giftColors[gift.kind]);
      painter.text(static_cast<int>(gift.at.x), static_cast<int>(gift.at.y) - 13, letters[gift.kind], fonts::caption, paint::black, Align::Center);
    }
    for (const Shot& shot : shots) painter.fillBox(static_cast<int>(shot.at.x) - 2, static_cast<int>(shot.at.y) - 7, 4, 14, paint::cyan);
    for (const Shot& bullet : bullets) painter.fillCircle(bullet.at.x, bullet.at.y, 5, paint::red), painter.fillCircle(bullet.at.x, bullet.at.y, 2, paint::white);
    if (safeLeft <= 0 || std::fmod(safeLeft, 0.2f) > 0.08f) {
      painter.fillTriangle(ship + Vec2{0, -20}, ship + Vec2{-8, 12}, ship + Vec2{8, 12}, paint::white);
      painter.fillTriangle(ship + Vec2{-4, -2}, ship + Vec2{-22, 14}, ship + Vec2{-6, 12}, paint::blue);
      painter.fillTriangle(ship + Vec2{4, -2}, ship + Vec2{22, 14}, ship + Vec2{6, 12}, paint::blue);
      painter.fillCircle(ship.x, ship.y - 4, 4, paint::cyan);
      painter.fillTriangle(ship + Vec2{-4, 13}, ship + Vec2{4, 13}, ship + Vec2{0, 20 + 6 * std::sin(time * 40)}, paint::orange);
    }
    particles.draw(painter);
    drawHud(painter, std::to_string(score()), std::string(static_cast<size_t>(shields), '*'), paint::fog);
    painter.text(width() / 2, 466, std::string(static_cast<size_t>(bombs), 'B'), fonts::caption, paint::red, Align::Center);
  }

  void onPause() override {}
  std::string statusLine() const override { return "Sector " + std::to_string(sector) + ", score " + std::to_string(score()); }

 private:
  struct Star {
    Vec2 at;
    float speed;
  };
  struct Shot {
    Vec2 at, way;
    bool isSpent = false;
  };
  struct Enemy {
    Vec2 at;
    Foe kind = Foe::Scout;
    int health = 1;
    float age = 0, reload = 1, phase = 0;
  };
  struct Gift {
    Vec2 at;
    int kind = 0;
    bool isTaken = false;
  };

  float pressure() const { return 1 + 0.18f * static_cast<float>(sector - 1); }

  void shoot() {
    reload = power >= 4 ? 0.11f : 0.15f;
    shots.add({ship + Vec2{0, -20}, {0, -560}});
    if (power >= 2) shots.add({ship + Vec2{-12, -6}, {0, -560}}), shots.add({ship + Vec2{12, -6}, {0, -560}});
    if (power >= 3) shots.add({ship + Vec2{-14, 0}, {-150, -520}}), shots.add({ship + Vec2{14, 0}, {150, -520}});
    audio().play({Wave::Square, 1200, 700, 0.04f, 0.07f});
  }

  void launchFoes(float dt) {
    if ((untilBoss -= dt) <= 0 && foes.isEmpty()) return summonBoss();
    if (untilBoss <= 0 || (untilFoe -= dt) > 0) return;
    untilFoe = random().between(0.7f, 1.5f) / pressure();
    const int choice = random().below(std::min(100, 45 + sector * 14));
    const Foe kind = choice < 35 ? Foe::Scout : choice < 55 ? Foe::Weaver : choice < 72 ? Foe::Hunter : choice < 88 ? Foe::Turret : Foe::Gunship;
    const float x = random().between(50, width() - 50.0f);
    const int count = kind == Foe::Scout ? 3 : kind == Foe::Weaver ? 2 : 1;
    for (int index = 0; index < count; ++index) {
      const FoeKind& info = foeKinds[static_cast<int>(kind)];
      foes.add({{std::clamp(x + (index - (count - 1) / 2.0f) * 44, 30.0f, width() - 30.0f), -20.0f - 24 * static_cast<float>(index)}, kind,
                static_cast<int>(std::ceil(static_cast<float>(info.health) * (0.7f + 0.3f * pressure()))), 0, random().between(0.6f, 1.6f), random().between(0, 6)});
    }
  }

  void aim(Vec2 from, float speed, float spread = 0) { bullets.add({from, Vec2::fromAngle((ship - from).angle() + spread, speed * std::min(1.6f, pressure()))}); }

  void moveFoe(Enemy& foe, float dt) {
    const FoeKind& info = foeKinds[static_cast<int>(foe.kind)];
    foe.age += dt;
    foe.at.y += info.speed * dt;
    if (foe.kind == Foe::Weaver) foe.at.x += std::cos(foe.age * 2.6f + foe.phase) * 130 * dt;
    if (foe.kind == Foe::Hunter) foe.at.x = approach(foe.at.x, ship.x, 105 * dt);
    if (foe.kind == Foe::Gunship && foe.at.y > 120) foe.at.y -= info.speed * 0.8f * dt;
    if (foe.at.y < 0 || foe.at.y > 330 || (foe.reload -= dt) > 0) return;
    foe.reload = random().between(1.4f, 2.6f) / pressure();
    if (foe.kind == Foe::Turret) aim(foe.at, 170);
    if (foe.kind == Foe::Weaver) aim(foe.at, 150);
    if (foe.kind == Foe::Gunship) {
      for (const float spread : {-0.35f, 0.0f, 0.35f}) aim(foe.at, 160, spread);
    }
  }

  void summonBoss() {
    bossHealth = bossFull = 90 + 50 * sector;
    boss = {width() / 2.0f, -60};
    bossAge = 0;
    bossReload = 2;
    audio().play({Wave::Saw, 80, 160, 1.2f, 0.6f});
  }

  void moveBoss(float dt) {
    bossAge += dt;
    boss.y = approach(boss.y, 125, 60 * dt);
    if (boss.y < 120) return;
    boss.x = width() / 2.0f + std::sin(bossAge * 0.8f) * 110;
    if ((bossReload -= dt) > 0) return;
    // Three patterns in turn. Badly damaged, it shoots faster.
    const bool isAngry = bossHealth < bossFull / 2;
    const int pattern = static_cast<int>(bossAge / 5) % 3;
    if (pattern == 0) {
      for (int index = 0; index < 12; ++index) bullets.add({boss, Vec2::fromAngle(bossAge + index * pi / 6, 125)});
      bossReload = isAngry ? 0.75f : 1.15f;
    } else if (pattern == 1) {
      for (const float side : {-34.0f, 34.0f}) aim(boss + Vec2{side, 16}, 200);
      bossReload = isAngry ? 0.28f : 0.45f;
    } else {
      for (int index = -3; index <= 3; ++index) aim(boss, 150, static_cast<float>(index) * 0.22f);
      bossReload = isAngry ? 0.8f : 1.2f;
    }
    audio().play({Wave::Saw, 500, 250, 0.08f, 0.2f});
  }

  void collide() {
    for (Shot& shot : shots) {
      for (Enemy& foe : foes) {
        const FoeKind& info = foeKinds[static_cast<int>(foe.kind)];
        if (shot.isSpent || foe.health <= 0 || !circlesTouch(shot.at, 4, foe.at, info.radius)) continue;
        shot.isSpent = true;
        if (--foe.health <= 0) destroy(foe);
      }
      if (!shot.isSpent && bossHealth > 0 && std::fabs(shot.at.x - boss.x) < 54 && std::fabs(shot.at.y - boss.y) < 26) {
        shot.isSpent = true;
        particles.add(shot.at, {random().between(-60, 60), random().between(20, 90)}, paint::yellow, 0.25f, 3);
        hitBoss(1);
      }
    }
    for (Gift& gift : gifts) {
      if (!circlesTouch(gift.at, 16, ship, 18)) continue;
      gift.isTaken = true;
      audio().play(sounds::powerUp);
      addScore(25);
      if (gift.kind == 0) power = std::min(4, power + 1);
      if (gift.kind == 1) shields = std::min(5, shields + 1);
      if (gift.kind == 2) bombs = std::min(3, bombs + 1);
    }
    if (safeLeft > 0) return;
    bool isHit = bossHealth > 0 && std::fabs(ship.x - boss.x) < 60 && std::fabs(ship.y - boss.y) < 36;
    for (Shot& bullet : bullets) {
      if (!isHit && circlesTouch(bullet.at, 4, ship, 9)) isHit = bullet.isSpent = true;
    }
    for (Enemy& foe : foes) {
      if (isHit || foe.health <= 0 || !circlesTouch(foe.at, foeKinds[static_cast<int>(foe.kind)].radius, ship, 11)) continue;
      isHit = true;
      foe.health = 0;
    }
    if (!isHit) return;
    particles.burst(random(), ship, paint::cyan, 30, 180, 0.8f);
    audio().play(sounds::explosion);
    if (--shields == 0) {
      audio().stopTune();
      return finish("Shot down in sector " + std::to_string(sector));
    }
    power = std::max(1, power - 1);
    safeLeft = 2;
  }

  void destroy(const Enemy& foe) {
    const FoeKind& info = foeKinds[static_cast<int>(foe.kind)];
    addScore(info.points);
    particles.burst(random(), foe.at, info.color, 12, 140);
    audio().play(foe.kind == Foe::Gunship ? sounds::explosion : sounds::hit);
    if (random().chance(foe.kind == Foe::Gunship ? 0.7f : 0.09f)) gifts.add({foe.at, random().chance(0.55f) ? 0 : random().chance(0.6f) ? 1 : 2});
  }

  void hitBoss(int damage) {
    bossHealth -= damage;
    if (bossHealth > 0) return;
    bossHealth = 0;
    addScore(500 * sector);
    for (int index = 0; index < 4; ++index) particles.burst(random(), boss + Vec2{random().between(-50, 50), random().between(-24, 24)}, index % 2 ? paint::orange : paint::yellow, 24, 220, 1.2f);
    audio().play(sounds::explosion);
    audio().play(sounds::win);
    gifts.add({boss, 0});
    gifts.add({boss + Vec2{30, 0}, 1});
    bullets.clear();
    ++sector;
    untilBoss = bossEvery;
  }

  void detonate() {
    --bombs;
    flash = 1;
    bullets.clear();
    audio().play(sounds::explosion);
    for (Enemy& foe : foes) {
      if (foe.at.y < 0) continue;
      foe.health = 0;
      destroy(foe);
    }
    if (bossHealth > 0) hitBoss(30);
  }

  void drawFoe(Painter& painter, const Enemy& foe) const {
    const FoeKind& info = foeKinds[static_cast<int>(foe.kind)];
    const Vec2 at = foe.at;
    const float r = info.radius;
    switch (foe.kind) {
      case Foe::Scout:
        painter.fillTriangle(at + Vec2{0, r}, at + Vec2{-r, -r}, at + Vec2{r, -r}, info.color);
        painter.fillCircle(at.x, at.y - 4, 3, paint::white);
        break;
      case Foe::Weaver:
        painter.fillCircle(at.x, at.y, r, info.color);
        painter.fillBox(static_cast<int>(at.x - r - 7), static_cast<int>(at.y) - 3, static_cast<int>(2 * r + 14), 6, paint::white);
        break;
      case Foe::Hunter:
        painter.fillTriangle(at + Vec2{0, r + 6}, at + Vec2{-r + 3, -r}, at + Vec2{r - 3, -r}, info.color);
        painter.fillTriangle(at + Vec2{0, -4}, at + Vec2{-4, -r - 9}, at + Vec2{4, -r - 9}, paint::yellow);
        break;
      case Foe::Turret: {
        painter.fillRounded(static_cast<int>(at.x - r), static_cast<int>(at.y - r), static_cast<int>(2 * r), static_cast<int>(2 * r), 6, info.color);
        painter.line(at, at + (ship - at).normalized() * (r + 6), paint::red, 5);
        break;
      }
      case Foe::Gunship:
        painter.fillRounded(static_cast<int>(at.x - r), static_cast<int>(at.y) - 10, static_cast<int>(2 * r), 22, 8, info.color);
        painter.fillBox(static_cast<int>(at.x) - 32, static_cast<int>(at.y) - 4, 64, 7, shade(info.color, 0.7f));
        painter.fillCircle(at.x, at.y + 4, 6, paint::black);
        break;
    }
  }

  void drawBoss(Painter& painter) const {
    const uint16_t color = bossHealth < bossFull / 2 ? paint::red : paint::violet;
    const int x = static_cast<int>(boss.x), y = static_cast<int>(boss.y);
    painter.fillRounded(x - 56, y - 14, 112, 26, 10, shade(color, 0.6f));
    painter.fillRounded(x - 30, y - 28, 60, 54, 14, color);
    painter.fillCircle(boss.x, boss.y + 4, 13, paint::black);
    painter.fillCircle(boss.x, boss.y + 4, 8 + 2 * std::sin(bossAge * 6), paint::yellow);
    for (const int side : {-1, 1}) painter.fillBox(x + side * 34 - 5, y + 4, 10, 24, paint::steel);
    painter.fillBox(105, 46, 200, 6, paint::slate);
    painter.fillBox(105, 46, 200 * bossHealth / std::max(1, bossFull), 6, color);
  }

  Vec2 ship, boss;
  int shields = 3, power = 1, bombs = 1, sector = 1, bossHealth = 0, bossFull = 1;
  float time = 0, reload = 0, safeLeft = 0, flash = 0, untilFoe = 1, untilBoss = bossEvery, bossAge = 0, bossReload = 0;
  Pool<Enemy, 32> foes;
  Pool<Shot, 64> shots;
  Pool<Shot, 96> bullets;
  Pool<Gift, 6> gifts;
  Particles particles;
  Star stars[50];
};

const GameRegistration registration({"nova", "Nova Run", icons::rocket, GameCategory::Arcade, 70,
                                     "Fly up through sector after sector of hostile ships. A flagship guards the end of each.",
                                     "Drag anywhere to move the ship; it fires by itself. A quick tap sets off a bomb that clears the screen. Collect P for stronger guns, S for "
                                     "a shield and B for another bomb. A hit costs a shield and some fire power.",
                                     ScoreKind::Points, {}, false, false, {}, [] { return std::make_unique<NovaRunGame>(); }});

}  // namespace

}  // namespace cyborg
