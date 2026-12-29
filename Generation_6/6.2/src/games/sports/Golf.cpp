#include "../framework/Game.h"

namespace cyborg {

namespace {

constexpr int holesPerRound = 9;
constexpr float gravity = 9.81f;

struct Club {
  const char* name;
  float speed, loft;  // m/s at full power, degrees
};
constexpr Club clubs[] = {{"Driver", 66, 13}, {"Wood", 57, 17}, {"Iron 4", 49, 23}, {"Iron 7", 42, 32}, {"Wedge", 36, 46}, {"Lob", 26, 58}, {"Putter", 13, 0}};
constexpr int clubCount = 7, putter = 6;

enum class Ground : uint8_t { Rough, Fairway, Green, Sand, Water, Out };

struct Blob {
  Vec2 center;
  float width, length, turn;
  bool contains(Vec2 at) const {
    const Vec2 local = (at - center).rotated(-turn);
    return local.x * local.x / (width * width) + local.y * local.y / (length * length) < 1;
  }
};

// One hole, in metres. The tee is at the origin and the way leads up the screen, towards negative y.
struct Hole {
  int par = 4;
  std::vector<Vec2> way;    // The middle of the fairway
  Vec2 pin;
  float greenRadius = 12, fairwayHalf = 15;
  std::vector<Blob> sand, water;
  std::vector<Vec3> trees;  // z is the radius
  uint32_t seed = 0;

  float awayFromWay(Vec2 at) const {
    float nearest = 1e9f;
    for (size_t index = 1; index < way.size(); ++index) nearest = std::min(nearest, distance(at, nearestOnSegment(at, way[index - 1], way[index])));
    return nearest;
  }
  Ground groundAt(Vec2 at) const {
    if (distance(at, pin) < greenRadius) return Ground::Green;
    for (const Blob& blob : sand) {
      if (blob.contains(at)) return Ground::Sand;
    }
    for (const Blob& blob : water) {
      if (blob.contains(at)) return Ground::Water;
    }
    const float away = awayFromWay(at);
    if (away < fairwayHalf && at.y < -35) return Ground::Fairway;
    if (at.length() < 5) return Ground::Fairway;  // The tee
    return away > 75 ? Ground::Out : Ground::Rough;
  }
  // The ground is gently waved; on the green this is what makes putts curve.
  float height(Vec2 at) const {
    const auto shift = static_cast<float>(seed % 100);
    return 0.42f * std::sin(at.x * 0.11f + shift) * std::cos(at.y * 0.09f + shift * 0.7f) + 0.8f * std::sin(at.y * 0.021f + shift * 1.7f);
  }
  Vec2 slope(Vec2 at) const {
    constexpr float step = 0.4f;
    return {(height(at + Vec2{step, 0}) - height(at - Vec2{step, 0})) / (2 * step), (height(at + Vec2{0, step}) - height(at - Vec2{0, step})) / (2 * step)};
  }

