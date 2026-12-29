#include "../../src/games/framework/GameTools.h"
#include "../../src/games/simulation/flight/FlightModel.h"
#include "../../src/graphics/Scene3D.h"
#include "Check.h"

using namespace cyborg;

namespace {

constexpr int columns = 120, rows = 100;

struct Picture {
  std::vector<uint16_t> pixels = std::vector<uint16_t>(static_cast<size_t>(columns * (rows + 2)), 0x1234);
  Painter painter{pixels.data() + columns, columns, rows};
  uint16_t at(int x, int y) const { return pixels[static_cast<size_t>((y + 1) * columns + x)]; }
  bool isEdgeClean() const {
    for (int x = 0; x < columns; ++x) {
      if (pixels[static_cast<size_t>(x)] != 0x1234 || pixels[static_cast<size_t>((rows + 1) * columns + x)] != 0x1234) return false;
    }
    return true;
  }
};

Camera lookingNorth() {
  Camera camera;
  camera.focus = 100;
  camera.center = {60, 50};
  return camera;
}

Scene3D::Look clearAir() {
  Scene3D::Look look;
  look.hazeFrom = 5000;
  look.hazeTo = 10000;
  return look;
}

}  // namespace

TEST(perspectiveFollowsTheRules) {
  Camera camera = lookingNorth();
  Vec2 point;
  CHECK(camera.project({1, 0, 10}, point));
  NEAR(point.x, 70, 0.001);  // One metre aside, ten ahead: a tenth of the focal length
  NEAR(point.y, 50, 0.001);
  CHECK(camera.project({1, 1, 20}, point));
  NEAR(point.x, 65, 0.001);
  NEAR(point.y, 45, 0.001);
  CHECK(!camera.project({0, 0, -5}, point));
  camera.attitude = Rotation::fromAngles(pi / 2, 0, 0);  // To the east
  CHECK(camera.project({10, 0, 0}, point));
  NEAR(point.x, 60, 0.01);
  CHECK(camera.project({10, 0, -1}, point));  // South of it lies to the right.
  CHECK(point.x > 60);
  // Turning there and back changes nothing.
  const Rotation turned = Rotation::fromAngles(1.1f, 0.4f, -0.7f);
  const Vec3 back = turned.toLocal(turned.toWorld({3, -4, 5}));
  NEAR(back.x, 3, 1e-4);
  NEAR(back.y, -4, 1e-4);
  NEAR(back.z, 5, 1e-4);
  NEAR(turned.heading(), 1.1, 1e-4);
  NEAR(turned.pitch(), 0.4, 1e-4);
  NEAR(turned.bank(), -0.7, 1e-4);
}

TEST(polygonsAreCutAtTheCamera) {
  // A floor that reaches from behind the camera to far ahead must fill the lower half of the picture and nothing above.
  Scene3D scene;
  Picture picture;
  picture.painter.clear(0);
  scene.begin(lookingNorth(), columns, rows, clearAir());
  const Vec3 corners[] = {{-500, -2, -300}, {-500, -2, 3000}, {500, -2, 3000}, {500, -2, -300}};
  scene.polygon(corners, 4, 0xF800);
  scene.draw(picture.painter);
  for (const int x : {2, 60, 117}) {
    EQUAL(picture.at(x, 48), uint16_t{0});
    EQUAL(picture.at(x, 53), uint16_t{0xF800});
    EQUAL(picture.at(x, 98), uint16_t{0xF800});
  }
  // Entirely behind: nothing at all
  scene.begin(lookingNorth(), columns, rows, clearAir());
  scene.triangle({-1, 0, -1}, {1, 0, -1}, {0, 1, -1}, 0xFFFF);
  EQUAL(scene.size(), size_t{0});
}

