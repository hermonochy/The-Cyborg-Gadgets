#include "../framework/Game.h"
#include "space/SpaceModel.h"

namespace cyborg {

namespace {

constexpr float warps[] = {1, 5, 25, 100, 500, 2500};
constexpr int warpCount = 6;

enum class Mission : uint8_t { Launch, Docking, Moon, Explore };
enum class Hold : uint8_t { Free, Forward, Backward, Up, Target, Match };
const char* const holdNames[] = {"Free", "Forward", "Backward", "Up", "Target", "Match"};
enum class ViewKind : uint8_t { Near, Orbit, System };
const char* const viewNames[] = {"Near", "Orbit", "System"};

std::string shortTime(float seconds) {
  const int whole = std::max(0, static_cast<int>(seconds));
  char text[16];
  whole >= 3600 ? std::snprintf(text, sizeof(text), "%d:%02d:%02d", whole / 3600, whole / 60 % 60, whole % 60) : std::snprintf(text, sizeof(text), "%d:%02d", whole / 60, whole % 60);
  return text;
}

std::string shortDistance(float kilometres) {
  char text[20];
  if (std::fabs(kilometres) < 1) {
    std::snprintf(text, sizeof(text), "%d m", static_cast<int>(kilometres * 1000));
  } else if (std::fabs(kilometres) < 10) {
    std::snprintf(text, sizeof(text), "%.1f km", static_cast<double>(kilometres));
  } else {
    std::snprintf(text, sizeof(text), "%d km", static_cast<int>(kilometres));
  }
  return text;
}

std::string shortSpeed(float speed) {
  char text[20];
  std::fabs(speed) < 1 ? std::snprintf(text, sizeof(text), "%d m/s", static_cast<int>(std::lround(speed * 1000))) : std::snprintf(text, sizeof(text), "%.2f km/s", static_cast<double>(speed));
  return text;
}

class SpaceGame : public Game {
 public:
  void start() override {
    mission = static_cast<Mission>(option("mission"));
    systemSeed = mission == Mission::Explore && option("system") == 1 ? (random().next() & 0xFFFF) + 1 : 0;
    system = systemSeed ? SpaceSystem::random(systemSeed) : SpaceSystem::home();
    ship = {};
    target = mission == Mission::Docking ? 1 : 2;
    const double phase = random().between(0, 6);
    if (mission == Mission::Docking) {
      ship.placeInOrbit(system, 0, 100, phase, 0);
      ship.fuel = 5;
    } else if (mission == Mission::Moon) {
      ship.placeInOrbit(system, 0, 100, phase, 0);
      ship.fuel = 13;
    } else {
      ship.placeOn(system, 0, phase, 0);
    }
    hold = mission == Mission::Launch || mission == Mission::Explore ? Hold::Free : Hold::Forward;
    view = ViewKind::Near;
    if (!ship.isLanded()) view = ViewKind::Orbit;
    warp = 0;
    warpUntil = 0;
    isDocked = false;
    hasOrbited = false;
    visited = 0;
    clock = 0;
    path.clear();
    forecast.clear();
    static const char* const tasks[] = {"Reach an orbit above the air", "Dock at the station", "Land on Ash", "Explore as you like"};
    say(tasks[static_cast<int>(mission)], 5);
    settleView(1);
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    readControls(dt);
    turnShip(dt);
    fly(dt);
    if (ship.end != SpaceEnd::None) return lose();
    checkGoals();
    predict();
    settleView(dt);
    audio().setTone(Wave::Noise, 260, ship.throttle > 0 && ship.fuel > 0 ? 0.3f : 0);
  }

  void draw(Painter& painter) override {
    painter.clear(rgb(0x03050A));
    GameRandom dice(9);
    for (int star = 0; star < 90; ++star) painter.dot(dice.below(width()), dice.below(height()), dice.chance(0.3f) ? paint::fog : paint::steel);
    drawBodies(painter);
    drawPath(painter);
    drawShip(painter);
    drawPanel(painter);
  }

  void onPause() override { audio().setTone(Wave::Noise, 260, 0); }

  std::string statusLine() const override { return "Mission time " + shortTime(static_cast<float>(ship.time)) + ", " + shortSpeed(ship.speedLeft()) + " of fuel left"; }

  void save(JsonObject state) const override {
    state["mission"] = static_cast<int>(mission);
    state["system"] = systemSeed;
    state["time"] = ship.time;
    for (const double value : {ship.position.x, ship.position.y, ship.velocity.x, ship.velocity.y}) state["ship"].add(value);
    state["angle"] = ship.angle;
    state["fuel"] = ship.fuel;
    state["landed"] = ship.landedOn;
    state["place"] = ship.landedAngle;
    state["target"] = target;
    state["hold"] = static_cast<int>(hold);
    state["view"] = static_cast<int>(view);
    state["docked"] = isDocked;
    state["orbited"] = hasOrbited;
    state["visited"] = visited;
    state["score"] = score();
  }

