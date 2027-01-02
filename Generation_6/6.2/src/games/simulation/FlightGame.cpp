#include "../framework/Game.h"
#include "flight/FlightWorld.h"

namespace cyborg {

namespace {

enum class Mission : uint8_t { Free, Approaches, AirPost };

class FlightGame : public Game {
 public:
  void start() override {
    static constexpr uint32_t seeds[] = {2, 11};
    begin(option("aircraft"), option("weather"), static_cast<Mission>(option("mission")), option("land") < 2 ? seeds[option("land")] : random().next() & 0xFFFF);
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    readControls(dt);
    Surroundings around = world.surroundings();
    around.wind.y += world.updraft(plane.position);
    const int touchdowns = plane.touchdowns;
    plane.step(controls, around, dt);
    if (plane.touchdowns > touchdowns) touchDown();
    followPlane(dt);
    sound(dt);
    if (plane.crash != CrashCause::None) return crash();
    if (!plane.isOnGround) {
      airborneFor += dt;
      flown += plane.velocity.length() * dt;
    } else if (airborneFor > 8 && plane.velocity.length() < 1.2f) {
      comeToRest();
    }
    if (plane.fuel <= 0 && plane.aircraft().hasEngine() && !hasWarnedOfFuel) {
      hasWarnedOfFuel = true;
      say("Out of fuel", 4);
    }
  }

  void draw(Painter& painter) override {
    scene.begin(camera, width(), height(), world.look());
    scene.drawHorizon(painter, rgb(world.weather().zenith), world.groundColor(), camera.position.y - world.heightAt(camera.position.x, camera.position.z));
    world.draw(scene, clock);
    scene.draw(painter);
    if (!isCockpit) {  // In front of everything, since nothing comes between the camera and the aircraft.
      scene.begin(camera, width(), height(), world.look());
      drawShadow();
      scene.mesh(aircraftMesh(type, plane.gear > 0.5f), plane.position, plane.attitude);
      drawPropeller();
      scene.draw(painter);
    } else {
      drawCockpit(painter);
    }
    drawInstruments(painter);
  }

  void onPause() override { audio().setTone(Wave::Saw, 60, 0); }

  std::string statusLine() const override {
    return std::string(plane.aircraft().name) + ", " + std::to_string(static_cast<int>(flown / 1000)) + " km flown" + (mission == Mission::AirPost ? ", " + std::to_string(delivered) + " deliveries" : "");
  }

  void save(JsonObject target) const override {
    target["seed"] = world.seed();
    target["type"] = type;
    target["weather"] = weather;
    target["mission"] = static_cast<int>(mission);
    const auto keep = [&target](const char* name, Vec3 value) { target[name].add(value.x), target[name].add(value.y), target[name].add(value.z); };
    keep("position", plane.position);
    keep("velocity", plane.velocity);
    keep("up", plane.attitude.up);
    keep("forward", plane.attitude.forward);
    target["fuel"] = plane.fuel;
    target["damage"] = plane.damage;
    target["power"] = plane.power;
    target["throttle"] = controls.throttle;
    target["flaps"] = controls.flaps;
    target["gear"] = controls.wantsGear;
    target["goal"] = goal;
    target["delivered"] = delivered;
    target["flown"] = flown;
    target["airborne"] = airborneFor;
    target["score"] = score();
  }