TEST(nearerThingsCoverFartherOnes) {
  Scene3D scene;
  Picture picture;
  for (const bool isNearFirst : {true, false}) {
    picture.painter.clear(0);
    scene.begin(lookingNorth(), columns, rows, clearAir());
    const auto wall = [&](float away, uint16_t color) {
      const Vec3 corners[] = {{-1, -1, away}, {-1, 1, away}, {1, 1, away}, {1, -1, away}};
      scene.polygon(corners, 4, color);
    };
    isNearFirst ? (wall(4, 0x07E0), wall(8, 0x001F)) : (wall(8, 0x001F), wall(4, 0x07E0));
    scene.draw(picture.painter);
    EQUAL(picture.at(60, 50), uint16_t{0x07E0});
  }
}

TEST(wildGeometryStaysInThePicture) {
  GameRandom dice(8);
  Scene3D scene;
  Picture picture;
  for (int round = 0; round < 300; ++round) {
    Camera camera = lookingNorth();
    camera.position = {dice.between(-1e5f, 1e5f), dice.between(-100, 5000), dice.between(-1e5f, 1e5f)};
    camera.attitude = Rotation::fromAngles(dice.between(-pi, pi), dice.between(-1.57f, 1.57f), dice.between(-pi, pi));
    scene.begin(camera, columns, rows, clearAir());
    scene.drawHorizon(picture.painter, 0x001F, 0x07E0, camera.position.y);
    for (int shape = 0; shape < 20; ++shape) {
      const float size = std::pow(10.0f, dice.between(-3, 5));
      const auto point = [&] { return camera.position + Vec3{dice.between(-size, size), dice.between(-size, size), dice.between(-size, size)}; };
      scene.triangle(point(), point(), point(), static_cast<uint16_t>(dice.next()));
      scene.line(point(), point(), static_cast<uint16_t>(dice.next()), 1 + dice.below(4));
      scene.disc(point(), size * 0.3f, static_cast<uint16_t>(dice.next()));
    }
    scene.draw(picture.painter);
    CHECK(picture.isEdgeClean());
  }
}

TEST(extremeFlightStaysFinite) {
  GameRandom dice(4);
  Surroundings around;
  around.groundHeight = [](float x, float z) { return 200 * std::sin(x * 0.01f) * std::cos(z * 0.013f); };
  around.isHard = [](float, float) { return false; };
  around.isWater = [](float, float) { return false; };
  around.turbulence = 12;
  int survived = 0;
  for (int round = 0; round < 200; ++round) {
    const AircraftType& type = aircraftTypes()[static_cast<size_t>(round) % aircraftTypes().size()];
    FlightModel plane(type);
    plane.launch({0, dice.between(210, 9000), 0}, 0, 40);
    plane.velocity = Vec3{dice.between(-1, 1), dice.between(-1, 1), dice.between(-1, 1)} * dice.between(0, 600);
    plane.attitude = Rotation::fromAngles(dice.between(-pi, pi), dice.between(-1.57f, 1.57f), dice.between(-pi, pi));
    plane.spin = Vec3{dice.between(-1, 1), dice.between(-1, 1), dice.between(-1, 1)} * dice.between(0, 25);
    FlightControls controls;
    for (int step = 0; step < 60 * 20; ++step) {
      if (step % 20 == 0) controls = {dice.between(-1, 1), dice.between(-1, 1), dice.between(-1, 1), dice.unit(), dice.unit(), dice.chance(0.5f), dice.chance(0.5f)};
      plane.step(controls, around, 1.0f / 60);
      if (plane.crash != CrashCause::None) break;
      CHECK(std::isfinite(plane.position.length()) && std::isfinite(plane.spin.length()));
      CHECK(plane.velocity.length() < 1500);
      NEAR(plane.attitude.up.length(), 1, 0.001);
      NEAR(plane.attitude.up.dot(plane.attitude.forward), 0, 0.001);
    }
    survived += plane.crash == CrashCause::None;
  }
  printf("  %d of 200 aircraft survive being thrown about for 20 seconds\n", survived);
}
