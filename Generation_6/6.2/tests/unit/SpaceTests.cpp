#include "../../src/games/simulation/space/SpaceModel.h"

#include "Check.h"

using namespace cyborg;

namespace {

float energyOf(const Spacecraft& ship, const SpaceSystem& system, int body) { return ship.orbitAround(system, body).energy; }

// Burns along or against the flight until the speed has changed by so much.
void burn(Spacecraft& ship, const SpaceSystem& system, int body, float change) {
  const float before = ship.speedLeft();
  while (before - ship.speedLeft() < std::fabs(change) && ship.fuel > 0) {
    const Vec2 way = (ship.velocity - system.velocity(body, ship.time)).near() * (change < 0 ? -1.0f : 1.0f);
    ship.angle = way.angle();
    ship.throttle = std::min(1.0f, (std::fabs(change) - (before - ship.speedLeft())) * 40 + 0.02f);
    ship.advance(system, 0.05);
  }
  ship.throttle = 0;
}

}  // namespace

TEST(orbitsFollowKeplersLaws) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  for (const float height : {100.0f, 800.0f, 3000.0f}) {
    ship.placeInOrbit(system, 0, height, 0.4, 0);
    const Orbit orbit = ship.orbitAround(system, 0);
    const float distance = 600 + height, period = 2 * pi * std::sqrt(distance * distance * distance / 3531.6f);
    NEAR(orbit.period, period, period * 0.002f);
    NEAR(orbit.lowest, distance, 0.5);
    NEAR(orbit.highest, distance, 0.5);
    const Place start = ship.position;
    ship.advance(system, period);
    CHECK((ship.position - start).near().length() < distance * 0.03f);  // The moons pull a little.
  }
}

TEST(orbitsStayStableForHundredsOfTurns) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  ship.placeInOrbit(system, 0, 120, 0, 0);
  ship.velocity = ship.velocity * 1.12;  // An ellipse
  const Orbit before = ship.orbitAround(system, 0);
  const float energy = energyOf(ship, system, 0);
  float worst = 0;
  for (int turn = 0; turn < 300; ++turn) {
    ship.advance(system, before.period);
    worst = std::max(worst, std::fabs(energyOf(ship, system, 0) - energy) / std::fabs(energy));
  }
  const Orbit after = ship.orbitAround(system, 0);
  printf("  after 300 turns: energy off by at most %.3f%%, lowest point %.1f km, was %.1f km\n", worst * 100, after.lowest, before.lowest);
  CHECK(worst < 0.004f);
  NEAR(after.lowest, before.lowest, 12);
}

TEST(timeStepsDoNotChangeTheResult) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft slow, fast;
  slow.placeInOrbit(system, 0, 300, 1, 0);
  fast.placeInOrbit(system, 0, 300, 1, 0);
  for (int step = 0; step < 6000; ++step) slow.advance(system, 0.5);
  for (int step = 0; step < 10; ++step) fast.advance(system, 300);
  CHECK((slow.position - fast.position).near().length() < 3);
}

TEST(rocketEquationHolds) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  ship.placeInOrbit(system, 0, 5000, 0, 0);
  const float promised = ship.speedLeft();
  NEAR(promised, 3.5f * std::log(5.0f), 0.001);
  const Place before = ship.velocity;
  ship.throttle = 1;
  ship.angle = 1;
  Spacecraft still = ship;
  still.throttle = 0;
  while (ship.fuel > 0) ship.advance(system, 1), still.advance(system, 1);
  (void)before;
  NEAR((ship.velocity - still.velocity).near().length(), promised, 0.12);  // Gravity differs a little along the two paths.
}

TEST(shipLaunchesIntoOrbit) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  ship.placeOn(system, 0, 0, 0);
  ship.advance(system, 100);
  CHECK(ship.isLanded());
  ship.throttle = 1;
  // Straight up at first, then leaning over more and more; coast, and round off the orbit at the top.
  while (ship.end == SpaceEnd::None && ship.time < 1000) {
    const Vec2 out = (ship.position - system.position(0, ship.time)).near();
    const float height = out.length() - 600;
    ship.angle = out.angle() + std::clamp((height - 1) / 45, 0.0f, 1.0f) * 1.45f;
    if (ship.orbitAround(system, 0).highest > 690) break;
    ship.advance(system, 0.1);
  }
  ship.throttle = 0;
  Orbit orbit = ship.orbitAround(system, 0);
  while (orbit.toHighest > 12 && orbit.toHighest < orbit.period * 0.6f) ship.advance(system, 1), orbit = ship.orbitAround(system, 0);
  while (ship.orbitAround(system, 0).lowest < 680 && ship.fuel > 0 && ship.end == SpaceEnd::None) {
    const Vec2 out = (ship.position - system.position(0, ship.time)).near();
    ship.angle = out.angle() + pi / 2;
    ship.throttle = 1;
    ship.advance(system, 0.1);
  }
  ship.throttle = 0;
  orbit = ship.orbitAround(system, 0);
  printf("  orbit of %.0f x %.0f km after %.0f s with %.2f km/s left\n", orbit.lowest - 600, orbit.highest - 600, ship.time, ship.speedLeft());
  CHECK(ship.end == SpaceEnd::None);
  CHECK(orbit.lowest > 675);
  CHECK(ship.speedLeft() > 1.2f);
}