  bool load(JsonObjectConst saved) override {
    if (!saved["position"].is<JsonArrayConst>() || saved["position"].size() != 3) return false;
    begin(std::clamp(saved["type"] | 0, 0, static_cast<int>(aircraftTypes().size()) - 1), saved["weather"] | 0, static_cast<Mission>(std::clamp(saved["mission"] | 0, 0, 2)), saved["seed"] | 2u);
    const auto take = [&saved](const char* name) { return Vec3{saved[name][0] | 0.0f, saved[name][1] | 0.0f, saved[name][2] | 0.0f}; };
    plane.position = take("position");
    plane.velocity = take("velocity");
    plane.attitude.up = take("up");
    plane.attitude.forward = take("forward");
    if (plane.attitude.up.length() < 0.5f || plane.attitude.forward.length() < 0.5f || !std::isfinite(plane.position.length())) return false;
    plane.attitude.straighten();
    plane.fuel = std::clamp(saved["fuel"] | 0.0f, 0.0f, plane.aircraft().fuel);
    plane.damage = std::clamp(saved["damage"] | 0.0f, 0.0f, 0.95f);
    plane.power = std::clamp(saved["power"] | 0.0f, 0.0f, 1.0f);
    controls.throttle = std::clamp(saved["throttle"] | 0.0f, 0.0f, 1.0f);
    controls.flaps = std::clamp(saved["flaps"] | 0.0f, 0.0f, 1.0f);
    controls.wantsGear = saved["gear"] | true;
    plane.flaps = controls.flaps;
    plane.gear = controls.wantsGear ? 1 : 0;
    goal = std::clamp(saved["goal"] | 0, 0, static_cast<int>(world.airports().size()) - 1);
    delivered = saved["delivered"] | 0;
    flown = saved["flown"] | 0.0f;
    airborneFor = saved["airborne"] | 0.0f;
    setScore(saved["score"] | 0);
    placeCamera();
    return true;
  }

 private:
  void begin(int aircraft, int weatherIndex, Mission task, uint32_t seed) {
    type = aircraft;
    weather = weatherIndex;
    mission = task;
    world.build(seed, weather);
    plane = FlightModel(aircraftTypes()[static_cast<size_t>(type)]);
    controls = {};
    controls.hasTrimHelp = option("help") == 0;
    delivered = 0;
    flown = clock = 0;
    airborneFor = 0;
    hasWarnedOfFuel = false;
    isCockpit = false;
    goal = 0;
    if (world.airports().empty()) return finish("No airport was found in this land");
    if (mission == Mission::Approaches) {
      startApproach();
    } else {
      const Airport& home = world.airports().front();
      const Vec3 along = home.along();
      // Into the wind
      const bool isTurned = world.wind().dot(along) > 0;
      const float heading = home.heading + (isTurned ? pi : 0);
      const Vec3 way = isTurned ? -along : along;
      if (plane.aircraft().hasEngine()) {
        plane.place(home.center - way * (home.length / 2 - 45), heading, world.surroundings());
      } else {
        plane.launch(home.center + Vec3{0, 650, 0} - way * 900, heading, plane.aircraft().cruise);
        controls.wantsGear = false;
        airborneFor = 20;
      }
      goal = mission == Mission::AirPost ? pickAirport(0) : 0;
      say(mission == Mission::AirPost ? "Mail for " + world.airports()[static_cast<size_t>(goal)].name : plane.aircraft().hasEngine() ? "Full throttle to take off" : "Look for rising air under clouds", 4);
    }
    placeCamera();
  }

  // A random one whose runway is long enough for the aircraft
  int pickAirport(int except) {
    const float needed = plane.aircraft().stallSpeed(0) > 45 ? 1300 : 0;
    std::vector<int> choices;
    for (int number = 0; number < static_cast<int>(world.airports().size()); ++number) {
      if (number != except && world.airports()[static_cast<size_t>(number)].length >= needed) choices.push_back(number);
    }
    return choices.empty() ? std::max(0, except) : choices[static_cast<size_t>(random().below(static_cast<int>(choices.size())))];
  }

  void startApproach() {
    goal = pickAirport(-1);
    const Airport& field = world.airports()[static_cast<size_t>(goal)];
    const bool isTurned = world.wind().dot(field.along()) > 0;
    const Vec3 way = isTurned ? -field.along() : field.along(), side = {way.z, 0, -way.x};
    const float away = plane.aircraft().hasEngine() ? 3300 : 2300, speed = plane.aircraft().stallSpeed(0) * 1.5f;
    Vec3 at = field.center - way * (field.length / 2 + away) + side * random().between(-260, 260);
    at.y = std::max(field.center.y + away * (plane.aircraft().hasEngine() ? 0.06f : 0.075f), world.heightAt(at.x, at.z) + 90);
    plane.launch(at, field.heading + (isTurned ? pi : 0), speed);
    plane.velocity += world.wind();
    plane.fuel = plane.aircraft().fuel;
    plane.damage = 0;
    plane.power = controls.throttle = plane.aircraft().hasEngine() ? 0.4f : 0;
    controls.wantsGear = true;
    plane.gear = 1;
    airborneFor = 20;
    say("Land at " + field.name, 3);
  }