  bool load(JsonObjectConst state) override {
    if (state["ship"].size() != 4) return false;
    mission = static_cast<Mission>(std::clamp(state["mission"] | 0, 0, 3));
    systemSeed = state["system"] | 0u;
    system = systemSeed ? SpaceSystem::random(systemSeed) : SpaceSystem::home();
    const int count = static_cast<int>(system.bodies().size());
    ship = {};
    ship.time = state["time"] | 0.0;
    ship.position = {state["ship"][0] | 0.0, state["ship"][1] | 0.0};
    ship.velocity = {state["ship"][2] | 0.0, state["ship"][3] | 0.0};
    if (!std::isfinite(ship.time) || !std::isfinite(ship.position.x + ship.position.y + ship.velocity.x + ship.velocity.y)) return false;
    ship.angle = state["angle"] | 0.0f;
    ship.fuel = std::clamp(state["fuel"] | 0.0f, 0.0f, Spacecraft::tank);
    ship.landedOn = std::clamp(state["landed"] | -1, -1, count - 1);
    ship.landedAngle = state["place"] | 0.0;
    target = std::clamp(state["target"] | 1, 1, count - 1);
    hold = static_cast<Hold>(std::clamp(state["hold"] | 0, 0, 5));
    view = static_cast<ViewKind>(std::clamp(state["view"] | 1, 0, 2));
    isDocked = state["docked"] | false;
    hasOrbited = state["orbited"] | false;
    visited = state["visited"] | 0;
    setScore(state["score"] | 0);
    messageLeft = 0;
    settleView(1);
    return true;
  }

 private:
  // ---- Controls ----

  Box holdButton() const { return {150, 352, 110, 40}; }
  Box slowerButton() const { return {138, 398, 66, 48}; }
  Box fasterButton() const { return {206, 398, 66, 48}; }
  Box viewButton() const { return {52, 50, 100, 40}; }
  Box targetButton() const { return {258, 50, 104, 40}; }
  Box planButton() const { return {70, 306, 270, 40}; }
  Box engineZone() const { return {272, 346, 138, 156}; }
  Box stickZone() const { return {0, 346, 138, 156}; }

  bool isDocking() const { return view == ViewKind::Near && system.body(target).isStation() && !ship.isLanded() && !isDocked && toTarget().length() < 6; }

  void readControls(float dt) {
    const GameTouch& finger = touch();
    const auto taps = [&](const Box& box) { return finger.tapped && box.contains(finger.start); };
    if (taps(holdButton())) {
      hold = static_cast<Hold>((static_cast<int>(hold) + 1) % 6);
      audio().play(sounds::tick);
    }
    if (taps(slowerButton())) warp = std::max(0, warp - 1), warpUntil = 0, audio().play(sounds::tick);
    if (taps(fasterButton())) warp = std::min(warpCount - 1, warp + 1), audio().play(sounds::tick);
    if (taps(viewButton())) view = static_cast<ViewKind>((static_cast<int>(view) + 1) % 3), forecast.clear(), path.clear(), audio().play(sounds::tick);
    if (taps(targetButton())) target = target % (static_cast<int>(system.bodies().size()) - 1) + 1, plan = {}, audio().play(sounds::tick);
    if (taps(planButton()) && plan.isPossible && plan.wait > leadTime() + 25) {
      warpUntil = ship.time + plan.wait - leadTime() - 15;  // Time to turn the ship
      warp = 0;
      audio().play(sounds::coin);
    }
    const bool isBurning = finger.isDown && engineZone().contains(finger.start);
    ship.throttle = isBurning && !isDocked && ship.fuel > 0 ? 1 : 0;
    if (isBurning) {
      warpUntil = 0;
      if (isDocked && finger.pressed) undock();
    }
    stick.update(finger, stickZone());
    float turn = stick.value().x;
    if (isBurning) turn += std::clamp((finger.position.x - finger.start.x) / 45, -1.0f, 1.0f);
    if (option("control") == 1) turn += tilt().steer();
    ship.nudge = {};
    if (isDocking() && stick.isActive()) {  // Small thrusters push the way the stick points.
      ship.nudge = stick.value().rotated(-viewAngle) * 0.0012f;
      ship.fuel = std::max(0.0f, ship.fuel - stick.value().length() * 0.002f * dt);
      turn = 0;
    }
    if (std::fabs(turn) > 0.1f) hold = Hold::Free;
    turning = turn;
  }

  float leadTime() const { return std::fabs(plan.burn) / std::max(0.004f, std::min(Spacecraft::force / ship.mass(), Spacecraft::strongest)) / 2; }

  // ---- Flying ----

