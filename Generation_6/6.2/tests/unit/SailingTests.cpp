#include "../../src/games/simulation/sailing/SailModel.h"

#include "Check.h"

using namespace cyborg;

namespace {

struct Result {
  float knots, madeGood, heel, leeway;  // madeGood: towards the wind
};

// Holds a course relative to a steady wind from the north and reports what the boat does after a while.
Result sail(float course, float windSpeed, float sheet = -1, float reef = 1) {
  SailBoat boat;
  boat.place({}, course);
  boat.velocity = fromHeading(course, 1.5f);
  boat.sailShare = reef;
  SailBoat::Controls controls;
  const Vec2 wind = {0, -windSpeed};
  for (int step = 0; step < 60 * 90; ++step) {
    controls.rudder = std::clamp(wrapAngle(course - boat.heading) * 3 - boat.turning * 1.2f, -1.0f, 1.0f);
    controls.sheet = sheet >= 0 ? sheet : boat.bestSheet();
    boat.step(controls, wind, 1.0f / 60);
  }
  return {boat.knots(), boat.velocity.y, toDegrees(boat.heel), toDegrees(wrapAngle(headingOf(boat.velocity) - boat.heading))};
}

}  // namespace

TEST(sailingDependsOnTheCourse) {
  printf("  course to the wind:");
  for (int degrees = 20; degrees <= 180; degrees += 20) printf(" %6d", degrees);
  float fastest[3] = {}, upwind = 0;
  int number = 0;
  for (const float wind : {3.0f, 6.0f, 9.0f}) {
    printf("\n  wind %2.0f m/s, knots: ", wind);
    for (int degrees = 20; degrees <= 180; degrees += 20) {
      const Result result = sail(toRadians(static_cast<float>(degrees)), wind);
      printf(" %6.1f", result.knots);
      fastest[number] = std::max(fastest[number], result.knots);
    }
    ++number;
  }
  printf("\n");
  const Result into = sail(toRadians(12), 6), close = sail(toRadians(45), 6), beam = sail(toRadians(100), 6), broad = sail(toRadians(130), 6), before = sail(pi, 6);
  printf("  at 45 degrees: %.1f knots, %.1f m/s towards the wind, heel %.0f, leeway %.1f degrees\n", close.knots, close.madeGood, close.heel, close.leeway);
  upwind = close.madeGood;
  CHECK(into.madeGood < 0.3f);                      // Nobody sails straight into the wind,
  CHECK(upwind > 0.9f);                             // but zigzagging gets there.
  CHECK(beam.knots > close.knots * 1.1f);
  CHECK(std::max(beam.knots, broad.knots) > before.knots * 1.1f);  // Running straight before it is not the fastest.
  CHECK(before.knots > 2);
  CHECK(fastest[0] < fastest[1] && fastest[1] < fastest[2]);
  CHECK(fastest[2] < 14);
  CHECK(std::fabs(close.leeway) > 1 && std::fabs(close.leeway) < 9);
  // Mirror images behave alike.
  NEAR(sail(-toRadians(60), 6).knots, sail(toRadians(60), 6).knots, 0.05);
}

TEST(sheetHasToFitTheCourse) {
  for (const int degrees : {50, 90, 140}) {
    const float course = toRadians(static_cast<float>(degrees)), good = sail(course, 6).knots, tight = sail(course, 6, 0).knots, loose = sail(course, 6, 1).knots;
    printf("  %3d degrees: trimmed %.1f knots, pulled in %.1f, let out %.1f\n", degrees, good, tight, loose);
    CHECK(good >= tight * 0.98f);
    CHECK(good >= loose * 0.98f);
  }
  CHECK(sail(toRadians(90), 6).knots > sail(toRadians(90), 6, 0).knots * 1.25f);
  CHECK(sail(toRadians(50), 6).knots > sail(toRadians(50), 6, 1).knots * 1.5f);
}

TEST(boatsTackThroughTheWind) {
  SailBoat boat;
  boat.place({}, toRadians(45));
  boat.velocity = fromHeading(boat.heading, 2.2f);
  SailBoat::Controls controls;
  const Vec2 wind = {0, -6};
  float slowest = 99;
  for (int step = 0; step < 60 * 60; ++step) {
    const float course = toRadians(step < 60 * 20 ? 45 : -45);
    controls.rudder = std::clamp(wrapAngle(course - boat.heading) * 3 - boat.turning * 1.2f, -1.0f, 1.0f);
    controls.sheet = boat.bestSheet();
    boat.step(controls, wind, 1.0f / 60);
    if (step > 60 * 20) slowest = std::min(slowest, boat.knots());
  }
  printf("  slowed down to %.1f knots in the tack, then %.1f knots on the new course\n", slowest, boat.knots());
  NEAR(toDegrees(boat.heading), -45, 6);
  CHECK(slowest < boat.knots() * 0.9f);
  CHECK(boat.knots() > 2.5f);
  CHECK(boat.boomAngle() < 0);  // The wind now comes from the right and has pushed the boom to the left.
}

TEST(strongWindCapsizesCarelessSailors) {
  SailBoat boat;
  boat.place({}, toRadians(70));
  SailBoat::Controls controls;
  controls.sheet = 0.05f;
  controls.hike = 0;
  for (int step = 0; step < 60 * 40 && boat.capsizes == 0; ++step) {
    controls.rudder = std::clamp(wrapAngle(toRadians(70) - boat.heading) * 3, -1.0f, 1.0f);
    boat.step(controls, {0, -15}, 1.0f / 60);
  }
  CHECK(boat.capsizes == 1);
  for (int step = 0; step < 60 * 8; ++step) boat.step(controls, {0, -3}, 1.0f / 60);
  CHECK(!boat.isCapsized());  // The crew rights it.
  // The same wind with an eased sheet, a reefed sail and the crew out on the edge
  const Result careful = sail(toRadians(70), 15, -1, 0.6f);
  printf("  careful in 15 m/s: %.1f knots, heel %.0f degrees\n", careful.knots, careful.heel);
  CHECK(careful.knots > 4 && std::fabs(careful.heel) < 55);
}

TEST(boatsComeToRestWithoutWind) {
  SailBoat boat;
  boat.place({}, 0);
  boat.velocity = {0, 4};
  SailBoat::Controls controls;
  float before = 99;
  for (int step = 0; step < 60 * 120; ++step) {
    boat.step(controls, {}, 1.0f / 60);
    const float now = boat.velocity.length();
    CHECK(now <= before + 1e-3f);
    before = now;
  }
  CHECK(before < 0.35f);
  CHECK(std::fabs(boat.heel) < 0.02f);
}