  static Hole make(uint32_t seed, int course);
};

Hole Hole::make(uint32_t seed, int course) {
  GameRandom dice(seed);
  Hole hole;
  hole.seed = dice.next();
  const float kind = dice.unit();
  hole.par = kind < 0.28f ? 3 : kind < 0.78f ? 4 : 5;
  const float length = hole.par == 3 ? dice.between(110, 175) : hole.par == 4 ? dice.between(265, 370) : dice.between(410, 480);
  // A bend or two to one side
  hole.way.push_back({0, 0});
  const int pieces = hole.par == 3 ? 1 : hole.par - 1;
  float turn = -pi / 2 + dice.between(-0.12f, 0.12f);
  for (int piece = 0; piece < pieces; ++piece) {
    hole.way.push_back(hole.way.back() + Vec2::fromAngle(turn, length / static_cast<float>(pieces)));
    turn = std::clamp(turn + dice.between(-0.55f, 0.55f), -pi / 2 - 0.75f, -pi / 2 + 0.75f);
  }
  hole.pin = hole.way.back();
  hole.greenRadius = dice.between(10, 14.5f);
  hole.fairwayHalf = course == 1 ? dice.between(12, 16) : dice.between(15, 20);
  const auto beside = [&](float share, float aside) {
    const float along = share * static_cast<float>(pieces);
    const size_t piece = std::min(static_cast<size_t>(along), hole.way.size() - 2);
    const Vec2 from = hole.way[piece], to = hole.way[piece + 1];
    return mix(from, to, along - static_cast<float>(piece)) + (to - from).normalized().perpendicular() * aside;
  };
  const int bunkers = dice.whole(1, 2) + (course == 2 ? 2 : 0);
  for (int number = 0; number < bunkers; ++number) {
    const float around = dice.between(-pi, pi);
    hole.sand.push_back({hole.pin + Vec2::fromAngle(around, hole.greenRadius + dice.between(5, 8)), dice.between(4, 6), dice.between(5, 9), around});
  }
  if (hole.par > 3) hole.sand.push_back({beside(dice.between(0.5f, 0.65f), (dice.chance(0.5f) ? 1.0f : -1.0f) * hole.fairwayHalf), dice.between(5, 7), dice.between(8, 12), dice.between(-pi, pi)});
  if (dice.chance(course == 0 ? 0.75f : 0.35f)) {
    const bool isAcross = hole.par == 3 || dice.chance(0.3f);
    const float side = dice.chance(0.5f) ? 1.0f : -1.0f;
    if (isAcross) {
      hole.water.push_back({beside(hole.par == 3 ? 0.5f : 0.72f, 0), dice.between(26, 36), dice.between(9, 14), 0});
    } else {
      hole.water.push_back({beside(dice.between(0.35f, 0.7f), side * (hole.fairwayHalf + 20)), dice.between(12, 17), dice.between(30, 48), dice.between(-0.3f, 0.3f)});
    }
  }
  const int trees = course == 1 ? 46 : course == 2 ? 10 : 28;
  for (int tries = 0; tries < 300 && static_cast<int>(hole.trees.size()) < trees; ++tries) {
    const Vec2 at = beside(dice.between(0.02f, 1.02f), (dice.chance(0.5f) ? 1.0f : -1.0f) * dice.between(hole.fairwayHalf + 7, 62));
    const float radius = dice.between(3.5f, 6);
    const bool isFree = hole.awayFromWay(at) > hole.fairwayHalf + radius && distance(at, hole.pin) > hole.greenRadius + radius + 4 && at.length() > 14 && hole.groundAt(at) == Ground::Rough;
    if (isFree) hole.trees.push_back({at.x, at.y, radius});
  }
  return hole;
}

struct Ball {
  Vec3 at, speed;  // z is the height above the ground.
  bool isMoving = false;
};

class GolfGame : public Game {
 public:
  void start() override {
    number = 0;
    total = 0;
    card.clear();
    openHole();
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    if (isHoled) {
      if (!touch().tapped || holedFor > clock - 0.6f) return;
      if (++number >= holesPerRound) {
        setScore(total);
        int par = 0;
        for (int hole = 0; hole < holesPerRound; ++hole) par += Hole::make(seedOf(hole), course).par;
        const int over = total - par;
        return finish(over == 0 ? "Round completed in par" : std::to_string(std::abs(over)) + (over > 0 ? " over par" : " under par"));
      }
      return openHole();
    }
    if (ball.isMoving) {
      constexpr int pieces = 4;
      for (int piece = 0; piece < pieces && ball.isMoving; ++piece) roll(dt / pieces);
      if (!ball.isMoving && !isHoled) settle();
    } else {
      aim();
    }
    placeCamera(dt);
  }

  void draw(Painter& painter) override {
    drawHole(painter);
    drawAim(painter);
    drawBall(painter);
    drawPanel(painter);
  }

  std::string statusLine() const override { return "Hole " + std::to_string(number + 1) + " of 9, " + std::to_string(total) + " strokes"; }

  void save(JsonObject state) const override {
    state["course"] = course;
    state["hole"] = isHoled ? number + 1 : number;
    state["total"] = total;
    state["strokes"] = isHoled ? 0 : strokes;
    const Vec2 at = ball.isMoving ? lie : Vec2{ball.at.x, ball.at.y};
    if (!isHoled) state["ball"].add(at.x), state["ball"].add(at.y);
  }