  Vec2 toTarget() const { return (system.position(target, ship.time) - ship.position).near(); }
  Vec2 speedAtTarget() const { return (ship.velocity - system.velocity(target, ship.time)).near(); }
  int center() const { return system.dominant(ship.position, ship.time); }
  Vec2 outward(int body) const { return (ship.position - system.position(body, ship.time)).near(); }

  // Close to the ground, speed counts relative to the ground, which turns with the body.
  Vec2 flightWay() const {
    const int body = center();
    const Vec2 out = outward(body);
    Vec2 way = (ship.velocity - system.velocity(body, ship.time)).near();
    if (isNearGround()) way -= out.perpendicular() * static_cast<float>(system.body(body).spin);
    return way;
  }
  bool isNearGround() const { return outward(center()).length() - system.body(center()).radius < system.body(center()).radius * 0.07f; }

  void turnShip(float dt) {
    if (ship.isLanded() && ship.throttle == 0) return;
    if (hold == Hold::Free) {
      ship.angle = wrapAngle(ship.angle + turning * 1.6f * dt);
      return;
    }
    Vec2 way;
    switch (hold) {
      case Hold::Forward:
        way = flightWay();
        break;
      case Hold::Backward:
        way = -flightWay();
        break;
      case Hold::Up:
        way = outward(center());
        break;
      case Hold::Target:
        way = toTarget();
        break;
      default:
        way = -speedAtTarget();
        break;
    }
    if (way.lengthSquared() < 1e-9f) return;
    const float rest = wrapAngle(way.angle() - ship.angle);
    ship.angle = wrapAngle(ship.angle + (warp > 1 ? rest : std::clamp(rest, -2.2f * dt, 2.2f * dt)));
  }

  void fly(float dt) {
    const int body = center();
    const float height = outward(body).length() - system.body(body).radius;
    int allowed = warpCount - 1;
    // Fast time only where nothing can happen quickly
    if (ship.throttle > 0) allowed = 1;
    if (!ship.isLanded() && height < system.body(body).airHeight) allowed = 1;
    if (!ship.isLanded() && !isDocked && height < system.body(body).radius * 0.06f) allowed = std::min(allowed, 1);
    if (!isDocked && system.station() > 0 && (system.position(system.station(), ship.time) - ship.position).near().length() < 40) allowed = std::min(allowed, 2);
    warp = std::min(warp, allowed);
    float seconds = dt * warps[warp];
    if (warpUntil > ship.time) {  // Gets there within a few seconds, whatever the distance is.
      const auto rest = static_cast<float>(warpUntil - ship.time);
      seconds = std::min(rest, std::max(dt * 4, std::min(dt * warps[allowed], rest * dt * 1.4f)));
      if (rest <= dt * 4) {
        warpUntil = 0;
        warp = 0;
        hold = plan.burn >= 0 ? Hold::Forward : Hold::Backward;
        say("Turn and burn: " + shortSpeed(std::fabs(plan.burn)), 5);
        audio().play(sounds::powerUp);
      }
    }
    if (isDocked) {
      ship.time += seconds;
      ship.position = system.position(system.station(), ship.time);
      ship.velocity = system.velocity(system.station(), ship.time);
      return;
    }
    const bool wasLanded = ship.isLanded();
    ship.advance(system, seconds);
    if (ship.isLanded() && !wasLanded) land();
  }

  void land() {
    const int body = ship.landedOn;
    warp = 0;
    audio().play(sounds::hit);
    const int softness = static_cast<int>(300 * (1 - ship.touchdownDown / 0.009f));
    say("Landed on " + system.body(body).name + " with " + shortSpeed(ship.touchdownDown), 5);
    if (body == 0 && visited == 0) return;
    if (visited & 1 << body) return;
    visited |= 1 << body;
    addScore((body == 0 ? 1500 : 1000) + softness);
    audio().play(sounds::win);
    if (mission == Mission::Moon && body == 2) {
      addScore(static_cast<int>(ship.speedLeft() * 500));
      finish("Landed on " + system.body(body).name);
    }
  }

  void undock() {
    isDocked = false;
    ship.velocity += toPlace(Vec2::fromAngle(ship.angle, -0.001f));
    ship.position += toPlace(Vec2::fromAngle(ship.angle, -0.06f));
    say("Undocked", 2);
  }

