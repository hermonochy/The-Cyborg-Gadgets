#include "../../src/games/simulation/flight/FlightWorld.h"
#include "GameInsides.h"
#include "GamePictures.h"

namespace inside {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/simulation/FlightGame.cpp"
}  // namespace inside

#undef GameRegistration
#undef private

using namespace cyborg;
using inside::cyborg::FlightGame;

namespace {

GameInfo flightInfo() {
  GameInfo info = *GameRegistration::find("flight");
  info.create = [] { return std::make_unique<FlightGame>(); };
  return info;
}

float heldClimb(const FlightModel& plane, float climb) { return std::clamp((climb - plane.velocity.y) * 0.16f + plane.spin.x * 0.35f, -1.0f, 1.0f); }
float turnTo(const FlightModel& plane, float heading, float steepest) {
  const float bank = std::clamp(wrapAngle(heading - plane.heading()) * 1.6f, -steepest, steepest);
  return std::clamp((bank - plane.attitude.bank()) * 1.6f + plane.spin.z * 0.3f, -1.0f, 1.0f);
}

// Flies the game's own aircraft by its needles: along the runway's line and down the ideal slope.
void autoLand(FlightGame& game) {
  FlightModel& plane = game.plane;
  const Airport& field = game.world.airports()[static_cast<size_t>(game.goal)];
  const AircraftType& type = plane.aircraft();
  const Vec3 way = game.target() - plane.position, along = way.dot(field.along()) > 0 || plane.isOnGround ? field.along() * (plane.velocity.dot(field.along()) > 0 ? 1.0f : -1.0f) : -field.along();
  const Vec3 rest = game.target() - along * (field.length / 2 - 190) - plane.position;
  const float ahead = rest.dot(along), aside = rest.x * along.z - rest.z * along.x, height = plane.position.y - plane.wheelsBelow() - field.center.y;
  const float speed = type.stallSpeed(type.hasFlaps() ? 1.0f : 0.0f) * 1.32f, path = type.hasEngine() ? 0.0585f : 0.045f;
  const Vec3 drift = game.world.wind();
  const float crab = std::asin(std::clamp(-(drift.x * along.z - drift.z * along.x) / plane.airspeed(), -0.5f, 0.5f));
  const float course = std::atan2(along.x, along.z) + std::clamp(aside / std::max(300.0f, ahead * 0.6f + 200), -0.6f, 0.6f) + crab;
  FlightControls& controls = game.controls;
  controls.flaps = 1;
  controls.wantsGear = true;
  controls.roll = plane.isOnGround ? std::clamp(wrapAngle(std::atan2(along.x, along.z) - plane.heading()) * 2 + aside * 0.02f, -1.0f, 1.0f) : turnTo(plane, course, height > 25 ? 0.5f : 0.15f);
  const float wanted = height > 11 ? (std::max(0.0f, ahead) * path - height) * 0.22f - plane.velocity.dot(along) * path : -0.4f - height * 0.13f;
  controls.pitch = plane.isOnGround ? 0 : heldClimb(plane, wanted);
  controls.throttle = plane.isOnGround || height < 4 ? 0 : std::clamp(0.38f + (speed - plane.airspeed()) * 0.12f, 0.03f, 1.0f);
}

}  // namespace

TEST(landscapesAreUsable) {
  for (uint32_t seed = 1; seed <= 12; ++seed) {
    static FlightWorld world;
    world.build(seed, 0);
    CHECK(world.airports().size() >= 5);
    float water = 0, highest = 0;
    for (int z = 0; z < 128; ++z) {
      for (int x = 0; x < 128; ++x) {
        const float height = world.heightAt(static_cast<float>(x) * 250, static_cast<float>(z) * 250);
        water += height < 0.05f ? 1.0f / 16384 : 0;
        highest = std::max(highest, height);
        CHECK(height >= 0 && height < 3500);
      }
    }
    CHECK(water > 0.05f && water < 0.75f);
    for (const Airport& field : world.airports()) {
      const Vec3 along = field.along(), side = {along.z, 0, -along.x};
      for (float place = -field.length / 2 - 60; place <= field.length / 2 + 60; place += 20) {
        for (const float aside : {-field.width, 0.0f, field.width}) {
          const Vec3 at = field.center + along * place + side * aside;
          NEAR(world.heightAt(at.x, at.z), field.center.y, 0.02);
        }
      }
      // The way in is clear on both sides: nothing reaches a slope of 1 in 22.
      for (const float end : {-1.0f, 1.0f}) {
        for (float out = 300; out < 4000; out += 60) {
          const Vec3 at = field.center + along * (end * (field.length / 2 + out));
          CHECK(world.heightAt(at.x, at.z) < field.center.y + 10 + out * 0.046f);
        }
      }
      CHECK(world.runwayAt(field.center.x, field.center.z) == &field);
      CHECK(world.runwayAt(field.center.x + FlightWorld::period, field.center.z - FlightWorld::period) == &field);
    }
    if (seed < 4) printf("  landscape %u: %d%% water, highest point %.0f m, %d airports\n", seed, static_cast<int>(water * 100), highest, static_cast<int>(world.airports().size()));
  }
}

