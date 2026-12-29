#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr float topSpeed = 300, shotSpeed = 430, shipRadius = 11;

class RockDriftGame : public Game {
 public:
  void start() override {
    lives = 3;
    wave = 0;
    rocks.clear();
    shots.clear();
    enemyShots.clear();
    particles.clear();
    saucerAlive = false;
    saucerIn = 18;
    for (Vec2& star : stars) star = {random().between(0, static_cast<float>(width())), random().between(0, static_cast<float>(height()))};
    respawn();
    nextWave();
  }

  void update(float dt) override {
    steer(dt);
    position = wrapped(position + velocity * dt);
    velocity *= std::exp2(-dt / 2.4f);
    safeLeft = std::max(0.0f, safeLeft - dt);
    particles.update(dt);
    if ((reload -= dt) <= 0 && (option("control") == 0 ? stick.isActive() || firesAlways() : touch().isDown || firesAlways())) shoot();

    for (Shot& shot : shots) shot.position = wrapped(shot.position + shot.velocity * dt), shot.left -= dt;
    for (Shot& shot : enemyShots) shot.position = wrapped(shot.position + shot.velocity * dt), shot.left -= dt;
    for (Rock& rock : rocks) {
      rock.position = wrapped(rock.position + rock.velocity * dt);
      rock.angle += rock.spin * dt;
    }
    moveSaucer(dt);
    collide();
    shots.removeIf([](const Shot& shot) { return shot.left <= 0; });
    enemyShots.removeIf([](const Shot& shot) { return shot.left <= 0; });
    rocks.removeIf([](const Rock& rock) { return rock.size == 0; });
    if (rocks.isEmpty() && (waveIn -= dt) < 0) nextWave();
  }

  void draw(Painter& painter) override {
    painter.clear(paint::black);
    for (const Vec2& star : stars) painter.dot(static_cast<int>(star.x), static_cast<int>(star.y), paint::steel);
    for (const Rock& rock : rocks) {
      Vec2 corners[9];
      for (int index = 0; index < 9; ++index) {
        const float uneven = 0.78f + 0.22f * static_cast<float>((rock.shape >> index * 3 & 7)) / 7;
        corners[index] = rock.position + Vec2::fromAngle(rock.angle + index * 2 * pi / 9, radiusOf(rock) * uneven);
      }
      painter.fillPolygon(corners, 9, rgb(0x18222C));
      for (int index = 0; index < 9; ++index) painter.line(corners[index], corners[(index + 1) % 9], paint::fog, 2);
    }
    if (saucerAlive) {
      painter.line(saucer.x - 20, saucer.y, saucer.x + 20, saucer.y, paint::pink, 3);
      painter.line(saucer.x - 20, saucer.y, saucer.x - 8, saucer.y - 9, paint::pink, 2);
      painter.line(saucer.x + 20, saucer.y, saucer.x + 8, saucer.y - 9, paint::pink, 2);
      painter.line(saucer.x - 8, saucer.y - 9, saucer.x + 8, saucer.y - 9, paint::pink, 2);
      painter.line(saucer.x - 20, saucer.y, saucer.x, saucer.y + 8, paint::pink, 2);
      painter.line(saucer.x + 20, saucer.y, saucer.x, saucer.y + 8, paint::pink, 2);
    }
    for (const Shot& shot : shots) painter.fillCircle(shot.position.x, shot.position.y, 2.5f, paint::yellow);
    for (const Shot& shot : enemyShots) painter.fillCircle(shot.position.x, shot.position.y, 3.5f, paint::red);
    if (safeLeft <= 0 || std::fmod(safeLeft, 0.24f) > 0.1f) {
      const Vec2 nose = position + Vec2::fromAngle(angle, 16), rearLeft = position + Vec2::fromAngle(angle + 2.5f, 14), rearRight = position + Vec2::fromAngle(angle - 2.5f, 14);
      if (isThrusting && random().chance(0.7f)) painter.fillTriangle(position + Vec2::fromAngle(angle + 2.8f, 10), position + Vec2::fromAngle(angle - 2.8f, 10), position - Vec2::fromAngle(angle, 26), paint::orange);
      painter.fillTriangle(nose, rearLeft, rearRight, rgb(0x0E3A44));
      painter.line(nose, rearLeft, paint::cyan, 2);
      painter.line(nose, rearRight, paint::cyan, 2);
      painter.line(rearLeft, rearRight, paint::cyan, 2);
    }
    particles.draw(painter);
    stick.draw(painter, paint::steel);
    drawHud(painter, std::to_string(score()), std::string(static_cast<size_t>(lives), '*'), paint::fog);
  }