  // ---- Controls ----

  Box throttleZone() const { return {0, 40, 46, 125}; }
  Box flapsButton() const { return {211, 50, 40, 32}; }
  Box gearButton() const { return {211, 84, 40, 32}; }
  Box viewButton() const { return {211, 118, 40, 32}; }

  void readControls(float dt) {
    const GameTouch& finger = touch();
    const bool isThrottling = finger.isDown && throttleZone().contains(finger.start);
    if (isThrottling && !finger.pressed) controls.throttle = std::clamp(controls.throttle - finger.moved.y / 85, 0.0f, 1.0f);
    bool isButton = false;
    if (finger.pressedIn(flapsButton()) && plane.aircraft().hasFlaps()) controls.flaps = controls.flaps > 0.9f ? 0 : controls.flaps > 0.4f ? 1 : 0.5f, audio().play(sounds::tick);
    if (finger.pressedIn(gearButton()) && plane.aircraft().hasRetractableGear) controls.wantsGear = !controls.wantsGear, audio().play(sounds::tick);
    if (finger.pressedIn(viewButton())) isCockpit = !isCockpit, audio().play(sounds::tick);
    for (const Box& button : {flapsButton(), gearButton(), viewButton()}) isButton |= finger.isDown && button.contains(finger.start);
    const bool isFree = finger.isDown && !isThrottling && !isButton;
    if (option("control") == 0) {
      controls.roll = curved(tilt().steer());
      controls.pitch = curved(tilt().pull());
      // Sliding sideways in the middle works the rudder; it returns to the center by itself.
      const float wanted = isFree ? std::clamp((finger.position.x - finger.start.x) / 45, -1.0f, 1.0f) : 0;
      controls.rudder = approach(controls.rudder, wanted, dt * 4);
    } else {
      stick.update(finger, {46, 24, 165, 181});
      controls.roll = curved(stick.value().x);
      controls.pitch = curved(stick.value().y);
      controls.rudder = 0;
    }
  }

  // Fine near the center, full at the ends
  static float curved(float value) { return value * (0.45f + 0.55f * std::fabs(value)); }

  // ---- What happens ----

  void touchDown() {
    audio().play({Wave::Noise, 2600, 1800, 0.18f, 0.5f});
    if (plane.damage > 0.02f) say("Hard landing", 2);
  }

  void comeToRest() {
    airborneFor = 0;
    const Airport* field = world.runwayAt(plane.position.x, plane.position.z);
    if (!field) {
      if (mission == Mission::Approaches) startApproach(), placeCamera();
      return say(mission == Mission::Approaches ? "That was not the runway. Try again." : "Safe, but this is no airport", 3);
    }
    const Vec3 way = plane.position - FlightWorld::nearestCopy(field->center, plane.position), along = field->along();
    const float aside = std::fabs(way.x * along.z - way.z * along.x);
    const int points = std::clamp(static_cast<int>(100 - plane.touchdownSpeed * 18 - aside * 2 - plane.damage * 60), 10, 100);
    const int number = static_cast<int>(field - world.airports().data());
    int bonus = 0;
    if (mission == Mission::AirPost && number == goal) {
      ++delivered;
      bonus = 150 + 25 * delivered;
      goal = pickAirport(goal);
      say("Delivered! +" + std::to_string(points + bonus) + ". Next: " + world.airports()[static_cast<size_t>(goal)].name, 5);
    } else {
      say(field->name + ": landing +" + std::to_string(points), 4);
    }
    addScore(points + bonus);
    audio().play(sounds::win);
    plane.fuel = plane.aircraft().fuel;
    plane.damage = 0;
    hasWarnedOfFuel = false;
    if (mission == Mission::Approaches) {
      startApproach();
      placeCamera();
    }
  }

  void crash() {
    audio().setTone(Wave::Saw, 60, 0);
    audio().play(sounds::explosion);
    static const char* const reasons[] = {"", "The landing was too hard", "Crashed into the ground", "Came down in the water", "The aircraft was overloaded and broke"};
    finish(reasons[static_cast<int>(plane.crash)]);
  }