  void checkGoals() {
    const int body = center();
    if (body == 0 && !hasOrbited && !ship.isLanded() && ship.throttle == 0) {
      const Orbit orbit = ship.orbitAround(system, 0);
      if (orbit.isClosed() && orbit.lowest > system.body(0).radius + system.body(0).airHeight + 2) {
        hasOrbited = true;
        if (mission == Mission::Launch || mission == Mission::Explore) {
          addScore(1000);
          audio().play(sounds::win);
          say("Orbit reached: " + shortDistance(orbit.lowest - system.body(0).radius) + " to " + shortDistance(orbit.highest - system.body(0).radius), 5);
        }
        if (mission == Mission::Launch) {
          addScore(static_cast<int>(ship.speedLeft() * 500));
          return finish("In orbit with " + shortSpeed(ship.speedLeft()) + " to spare");
        }
      }
    }
    const int station = system.station();
    if (isDocked || ship.isLanded() || station < 0) return;
    const Vec2 way = (system.position(station, ship.time) - ship.position).near();
    if (way.length() > 0.03f) return;
    const float speed = (ship.velocity - system.velocity(station, ship.time)).near().length();
    if (speed > 0.015f) {
      ship.end = SpaceEnd::Impact;
      return;
    }
    if (speed > 0.004f) {
      if (messageLeft <= 0) say("Too fast to dock", 1);
      return;
    }
    isDocked = true;
    warp = 0;
    ship.throttle = 0;
    audio().play(sounds::win);
    addScore(800 + static_cast<int>(ship.speedLeft() * 200));
    if (mission == Mission::Docking) return finish("Docked with " + shortSpeed(speed));
    ship.fuel = Spacecraft::tank;
    say("Docked and refuelled", 4);
  }

  void lose() {
    audio().setTone(Wave::Noise, 260, 0);
    audio().play(sounds::explosion);
    if (ship.end == SpaceEnd::Overload) return finish("Torn apart by too much force");
    finish(ship.touchdownDown > 0.009f ? "Hit the ground with " + shortSpeed(ship.touchdownDown) : ship.touchdownAside > 0.007f ? "Tipped over at " + shortSpeed(ship.touchdownAside) + " sideways" : "Crashed");
  }

  void say(std::string text, float seconds) {
    message = std::move(text);
    messageLeft = seconds;
  }

  // ---- The path ahead ----

  int pathFrame() const {
    if (isDocking() || (view == ViewKind::Near && system.body(target).isStation() && toTarget().length() < 150)) return target;
    return view == ViewKind::System ? 0 : center();
  }

  // A few points per step; the finished path replaces the one on the screen.
  void predict() {
    const int frame = pathFrame();
    if (ship.isLanded() || isDocked) {
      path.clear();
      return;
    }
    if (forecast.empty() || frame != forecastFrame) {
      forecast.clear();
      forecastFrame = frame;
      ghost = ship;
      ghost.throttle = 0;
      ghost.nudge = {};
      ghost.isForecast = true;
      const Orbit orbit = ship.orbitAround(system, center());
      const Body& home = system.body(center());
      if (system.body(frame).isStation()) {
        horizon = std::min(2400.0f, 240 + toTarget().length() * 60);
      } else if (orbit.isClosed() && orbit.highest < home.reach) {
        horizon = orbit.period * 1.01f;
      } else {
        horizon = std::min(400000.0f, 1.6f * std::min(home.reach, 40000.0f) / std::max(0.05f, flightWay().length()));
      }
      nearest = {1e9f, 0, 0};
      const Transfer next = target != center() ? ship.transferTo(system, target) : Transfer();
      plan = next;
    }
    for (int count = 0; count < 4 && forecast.size() < pathPoints; ++count) {
      forecast.push_back((ghost.position - system.position(frame, ghost.time)).near());
      // More points where the path bends most
      const int body = system.dominant(ghost.position, ghost.time);
      const float distance = (ghost.position - system.position(body, ghost.time)).near().length();
      const float share = std::clamp(distance / std::max(1.0f, ship.orbitAround(system, body).highest), 0.25f, 1.2f);
      ghost.advance(system, std::min(horizon / pathPoints * (system.body(frame).isStation() ? 1 : share * 1.4f), horizon));
      const float gap = (ghost.position - system.position(target, ghost.time)).near().length();
      if (gap < nearest.distance) nearest = {gap, static_cast<float>(ghost.time - ship.time), static_cast<int>(forecast.size())};
      if (ghost.end != SpaceEnd::None || ghost.isLanded() || ghost.time - ship.time > horizon) {
        forecast.push_back((ghost.position - system.position(frame, ghost.time)).near());
        finishForecast(ghost.end != SpaceEnd::None || ghost.isLanded());
        return;
      }
    }
    if (forecast.size() >= pathPoints) finishForecast(false);
  }

  void finishForecast(bool endsOnGround) {
    std::swap(path, forecast);
    forecast.clear();
    pathShownFor = forecastFrame;
    endsInImpact = endsOnGround;
    closest = nearest;
  }

  // ---- The view ----