  bool load(JsonObjectConst state) override {
    const int hole = state["hole"] | -1;
    if (hole < 0 || hole >= holesPerRound) return false;
    number = hole;
    total = std::clamp(state["total"] | 0, 0, 999);
    openHole();
    strokes = std::clamp(state["strokes"] | 0, 0, 99);
    if (state["ball"].size() == 2) {
      const Vec2 at = {std::clamp(state["ball"][0] | 0.0f, -600.0f, 600.0f), std::clamp(state["ball"][1] | 0.0f, -700.0f, 100.0f)};
      const Ground ground = this->hole.groundAt(at);
      if (ground != Ground::Out && ground != Ground::Water) ball.at = {at.x, at.y, 0};
    }
    lie = {ball.at.x, ball.at.y};
    chooseClub();
    placeCamera(1);
    return true;
  }

 private:
  uint32_t seedOf(int hole) const { return static_cast<uint32_t>(course * 100 + hole + 1) * 7919u + 17; }

  void openHole() {
    course = option("course");
    hole = Hole::make(seedOf(number), course);
    ball = {};
    lie = {};
    strokes = 0;
    isHoled = isAiming = false;
    const float strength = random().between(0, option("wind") == 0 ? 0 : option("wind") == 1 ? 5 : 9);
    wind = Vec2::fromAngle(random().between(-pi, pi), strength);
    chooseClub();
    placeCamera(1);
    say("Hole " + std::to_string(number + 1) + ", par " + std::to_string(hole.par), 2.5f);
  }

  Vec2 flat() const { return {ball.at.x, ball.at.y}; }

  // The weakest club that still reaches the pin
  void chooseClub() {
    const float away = distance(flat(), hole.pin);
    const Ground ground = hole.groundAt(flat());
    if (ground == Ground::Green || (away < hole.greenRadius + 4 && ground == Ground::Fairway)) {
      club = putter;
      return;
    }
    club = 5;
    while (club > (ground == Ground::Fairway && strokes == 0 ? 0 : 1) && reachOf(club) * lieFactor(ground) < away) --club;
    if (ground == Ground::Sand) club = std::max(club, 3);
  }

  static float lieFactor(Ground ground) { return ground == Ground::Sand ? 0.62f : ground == Ground::Rough ? 0.84f : 1; }

  // How far a full shot flies without wind; worked out once.
  static float reachOf(int club) {
    static std::array<float, clubCount> known{};
    float& reach = known[static_cast<size_t>(club)];
    if (reach > 0 || club == putter) return reach;
    Ball test;
    launch(test, {1, 0}, club, 1);
    while (test.speed.z > 0 || test.at.z > 0) fly(test, {}, 0.01f);
    return reach = test.at.x;
  }

  static void launch(Ball& ball, Vec2 way, int club, float power) {
    const float loft = toRadians(clubs[club].loft), speed = clubs[club].speed * power;
    ball.speed = {way.x * std::cos(loft) * speed, way.y * std::cos(loft) * speed, std::sin(loft) * speed};
    ball.isMoving = true;
  }

  // Air resistance and a little lift from the backspin
  static void fly(Ball& ball, Vec2 wind, float dt) {
    const Vec3 through = ball.speed - Vec3{wind.x, wind.y, 0};
    const float speed = through.length();
    Vec3 force = through * (-0.0042f * speed);
    force.z += 0.0022f * speed * std::hypot(through.x, through.y) - gravity;
    ball.speed += force * dt;
    ball.at += ball.speed * dt;
  }

  // ---- The swing ----

  void aim() {
    const GameTouch& finger = touch();
    if (finger.tapped && Box{26, 420, 130, 60}.contains(finger.start)) {
      do {
        club = (club + 1) % clubCount;
      } while (club == 0 && strokes > 0);  // The driver is for the tee only.
      audio().play(sounds::tick);
      return;
    }
    if (finger.isDown && distance(finger.position, finger.start) > 14) {
      isAiming = true;
      const Vec2 pull = finger.start - finger.position;
      power = std::min(1.0f, (pull.length() - 14) / 150);
      way = pull.normalized();
      return;
    }
    if (finger.isDown || !isAiming) {
      if (finger.isDown) isAiming = false;
      return;
    }
    isAiming = false;
    if (power < 0.03f) return;
    swing();
  }