  void say(std::string text, float seconds) {
    message = std::move(text);
    messageLeft = seconds;
  }

  void sound(float dt) {
    (void)dt;
    const AircraftType& aircraft = plane.aircraft();
    const float rush = std::min(1.0f, plane.airspeed() / aircraft.neverExceed);
    if (aircraft.hasEngine() && plane.power > 0.01f) {
      audio().setTone(aircraft.power > 0 ? Wave::Saw : Wave::Noise, aircraft.power > 0 ? 42 + plane.power * 55 + rush * 18 : 900 + 1800 * plane.power, 0.07f + 0.13f * plane.power);
    } else {
      audio().setTone(Wave::Noise, 400 + 2600 * rush, 0.03f + 0.14f * rush);
    }
    if (plane.isNearStall() && std::fmod(clock, 0.34f) < 0.017f) audio().play({Wave::Square, 1500, 1500, 0.12f, 0.35f});
  }

  // ---- The camera ----

  void placeCamera() {
    camera.focus = static_cast<float>(width()) * 0.78f;
    camera.center = {static_cast<float>(width()) / 2, static_cast<float>(height()) * 0.5f};
    chase = plane.attitude;
    followPlane(1);
  }

  void followPlane(float dt) {
    if (isCockpit) {
      camera.attitude = plane.attitude;
      camera.position = plane.position + plane.attitude.up * (plane.aircraft().length * 0.12f);
      chase = plane.attitude;
      return;
    }
    // Looks where the aircraft flies to and leans into turns a little.
    const Vec3 way = plane.velocity.length() > 8 ? plane.velocity.normalized() * 0.5f + plane.attitude.forward * 0.5f : plane.attitude.forward;
    const float share = easing(dt, 0.16f);
    chase.forward = mix(chase.forward, way, share).normalized();
    chase.up = mix(chase.up, (plane.attitude.up * 0.55f + Vec3{0, 0.6f, 0}), share).normalized();
    if (std::fabs(chase.forward.dot(chase.up)) > 0.98f) chase.up = plane.attitude.up;
    chase.straighten();
    camera.attitude = chase;
    const float away = std::max(plane.aircraft().length, plane.aircraft().span * 0.8f) * 1.9f;
    camera.position = plane.position - chase.forward * away + chase.up * (away * 0.17f);
    camera.position.y = std::max(camera.position.y, world.heightAt(camera.position.x, camera.position.z) + 1.5f);
  }

  // ---- Drawing ----

  void drawShadow() {
    const float ground = world.heightAt(plane.position.x, plane.position.z), height = plane.position.y - ground;
    if (height > 70) return;
    const AircraftType& aircraft = plane.aircraft();
    const uint16_t color = shade(world.groundColor(), 0.45f);
    const auto below = [&](Vec3 local) {
      Vec3 at = plane.position + plane.attitude.toWorld(local);
      at.y = world.heightAt(at.x, at.z) + 0.12f;
      return at;
    };
    const float half = aircraft.span / 2, chord = aircraft.wingArea / aircraft.span / 2, length = aircraft.length / 2;
    scene.triangle(below({-half, 0, 0}), below({0, 0, chord}), below({half, 0, 0}), color, 900);
    scene.triangle(below({-half, 0, 0}), below({half, 0, 0}), below({0, 0, -chord}), color, 900);
    scene.triangle(below({-0.5f, 0, -length}), below({0, 0, length}), below({0.5f, 0, -length}), color, 900);
  }

  void drawPropeller() {
    const AircraftType& aircraft = plane.aircraft();
    if (aircraft.power <= 0) return;
    const Vec3 hub = {0, -aircraft.length * 0.011f, aircraft.length * 0.51f};
    const float size = aircraft.length * 0.13f, turn = clock * (8 + 60 * plane.power);
    for (int blade = 0; blade < 2; ++blade) {
      const Vec3 tip = {std::cos(turn + static_cast<float>(blade) * pi) * size, std::sin(turn + static_cast<float>(blade) * pi) * size, 0};
      scene.line(plane.position + plane.attitude.toWorld(hub), plane.position + plane.attitude.toWorld(hub + tip), rgb(0x2A3036), 2);
    }
  }