  void settleView(float dt) {
    const int body = center();
    const Vec2 out = outward(body);
    const float radius = system.body(body).radius, height = out.length() - radius;
    float wantedScale, wantedAngle = 0;
    if (view == ViewKind::Near) {
      const bool isAtStation = pathFrame() == target && system.body(target).isStation();
      const float span = isAtStation ? std::max(0.06f, toTarget().length() * 1.25f) : std::max(0.25f, height * 1.15f);
      wantedScale = 125 / span;
      wantedAngle = -pi / 2 - out.angle();
    } else {
      float span = radius * 1.4f;
      if (view == ViewKind::Orbit) {
        const Orbit orbit = ship.orbitAround(system, body);
        span = std::max(span, orbit.isClosed() ? std::min(orbit.highest, 42000.0f) : std::min(out.length() * 1.6f, 42000.0f));
        if (body == 0 && plan.isPossible && system.body(target).orbit < 1.8f * span) span = std::max(span, static_cast<float>(system.body(target).orbit));
      } else {
        span = static_cast<float>(system.body(target).orbit) * 1.05f;
        span = std::max(span, (ship.position - system.position(0, ship.time)).near().length() * 1.05f);
      }
      wantedScale = 152 / span;
    }
    const float share = dt >= 1 ? 1 : easing(dt, 0.18f);
    scale = scale <= 0 || dt >= 1 ? wantedScale : std::exp(mix(std::log(scale), std::log(wantedScale), share));
    viewAngle = wrapAngle(viewAngle + wrapAngle(wantedAngle - viewAngle) * share);
    // Near the ship the picture is centered on it, otherwise on the body.
    const Vec2 wantedOffset = view == ViewKind::Near ? Vec2{} : view == ViewKind::System ? (system.position(0, ship.time) - ship.position).near() : -out;
    offset = dt >= 1 || view == ViewKind::Near ? mix(offset, wantedOffset, view == ViewKind::Near && dt < 1 ? easing(dt, 0.08f) : 1) : wantedOffset;
  }

  // From a place relative to the ship to the picture
  Vec2 onScreen(Vec2 relative) const { return middle + (relative - offset).rotated(viewAngle) * scale; }

  // ---- Drawing ----

  void drawBodies(Painter& painter) const {
    for (int index = 0; index < static_cast<int>(system.bodies().size()); ++index) {
      const Body& body = system.body(index);
      const Vec2 at = onScreen((system.position(index, ship.time) - ship.position).near());
      if (body.parent >= 0 && view != ViewKind::Near) {
        const Vec2 parent = onScreen((system.position(body.parent, ship.time) - ship.position).near());
        painter.drawCircle(parent.x, parent.y, static_cast<float>(body.orbit) * scale, index == target ? rgb(0x1F5A66) : rgb(0x1E2A36), 1);
      }
      if (body.isStation()) {
        if (at.x < -40 || at.y < -40 || at.x > width() + 40 || at.y > height() + 40) continue;
        const float size = std::clamp(0.02f * scale, 5.0f, 26.0f);
        painter.fillBox({at.x - size, at.y - size * 0.18f, 2 * size, size * 0.36f}, paint::steel);
        painter.fillBox({at.x - size, at.y - size * 0.5f, size * 0.6f, size}, paint::blue);
        painter.fillBox({at.x + size * 0.4f, at.y - size * 0.5f, size * 0.6f, size}, paint::blue);
        painter.fillCircle(at.x, at.y, size * 0.38f, paint::white);
        continue;
      }
      const float radius = body.radius * scale;
      if (body.airHeight > 0 && radius > 6) {
        for (int layer = 3; layer > 0; --layer) painter.fillCircle(at.x, at.y, radius + body.airHeight * scale * static_cast<float>(layer) / 3, mixColors(rgb(0x03050A), rgb(0x3F8FE0), 3 + (3 - layer) * 4));
      }
      painter.fillCircle(at.x, at.y, std::max(3.0f, radius), body.color);
      if (radius > 12 && radius < 900) {
        painter.fillCircle(at.x - radius * 0.25f, at.y - radius * 0.25f, radius * 0.6f, mixColors(body.color, paint::white, 3));
        GameRandom dice(static_cast<uint32_t>(index) * 77 + 5);
        for (int mark = 0; mark < 7; ++mark) {
          const Vec2 spot = Vec2::fromAngle(dice.between(-pi, pi) + static_cast<float>(std::remainder(body.spin * ship.time, 2 * M_PI)) + viewAngle, dice.between(0.15f, 0.75f) * radius);
          painter.fillCircle(at.x + spot.x, at.y + spot.y, radius * dice.between(0.08f, 0.2f), mixColors(body.color, index == 0 ? rgb(0x3C8A4C) : 0, index == 0 ? 20 : 6));
        }
      }
      if (radius >= 900) drawSurface(painter, index, at, radius);
      if (view != ViewKind::Near && index != 0 && radius < 40) painter.text(static_cast<int>(at.x), static_cast<int>(at.y) + 8, body.name, fonts::caption, paint::fog, Align::Center);
    }
  }

