#include <random>

#include "../../src/games/framework/GameInput.h"
#include "Check.h"

using namespace cyborg;

// Plays a watch in a hand to the filter and the tilt control: a sensor with the errors that such sensors have, held by
// someone who trembles.
namespace {

struct Hand {
  // How the watch is turned: first about its right edge (the top comes up), then about its own long axis (the right side
  // goes down).
  float pitch = 0, roll = 0;
  float lastPitch = 0, lastRoll = 0;
  Vec3 gyroscopeError{};
  float accelerationNoise = 0.012f, rotationNoise = 1.2f, tremble = 0;
  Vec3 gyroscopeAxes{1, 1, 1};  // Signs, for a sensor that is mounted differently from what everyone thinks.
  std::mt19937 random{7};
  float clock = 0;

  AttitudeFilter filter;
  TiltControl tilt;

  static Vec3 upIn(float pitch, float roll) { return {std::sin(toRadians(pitch)) * std::cos(toRadians(roll)), -std::sin(toRadians(roll)), -std::cos(toRadians(pitch)) * std::cos(toRadians(roll))}; }

  void step(float dt = 0.01f) {
    clock += dt;
    std::normal_distribution<float> noise(0, 1);
    const float shake = tremble * std::sin(clock * 2 * pi * 9);
    const float p = pitch + shake, r = roll + shake * 0.7f;
    const Vec3 up = upIn(p, r), before = upIn(lastPitch, lastRoll);
    lastPitch = p;
    lastRoll = r;
    // The turn that brings the last direction to the new one, as the gyroscope feels it: d(up)/dt = up x rate.
    const Vec3 rate = (up - before).cross((up + before).normalized()) / dt * (180 / pi);
    const Vec3 acceleration = up + Vec3{noise(random), noise(random), noise(random)} * accelerationNoise;
    Vec3 rotation = rate + gyroscopeError + Vec3{noise(random), noise(random), noise(random)} * rotationNoise;
    rotation = {rotation.x * gyroscopeAxes.x, rotation.y * gyroscopeAxes.y, rotation.z * gyroscopeAxes.z};
    filter.feed(acceleration, rotation, dt);
    tilt.follow({filter.up(), filter.isKnown(), filter.isSteady(), filter.isSettled()}, dt);
  }
  void hold(float seconds) {
    for (float left = seconds; left > 0; left -= 0.01f) step();
  }
  void move(float toPitch, float toRoll, float seconds) {
    const float fromPitch = pitch, fromRoll = roll;
    for (float t = 0; t < seconds; t += 0.01f) {
      const float share = std::min(1.0f, (t + 0.01f) / seconds), eased = share * share * (3 - 2 * share);
      pitch = fromPitch + (toPitch - fromPitch) * eased;
      roll = fromRoll + (toRoll - fromRoll) * eased;
      step();
    }
  }
  float error() const { return std::acos(std::clamp(filter.up().dot(upIn(pitch, roll)), -1.0f, 1.0f)) * 180 / pi; }
};

}  // namespace

TEST(tiltKeepsItsMiddle) {
  // A gyroscope that reports six degrees per second at rest is an ordinary one.
  for (const Vec3 wrong : {Vec3{0, 0, 0}, Vec3{6, -5, 4}, Vec3{-12, 9, -7}}) {
    Hand hand;
    hand.gyroscopeError = wrong;
    hand.tremble = 0.25f;
    hand.pitch = hand.lastPitch = 35;
    hand.tilt.begin(ScreenOrientation::Portrait, {});
    hand.hold(1.2f);
    CHECK(!hand.tilt.isCalibrating());
    for (int second = 0; second < 30; ++second) {
      hand.hold(1);
      CHECK(hand.error() < 1.0f);
      EQUAL(hand.tilt.steer(), 0.0f);
      EQUAL(hand.tilt.pull(), 0.0f);
    }
  }
}

