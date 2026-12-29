#include "../../src/games/simulation/space/SpaceModel.h"
#include "GameInsides.h"
#include "GamePictures.h"

namespace inside {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/simulation/SpaceGame.cpp"
}  // namespace inside

#undef GameRegistration
#undef private

using namespace cyborg;
using inside::cyborg::Hold;
using inside::cyborg::SpaceGame;
using inside::cyborg::ViewKind;

namespace {

GameInfo spaceInfo() {
  GameInfo info = *GameRegistration::find("space");
  info.create = [] { return std::make_unique<SpaceGame>(); };
  return info;
}

// Plays with a finger on the real buttons.
struct Pilot {
  GameBench& bench;
  SpaceGame& game;

  void tap(const Box& box) { bench.tap(box.center().x, box.center().y); }
  void choose(Hold wanted) {
    for (int tries = 0; tries < 6 && game.hold != wanted; ++tries) tap(game.holdButton());
  }
  void show(ViewKind wanted) {
    for (int tries = 0; tries < 3 && game.view != wanted; ++tries) tap(game.viewButton());
  }
  template <typename Condition>
  void burnUntil(Condition&& isDone, float longest = 200) {
    bench.press(326, 398);
    for (float spent = 0; spent < longest && !isDone() && !game.isOver(); spent += bench.session.stepSeconds()) bench.session.step();
    bench.release();
    bench.session.step();
  }
  template <typename Condition>
  bool waitUntil(Condition&& isDone, float longest = 240) {
    for (float spent = 0; spent < longest && !game.isOver(); spent += bench.session.stepSeconds()) {
      if (isDone()) return true;
      bench.session.step();
    }
    return isDone();
  }
  void transfer() {
    show(ViewKind::Orbit);
    CHECK(waitUntil([&] { return game.plan.isPossible; }, 5));
    if (game.plan.wait > game.leadTime() + 25) {
      tap(game.planButton());
      CHECK(waitUntil([&] { return game.warpUntil == 0; }, 60));
    }
    choose(game.plan.burn >= 0 ? Hold::Forward : Hold::Backward);
    CHECK(waitUntil([&] { return game.plan.wait <= game.leadTime() + 0.5f; }, 60));
    const float fuel = game.ship.speedLeft(), change = std::fabs(game.plan.burn);
    burnUntil([&] { return fuel - game.ship.speedLeft() >= change * 1.001f; });
  }
};

}  // namespace

TEST(spaceMissionDocking) {
  const GameInfo info = spaceInfo();
  GameBench bench(info, 4);
  bench.options["mission"] = 1;
  bench.session.start();
  auto& game = bench.as<SpaceGame>();
  Pilot pilot{bench, game};
  pilot.transfer();
  bench.run(3);
  savePicture(bench, "transfer");
  printf("  after the burn: closest %.1f km in %.0f s\n", game.closest.distance, game.closest.after);
  CHECK(game.closest.distance < 60);
  pilot.tap(game.fasterButton());
  pilot.tap(game.fasterButton());
  float before = 1e9f;
  CHECK(pilot.waitUntil([&] {
    const float now = game.toTarget().length();
    const bool isPassing = now < 60 && now > before;
    before = now;
    return isPassing;
  }));
  pilot.choose(Hold::Match);
  bench.run(2);
  float last = 1e9f;
  pilot.burnUntil([&] {
    const float now = game.speedAtTarget().length();
    const bool isDone = now < 0.004f || (now > last && now < 0.03f);
    last = now;
    return isDone;
  });
  // Closer in stages: a push towards the station, then brake again.
  for (int stage = 0; stage < 6 && game.toTarget().length() > 4; ++stage) {
    pilot.choose(Hold::Target);
    bench.run(2);
    const float goal = std::clamp(game.toTarget().length() * 0.006f, 0.02f, 0.12f);
    pilot.burnUntil([&] { return game.speedAtTarget().length() > goal; });
    pilot.choose(Hold::Match);
    before = 1e9f;
    pilot.tap(game.fasterButton());
    pilot.waitUntil([&] {
      const float now = game.toTarget().length();
      const bool isDone = now < 3 || now > before;
      before = now;
      return isDone;
    }, 400);
    while (game.warp > 0) pilot.tap(game.slowerButton());
    bench.run(1.5f);
    last = 1e9f;
    pilot.burnUntil([&] {
      const float now = game.speedAtTarget().length();
      const bool isDone = now < 0.004f || now > last;
      last = now;
      return isDone;
    });
  }
  printf("  %.2f km from the station at %.1f m/s, %.2f km/s left\n", game.toTarget().length(), game.speedAtTarget().length() * 1000, game.ship.speedLeft());
  pilot.show(ViewKind::Near);
  bench.run(1);
  CHECK(game.isDocking());
  savePicture(bench, "docking");
  bench.press(84, 398);
  bench.session.step();
  for (int step = 0; step < 60 * 900 && !game.isOver(); ++step) {
    const Vec2 way = game.toTarget(), wanted = way.normalized() * std::clamp(way.length() * 0.012f, 0.0022f, 0.03f);
    const Vec2 push = ((wanted - game.speedAtTarget()) * 400).rotated(game.viewAngle).limited(1) * 40;
    bench.session.touches().move({84 + push.x, 398 + push.y});
    bench.session.step();
  }
  printf("  %s, score %d\n", game.verdict().c_str(), game.score());
  CHECK(game.isDocked);
}