  // The hands are never quite still: the aim sways, more so with long clubs and from a bad lie.
  float sway() const {
    const Ground ground = hole.groundAt(flat());
    const float wide = (club == putter ? 0.011f : 0.030f + 0.004f * static_cast<float>(3 - std::min(3, club))) * (ground == Ground::Rough ? 1.5f : ground == Ground::Sand ? 1.8f : 1) * (0.35f + 0.65f * power);
    return wide * std::sin(clock * 2.7f) * (0.8f + 0.2f * std::sin(clock * 1.3f));
  }

  void swing() {
    ++strokes;
    lie = flat();
    const Ground ground = hole.groundAt(flat());
    launch(ball, way.rotated(sway() - turn), club,  // The picture is turned so that the pin is at the top.
           power * (club == putter ? 1 : lieFactor(ground)));
    ball.at.z = 0.02f;
    hasLanded = false;
    audio().play(club == putter ? Sound{Wave::Triangle, 900, 600, 0.05f, 0.4f} : Sound{Wave::Noise, 3800, 900, 0.09f, 0.6f});
  }

  void roll(float dt) {
    if (ball.at.z > 0.01f || ball.speed.z > 0.3f) {
      fly(ball, wind, dt);
      for (const Vec3& tree : hole.trees) {
        if (ball.at.z > tree.z * 2.2f || distance(flat(), {tree.x, tree.y}) > tree.z * 0.75f) continue;
        if (ball.speed.length() < 4) continue;
        audio().play(sounds::hit);
        ball.speed = {-ball.speed.x * 0.15f + random().between(-2, 2), -ball.speed.y * 0.15f + random().between(-2, 2), std::min(0.0f, ball.speed.z * 0.2f)};
      }
      if (ball.at.z > 0) return;
      // Touching the ground
      ball.at.z = 0;
      const Ground ground = hole.groundAt(flat());
      if (ground == Ground::Water || ground == Ground::Out) return penalty(ground);
      static constexpr float bounce[] = {0.22f, 0.36f, 0.27f, 0.02f}, keeps[] = {0.45f, 0.66f, 0.55f, 0.15f};
      const auto kind = static_cast<size_t>(ground);
      const float down = -ball.speed.z;
      ball.speed = {ball.speed.x * keeps[kind], ball.speed.y * keeps[kind], down * bounce[kind]};
      if (!hasLanded) audio().play({Wave::Noise, 900, 300, 0.06f, std::min(0.4f, down * 0.02f)});
      hasLanded = true;
      if (ball.speed.z < 1) ball.speed.z = 0;
      return;
    }
    const Ground ground = hole.groundAt(flat());
    if (ground == Ground::Water || ground == Ground::Out) return penalty(ground);
    ball.at.z = 0;
    ball.speed.z = 0;
    Vec2 speed = {ball.speed.x, ball.speed.y};
    static constexpr float resistance[] = {5.5f, 2.3f, 0.75f, 11};
    const float brake = resistance[static_cast<size_t>(ground)];
    const Vec2 pull = hole.slope(flat()) * -gravity * 0.72f;
    // It falls in when it is not too fast; a fast one that only touches the edge is turned aside.
    const Vec2 toPin = hole.pin - flat();
    if (toPin.length() < 0.16f && speed.length() < 3.4f) return drop();
    speed += pull * dt;
    const float now = speed.length();
    if (now <= brake * dt || (now < 0.12f && pull.length() < brake)) {
      ball.speed = {};
      ball.isMoving = false;
      return;
    }
    speed = speed * ((now - brake * dt) / now);
    ball.speed = {speed.x, speed.y, 0};
    ball.at += ball.speed * dt;
  }

  void drop() {
    ball.isMoving = false;
    isHoled = true;
    holedFor = clock;
    ball.at = {hole.pin.x, hole.pin.y, 0};
    total += strokes;
    setScore(total);
    card.push_back(strokes);
    const int over = strokes - hole.par;
    static const char* const names[] = {"Albatross!", "Eagle!", "Birdie!", "Par", "Bogey", "Double bogey"};
    verdictText = strokes == 1 ? "Hole in one!" : over <= -3 ? names[0] : over <= 2 ? names[over + 3] : std::to_string(over) + " over par";
    audio().play({Wave::Triangle, 300, 200, 0.12f, 0.6f});
    if (over <= 0) audio().play(sounds::win);
  }

