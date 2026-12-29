#include "SpaceModel.h"

#include <algorithm>
#include <limits>

#include "../../framework/GameTools.h"
#include "../../framework/Game.h"

namespace cyborg {

namespace {

constexpr float standardGravity = 0.00981f;  // km/s^2

}  // namespace

void SpaceSystem::add(Body body) {
  if (body.parent >= 0) {
    const Body& parent = all[static_cast<size_t>(body.parent)];
    body.rate = std::sqrt(static_cast<double>(parent.gravity) / (body.orbit * body.orbit * body.orbit));
    body.reach = static_cast<float>(body.orbit) * std::pow(body.gravity / parent.gravity, 0.4f);
    if (body.spin == 0) body.spin = body.rate;  // The same side always faces the parent.
  } else {
    body.reach = std::numeric_limits<float>::infinity();
  }
  all.push_back(std::move(body));
}

SpaceSystem SpaceSystem::home() {
  SpaceSystem result;
  Body planet;
  planet.name = "Terrane";
  planet.gravity = 3531.6f;
  planet.radius = 600;
  planet.airHeight = 70;
  planet.spin = 2 * M_PI / 21600;
  planet.color = rgb(0x2F6FB5);
  result.add(planet);
  Body station;
  station.name = "Halo";
  station.parent = 0;
  station.orbit = 780;
  station.phase = 0.9;
  station.radius = 0.02f;
  station.color = paint::cyan;
  result.add(station);
  Body moon;
  moon.name = "Ash";
  moon.parent = 0;
  moon.orbit = 12000;
  moon.phase = 1.7;
  moon.gravity = 65.1f;
  moon.radius = 200;
  moon.color = rgb(0x9A9FA6);
  result.add(moon);
  Body outer;
  outer.name = "Ember";
  outer.parent = 0;
  outer.orbit = 27000;
  outer.phase = 4.1;
  outer.gravity = 22;
  outer.radius = 130;
  outer.color = rgb(0xB5653A);
  result.add(outer);
  return result;
}

SpaceSystem SpaceSystem::random(uint32_t seed) {
  static const char* const names[] = {"Vesper", "Corrin", "Tahl", "Ishmere", "Dusk", "Orrin", "Pell", "Quill", "Sable", "Wren"};
  static constexpr uint32_t planets[] = {0x2F6FB5, 0x3E8F6A, 0xB07C3F, 0x7C5BB0, 0xA8483E}, moons[] = {0x9A9FA6, 0xB5653A, 0x7FA8B8, 0xC9B36A, 0x8E7FA8};
  GameRandom dice(seed * 101 + 13);
  SpaceSystem result;
  Body planet;
  int name = dice.below(10);
  planet.name = names[name];
  planet.radius = dice.between(450, 750);
  const float surface = dice.between(0.0065f, 0.0105f);
  planet.gravity = surface * planet.radius * planet.radius;
  planet.airHeight = dice.between(45, 80);
  planet.spin = 2 * M_PI / dice.between(14000, 40000);
  planet.color = rgb(planets[dice.below(5)]);
  const float size = planet.radius;
  result.add(planet);
  Body station;
  station.name = "Outpost";
  station.parent = 0;
  station.orbit = size + dice.between(150, 260);
  station.phase = dice.between(0, 6.2f);
  station.radius = 0.02f;
  station.color = paint::cyan;
  result.add(station);
  const int count = dice.whole(2, 4);
  double orbit = size * dice.between(12, 18);
  for (int index = 0; index < count; ++index) {
    Body moon;
    name = (name + dice.whole(1, 2)) % 10;
    moon.name = names[name];
    moon.parent = 0;
    moon.orbit = orbit;
    moon.phase = dice.between(0, 6.2f);
    moon.radius = dice.between(90, 240);
    moon.gravity = dice.between(0.0008f, 0.0019f) * moon.radius * moon.radius;
    moon.color = rgb(moons[(dice.below(5) + index) % 5]);
    result.add(moon);
    orbit *= dice.between(1.8f, 2.4f);
  }
  return result;
}

Place SpaceSystem::position(int index, double time) const {
  const Body& body = all[static_cast<size_t>(index)];
  if (body.parent < 0) return {};
  const double angle = body.phase + body.rate * time;
  return position(body.parent, time) + Place{std::cos(angle), std::sin(angle)} * body.orbit;
}

Place SpaceSystem::velocity(int index, double time) const {
  const Body& body = all[static_cast<size_t>(index)];
  if (body.parent < 0) return {};
  const double angle = body.phase + body.rate * time;
  return velocity(body.parent, time) + Place{-std::sin(angle), std::cos(angle)} * (body.orbit * body.rate);
}

// All moons orbit the first body, which rests at the origin.
void SpaceSystem::look(double time, bool isRough, Moment& moment) const {
  moment.time = time;
  for (size_t index = 0; index < all.size(); ++index) {
    const Body& body = all[index];
    if (body.parent < 0) {
      moment.places[index] = {};
      continue;
    }
    const double angle = std::remainder(body.phase + body.rate * time, 2 * M_PI);
    moment.places[index] = isRough ? toPlace(Vec2::fromAngle(static_cast<float>(angle), static_cast<float>(body.orbit))) : Place{std::cos(angle), std::sin(angle)} * body.orbit;
  }
}

Vec2 SpaceSystem::pull(Place at, const Moment& moment) const {
  Vec2 total;
  for (size_t index = 0; index < all.size(); ++index) {
    if (all[index].isStation()) continue;
    const Vec2 way = (moment.places[index] - at).near();
    const float square = std::max(1.0f, way.lengthSquared());
    total += way * (all[index].gravity / (square * std::sqrt(square)));
  }
  return total;
}

int SpaceSystem::dominant(Place at, double time) const {
  int best = 0;
  float smallest = std::numeric_limits<float>::infinity();
  for (int index = 0; index < static_cast<int>(all.size()); ++index) {
    const Body& body = all[static_cast<size_t>(index)];
    if (body.isStation() || body.parent < 0) continue;
    if ((position(index, time) - at).near().length() < body.reach && body.reach < smallest) smallest = body.reach, best = index;
  }
  return best;
}

int SpaceSystem::station() const {
  for (int index = 0; index < static_cast<int>(all.size()); ++index) {
    if (all[static_cast<size_t>(index)].isStation()) return index;
  }
  return -1;
}

Orbit Orbit::of(Vec2 position, Vec2 velocity, float gravity) {
  Orbit orbit;
  const float distance = position.length(), swirl = position.cross(velocity);
  orbit.energy = velocity.lengthSquared() / 2 - gravity / distance;
  orbit.isClockwise = swirl < 0;
  // The eccentricity vector points to the lowest point.
  const Vec2 toLowest = Vec2{velocity.y, -velocity.x} * (swirl / gravity) - position / distance;
  orbit.eccentricity = toLowest.length();
  orbit.lowestAngle = orbit.eccentricity > 1e-5f ? toLowest.angle() : position.angle();
  const float parameter = swirl * swirl / gravity;
  orbit.lowest = parameter / (1 + orbit.eccentricity);
  if (orbit.energy >= 0) {
    orbit.highest = std::numeric_limits<float>::infinity();
    return orbit;
  }
  const float half = -gravity / (2 * orbit.energy);
  orbit.highest = 2 * half - orbit.lowest;
  orbit.period = 2 * pi * std::sqrt(half * half * half / gravity);
  // Kepler's equation gives the time since the lowest point.
  const float angle = wrapAngle(position.angle() - orbit.lowestAngle) * (orbit.isClockwise ? -1 : 1), e = std::min(orbit.eccentricity, 0.9999f);
  const float anomaly = 2 * std::atan(std::sqrt((1 - e) / (1 + e)) * std::tan(angle / 2));
  float since = (anomaly - e * std::sin(anomaly)) / (2 * pi) * orbit.period;
  if (since < 0) since += orbit.period;
  orbit.toLowest = orbit.period - since;
  orbit.toHighest = orbit.period / 2 - since;
  if (orbit.toHighest < 0) orbit.toHighest += orbit.period;
  return orbit;
}

// ---- The spacecraft ----

void Spacecraft::placeOn(const SpaceSystem& system, int body, double place, double now) {
  time = now;
  landedOn = body;
  landedAngle = place - system.body(body).spin * now;
  angle = static_cast<float>(place);
  throttle = 0;
  nudge = {};
  end = SpaceEnd::None;
  advance(system, 0);
}

void Spacecraft::placeInOrbit(const SpaceSystem& system, int body, float height, double place, double now) {
  time = now;
  landedOn = -1;
  const double distance = system.body(body).radius + height, speed = std::sqrt(system.body(body).gravity / distance);
  position = system.position(body, now) + Place{std::cos(place), std::sin(place)} * distance;
  velocity = system.velocity(body, now) + Place{-std::sin(place), std::cos(place)} * speed;
  angle = static_cast<float>(std::remainder(place + M_PI / 2, 2 * M_PI));
  throttle = 0;
  nudge = {};
  end = SpaceEnd::None;
}

Vec2 Spacecraft::pushes(const SpaceSystem& system, const SpaceSystem::Moment& now) {
  Vec2 total = Vec2::fromAngle(angle, acceleration()) + nudge;
  for (int index = 0; index < static_cast<int>(system.bodies().size()); ++index) {
    const Body& body = system.body(index);
    if (body.airHeight <= 0) continue;
    const Vec2 out = (position - now.places[static_cast<size_t>(index)]).near();
    const float height = out.length() - body.radius;
    if (height > body.airHeight) continue;
    const Vec2 wind = (velocity - system.velocity(index, now.time)).near() - out.perpendicular() * static_cast<float>(body.spin);
    const float speed = wind.length(), density = std::exp(-std::max(0.0f, height) / (body.airHeight * 0.085f)) * (1 - std::max(0.0f, height) / body.airHeight);
    // The nose cone cuts through the air; coming down, the broad heat shield brakes. The parachute opens by itself.
    const float broadside = throttle > 0 ? 0.0011f : 0.0075f;
    hasParachute = throttle == 0 && height < body.airHeight * 0.09f && speed < 0.4f && wind.dot(out) < 0;
    // It unfolds gradually, which limits the jerk to 6 g.
    const float brake = std::min(600 * density * speed * speed * (hasParachute ? 5.5f : broadside) / mass(), hasParachute ? 0.06f : 0.35f);
    total -= wind.normalized() * brake;
  }
  return total;
}

void Spacecraft::advance(const SpaceSystem& system, double seconds) {
  if (end != SpaceEnd::None) return;
  if (isLanded()) {
    const Body& body = system.body(landedOn);
    const auto stand = [&] {
      const double place = landedAngle + body.spin * time;
      const Place out = {std::cos(place), std::sin(place)};
      position = system.position(landedOn, time) + out * body.radius;
      velocity = system.velocity(landedOn, time) + Place{-out.y, out.x} * (body.radius * body.spin);
    };
    const float weight = body.gravity / (body.radius * body.radius);
    if (acceleration() <= weight || std::cos(angle - static_cast<float>(std::remainder(landedAngle + body.spin * time, 2 * M_PI))) < 0.3f) {
      time += seconds;
      stand();
      strain = weight / standardGravity;
      return;
    }
    stand();
    const Place out = position - system.position(landedOn, time);
    position += out * (0.0005 / body.radius);  // Clear of the ground, so that this does not count as a landing.
    landedOn = -1;
  }
  SpaceSystem::Moment moment;
  system.look(time, isForecast, moment);
  while (seconds > 1e-9 && end == SpaceEnd::None && !isLanded()) {
    // The step is a small part of the time an orbit at this distance would take, so that energy is kept.
    double step = seconds;
    int closest = 0;
    float closestHeight = std::numeric_limits<float>::infinity();
    for (int index = 0; index < static_cast<int>(system.bodies().size()); ++index) {
      const Body& body = system.body(index);
      if (body.isStation()) continue;
      const float away = (position - moment.places[static_cast<size_t>(index)]).near().length(), height = away - body.radius;
      step = std::min(step, 0.022 * std::sqrt(static_cast<double>(away) * away * away / body.gravity));
      if (height < closestHeight) closestHeight = height, closest = index;
      if (height < body.airHeight) step = std::min(step, 0.1);
      if (height < 25) step = std::min(step, std::max(0.02, static_cast<double>(height) * 0.03));
    }
    if (throttle > 0 && fuel > 0) step = std::min(step, 0.25);
    // Velocity Verlet: half a kick, a drift and the other half.
    const Vec2 before = system.pull(position, moment), push = pushes(system, moment);
    velocity += toPlace((before + push) * static_cast<float>(step / 2));
    position += velocity * step;
    time += step;
    system.look(time, isForecast, moment);
    const Vec2 after = system.pull(position, moment);
    velocity += toPlace((after + push) * static_cast<float>(step / 2));
    strain = push.length() / standardGravity;
    if (strain > 17) end = SpaceEnd::Overload;
    if (throttle > 0) fuel = std::max(0.0f, fuel - acceleration() * mass() / exhaust * static_cast<float>(step));
    seconds -= step;
    if ((position - moment.places[static_cast<size_t>(closest)]).near().length() <= system.body(closest).radius) touchGround(system, closest);
  }
}

void Spacecraft::touchGround(const SpaceSystem& system, int index) {
  const Body& body = system.body(index);
  const Vec2 out = (position - system.position(index, time)).near(), up = out.normalized();
  const Vec2 moving = (velocity - system.velocity(index, time)).near() - out.perpendicular() * static_cast<float>(body.spin);
  touchdownDown = -moving.dot(up);
  touchdownAside = std::fabs(moving.cross(up));
  const float lean = std::fabs(wrapAngle(angle - up.angle()));
  if (touchdownDown > 0.009f || touchdownAside > 0.007f || lean > 0.45f) {
    end = SpaceEnd::Impact;
    return;
  }
  landedOn = index;
  landedAngle = std::atan2(static_cast<double>(up.y), static_cast<double>(up.x)) - body.spin * time;
  angle = up.angle();
  throttle = 0;
  nudge = {};
  hasParachute = false;
  advance(system, 0);
}

Orbit Spacecraft::orbitAround(const SpaceSystem& system, int body) const {
  return Orbit::of((position - system.position(body, time)).near(), (velocity - system.velocity(body, time)).near(), system.body(body).gravity);
}

Transfer Spacecraft::transferTo(const SpaceSystem& system, int target) const {
  Transfer result;
  const Body& goal = system.body(target);
  const int center = goal.parent;
  if (center < 0 || isLanded() || system.dominant(position, time) != center) return result;
  const Orbit orbit = orbitAround(system, center);
  if (!orbit.isClosed() || orbit.eccentricity > 0.2f || orbit.lowest < system.body(center).radius) return result;
  const float gravity = system.body(center).gravity, from = (orbit.lowest + orbit.highest) / 2, to = static_cast<float>(goal.orbit);
  const float middle = (from + to) / 2, way = orbit.isClockwise ? -1.0f : 1.0f;
  const float speed = 2 * pi / orbit.period, travel = pi * std::sqrt(middle * middle * middle / gravity);
  result.burn = std::sqrt(gravity / from) * (std::sqrt(2 * to / (from + to)) - 1);
  result.travel = travel;
  // The target has to be this far ahead when the engine starts, so that both arrive at the same time.
  const float needed = pi - way * static_cast<float>(goal.rate) * travel;
  const Vec2 here = (position - system.position(center, time)).near(), there = (system.position(target, time) - system.position(center, time)).near();
  const float ahead = way * wrapAngle(there.angle() - here.angle()), closing = speed - way * static_cast<float>(goal.rate);
  if (std::fabs(closing) < 1e-9f) return result;
  float wait = std::remainder(ahead - needed, 2 * pi) / closing;
  const float every = 2 * pi / std::fabs(closing);
  while (wait < -15) wait += every;
  result.wait = wait;
  result.isPossible = true;
  return result;
}

}  // namespace cyborg