  std::string statusLine() const override { return "Wave " + std::to_string(wave) + ", score " + std::to_string(score()); }

 private:
  struct Shot {
    Vec2 position, velocity;
    float left = 0;
  };
  struct Rock {
    Vec2 position, velocity;
    float angle = 0, spin = 0;
    uint32_t shape = 0;
    int size = 3;
  };
  static float radiusOf(const Rock& rock) { return rock.size == 3 ? 44.0f : rock.size == 2 ? 26.0f : 14.0f; }
  bool firesAlways() const { return option("fire") == 0; }

  Vec2 wrapped(Vec2 at) const {
    const auto w = static_cast<float>(width()), h = static_cast<float>(height());
    return {at.x < -20 ? at.x + w + 40 : at.x > w + 20 ? at.x - w - 40 : at.x, at.y < -20 ? at.y + h + 40 : at.y > h + 20 ? at.y - h - 40 : at.y};
  }

  void respawn() {
    position = {width() / 2.0f, height() / 2.0f};
    velocity = {};
    angle = -pi / 2;
    safeLeft = 2.5f;
  }

  void steer(float dt) {
    isThrusting = false;
    if (option("control") == 0) {
      stick.update(touch(), {0, 0, static_cast<float>(width()), static_cast<float>(height())});
      const Vec2 way = stick.value();
      if (way.length() > 0.2f) {
        const float turn = wrapAngle(way.angle() - angle);
        angle += std::clamp(turn, -6.5f * dt, 6.5f * dt);
        isThrusting = way.length() > 0.65f && std::fabs(turn) < 0.9f;
      }
    } else {
      angle += tilt().steer() * 4.2f * dt;
      isThrusting = touch().isDown;
    }
    if (isThrusting) velocity = (velocity + Vec2::fromAngle(angle, 330 * dt)).limited(topSpeed);
    audio().setTone(Wave::Noise, 900, isThrusting ? 0.12f : 0);
  }

  void shoot() {
    reload = 0.24f;
    shots.add({position + Vec2::fromAngle(angle, 16), Vec2::fromAngle(angle, shotSpeed) + velocity * 0.4f, 0.9f});
    audio().play(sounds::shot);
  }

  void nextWave() {
    ++wave;
    waveIn = 1.5f;
    const int count = std::min(3 + wave, 10);
    for (int index = 0; index < count; ++index) {
      Vec2 at;
      do {
        at = {random().between(0, static_cast<float>(width())), random().between(0, static_cast<float>(height()))};
      } while (distance(at, position) < 150);
      addRock(at, 3);
    }
  }

  void addRock(Vec2 at, int size) {
    const float speed = random().between(24, 50) * (4.0f - static_cast<float>(size)) * (1 + 0.06f * static_cast<float>(wave));
    rocks.add({at, Vec2::fromAngle(random().between(-pi, pi), speed), random().between(0, 6), random().between(-1.6f, 1.6f), random().next(), size});
  }