  void penalty(Ground ground) {
    ++strokes;
    ball.isMoving = false;
    ball.speed = {};
    ball.at = {lie.x, lie.y, 0};
    say(ground == Ground::Water ? "In the water: one penalty stroke" : "Out of bounds: one penalty stroke", 3);
    audio().play(ground == Ground::Water ? Sound{Wave::Noise, 900, 200, 0.4f, 0.5f} : sounds::hurt);
    chooseClub();
  }

  void settle() {
    lie = flat();
    if (strokes >= 12) {  // Picked up, so that no hole lasts forever.
      strokes = 12;
      drop();
      verdictText = "Picked up after 12";
      return;
    }
    chooseClub();
  }

  void say(std::string text, float seconds) {
    message = std::move(text);
    messageLeft = seconds;
  }

  // ---- The view ----

  void placeCamera(float dt) {
    const float away = std::max(distance(flat(), hole.pin), isAiming && club != putter ? 0.0f : 3.5f);
    const float wanted = std::clamp(250 / (away + 6), 0.78f, 26.0f);
    const Vec2 middle = mix(flat(), hole.pin, 0.5f);
    const float share = dt >= 1 ? 1 : easing(dt, ball.isMoving ? 0.35f : 0.22f);
    scale = dt >= 1 ? wanted : std::exp(mix(std::log(scale), std::log(wanted), share));
    camera = mix(camera, middle, share);
    // The pin is always at the top.
    const Vec2 toPin = hole.pin - (ball.isMoving ? lie : flat());
    if (!ball.isMoving && toPin.length() > 0.3f) {
      const float goal = -pi / 2 - toPin.angle();
      turn = dt >= 1 ? goal : wrapAngle(turn + wrapAngle(goal - turn) * share);
    }
  }
  Vec2 onScreen(Vec2 at) const { return Vec2{static_cast<float>(width()) / 2, 236} + (at - camera).rotated(turn) * scale; }

  // ---- Drawing ----

  void drawBlob(Painter& painter, const Blob& blob, float grow, uint16_t color) const {
    Vec2 corners[18];
    for (int index = 0; index < 18; ++index) {
      const float angle = static_cast<float>(index) * 2 * pi / 18;
      corners[index] = onScreen(blob.center + Vec2{std::cos(angle) * (blob.width + grow), std::sin(angle) * (blob.length + grow)}.rotated(blob.turn));
    }
    painter.fillPolygon(corners, 18, color);
  }

