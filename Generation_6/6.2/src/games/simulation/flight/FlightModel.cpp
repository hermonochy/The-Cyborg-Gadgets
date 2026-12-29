#include "FlightModel.h"

#include <algorithm>

namespace cyborg {

namespace {

constexpr float gravity = 9.81f, substepSeconds = 1.0f / 240;

float airDensity(float altitude) { return 1.225f * std::exp(-altitude / 8500); }

}  // namespace

const std::vector<AircraftType>& aircraftTypes() {
  static const std::vector<AircraftType> types = {
      {"Skylark", "A calm trainer that forgives mistakes", 1050, 16, 11, 8.2f, 0.32f, 5.0f, 0.27f, 0.030f, 0.055f, 2900, 98000, 110, 0.011f, 1.15f, 1.0f, 56, 82, 4.4f, 0.55f, 0.035f, 0, false},
      {"Heron", "A bush plane for short runways", 1250, 23, 14.5f, 8.8f, 0.45f, 5.1f, 0.30f, 0.042f, 0.052f, 4900, 175000, 200, 0.020f, 0.85f, 1.05f, 48, 76, 4.2f, 0.9f, 0.075f, 0, false},
      {"Sparrow", "Light and quick, made for aerobatics", 780, 10.8f, 7.8f, 6.6f, 0.06f, 4.7f, 0.29f, 0.029f, 0.068f, 5400, 225000, 95, 0.020f, 3.4f, 1.35f, 82, 122, 9, 0, 0, 0, false},
      {"Peregrine", "A fast jet with retractable gear", 4400, 18, 9.4f, 12, 0.10f, 4.5f, 0.27f, 0.022f, 0.090f, 19500, 0, 1150, 0.55f, 2.5f, 1.15f, 165, 265, 8, 0.60f, 0.060f, 0.022f, true},
      {"Albatross", "A glider that lives on rising air", 380, 11.4f, 17, 6.8f, 0.42f, 5.8f, 0.23f, 0.0115f, 0.0165f, 0, 0, 0, 0, 0.95f, 0.95f, 27, 70, 5.3f, 0, 0, 0.004f, true}};
  return types;
}

float AircraftType::stallSpeed(float flaps, float density) const {
  const float highest = liftAtZero + flapLift * flaps + liftSlope * (stallAngle - 0.035f * flaps);
  return std::sqrt(2 * mass * gravity / (density * wingArea * highest));
}

float FlightModel::liftCoefficient(float angle, float flapPosition) const {
  const float stall = type->stallAngle - 0.035f * flapPosition, attached = type->liftAtZero + type->flapLift * flapPosition;
  // Beyond the stall the wing works like a flat plate: much less lift and a lot of drag.
  const float plate = 1.05f * std::sin(2 * angle);
  if (angle > stall) return mix(attached + type->liftSlope * stall, plate, smoothStep(std::min(1.0f, (angle - stall) / 0.14f)));
  if (angle < -stall) return mix(attached - type->liftSlope * stall, plate, smoothStep(std::min(1.0f, (-stall - angle) / 0.14f)));
  return attached + type->liftSlope * angle;
}

float FlightModel::mechanicalEnergy() const { return velocity.lengthSquared() / 2 + gravity * position.y; }

void FlightModel::place(Vec3 where, float heading, const Surroundings& around) {
  position = where;
  position.y = around.groundHeight(where.x, where.z) + wheelsBelow() - 0.08f;
  velocity = spin = {};
  attitude = Rotation::fromAngles(heading, 0, 0);
  isOnGround = true;
  gear = 1;
  crash = CrashCause::None;
}

void FlightModel::launch(Vec3 where, float heading, float airspeed) {
  position = where;
  const float wanted = type->mass * gravity / (0.5f * airDensity(where.y) * airspeed * airspeed * type->wingArea);
  attack = (wanted - type->liftAtZero) / type->liftSlope;
  attitude = Rotation::fromAngles(heading, attack, 0);
  velocity = Vec3{std::sin(heading), 0, std::cos(heading)} * airspeed;
  airVelocity = velocity;
  trim = attack;
  spin = {};
  isOnGround = false;
  airborneFor = 10;
  gear = type->hasRetractableGear ? 0 : 1;
  crash = CrashCause::None;
}

void FlightModel::step(const FlightControls& controls, const Surroundings& around, float dt) {
  if (crash != CrashCause::None) return;
  const int pieces = std::max(1, static_cast<int>(std::ceil(dt / substepSeconds - 0.01f)));
  for (int piece = 0; piece < pieces && crash == CrashCause::None; ++piece) substep(controls, around, dt / static_cast<float>(pieces));
  attitude.straighten();
}

void FlightModel::substep(const FlightControls& controls, const Surroundings& around, float dt) {
  // ---- Machinery ----
  const bool runs = fuel > 0 && type->hasEngine();
  power = approach(power, runs ? controls.throttle * (1 - 0.5f * damage) : 0, dt * (type->power > 0 ? 0.9f : 0.45f));
  fuel = std::max(0.0f, fuel - type->burn * (0.15f + 0.85f * power) * (runs ? 1 : 0) * dt);
  flaps = approach(flaps, type->hasFlaps() ? controls.flaps : 0, dt * 0.4f);
  gear = approach(gear, !type->hasRetractableGear || controls.wantsGear || isOnGround ? 1 : 0, dt * 0.45f);

  // ---- Air ----
  if ((gustLeft -= dt) <= 0) {
    const auto next = [this] {
      dice ^= dice << 13, dice ^= dice >> 17, dice ^= dice << 5;
      return static_cast<float>(dice >> 8) / 8388608.0f - 1;
    };
    gustLeft = 0.5f + 0.4f * next();
    gustGoal = Vec3{next(), next() * 0.8f, next()} * around.turbulence;
  }
  gust = mix(gust, gustGoal, 1 - std::exp(-dt * 2.5f));
  airVelocity = velocity - around.wind - gust;
  const float speed = airVelocity.length();
  const Vec3 flow = attitude.toLocal(airVelocity);
  attack = speed > 1 ? std::atan2(-flow.y, flow.z) : 0;
  slip = speed > 1 ? std::asin(std::clamp(flow.x / speed, -1.0f, 1.0f)) : 0;
  const float density = airDensity(position.y), pressure = 0.5f * density * speed * speed;

  // Close to the ground, the wing's own vortices are weaker, which carries the aircraft along the runway.
  const float height = std::max(0.0f, position.y - around.groundHeight(position.x, position.z)), ratio = 16 * height / type->span;
  const float cushion = ratio * ratio / (1 + ratio * ratio);
  const float lift = liftCoefficient(attack, flaps);
  const float excess = std::max(0.0f, std::fabs(attack) - stallAngleNow());
  const float dragCoefficient = type->drag + type->inducedDrag * lift * lift * mix(0.55f, 1, cushion) + type->flapDrag * flaps * flaps + type->gearDrag * gear + 1.3f * std::sin(excess) * std::sin(std::min(pi / 2, std::fabs(attack))) + 0.5f * slip * slip;

  Vec3 force = {0, -type->mass * gravity, 0};
  if (speed > 0.5f) {
    const Vec3 along = airVelocity / speed;
    force += along.cross(attitude.right).normalized() * (lift * pressure * type->wingArea * std::cos(slip));
    force -= along * (dragCoefficient * pressure * type->wingArea);
    force -= attitude.right * (1.1f * slip * pressure * type->wingArea);
  }
  if (type->hasEngine()) {
    const float strongest = type->power > 0 ? std::min(type->staticThrust, 0.82f * type->power / std::max(speed, 5.0f)) : type->staticThrust;
    force += attitude.forward * (strongest * power * density / 1.225f);
  }

  // ---- Turning ----
  // The moments are given as angular accelerations at cruising speed and grow with the pressure of the air.
  const float cruisePressure = 0.5f * 1.225f * type->cruise * type->cruise;
  const float strength = std::min(2.5f, pressure / cruisePressure), damping = density / 1.225f * std::min(2.0f, speed / type->cruise);
  const float stall = type->stallSpeed(0, density);
  // The stick gets heavier with speed, so that a quick pull does not tear the wings off.
  const float ease = std::min(1.0f, 0.62f * type->loadLimit * stall * stall / std::max(1.0f, speed * speed));
  if (controls.hasTrimHelp && !isOnGround) {
    const float level = std::max(0.35f, attitude.up.y), needed = type->mass * gravity / (std::max(1.0f, pressure) * type->wingArea * level);
    const float goal = (needed - type->liftAtZero - type->flapLift * flaps) / type->liftSlope;
    trim = approach(trim, std::clamp(goal, -0.08f, stallAngleNow() - 0.06f), dt * 0.12f);
  } else if (!controls.hasTrimHelp) {
    trim = approach(trim, (type->mass * gravity / (cruisePressure * type->wingArea) - type->liftAtZero) / type->liftSlope, dt * 0.05f);
  }
  const float reach = (stallAngleNow() + 0.07f - trim) * type->pitchAuthority, wantedAttack = trim + controls.pitch * ease * (controls.pitch > 0 ? reach : 0.22f);
  // Beyond the stall the elevator loses its grip and the nose falls by itself.
  const float noseUp = strength * 15 * (std::clamp(wantedAttack, -0.3f, 0.45f) - attack) - excess * 9 * std::min(1.0f, strength * 4);
  const float rollRight = strength * 9 * controls.roll * type->rollRate * (excess > 0 ? 0.35f : 1) - strength * 2.2f * slip;
  float yawRight = strength * (3.2f * controls.rudder + 9 * slip);
  // The help also adds the rudder that a turn needs, so that the aircraft does not slip sideways in it.
  if (controls.hasTrimHelp && !isOnGround) yawRight += 3.4f * damping * gravity * -attitude.right.y / std::max(speed, 15.0f);
  spin.x += (-noseUp - 5.5f * damping * spin.x) * dt;
  spin.z += (-rollRight - 9 * damping * spin.z) * dt;
  spin.y += (yawRight - 3.4f * damping * spin.y) * dt;
  if (excess > 0 && !isOnGround) spin.z += (std::sin(position.x * 0.31f + position.z * 0.17f) > 0 ? 1.0f : -1.0f) * excess * 5 * strength * 4 * dt;  // One wing gives way first.
  if (controls.hasTrimHelp && !isOnGround && std::fabs(controls.roll) < 0.05f) spin.z += std::clamp(-attitude.right.y, -0.5f, 0.5f) * 0.55f * strength * dt * 4;

  // ---- Ground ----
  Vec3 torque;
  const Vec3 airForce = force + Vec3{0, type->mass * gravity, 0};
  applyGround(controls, around, force, torque, dt);
  if (crash != CrashCause::None) return;
  airborneFor = isOnGround ? 0 : airborneFor + dt;
  load = attitude.up.dot(airForce) / (type->mass * gravity);
  if (load > type->loadLimit * 1.5f || speed > type->neverExceed * 1.18f) {
    damage += dt * 0.8f;
  } else if (load > type->loadLimit * 1.15f || speed > type->neverExceed) {
    damage += dt * 0.05f;
  }
  if (damage >= 1) {
    crash = CrashCause::Overload;
    return;
  }

  velocity += force * (dt / type->mass);
  const float size = type->mass * type->length * type->length;
  spin += {torque.x / (0.055f * size) * dt, torque.y / (0.09f * size) * dt, torque.z / (0.04f * type->mass * type->span * type->span) * dt};
  position += velocity * dt;
  attitude.turn(spin * dt);
}

void FlightModel::applyGround(const FlightControls& controls, const Surroundings& around, Vec3& force, Vec3& torque, float dt) {
  const float under = around.groundHeight(position.x, position.z);
  if (position.y - under > type->span + type->length) {
    isOnGround = false;
    return;
  }
  const bool isWater = around.isWater && around.isWater(position.x, position.z);
  const Vec3 turning = attitude.toWorld(spin);

  // Wheels: two main ones slightly behind the center of mass and one in front.
  const float below = -wheelsBelow(), track = wheelTrack();
  const Vec3 wheels[] = {{-track, below, -type->length * 0.06f}, {track, below, -type->length * 0.06f}, {0, below, type->length * 0.24f}};
  bool touches = false;
  float sinking = -velocity.y;
  if (gear > 0.95f && !isWater) {
    const float spring = type->mass * 48, damper = type->mass * 5.2f;
    for (int index = 0; index < 3; ++index) {
      const Vec3 arm = attitude.toWorld(wheels[index]), at = position + arm;
      const float depth = around.groundHeight(at.x, at.z) - at.y;
      if (depth <= 0) continue;
      const Vec3 moving = velocity + turning.cross(arm);
      if (!touches && !isOnGround && airborneFor > 0.6f) {
        ++touchdowns;
        touchdownSpeed = sinking;
        airborneFor = 0;
        if (sinking > 6.5f) {
          crash = CrashCause::HardLanding;
          return;
        }
        if (sinking > 3.2f) damage += (sinking - 3.2f) * 0.16f;
      }
      touches = true;
      const float pressing = std::max(0.0f, spring * depth - damper * moving.y);
      const bool isHard = around.isHard && around.isHard(at.x, at.z);
      const float turn = index == 2 ? std::clamp(controls.rudder + controls.roll, -1.0f, 1.0f) * 0.42f / (1 + velocity.length() / 7) : 0;
      Vec3 ahead = attitude.forward * std::cos(turn) + attitude.right * std::sin(turn);
      ahead.y = 0;
      ahead = ahead.normalized();
      const Vec3 aside = Vec3{ahead.z, 0, -ahead.x};
      const float rolling = moving.dot(ahead), sliding = moving.dot(aside);
      const bool isBraking = controls.throttle < 0.02f && index != 2;
      const float grip = (isHard ? 0.6f : 0.5f) * pressing, resistance = ((isHard ? 0.018f : 0.055f) + (isBraking ? 0.34f : 0)) * pressing;
      const Vec3 friction = aside * -std::clamp(sliding * type->mass * 3.5f, -grip, grip) + ahead * -std::clamp(rolling * type->mass * 3.5f, -resistance, resistance);
      const Vec3 push = Vec3{0, pressing, 0} + friction;
      force += push;
      torque += attitude.toLocal(arm.cross(push));
    }
  }

  // Everything else should stay clear of the ground.
  const float half = type->length / 2;
  const Vec3 hull[] = {{0, -0.1f, half}, {0, 0.25f, -half}, {-type->span / 2, 0.45f, 0}, {type->span / 2, 0.45f, 0}, {0, -type->length * 0.09f - 0.15f, 0.4f}, {0, -type->length * 0.09f - 0.15f, -0.9f}};
  for (int index = 0; index < 6; ++index) {
    const Vec3 arm = attitude.toWorld(hull[index]), at = position + arm;
    const float depth = around.groundHeight(at.x, at.z) - at.y;
    if (depth <= 0) continue;
    const Vec3 moving = velocity + turning.cross(arm);
    if (isWater) {
      crash = CrashCause::Water;
      return;
    }
    const float slope = std::fabs(around.groundHeight(at.x + velocity.x * 0.2f, at.z + velocity.z * 0.2f) - around.groundHeight(at.x, at.z));
    const bool isBelly = index >= 4;
    if (moving.y < -4.5f || slope > 3 || (!isBelly && velocity.length() > 14)) {
      crash = moving.y < -4.5f && slope <= 3 ? CrashCause::HardLanding : CrashCause::Terrain;
      return;
    }
    if (isBelly && !isOnGround && airborneFor > 0.6f) {
      ++touchdowns;
      touchdownSpeed = sinking;
      airborneFor = 0;
    }
    touches = true;
    damage += std::min(0.4f, velocity.length() * 0.006f) * dt * 2;
    const float pressing = std::max(0.0f, type->mass * 60 * depth - type->mass * 7 * moving.y);
    Vec3 flat = moving;
    flat.y = 0;
    const Vec3 push = Vec3{0, pressing, 0} - flat.normalized() * std::min(0.45f * pressing, flat.length() * type->mass * 3);
    force += push;
    torque += attitude.toLocal(arm.cross(push));
  }
  isOnGround = touches;
}

}  // namespace cyborg