  void moveSaucer(float dt) {
    if (!saucerAlive) {
      if ((saucerIn -= dt) > 0 || wave < 2) return;
      saucerAlive = true;
      saucerWay = random().chance(0.5f) ? 1.0f : -1.0f;
      saucer = {saucerWay > 0 ? -20.0f : width() + 20.0f, random().between(80, height() - 120.0f)};
      saucerReload = 1;
      return;
    }
    saucer += Vec2{saucerWay * (80 + 6 * static_cast<float>(wave)), std::sin(saucer.x * 0.03f) * 60} * dt;
    if ((saucerReload -= dt) < 0) {
      saucerReload = std::max(0.7f, 1.7f - 0.1f * static_cast<float>(wave));
      const float aim = (position - saucer).angle() + random().between(-0.35f, 0.35f);
      enemyShots.add({saucer, Vec2::fromAngle(aim, 210), 2.2f});
      audio().play({Wave::Saw, 700, 300, 0.12f, 0.2f});
    }
    if (saucer.x < -30 || saucer.x > width() + 30) removeSaucer();
  }

  void removeSaucer() {
    saucerAlive = false;
    saucerIn = random().between(12, 22);
  }

  void collide() {
    for (Shot& shot : shots) {
      if (shot.left <= 0) continue;
      for (Rock& rock : rocks) {
        if (rock.size == 0 || !circlesTouch(shot.position, 2, rock.position, radiusOf(rock))) continue;
        shot.left = 0;
        split(rock);
        break;
      }
      if (shot.left > 0 && saucerAlive && circlesTouch(shot.position, 2, saucer, 18)) {
        shot.left = 0;
        addScore(250);
        particles.burst(random(), saucer, paint::pink, 26, 160, 0.8f);
        audio().play(sounds::explosion);
        removeSaucer();
      }
    }
    if (safeLeft > 0) return;
    bool isHit = saucerAlive && circlesTouch(position, shipRadius, saucer, 16);
    for (Rock& rock : rocks) {
      if (isHit || rock.size == 0 || !circlesTouch(position, shipRadius, rock.position, radiusOf(rock) * 0.88f)) continue;
      isHit = true;
      split(rock);
    }
    for (Shot& shot : enemyShots) {
      if (!isHit && circlesTouch(position, shipRadius, shot.position, 3)) isHit = true, shot.left = 0;
    }
    if (!isHit) return;
    particles.burst(random(), position, paint::cyan, 40, 200, 1);
    audio().play(sounds::explosion);
    audio().setTone(Wave::Noise, 0, 0);
    if (--lives == 0) return finish("Ship destroyed in wave " + std::to_string(wave));
    respawn();
  }

  void split(Rock& rock) {
    static constexpr int values[] = {0, 100, 50, 20};
    addScore(values[rock.size]);
    particles.burst(random(), rock.position, paint::fog, 5 * rock.size, 110);
    audio().play({Wave::Noise, 1500, 200, 0.12f + 0.08f * static_cast<float>(rock.size), 0.4f});
    const Rock old = rock;
    rock.size = 0;
    if (old.size == 1) return;
    for (int part = 0; part < 2; ++part) addRock(old.position, old.size - 1);
  }

  Vec2 position, velocity, saucer;
  float angle = 0, reload = 0, safeLeft = 0, waveIn = 0, saucerIn = 0, saucerReload = 0, saucerWay = 1;
  int lives = 3, wave = 0;
  bool isThrusting = false, saucerAlive = false;
  VirtualStick stick{46};
  Pool<Rock, 64> rocks;
  Pool<Shot, 12> shots;
  Pool<Shot, 8> enemyShots;
  Particles particles;
  Vec2 stars[60];
};

const GameRegistration registration({"rocks", "Rock Drift", icons::meteor, GameCategory::Arcade, 50,
                                     "Drift through a field of asteroids, break them up and dodge what is left.",
                                     "Put a finger anywhere and drag: the ship turns that way, and further out it fires its engine. It keeps drifting when you let go. In the "
                                     "settings you can steer by tilting instead and hold the screen for thrust. The guns fire by themselves unless you turn that off.",
                                     ScoreKind::Points, {}, true, false,
                                     {{"control", "Steering", {"Drag", "Tilt"}}, {"fire", "Guns", {"Always firing", "Only while touching"}}},
                                     [] { return std::make_unique<RockDriftGame>(); }});

}  // namespace

}  // namespace cyborg