  // Hills and rocks along the horizon show how fast the ground goes by.
  void drawSurface(Painter& painter, int index, Vec2 center, float radius) const {
    const Body& body = system.body(index);
    const Vec2 up = (middle - center).normalized();
    const double turned = body.spin * ship.time - viewAngle;
    (void)turned;
    const double here = std::atan2(static_cast<double>(outward(index).y), static_cast<double>(outward(index).x)) - body.spin * ship.time;
    float spacing = 0.05f;  // Kilometres
    while (spacing * scale < 26) spacing *= 4;
    const double along = here * body.radius / spacing;
    const auto first = static_cast<int64_t>(std::floor(along)) - 10;
    for (int64_t mark = first; mark < first + 21; ++mark) {
      const auto aside = static_cast<float>((static_cast<double>(mark) - along) * spacing * scale);
      if (std::fabs(aside) > 260) continue;
      GameRandom dice(static_cast<uint32_t>(mark) * 2654435761u + static_cast<uint32_t>(index));
      dice.next();
      const Vec2 foot = center + up.rotated(aside / radius) * radius;
      const float size = dice.between(3, 13);
      painter.fillTriangle(foot + up.perpendicular() * size, foot - up.perpendicular() * size, foot + up * (size * 0.8f), mixColors(body.color, 0, 5));
      if (mark % 4 == 0) painter.fillCircle(foot.x - up.x * 16, foot.y - up.y * 16, size * 0.5f, mixColors(body.color, 0, 7));
    }
    if (index == 0 && ship.time < 3000) {  // The launch pad
      const double offsetKm = std::remainder(ship.landedAngle - here, 2 * M_PI) * body.radius;
      if (ship.isLanded() || std::fabs(offsetKm) < 5) {
        const Vec2 pad = center + up.rotated(static_cast<float>(offsetKm) * scale / radius) * radius;
        painter.fillBox(static_cast<int>(pad.x) - 16, static_cast<int>(pad.y) - 3, 32, 5, paint::fog);
      }
    }
  }

  void drawPath(Painter& painter) const {
    if (path.size() < 2 || pathShownFor != pathFrame()) return;
    const Vec2 base = (system.position(pathShownFor, ship.time) - ship.position).near();
    Vec2 before = onScreen(base + path[0]);
    for (size_t index = 1; index < path.size(); ++index) {
      const Vec2 next = onScreen(base + path[index]);
      const int fading = static_cast<int>(26 * index / path.size());
      if (distance(before, next) < 3000) painter.line(before, next, mixColors(paint::cyan, rgb(0x0A2A38), fading), 2);
      before = next;
    }
    if (endsInImpact) painter.fillCircle(before.x, before.y, 5, paint::red);
    // The highest and the lowest point
    const Orbit orbit = ship.orbitAround(system, center());
    if (view == ViewKind::Orbit && pathShownFor == center()) {
      const Vec2 way = Vec2::fromAngle(orbit.lowestAngle);
      if (orbit.lowest > system.body(center()).radius) painter.fillCircle(onScreen(base + way * orbit.lowest).x, onScreen(base + way * orbit.lowest).y, 4, paint::amber);
      if (orbit.isClosed()) painter.fillCircle(onScreen(base - way * orbit.highest).x, onScreen(base - way * orbit.highest).y, 4, paint::green);
    }
    // Where the ship and its target come closest, and where the target will be then
    if (closest.index > 0 && closest.index < static_cast<int>(path.size()) && target != pathShownFor && view != ViewKind::Near) {
      const Vec2 own = onScreen(base + path[static_cast<size_t>(closest.index)]);
      const Vec2 other = onScreen(base + (system.position(target, ship.time + closest.after) - system.position(pathShownFor, ship.time + closest.after)).near());
      painter.drawCircle(own.x, own.y, 5, paint::pink, 2);
      painter.drawCircle(other.x, other.y, std::max(6.0f, system.body(target).radius * scale), paint::pink, 2);
    }
  }

