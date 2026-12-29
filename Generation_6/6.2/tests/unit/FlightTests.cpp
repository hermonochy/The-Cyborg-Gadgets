#include "../../src/games/simulation/flight/FlightModel.h"

#include "Check.h"

using namespace cyborg;

namespace {

Surroundings flatWorld() {
  Surroundings around;
  around.groundHeight = [](float, float) { return 0.0f; };
  around.isHard = [](float, float) { return true; };
  around.isWater = [](float, float) { return false; };
  return around;
}

const AircraftType& typeOf(int index) { return aircraftTypes()[static_cast<size_t>(index)]; }

// A simple pilot for the tests: holds a height by means of the pitch and keeps the wings level.
float holdClimb(const FlightModel& plane, float climb) { return std::clamp((climb - plane.velocity.y) * 0.16f - plane.spin.x * -0.35f, -1.0f, 1.0f); }

void fly(FlightModel& plane, FlightControls& controls, const Surroundings& around, float seconds, const std::function<void()>& pilot = {}) {
  for (int step = 0; step < static_cast<int>(seconds * 60); ++step) {
    if (pilot) pilot();
    plane.step(controls, around, 1.0f / 60);
  }
}

}  // namespace

TEST(aircraftStandStillOnTheGround) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    FlightModel plane(type);
    plane.place({100, 0, 200}, 0.7f, around);
    FlightControls controls;
    fly(plane, controls, around, 60);
    CHECK(plane.crash == CrashCause::None);
    CHECK(plane.isOnGround);
    CHECK(plane.velocity.length() < 0.05f);
    CHECK((plane.position - Vec3{100, plane.position.y, 200}).length() < 0.5f);
    CHECK(std::fabs(plane.attitude.pitch()) < 0.08f);
    NEAR(plane.damage, 0, 0.001);
  }
}

TEST(aircraftTakeOffAndClimb) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    if (!type.hasEngine()) continue;
    FlightModel plane(type);
    plane.place({}, 0, around);
    FlightControls controls;
    controls.throttle = 1;
    controls.flaps = type.hasFlaps() ? 0.5f : 0;
    float liftOff = 0, liftOffSpeed = 0, seconds = 0;
    fly(plane, controls, around, 45, [&] {
      seconds += 1.0f / 60;
      controls.pitch = plane.airspeed() > type.stallSpeed(0) * 1.1f ? holdClimb(plane, 4) : 0;
      if (plane.position.y > 5) controls.wantsGear = false;
      if (liftOff == 0 && !plane.isOnGround && plane.position.y > plane.wheelsBelow() + 1) liftOff = plane.position.z, liftOffSpeed = plane.airspeed();
    });
    printf("  %-10s stalls at %4.0f km/h, leaves the ground after %4.0f m at %4.0f km/h, %4.0f m high after 45 s\n", type.name, type.stallSpeed(0) * 3.6f, liftOff, liftOffSpeed * 3.6f, plane.position.y);
    CHECK(plane.crash == CrashCause::None);
    CHECK(liftOff > 40 && liftOff < 900);
    CHECK(plane.position.y > 60);
    CHECK(std::fabs(plane.position.x) < 40);
  }
}

TEST(aircraftReachSensibleSpeedsAndKeepFlyingLevel) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    if (!type.hasEngine()) continue;
    FlightModel plane(type);
    plane.launch({0, 1000, 0}, 0, type.cruise);
    FlightControls controls;
    controls.throttle = 0.7f;
    controls.wantsGear = false;
    fly(plane, controls, around, 180, [&] { controls.pitch = holdClimb(plane, (1000 - plane.position.y) * 0.05f); });
    printf("  %-10s flies level at %4.0f km/h with 70%% power, angle of attack %4.1f degrees, load %.2f g\n", type.name, plane.airspeed() * 3.6f, toDegrees(plane.angleOfAttack()), plane.loadFactor());
    CHECK(plane.crash == CrashCause::None);
    NEAR(plane.position.y, 1000, 25);
    CHECK(plane.airspeed() > type.cruise * 0.7f && plane.airspeed() < type.neverExceed);
    NEAR(plane.loadFactor(), 1, 0.06);
  }
}