TEST(everyAircraftLandsAtRealAirports) {
  const GameInfo info = flightInfo();
  for (int weather = 0; weather < 2; ++weather) {
    for (int type = 0; type < 5; ++type) {
      GameBench bench(info, 40 + static_cast<uint32_t>(type));
      bench.options["mission"] = 1;
      bench.options["aircraft"] = type;
      bench.options["weather"] = weather;
      bench.session.start();
      auto& game = bench.as<FlightGame>();
      int landed = 0, last = 0;
      const float dt = bench.session.stepSeconds();
      for (int step = 0; step < 60 * 420 && landed < 2 && !game.isOver(); ++step) {
        autoLand(game);
        // Instead of update(), so that the test's pilot keeps the controls
        Surroundings around = game.world.surroundings();
        game.plane.step(game.controls, around, dt);
        game.clock += dt;
        if (game.plane.crash != CrashCause::None) {
          const Vec3 off = game.target() - game.plane.position;
          printf("    %s: %.0f m from the airport's middle, sink %.1f, speed %.0f km/h, bank %.0f, pitch %.0f, load %.1f, stalled %d\n", game.world.airports()[static_cast<size_t>(game.goal)].name.c_str(), off.length(), -game.plane.velocity.y, game.plane.airspeed() * 3.6f, toDegrees(game.plane.attitude.bank()), toDegrees(game.plane.attitude.pitch()), game.plane.loadFactor(), game.plane.isStalled());
          game.crash();
        }
        if (!game.plane.isOnGround) game.airborneFor += dt;
        if (game.plane.isOnGround && game.airborneFor > 8 && game.plane.velocity.length() < 1.2f) game.comeToRest(), ++landed;
        if (landed == 0 && step == 60 * 22 && weather == 0) {
          game.placeCamera();
          savePicture(bench, (std::string("approach") + std::to_string(type)).c_str());
        }
        last = game.score();
      }
      printf("  %-10s %-6s %d landings, %d points%s%s\n", aircraftTypes()[static_cast<size_t>(type)].name, game.world.weather().name, landed, last, game.isOver() ? ", " : "", game.verdict().c_str());

      CHECK(landed == 2);
      CHECK(last > 60);
    }
  }
}

TEST(flightIsKeptAndContinued) {
  const GameInfo info = flightInfo();
  GameBench bench(info, 3), other(info, 77);
  bench.options["aircraft"] = 3;
  bench.options["mission"] = 1;
  bench.options["land"] = 2;
  bench.session.start();
  bench.run(5);
  JsonDocument document;
  bench.game().save(document.to<JsonObject>());
  other.session.start();
  CHECK(other.game().load(document.as<JsonObjectConst>()));
  auto &before = bench.as<FlightGame>(), &after = other.as<FlightGame>();
  CHECK((before.plane.position - after.plane.position).length() < 0.1f);
  CHECK((before.plane.attitude.forward - after.plane.attitude.forward).length() < 0.001f);
  EQUAL(before.type, after.type);
  EQUAL(before.world.seed(), after.world.seed());
  other.run(2);
  CHECK(!other.game().isOver());
}

TEST(flightPictures) {
  if (!std::getenv("GAME_PICTURES")) return;
  const GameInfo info = flightInfo();
  const struct {
    const char* name;
    int type, weather, land;
    float height, bank, pitch;
    bool isCockpit;
  } scenes[] = {{"hills", 0, 0, 1, 500, 0.5f, 0.1f, false}, {"jet", 3, 4, 0, 900, -0.7f, 0, false}, {"storm", 2, 2, 1, 350, 0.2f, -0.1f, false}, {"glider", 4, 0, 0, 800, 0.4f, 0, false}, {"cockpit", 1, 1, 0, 250, -0.2f, -0.05f, true}, {"low", 1, 0, 0, 25, 0.1f, 0.05f, false}};
  for (const auto& scene : scenes) {
    GameBench bench(info, 5);
    bench.options["aircraft"] = scene.type;
    bench.options["weather"] = scene.weather;
    bench.options["land"] = scene.land;
    bench.options["control"] = 1;
    bench.session.start();
    auto& game = bench.as<FlightGame>();
    const Vec3 at = game.world.airports()[1].center + Vec3{1500, 0, -2600};
    game.plane.launch({at.x, game.world.heightAt(at.x, at.z) + scene.height, at.z}, 0.5f, game.plane.aircraft().cruise);
    game.plane.attitude = Rotation::fromAngles(0.5f, scene.pitch, scene.bank);
    game.controls.throttle = game.plane.power = 0.7f;
    game.controls.wantsGear = false;
    game.isCockpit = scene.isCockpit;
    game.messageLeft = 0;
    game.placeCamera();
    bench.run(0.7f);
    savePicture(bench, scene.name);
    printf("  %-8s %d polygons in the last picture\n", scene.name, static_cast<int>(game.scene.size()));
  }
}