  void drawHole(Painter& painter) const {
    static constexpr uint32_t roughs[] = {0x2F6B38, 0x2A5F3C, 0xA9935A}, fairways[] = {0x5AA64B, 0x4F9A54, 0x8FA857};
    painter.clear(rgb(roughs[course]));
    // Out of bounds is darker: everything far from the way.
    const uint16_t light = mixColors(rgb(roughs[course]), paint::white, 2);
    for (int index = 0; index < 60; ++index) {
      GameRandom dice(hole.seed + static_cast<uint32_t>(index) * 31);
      const Vec2 at = onScreen({dice.between(-150, 150), dice.between(-520, 40)});
      painter.fillCircle(at.x, at.y, dice.between(3, 7) * std::min(3.0f, scale), light);
    }
    const uint16_t fairway = rgb(fairways[course]), stripe = mixColors(fairway, paint::white, 3);
    for (size_t index = 1; index < hole.way.size(); ++index) {
      const Vec2 from = hole.way[index - 1], to = hole.way[index], along = (to - from).normalized(), side = along.perpendicular() * hole.fairwayHalf;
      const float length = distance(from, to);
      for (float at = index == 1 ? 35.0f : 0.0f; at < length; at += 12) {
        const Vec2 a = from + along * at, b = from + along * std::min(length, at + 12.5f);
        const Vec2 corners[] = {onScreen(a - side), onScreen(b - side), onScreen(b + side), onScreen(a + side)};
        painter.fillPolygon(corners, 4, static_cast<int>(at / 12) % 2 ? fairway : stripe);
      }
      const Vec2 joint = onScreen(to);
      if (index + 1 < hole.way.size()) painter.fillCircle(joint.x, joint.y, hole.fairwayHalf * scale, fairway);
    }
    for (const Blob& blob : hole.water) drawBlob(painter, blob, 1.5f, rgb(0x7FA9B8)), drawBlob(painter, blob, 0, rgb(0x2A77B5));
    for (const Blob& blob : hole.sand) drawBlob(painter, blob, 0.7f, rgb(0xC2A567)), drawBlob(painter, blob, 0, rgb(0xEBD9A3));
    const Vec2 green = onScreen(hole.pin), tee = onScreen({});
    painter.fillCircle(green.x, green.y, (hole.greenRadius + 2) * scale, mixColors(rgb(0x8FD06A), 0, 5));
    painter.fillCircle(green.x, green.y, hole.greenRadius * scale, rgb(0x8FD06A));
    painter.fillCircle(tee.x, tee.y, 4 * scale, rgb(0x7DC460));
    if (scale > 7) {  // Arrows show which way the green falls.
      for (float y = -hole.greenRadius; y <= hole.greenRadius; y += 2.5f) {
        for (float x = -hole.greenRadius; x <= hole.greenRadius; x += 2.5f) {
          const Vec2 at = hole.pin + Vec2{x, y};
          if (Vec2{x, y}.length() > hole.greenRadius - 1) continue;
          const Vec2 fall = -hole.slope(at);
          const Vec2 from = onScreen(at), to = onScreen(at + fall * 16);
          painter.line(from, to, rgb(0x5FA84A), 2);
          painter.fillCircle(to.x, to.y, 2.4f, rgb(0x5FA84A));
        }
      }
    }
    const float cup = std::max(3.0f, 0.13f * scale);
    painter.fillCircle(green.x, green.y, cup, rgb(0x14301A));
    const float pole = std::clamp(3.2f * scale, 20.0f, 52.0f);
    painter.line(green.x, green.y, green.x, green.y - pole, paint::white, 2);
    painter.fillTriangle({green.x, green.y - pole}, {green.x + pole * 0.5f, green.y - pole * 0.82f}, {green.x, green.y - pole * 0.64f}, paint::red);
    for (const Vec3& tree : hole.trees) {
      const Vec2 at = onScreen({tree.x, tree.y});
      const float radius = tree.z * scale;
      if (at.x < -radius || at.y < -radius || at.x > static_cast<float>(width()) + radius || at.y > static_cast<float>(height()) + radius) continue;
      painter.fillCircle(at.x + radius * 0.25f, at.y + radius * 0.3f, radius, mixColors(rgb(roughs[course]), 0, 11));
      painter.fillCircle(at.x, at.y, radius, course == 2 ? rgb(0x6B7A3A) : rgb(0x1E5530));
      painter.fillCircle(at.x - radius * 0.2f, at.y - radius * 0.2f, radius * 0.65f, course == 2 ? rgb(0x83924A) : rgb(0x2F7341));
    }
  }

  void drawAim(Painter& painter) const {
    if (!isAiming || ball.isMoving || isHoled) return;
    const Vec2 from = onScreen(flat()), aimed = way.rotated(sway());
    const float reach = (club == putter ? rollOf(power) : reachOf(club) * lieFactor(hole.groundAt(flat())) * flightShare(power)) * scale;
    for (float at = 14; at < reach; at += 12) painter.fillCircle(from.x + aimed.x * at, from.y + aimed.y * at, 2, paint::white);
    const Vec2 end = from + aimed * reach;
    painter.drawCircle(end.x, end.y, 7, paint::yellow, 2);
    painter.fillRounded(384, 170, 9, 150, 4, paint::slate);
    const int level = static_cast<int>(150 * power);
    painter.fillRounded(384, 320 - level, 9, std::max(9, level), 4, power > 0.95f ? paint::red : paint::green);
  }
  // Range grows a little slower than with the square of the speed, because of the air.
  static float flightShare(float power) { return std::pow(power, 1.72f); }
  // On a level green
  static float rollOf(float power) { return clubs[putter].speed * power * clubs[putter].speed * power / (2 * 0.75f); }