  void drawShip(Painter& painter) const {
    const Vec2 at = onScreen({});
    const float turn = ship.angle + viewAngle, size = view == ViewKind::Near ? 13 : 9;
    const Vec2 nose = Vec2::fromAngle(turn), side = nose.perpendicular();
    // Ticks around the ship: the way it moves (green) and the way to the target (cyan)
    const Vec2 moving = isDocking() ? speedAtTarget() : flightWay();
    if (moving.length() > 0.0005f) {
      const Vec2 way = moving.rotated(viewAngle).normalized();
      painter.line(at + way * (size + 14), at + way * (size + 24), paint::green, 3);
    }
    const Vec2 goal = toTarget().rotated(viewAngle).normalized();
    if (!isDocked) painter.line(at + goal * (size + 16), at + goal * (size + 22), paint::cyan, 3);
    if (ship.throttle > 0 && ship.fuel > 0) {
      const float flame = size * (1.6f + 0.5f * std::sin(clock * 55));
      painter.fillTriangle(at - nose * size + side * (size * 0.4f), at - nose * size - side * (size * 0.4f), at - nose * (size + flame), paint::orange);
      painter.fillTriangle(at - nose * size + side * (size * 0.2f), at - nose * size - side * (size * 0.2f), at - nose * (size + flame * 0.6f), paint::yellow);
    }
    if (ship.nudge.length() > 0) painter.line(at, at - ship.nudge.rotated(viewAngle).normalized() * (size + 9), paint::white, 2);
    painter.fillTriangle(at + nose * size, at + side * (size * 0.5f), at - side * (size * 0.5f), paint::white);
    const Vec2 hull[] = {at + side * (size * 0.5f), at - nose * size + side * (size * 0.5f), at - nose * size - side * (size * 0.5f), at - side * (size * 0.5f)};
    painter.fillPolygon(hull, 4, paint::fog);
    painter.fillTriangle(at - nose * (size * 0.3f) + side * (size * 0.5f), at - nose * (size * 1.25f) + side * size, at - nose * size + side * (size * 0.4f), paint::red);
    painter.fillTriangle(at - nose * (size * 0.3f) - side * (size * 0.5f), at - nose * (size * 1.25f) - side * size, at - nose * size - side * (size * 0.4f), paint::red);
    if (ship.hasParachute) {
      painter.fillCircle(at.x, at.y - 34, 15, paint::orange);
      painter.fillBox(static_cast<int>(at.x) - 16, static_cast<int>(at.y) - 32, 32, 16, rgb(0x2A5E92));
      painter.line(at.x - 14, at.y - 32, at.x, at.y - 10, paint::white);
      painter.line(at.x + 14, at.y - 32, at.x, at.y - 10, paint::white);
    }
  }

  void drawPanel(Painter& painter) const {
    const int body = center();
    const Orbit orbit = ship.orbitAround(system, body);
    const float height = outward(body).length() - system.body(body).radius;
    const auto pill = [&painter](const Box& box, const std::string& text, uint16_t color) {
      painter.fillRounded(static_cast<int>(box.x), static_cast<int>(box.y), static_cast<int>(box.width), static_cast<int>(box.height), 14, rgb(0x141D28));
      painter.text(static_cast<int>(box.x + box.width / 2), static_cast<int>(box.y) + 8, text, fonts::caption, color, Align::Center);
    };
    drawHud(painter, shortDistance(height), isDocking() ? shortSpeed(speedAtTarget().length()) : shortSpeed(flightWay().length()), paint::white);
    pill(viewButton(), viewNames[static_cast<int>(view)], paint::fog);
    pill(targetButton(), system.body(target).name.substr(0, 9), paint::cyan);

    int line = 96;
    const auto row = [&](const std::string& text, uint16_t color) {
      painter.text(20, line, text, fonts::caption, color);
      line += 23;
    };
    if (!ship.isLanded() && !isDocked) {
      if (isNearGround()) {
        const Vec2 up = outward(body).normalized(), moving = flightWay();
        row((moving.dot(up) > 0 ? "Climb " : "Sink ") + shortSpeed(std::fabs(moving.dot(up))), moving.dot(up) < -0.009f && height < 1 ? paint::red : paint::white);
        row("Aside " + shortSpeed(std::fabs(moving.cross(up))), std::fabs(moving.cross(up)) > 0.007f && height < 1 ? paint::red : paint::white);
      }
      if (view != ViewKind::Near || height > 5) {
        if (orbit.isClosed()) row("Top " + shortDistance(orbit.highest - system.body(body).radius), paint::green);
        if (orbit.lowest > system.body(body).radius * 0.2f) row("Low " + shortDistance(orbit.lowest - system.body(body).radius), orbit.lowest < system.body(body).radius + system.body(body).airHeight ? paint::orange : paint::amber);
        if (orbit.isClosed()) row(orbit.toHighest < orbit.toLowest ? "Top in " + shortTime(orbit.toHighest) : "Low in " + shortTime(orbit.toLowest), paint::fog);
      }
      if (ship.strain > 1.5f) row(std::to_string(static_cast<int>(ship.strain)) + " g", ship.strain > 12 ? paint::red : paint::orange);
      // The target on the right side
      const float gap = toTarget().length() - (system.body(target).isStation() ? 0 : system.body(target).radius);
      painter.text(width() - 18, 96, shortDistance(gap), fonts::caption, paint::cyan, Align::Right);
      painter.text(width() - 18, 119, shortSpeed(speedAtTarget().length()), fonts::caption, paint::cyan, Align::Right);
      if (closest.distance < 1e8f && closest.after > 5 && target != body) {
        painter.text(width() - 18, 142, shortDistance(std::max(0.0f, closest.distance - (system.body(target).isStation() ? 0 : system.body(target).radius))), fonts::caption, paint::pink, Align::Right);
        painter.text(width() - 18, 165, "in " + shortTime(closest.after), fonts::caption, paint::pink, Align::Right);
      }
    }
    // What the fuel is good for
    const float full = Spacecraft::exhaust * std::log((Spacecraft::dryMass + Spacecraft::tank) / Spacecraft::dryMass);
    painter.fillRounded(394, 200, 7, 100, 3, paint::slate);
    const int level = static_cast<int>(100 * ship.speedLeft() / full);
    painter.fillRounded(394, 300 - level, 7, level, 3, level > 15 ? paint::amber : paint::red);
    painter.text(386, 278, shortSpeed(ship.speedLeft()), fonts::caption, paint::amber, Align::Right);

    if (messageLeft > 0) {
      painter.text(width() / 2, 312, message, fonts::caption, paint::yellow, Align::Center);
    } else if (plan.isPossible && !isDocked && !isDocking() && view != ViewKind::Near) {
      pill(planButton(), (plan.burn >= 0 ? "Speed up " : "Slow down ") + shortSpeed(std::fabs(plan.burn)) + " in " + shortTime(std::max(0.0f, plan.wait - leadTime())), paint::cyan);
    }
    pill(holdButton(), holdNames[static_cast<int>(hold)], hold == Hold::Free ? paint::fog : paint::green);
    pill({138, 398, 134, 48}, std::to_string(static_cast<int>(warpUntil > ship.time ? 0 : warps[warp])) + "x", warp > 0 ? paint::amber : paint::white);
    if (warpUntil > ship.time) pill({138, 398, 134, 48}, "Waiting", paint::amber);
    painter.text(158, 406, icons::chevronLeft, fonts::iconSmall, paint::fog, Align::Center);
    painter.text(252, 406, icons::chevronRight, fonts::iconSmall, paint::fog, Align::Center);
    painter.drawCircle(84, 398, 40, isDocking() ? paint::cyan : paint::steel, 3);
    const Vec2 knob = Vec2{84, 398} + stick.value() * 26;
    painter.fillCircle(knob.x, knob.y, 15, stick.isActive() ? paint::white : paint::steel);
    painter.fillCircle(326, 398, 42, ship.throttle > 0 ? paint::orange : rgb(0x4A2A1C));
    painter.drawCircle(326, 398, 42, paint::orange, 3);
    painter.text(326, 382, icons::flame, fonts::icon, ship.throttle > 0 ? paint::white : paint::orange, Align::Center);
    painter.text(width() / 2, 456, isDocked ? "Docked" : shortTime(static_cast<float>(ship.time)), fonts::caption, paint::steel, Align::Center);
  }