  void drawCockpit(Painter& painter) const {
    const auto w = static_cast<float>(width()), h = static_cast<float>(height());
    const Vec2 nose[] = {{w * 0.26f, h}, {w * 0.38f, h * 0.86f}, {w * 0.62f, h * 0.86f}, {w * 0.74f, h}};
    painter.fillPolygon(nose, 4, rgb(0x2A323A));
    painter.line(w * 0.38f, h * 0.86f, w * 0.62f, h * 0.86f, paint::steel, 2);
    painter.line(w * 0.10f, 0, w * 0.02f, h * 0.7f, rgb(0x2A323A), 5);
    painter.line(w * 0.90f, 0, w * 0.98f, h * 0.7f, rgb(0x2A323A), 5);
  }

  // Light letters with a dark edge stay readable on any ground.
  static void label(Painter& painter, int x, int y, const std::string& text, const lv_font_t* font, uint16_t color, Align align = Align::Left) {
    painter.text(x + 1, y + 1, text, font, paint::black, align);
    painter.text(x, y, text, font, color, align);
  }

  void drawInstruments(Painter& painter) const {
    const AircraftType& aircraft = plane.aircraft();
    const int middle = width() / 2;
    // Speed on the left, height on the right
    const float speed = plane.airspeed() * 3.6f, height = plane.position.y - plane.wheelsBelow();
    const uint16_t speedColor = plane.isNearStall() ? paint::red : plane.airspeed() > aircraft.neverExceed * 0.93f ? paint::orange : paint::white;
    label(painter, 24, 60, std::to_string(static_cast<int>(speed)), fonts::caption, speedColor);
    label(painter, 24, 82, "km/h", fonts::tiny, paint::fog);
    label(painter, 206, 60, std::to_string(static_cast<int>(height)), fonts::caption, paint::white, Align::Right);
    char climb[16];
    std::snprintf(climb, sizeof(climb), "%+.1f", static_cast<double>(plane.velocity.y));
    label(painter, 206, 82, climb, fonts::tiny, plane.velocity.y < -6 ? paint::orange : paint::fog, Align::Right);
    const float above = height - world.heightAt(plane.position.x, plane.position.z);
    if (above < 150 && !plane.isOnGround) label(painter, 206, 96, std::to_string(static_cast<int>(above)) + " above", fonts::tiny, paint::amber, Align::Right);

    drawCompass(painter, middle, 27);
    drawArtificialHorizon(painter, middle, 179);

    // Throttle and fuel
    painter.fillBox(8, 52, 8, 100, paint::slate);
    const int level = static_cast<int>(controls.throttle * 100), actual = static_cast<int>(plane.power * 100);
    painter.fillBox(8, 152 - actual, 8, actual, aircraft.hasEngine() ? paint::green : paint::steel);
    painter.fillBox(5, 151 - level, 14, 3, paint::white);
    if (aircraft.hasEngine()) {
      const float left = plane.fuel / aircraft.fuel;
      const int rest = static_cast<int>(left * 100);
      painter.fillBox(18, 52, 3, 100, paint::slate);
      painter.fillBox(18, 152 - rest, 3, rest, left < 0.2f ? paint::red : paint::amber);
      if (left < 0.2f) label(painter, 26, 140, "Fuel", fonts::tiny, paint::red);
    }
    if (plane.damage > 0.01f) label(painter, 26, 126, "Damage " + std::to_string(static_cast<int>(plane.damage * 100)) + "%", fonts::tiny, paint::orange);

    // Buttons
    const auto button = [&](const Box& box, const char* text, uint16_t color) {
      painter.tintBox(static_cast<int>(box.x) + 3, static_cast<int>(box.y) + 4, 34, 24, paint::black, 14);
      painter.text(static_cast<int>(box.x) + 20, static_cast<int>(box.y) + 9, text, fonts::tiny, color, Align::Center);
    };
    if (aircraft.hasFlaps()) button(flapsButton(), controls.flaps > 0.9f ? "Flap 2" : controls.flaps > 0.4f ? "Flap 1" : "Flaps", controls.flaps > 0 ? paint::amber : paint::white);
    if (aircraft.hasRetractableGear) button(gearButton(), "Gear", plane.gear > 0.95f ? paint::green : plane.gear > 0.05f ? paint::amber : paint::white);
    button(viewButton(), "View", paint::white);

    drawNavigation(painter);
    if (plane.isStalled()) label(painter, middle, 108, "STALL", fonts::caption, std::fmod(clock, 0.4f) < 0.25f ? paint::red : paint::white, Align::Center);
    if (plane.damage > 0.01f && (plane.loadFactor() > aircraft.loadLimit * 1.15f || plane.airspeed() > aircraft.neverExceed)) label(painter, middle, 124, "OVERLOAD", fonts::tiny, paint::red, Align::Center);
    if (messageLeft > 0) label(painter, middle, 46, message, fonts::tiny, paint::yellow, Align::Center);
    if (option("control") == 1) stick.draw(painter, paint::fog);
  }