TEST(energyIsOnlyLostWithoutAnEngine) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    FlightModel plane(type);
    plane.launch({0, 3000, 0}, 0, type.cruise);
    plane.fuel = 0;
    FlightControls controls;
    controls.wantsGear = false;
    float energy = plane.mechanicalEnergy();

    for (int step = 0; step < 60 * 60 && plane.position.y > 100; ++step) {
      controls.pitch = 0.6f * std::sin(static_cast<float>(step) * 0.013f);
      controls.roll = 0.8f * std::sin(static_cast<float>(step) * 0.021f);
      plane.step(controls, around, 1.0f / 60);
      const float now = plane.mechanicalEnergy();
      CHECK(now <= energy + 0.5f);
      energy = now;
    }
  }
}

TEST(glidersGlideFarAndTrainersLessSo) {
  const Surroundings around = flatWorld();
  float ratios[2] = {};
  int index = 0;
  for (const int number : {4, 0}) {
    FlightModel plane(typeOf(number));
    plane.launch({0, 2000, 0}, 0, typeOf(number).stallSpeed(0) * 1.45f);
    plane.fuel = 0;
    FlightControls controls;
    controls.wantsGear = false;
    const float wanted = typeOf(number).stallSpeed(0) * 1.45f;
    fly(plane, controls, around, 60, [&] { controls.pitch = std::clamp((plane.airspeed() - wanted) * 0.05f + plane.spin.x * 0.8f, -0.6f, 0.6f); });
    ratios[index++] = plane.position.z / (2000 - plane.position.y);
    printf("  %-10s glides %.1f m for each metre of height\n", typeOf(number).name, ratios[index - 1]);
  }
  CHECK(ratios[0] > 24 && ratios[0] < 45);
  CHECK(ratios[1] > 7 && ratios[1] < 14);
}

TEST(wingsStallAndRecover) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    FlightModel plane(type);
    plane.launch({0, 2000, 0}, 0, type.stallSpeed(0) * 1.35f);
    FlightControls controls;
    controls.wantsGear = false;
    controls.pitch = 1;
    bool hasStalled = false;
    float slowest = 999, sinking = 0;
    fly(plane, controls, around, 14, [&] {
      hasStalled |= plane.isStalled();
      slowest = std::min(slowest, plane.airspeed());
      sinking = std::min(sinking, plane.velocity.y);
    });
    CHECK(hasStalled);
    CHECK(sinking < -3);
    // Letting go and adding power brings it back.
    controls.pitch = -0.25f;
    controls.throttle = 1;
    fly(plane, controls, around, 4);
    controls.pitch = 0;
    fly(plane, controls, around, 12);
    printf("  %-10s stalled, sank with up to %4.1f m/s, then flies again at %3.0f km/h\n", type.name, -sinking, plane.airspeed() * 3.6f);
    CHECK(!plane.isStalled());
    CHECK(plane.airspeed() > type.stallSpeed(0));
    CHECK(plane.crash == CrashCause::None);
  }
}

TEST(liftFallsBeyondTheStallAngle) {
  for (const AircraftType& type : aircraftTypes()) {
    const FlightModel plane(type);
    const float best = plane.liftCoefficient(type.stallAngle, 0);
    CHECK(best > plane.liftCoefficient(type.stallAngle - 0.1f, 0));
    CHECK(best > plane.liftCoefficient(type.stallAngle + 0.15f, 0) * 1.2f);
    CHECK(plane.liftCoefficient(type.stallAngle * 0.5f, 1) >= plane.liftCoefficient(type.stallAngle * 0.5f, 0));
    // No jumps anywhere
    for (float angle = -1.5f; angle < 1.5f; angle += 0.002f) CHECK(std::fabs(plane.liftCoefficient(angle + 0.002f, 0.5f) - plane.liftCoefficient(angle, 0.5f)) < 0.05f);
  }
}