TEST(tiltFollowsTheHand) {
  Hand hand;
  hand.gyroscopeError = {5, 6, -4};
  hand.tremble = 0.3f;
  hand.pitch = hand.lastPitch = 40;
  hand.tilt.begin(ScreenOrientation::Portrait, {});
  hand.hold(1.2f);
  hand.move(40, 12, 0.25f);  // The right side goes down.
  hand.hold(0.08f);
  CHECK(hand.tilt.steer() > 0.25f && std::fabs(hand.tilt.pull()) < 0.05f);
  hand.hold(4);
  CHECK(hand.tilt.steer() > 0.28f && hand.tilt.steer() < 0.5f);
  hand.move(40, 0, 0.25f);
  hand.hold(0.25f);
  EQUAL(hand.tilt.steer(), 0.0f);
  hand.move(55, 0, 0.25f);   // The top edge comes up: a ball rolls to the bottom of the screen.
  hand.hold(0.1f);
  CHECK(hand.tilt.pull() > 0.3f && hand.tilt.lean().y > 0.3f && std::fabs(hand.tilt.lean().x) < 0.05f);
  hand.move(25, -12, 0.3f);
  hand.hold(0.1f);
  CHECK(hand.tilt.lean().y < -0.3f && hand.tilt.lean().x < -0.25f);
  hand.move(-60, -80, 0.6f);  // Never more than everything.
  hand.hold(0.3f);
  CHECK(hand.tilt.pull() >= -1 && hand.tilt.pull() < -0.9f && hand.tilt.steer() >= -1 && hand.tilt.steer() < -0.9f);
}

TEST(tiltWaitsForRest) {
  Hand hand;
  hand.gyroscopeError = {4, 0, 3};
  hand.tilt.begin(ScreenOrientation::Portrait, {});
  hand.pitch = hand.lastPitch = 0;
  hand.move(45, 10, 0.9f);  // Still lifting the watch when the game begins.
  CHECK(hand.tilt.isCalibrating() && hand.tilt.steer() == 0);
  hand.hold(1);
  CHECK(!hand.tilt.isCalibrating());
  hand.hold(1);
  EQUAL(hand.tilt.steer(), 0.0f);
  EQUAL(hand.tilt.pull(), 0.0f);
  // Someone on a bumpy ride gets a neutral position too, only later.
  hand.tremble = 6;
  hand.tilt.calibrate();
  hand.hold(1);
  CHECK(hand.tilt.isCalibrating());
  hand.hold(2);
  CHECK(!hand.tilt.isCalibrating());
}

TEST(tiltWorksInEveryPosition) {
  // The screen lies on its side, and the watch is turned like a steering wheel in front of the player.
  struct Case {
    ScreenOrientation orientation;
    Vec3 right, top;
  };
  for (const Case& now : {Case{ScreenOrientation::Portrait, {0, 1, 0}, {1, 0, 0}}, Case{ScreenOrientation::LeftEdgeUp, {1, 0, 0}, {0, -1, 0}}, Case{ScreenOrientation::RightEdgeUp, {-1, 0, 0}, {0, 1, 0}},
                          Case{ScreenOrientation::UpsideDown, {0, -1, 0}, {-1, 0, 0}}}) {
    const Vec3 out{0, 0, -1};
    for (const float leaning : {0.0f, 45.0f, 80.0f}) {
      TiltControl tilt;
      tilt.begin(now.orientation, {});
      const Vec3 held = out * std::cos(toRadians(leaning)) + now.top * std::sin(toRadians(leaning));
      for (int step = 0; step < 30; ++step) tilt.follow({held, true, true, true}, 0.01f);
      CHECK(!tilt.isCalibrating());
      const Vec3 lowered = held * std::cos(toRadians(15)) - now.right * std::sin(toRadians(15));  // The right side is lower now.
      for (int step = 0; step < 60; ++step) tilt.follow({lowered, true, true, true}, 0.01f);
      CHECK(tilt.steer() > 0.35f && std::fabs(tilt.pull()) < 0.02f);
      const Vec3 raised = out * std::cos(toRadians(leaning + 15)) + now.top * std::sin(toRadians(leaning + 15));
      for (int step = 0; step < 60; ++step) tilt.follow({raised, true, true, true}, 0.01f);
      CHECK(tilt.pull() > 0.35f && std::fabs(tilt.steer()) < 0.02f);
    }
  }
}

TEST(tiltDoubtsTheGyroscope) {
  // Mounted the other way round, or not working at all: the accelerometer is right.
  for (const Vec3 signs : {Vec3{-1, -1, -1}, Vec3{0, 0, 0}}) {
    Hand hand;
    hand.gyroscopeAxes = signs;
    hand.gyroscopeError = {5, -3, 2};
    hand.pitch = hand.lastPitch = 30;
    hand.tilt.begin(ScreenOrientation::Portrait, {});
    hand.hold(1.5f);
    for (int turn = 0; turn < 12; ++turn) hand.move(30 + (turn % 2 ? 20 : -20), turn % 3 ? 25 : -25, 0.4f);
    hand.move(30, 0, 0.4f);
    hand.hold(0.6f);
    CHECK(hand.error() < 3);
    CHECK(std::fabs(hand.tilt.steer()) < 0.06f && std::fabs(hand.tilt.pull()) < 0.06f);
  }
}