  void drawCompass(Painter& painter, int x, int y) const {
    const float heading = toDegrees(plane.heading());
    for (int mark = -5; mark <= 5; ++mark) {
      const float value = std::round(heading / 10) * 10 + static_cast<float>(mark) * 10, offset = std::remainder(value - heading, 360.0f);
      if (std::fabs(offset) > 42) continue;
      const int column = x + static_cast<int>(offset * 1.3f), degree = (static_cast<int>(std::lround(value)) % 360 + 360) % 360;
      if (degree % 90 == 0) {
        label(painter, column, y - 1, std::string(1, "NESW"[degree / 90]), fonts::tiny, paint::white, Align::Center);
      } else {
        painter.fillBox(column, y + (degree % 30 ? 7 : 4), 1, degree % 30 ? 4 : 7, paint::white);
      }
    }
    painter.fillTriangle({static_cast<float>(x) - 3, static_cast<float>(y) + 18}, {static_cast<float>(x) + 4, static_cast<float>(y) + 18}, {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 13}, paint::amber);
    const Vec3 way = target() - plane.position;
    const float offset = std::clamp(toDegrees(wrapAngle(std::atan2(way.x, way.z) - plane.heading())), -46.0f, 46.0f);
    painter.fillBox(x + static_cast<int>(offset * 1.3f) - 1, y + 12, 3, 4, paint::cyan);
  }

  void drawArtificialHorizon(Painter& painter, int x, int y) const {
    constexpr int radius = 20;
    const float bank = plane.attitude.bank(), pitch = plane.attitude.pitch();
    const float c = std::cos(bank), s = std::sin(bank), shift = std::clamp(toDegrees(pitch) * 0.62f, -20.0f, 20.0f);
    for (int dy = -radius; dy <= radius; ++dy) {
      const int half = static_cast<int>(std::sqrt(static_cast<float>(radius * radius - dy * dy)));
      for (int dx = -half; dx <= half; ++dx) {
        const float up = -static_cast<float>(dy) * c - static_cast<float>(dx) * s + shift;  // Above the horizon in the aircraft's picture
        painter.dot(x + dx, y + dy, std::fabs(up) < 0.8f ? paint::white : up > 0 ? rgb(0x3B8FD8) : rgb(0x8A5A34));
      }
    }
    painter.drawCircle(static_cast<float>(x), static_cast<float>(y), radius + 1, paint::black, 2);
    painter.fillBox(x - 13, y, 8, 2, paint::yellow);
    painter.fillBox(x + 6, y, 8, 2, paint::yellow);
    painter.fillBox(x - 1, y, 3, 2, paint::yellow);
    const Vec2 pointer = Vec2{0, -static_cast<float>(radius) - 3}.rotated(-bank);
    painter.fillCircle(static_cast<float>(x) + pointer.x, static_cast<float>(y) + pointer.y, 2, paint::white);
  }

  Vec3 target() const {
    const int number = mission == Mission::Free ? world.nearestAirport(plane.position) : goal;
    return FlightWorld::nearestCopy(world.airports()[static_cast<size_t>(std::max(0, number))].center, plane.position);
  }