TEST(banksTurnTheAircraft) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    if (!type.hasEngine()) continue;
    FlightModel plane(type);
    plane.launch({0, 1500, 0}, 0, type.cruise);
    FlightControls controls;
    controls.throttle = 0.9f;
    controls.wantsGear = false;
    const float goal = toRadians(45);
    float turned = 0, expected = 0, last = plane.heading();
    fly(plane, controls, around, 30, [&] {
      controls.roll = std::clamp((goal - plane.attitude.bank()) * 1.5f + plane.spin.z * 0.3f, -1.0f, 1.0f);
      controls.pitch = holdClimb(plane, (1500 - plane.position.y) * 0.05f);
      turned += wrapAngle(plane.heading() - last);
      last = plane.heading();
      expected += 9.81f * std::tan(plane.attitude.bank()) / plane.airspeed() / 60;  // A coordinated turn
    });
    printf("  %-10s turned %4.0f degrees in 30 s; a coordinated turn makes %4.0f; %.1f g\n", type.name, toDegrees(turned), toDegrees(expected), plane.loadFactor());
    CHECK(turned > expected * 0.85f && turned < expected * 1.15f);
    NEAR(plane.loadFactor(), 1 / std::cos(plane.attitude.bank()), 0.1);
  }
}

TEST(aircraftLand) {
  const Surroundings around = flatWorld();
  for (const AircraftType& type : aircraftTypes()) {
    FlightModel plane(type);
    const float approachSpeed = type.stallSpeed(1) * 1.35f;
    plane.launch({0, 150, -2400}, 0, approachSpeed);
    FlightControls controls;
    controls.flaps = 1;
    float seconds = 0;
    fly(plane, controls, around, 160, [&] {
      seconds += 1.0f / 60;
      const float height = plane.position.y - plane.wheelsBelow();
      const float path = type.hasEngine() ? 0.0625f : 0.04f, wantedClimb = height > 12 ? (std::max(0.0f, -plane.position.z) * path + 2 - height) * 0.25f - plane.airspeed() * path : -0.35f - height * 0.13f;
      controls.throttle = plane.isOnGround || height < 4 ? 0 : std::clamp(0.35f + (approachSpeed - plane.airspeed()) * 0.12f, 0.03f, 1.0f);
      controls.pitch = plane.isOnGround ? 0 : holdClimb(plane, wantedClimb);
      controls.roll = std::clamp(-plane.attitude.bank() * 1.5f, -1.0f, 1.0f);
    });
    printf("  %-10s touched down with %.1f m/s and came to rest at %5.0f m, damage %.2f\n", type.name, plane.touchdownSpeed, plane.position.z, plane.damage);
    CHECK(plane.crash == CrashCause::None);
    CHECK(plane.isOnGround);
    CHECK(plane.velocity.length() < 1);
    CHECK(plane.touchdownSpeed < 3.2f);
  }
}

TEST(hardLandingsAndDivesEndBadly) {
  const Surroundings around = flatWorld();
  FlightModel plane(typeOf(0));
  plane.launch({0, 60, 0}, 0, 40);
  FlightControls controls;
  controls.pitch = -1;
  fly(plane, controls, around, 20);
  CHECK(plane.crash == CrashCause::Terrain || plane.crash == CrashCause::HardLanding);
  FlightModel fast(typeOf(0));
  fast.launch({0, 6000, 0}, 0, 70);
  controls.throttle = 1;
  controls.pitch = -0.5f;
  controls.hasTrimHelp = false;
  fly(fast, controls, around, 60);
  CHECK(fast.crash != CrashCause::None);
}

TEST(windCarriesAircraftAlong) {
  Surroundings around = flatWorld();
  around.wind = {10, 0, 0};
  FlightModel plane(typeOf(0));
  plane.launch({0, 1000, 0}, 0, 50);
  plane.velocity += around.wind;
  FlightControls controls;
  controls.throttle = 0.6f;
  fly(plane, controls, around, 60);
  NEAR(plane.position.x, 600, 90);
  CHECK(std::fabs(wrapAngle(plane.heading())) < 0.2f);
  around.turbulence = 5;
  fly(plane, controls, around, 60);
  CHECK(plane.crash == CrashCause::None);
}