  static constexpr size_t pathPoints = 200;
  struct Approach {
    float distance = 1e9f, after = 0;
    int index = 0;
  };

  SpaceSystem system;
  Spacecraft ship, ghost;
  Mission mission = Mission::Launch;
  Hold hold = Hold::Free;
  ViewKind view = ViewKind::Near;
  uint32_t systemSeed = 0;
  int target = 1, warp = 0, visited = 0;
  double warpUntil = 0;
  bool isDocked = false, hasOrbited = false, endsInImpact = false;
  float turning = 0, clock = 0, messageLeft = 0, horizon = 0;
  std::string message;
  Transfer plan;
  std::vector<Vec2> path, forecast;  // Relative to the body they are shown for
  int forecastFrame = -1, pathShownFor = -1;
  Approach nearest, closest;
  VirtualStick stick{40};
  Vec2 middle{205, 205}, offset;
  float scale = 0, viewAngle = 0;
};

const GameRegistration registration({"space", "Long Way Up", icons::satellite, GameCategory::Simulation, 20, "Spaceflight by Newton's laws: launch, orbit, dock with a station and land on moons.",
                                     "Hold the flame to run the engine; sliding sideways there turns the ship, as the round pad on the left does. The button in the middle holds a direction: Forward and Backward along "
                                     "the flight, Up, towards the Target, or Match, which cancels the speed relative to it. The arrows below make time run faster. Tap the names at the top to change view and target. "
                                     "To launch, climb and lean over to the right little by little; at the top of the path, hold Forward and burn until the low point is above 70 km. The line \"Speed up ... in ...\" "
                                     "tells when and how much to burn to meet the target; tap it to wait for the moment. Within 6 km of the station the pad pushes gently sideways: dock with less than 4 m/s. Land with "
                                     "less than 9 m/s, upright. Coming home, the parachute opens by itself.",
                                     ScoreKind::Points, {}, true, true,
                                     {{"mission", "Mission", {"Launch", "Docking", "Moon landing", "Explore"}}, {"control", "Turning", {"Touch", "Touch and tilt"}}, {"system", "Explore", {"Home", "A new system"}}},
                                     [] { return std::make_unique<SpaceGame>(); }, "mission", {26, 0.6f}});

}  // namespace

}  // namespace cyborg