TEST(spaceMissionMoon) {
  const GameInfo info = spaceInfo();
  GameBench bench(info, 8);
  bench.options["mission"] = 2;
  bench.session.start();
  auto& game = bench.as<SpaceGame>();
  Pilot pilot{bench, game};
  pilot.transfer();
  bench.run(2);
  savePicture(bench, "tomoon");
  printf("  after the burn: closest %.0f km in %.0f s\n", game.closest.distance, game.closest.after);
  CHECK(game.closest.distance < 1500);
  for (int tap = 0; tap < 4; ++tap) pilot.tap(game.fasterButton());
  CHECK(pilot.waitUntil([&] { return game.center() == 2; }, 200));
  CHECK(pilot.waitUntil([&] { return game.toTarget().length() < 700 || game.toTarget().dot(game.speedAtTarget()) < 0; }, 200));
  while (game.warp > 0) pilot.tap(game.slowerButton());
  // Stop, fall and brake again just above the ground, always holding against the flight.
  pilot.show(ViewKind::Near);
  pilot.choose(Hold::Backward);
  bench.run(2);
  pilot.burnUntil([&] { return game.flightWay().length() < 0.03f; });
  savePicture(bench, "falling");
  bool isDown = false, isUpright = false;
  for (int step = 0; step < 60 * 3000 && !game.isOver() && !game.ship.isLanded(); ++step) {
    const float height = game.outward(2).length() - 200, speed = game.flightWay().length();
    const float brake = std::min(Spacecraft::force / game.ship.mass(), Spacecraft::strongest) - 0.0016f, needed = speed * speed / (2 * brake);
    const bool wantsBurn = height < needed * 1.25f + 0.05f && speed > 0.006f;
    if (height > 30 && speed < 0.2f && game.warp == 0 && !isDown) pilot.tap(game.fasterButton());
    if (height < 20) while (game.warp > 0) pilot.tap(game.slowerButton());
    if (height < 0.15f && speed < 0.012f && !isUpright) pilot.choose(Hold::Up), isUpright = true;
    if (wantsBurn != isDown) {
      wantsBurn ? bench.press(326, 398) : bench.release();
      isDown = wantsBurn;
    }
    bench.session.step();
    if (height < 6 && height > 5.9f) savePicture(bench, "landing");
  }
  printf("  %s, sank with %.1f m/s, score %d\n", game.verdict().c_str(), game.ship.touchdownDown * 1000, game.score());
  CHECK(game.ship.landedOn == 2);
}

TEST(spaceMissionLaunch) {
  const GameInfo info = spaceInfo();
  GameBench bench(info, 6);
  bench.session.start();
  auto& game = bench.as<SpaceGame>();
  Pilot pilot{bench, game};
  bench.run(1);
  savePicture(bench, "pad");
  // Hold the flame and slide to lean over, as the instructions say.
  bench.press(326, 398);
  for (int step = 0; step < 60 * 400 && !game.isOver(); ++step) {
    const Vec2 out = game.outward(0);
    const float height = out.length() - 600, wanted = out.angle() + std::clamp((height - 1) / 45, 0.0f, 1.0f) * 1.45f;
    bench.session.touches().move({326 + std::clamp(wrapAngle(wanted - game.ship.angle) * 200, -40.0f, 40.0f), 398});
    bench.session.step();
    if (step == 60 * 40) savePicture(bench, "climb");
    if (game.ship.orbitAround(game.system, 0).highest > 690) break;
  }
  bench.release();
  bench.run(1);
  pilot.show(ViewKind::Orbit);
  pilot.choose(Hold::Forward);
  pilot.tap(game.fasterButton());
  CHECK(pilot.waitUntil([&] { return game.ship.orbitAround(game.system, 0).toHighest < 22; }, 200));
  savePicture(bench, "coast");
  pilot.burnUntil([&] { return game.ship.orbitAround(game.system, 0).lowest > 675; });
  bench.run(1);
  printf("  %s, score %d\n", game.verdict().c_str(), game.score());
  CHECK(game.hasOrbited);
}