  void drawBall(Painter& painter) const {
    if (isHoled) return;
    const Vec2 at = onScreen(flat());
    const float size = std::clamp(0.05f * scale * 3, 4.0f, 7.0f) + std::min(6.0f, ball.at.z * 0.14f);
    painter.fillCircle(at.x + 2 + ball.at.z * scale * 0.12f, at.y + 3 + ball.at.z * scale * 0.12f, size, rgb(0x1C3A22));
    const Vec2 raised = at - Vec2{0, std::min(120.0f, ball.at.z * scale * 0.5f)};
    painter.fillCircle(raised.x, raised.y, size, paint::white);
    painter.fillCircle(raised.x - size * 0.25f, raised.y - size * 0.25f, size * 0.4f, rgb(0xFFFFFF));
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, "Hole " + std::to_string(number + 1) + "  Par " + std::to_string(hole.par), std::to_string(strokes) + " / " + std::to_string(total + (isHoled ? 0 : strokes)), paint::white);
    const float away = distance(flat(), hole.pin);
    char text[24];
    std::snprintf(text, sizeof(text), away < 20 ? "%.1f m" : "%.0f m", static_cast<double>(away));
    painter.text(width() - 40, 430, text, fonts::body, paint::white, Align::Right);
    painter.fillRounded(28, 424, 126, 46, 16, rgb(0x14251A));
    painter.text(91, 432, clubs[club].name, fonts::body, paint::amber, Align::Center);
    // Wind: where it blows to and how strong
    if (wind.length() > 0.3f) {
      const Vec2 center = {205, 446}, along = wind.normalized().rotated(turn), side = along.perpendicular();
      painter.fillCircle(center.x, center.y, 23, rgb(0x14251A));
      painter.fillTriangle(center + along * 15, center - along * 11 + side * 8, center - along * 11 - side * 8, paint::cyan);
      std::snprintf(text, sizeof(text), "%.0f", static_cast<double>(wind.length()));
      painter.text(240, 434, text, fonts::caption, paint::cyan);
    }
    if (messageLeft > 0) painter.text(width() / 2, 392, message, fonts::caption, paint::yellow, Align::Center);
    if (!isHoled) return;
    painter.fillRounded(65, 170, 280, 140, 24, rgb(0x14251A));
    painter.text(width() / 2, 186, verdictText, fonts::title, paint::yellow, Align::Center);
    painter.text(width() / 2, 232, std::to_string(strokes) + (strokes == 1 ? " stroke" : " strokes") + ", " + std::to_string(total) + " in all", fonts::caption, paint::white, Align::Center);
    painter.text(width() / 2, 268, number + 1 < holesPerRound ? "Tap for the next hole" : "Tap to finish", fonts::caption, paint::fog, Align::Center);
  }

  Hole hole;
  Ball ball;
  Vec2 lie, wind, way{0, -1}, camera;
  int course = 0, number = 0, strokes = 0, total = 0, club = 0;
  float power = 0, clock = 0, scale = 1, turn = 0, holedFor = 0, messageLeft = 0;
  bool isAiming = false, isHoled = false, hasLanded = false;
  std::vector<int> card;
  std::string message, verdictText;
};

const GameRegistration registration({"golf", "Fairways", icons::golf, GameCategory::Sports, 10, "Nine holes on three courses, with wind, bunkers, water and sloping greens.",
                                     "Drag back from anywhere like a slingshot: the ball flies the opposite way, and the further you pull, the harder it is hit. The dots show how far it would go without wind and slopes. "
                                     "The aim sways a little, so let go at the right moment. Tap the club to change it. On the green, the small arrows show which way it falls. Water and out of bounds cost a stroke.",
                                     ScoreKind::Strokes, {}, false, true, {{"course", "Course", {"Lakeside", "Pine Hills", "The Dunes"}}, {"wind", "Wind", {"None", "Some", "Strong"}, 1}}, [] { return std::make_unique<GolfGame>(); }, "course"});

}  // namespace

}  // namespace cyborg