TEST(shipFliesToTheMoonAndLands) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  ship.placeInOrbit(system, 0, 100, 2, 0);
  Transfer plan = ship.transferTo(system, 2);
  CHECK(plan.isPossible);
  NEAR(plan.burn, 0.842f, 0.01);
  const float lead = plan.burn / 0.02f / 2;
  ship.advance(system, plan.wait - lead);
  burn(ship, system, 0, plan.burn * 1.003f);
  // Coast until the moon's gravity rules, and on to the lowest point there.
  float nearest = 1e9f;
  for (int step = 0; step < 6000 && system.dominant(ship.position, ship.time) != 2; ++step) {
    ship.advance(system, 10);
    nearest = std::min(nearest, (ship.position - system.position(2, ship.time)).near().length());
  }
  CHECK(system.dominant(ship.position, ship.time) == 2);
  const Orbit arrival = ship.orbitAround(system, 2);
  printf("  arrives after %.1f h, would pass the moon's center at %.0f km\n", ship.time / 3600, arrival.lowest);
  // Straight in: brake as late as is safe, then come down slowly.
  while (!ship.isLanded() && ship.end == SpaceEnd::None && ship.time < 90000) {
    const Vec2 out = (ship.position - system.position(2, ship.time)).near(), up = out.normalized();
    const Vec2 moving = (ship.velocity - system.velocity(2, ship.time)).near() - out.perpendicular() * static_cast<float>(system.body(2).spin);
    const float height = out.length() - 200;
    // The speed that can still be braked with a part of the thrust
    const float allowed = std::max(0.003f, std::sqrt(2 * 0.006f * std::max(0.0f, height - 0.1f)));
    const Vec2 wanted = height > 60 ? (-up * std::min(0.5f, allowed)) : -up * allowed;
    const Vec2 correction = wanted - moving;
    const bool isLow = height < 0.4f;
    ship.angle = isLow ? up.angle() : correction.angle();
    const float need = isLow ? std::max(0.0f, correction.dot(up)) : correction.length();
    ship.throttle = height > 300 && moving.length() < 0.6f && correction.dot(up) < 0 ? 0 : std::clamp(need * 45, 0.0f, 1.0f);
    ship.advance(system, height > 300 ? 1 : 0.05);
  }
  printf("  touched down with %.1f m/s, sideways %.1f m/s, %.2f km/s left\n", ship.touchdownDown * 1000, ship.touchdownAside * 1000, ship.speedLeft());
  CHECK(ship.landedOn == 2);
}

TEST(shipReturnsThroughTheAir) {
  const SpaceSystem system = SpaceSystem::home();
  Spacecraft ship;
  ship.placeInOrbit(system, 0, 100, 0, 0);
  ship.fuel = 3;
  burn(ship, system, 0, -0.09f);
  float highest = 0;
  while (!ship.isLanded() && ship.end == SpaceEnd::None && ship.time < 12000) {
    const Vec2 out = (ship.position - system.position(0, ship.time)).near();
    ship.angle = out.angle();
    ship.advance(system, 0.2);
    highest = std::max(highest, ship.strain);
  }
  printf("  landed after %.0f s with %.1f m/s, up to %.1f g\n", ship.time, ship.touchdownDown * 1000, highest);
  CHECK(ship.isLanded());
  CHECK(highest > 2 && highest < 15);
}

TEST(randomSystemsAreStableAndReachable) {
  for (uint32_t seed = 1; seed <= 30; ++seed) {
    const SpaceSystem system = SpaceSystem::random(seed);
    CHECK(system.bodies().size() >= 4);
    CHECK(system.station() == 1);
    CHECK(system.body(1).orbit > system.body(0).radius + system.body(0).airHeight + 20);
    for (size_t index = 2; index < system.bodies().size(); ++index) {
      const Body& moon = system.body(static_cast<int>(index));
      CHECK(moon.reach > moon.radius * 2);
      if (index > 2) CHECK(moon.orbit - moon.reach > system.body(static_cast<int>(index) - 1).orbit + system.body(static_cast<int>(index) - 1).reach);
    }
    Spacecraft ship;
    ship.placeInOrbit(system, 0, system.body(0).airHeight + 30, 1, 0);
    const Orbit before = ship.orbitAround(system, 0);
    ship.advance(system, 200000);
    const Orbit after = ship.orbitAround(system, 0);
    CHECK(ship.end == SpaceEnd::None);
    NEAR(after.lowest, before.lowest, 25);
  }
}