  // The name and the distance of the airport ahead; close to it, how far off the ideal approach the aircraft is.
  void drawNavigation(Painter& painter) const {
    const int number = mission == Mission::Free ? world.nearestAirport(plane.position) : goal;
    if (number < 0) return;
    const Airport& field = world.airports()[static_cast<size_t>(number)];
    const Vec3 way = target() - plane.position;
    const float away = std::hypot(way.x, way.z);
    char text[32];
    std::snprintf(text, sizeof(text), "%.1f km", static_cast<double>(away / 1000));
    // A mark above the airport shows where to look for it.
    Vec2 mark;
    if (away > 500 && camera.project(target() + Vec3{0, away * 0.02f + 12, 0}, mark) && std::hypot(mark.x - camera.center.x, mark.y - camera.center.y) < 95) {
      painter.fillTriangle(mark + Vec2{-4, -7}, mark + Vec2{4, -7}, mark, paint::cyan);
    }
    label(painter, 184, 158, field.name, fonts::tiny, paint::cyan, Align::Center);
    label(painter, 184, 172, text, fonts::tiny, paint::cyan, Align::Center);
    if (away > 7000 || plane.isOnGround) return;
    const Vec3 along = way.dot(field.along()) > 0 ? field.along() : -field.along(), threshold = target() - along * (field.length / 2 - 150);
    const Vec3 rest = threshold - plane.position;
    const float ahead = rest.dot(along);
    if (ahead < 150 || std::fabs(wrapAngle(std::atan2(along.x, along.z) - plane.heading())) > 0.9f) return;
    const float aside = std::clamp(-(rest.x * along.z - rest.z * along.x) / ahead / 0.09f, -1.0f, 1.0f), high = std::clamp((-rest.y / ahead - 0.0585f) / 0.03f, -1.0f, 1.0f);
    // Crossed needles: steer towards them.
    painter.fillBox(75, 176, 41, 1, paint::fog);
    painter.fillBox(75, 176, 1, 1, paint::fog);
    painter.fillBox(94 - static_cast<int>(aside * 18), 171, 3, 11, std::fabs(aside) < 0.3f ? paint::green : paint::amber);
    painter.fillBox(66, 156, 1, 41, paint::fog);
    painter.fillBox(61, 175 + static_cast<int>(high * 18), 11, 3, std::fabs(high) < 0.3f ? paint::green : paint::amber);
  }

  FlightWorld world;
  FlightModel plane;
  FlightControls controls;
  Scene3D scene;
  Camera camera;
  Rotation chase;
  VirtualStick stick{40};
  Mission mission = Mission::Free;
  int type = 0, weather = 0, goal = 0, delivered = 0;
  float clock = 0, flown = 0, airborneFor = 0, messageLeft = 0;
  bool isCockpit = false, hasWarnedOfFuel = false;
  std::string message;
};

const GameRegistration registration({"flight", "Open Skies", icons::plane, GameCategory::Simulation, 10, "A flight simulator with real aerodynamics, five aircraft, six airports and changing weather.",
                                     "Hold the watch sideways and tilt it to fly: lower the right side to bank right, raise the top edge to climb. Slide up and down at the left edge for the throttle and sideways in the "
                                     "middle for the rudder. To take off, give full throttle and pull gently at about 110 km/h (jet: 230). Never get too slow: when the warning sounds, lower the nose. To land, come in "
                                     "with flaps along the runway's line: two white and two red lights mean the right slope. Close the throttle over the runway; at idle, the wheels brake. The two needles show the ideal "
                                     "path. Touch control replaces tilting in the settings.",
                                     ScoreKind::Points, {true, 2}, true, true,
                                     {{"mission", "Mission", {"Free flight", "Landings", "Air post"}},
                                      {"aircraft", "Aircraft", {"Skylark", "Heron", "Sparrow", "Peregrine jet", "Albatross glider"}},
                                      {"weather", "Weather", {"Fair", "Windy", "Stormy", "Haze", "Evening"}},
                                      {"control", "Control", {"Tilt", "Touch"}},
                                      {"help", "Trim help", {"On", "Off"}},
                                      {"land", "Landscape", {"Green isles", "High country", "New each time"}}},
                                     [] { return std::make_unique<FlightGame>(); }, "mission", {28, 0}});

}  // namespace

}  // namespace cyborg
