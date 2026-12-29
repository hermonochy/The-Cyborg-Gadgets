#include "../../graphics/Scene3D.h"
#include "../framework/Game.h"
#include "sailing/SailModel.h"

namespace cyborg {

namespace {

constexpr float markReach = 13;

class SailingGame : public Game {
 public:
  void start() override {
    course = option("course");
    static constexpr float speeds[] = {4, 6.5f, 9.5f}, gusts[] = {0.22f, 0.28f, 0.3f};
    wind.speed = speeds[option("wind")];
    wind.gusts = gusts[option("wind")];
    wind.from = random().between(-pi, pi);
    wind.seed = random().next() & 0xFFFF;
    layCourse();
    fleet.clear();
    const Vec2 up = fromHeading(wind.from), side = {up.y, -up.x};
    const int count = course == 0 ? 1 : 1 + (option("rivals") == 0 ? 0 : 3);
    for (int number = 0; number < count; ++number) {
      Entry entry;
      const float lane = (static_cast<float>(number) - static_cast<float>(count - 1) / 2) * 17;
      entry.boat.place(side * lane - up * 22, wind.from + (lane < 0 ? 0.85f : -0.85f));
      entry.boat.heading = wrapAngle(entry.boat.heading);
      entry.boat.sailShare = 1;
      entry.skill = 0.86f + 0.045f * static_cast<float>(number);
      static constexpr uint16_t colors[] = {paint::white, paint::red, paint::amber, paint::green};
      entry.color = colors[number];
      entry.tack = lane < 0 ? 1 : -1;
      fleet.push_back(entry);
    }
    controls = {};
    controls.sheet = 0.25f;
    countdown = course == 0 ? 0 : 5.2f;
    clock = raceClock = 0;
    messageLeft = 0;
    foam.clear();
    placeCamera(1);
    say(course == 0 ? "Free sailing" : "Round the marks in turn", 3);
  }

  void update(float dt) override {
    clock += dt;
    messageLeft = std::max(0.0f, messageLeft - dt);
    steer(dt);
    if (countdown > 0) {
      const int before = static_cast<int>(std::ceil(countdown));
      countdown -= dt;
      const int now = static_cast<int>(std::ceil(countdown));
      if (now != before && now < 4) audio().play(now > 0 ? sounds::tick : Sound{Wave::Triangle, 700, 700, 0.6f, 0.6f});
    } else {
      raceClock += dt;
      for (size_t number = 0; number < fleet.size(); ++number) sail(fleet[number], number == 0, dt);
      keepApart();
    }
    const SailBoat& own = fleet[0].boat;
    if (own.hasGybed) audio().play({Wave::Noise, 1500, 300, 0.2f, 0.6f});
    if (own.isCapsized() && messageLeft <= 0) say("Capsized! Ease the sheet in gusts", 3);
    foamLeft -= dt;
    if (foamLeft <= 0 && own.velocity.length() > 1) {
      foamLeft = 0.16f;
      foam.push_back({own.position - fromHeading(own.heading, 2.8f), clock});
      if (foam.size() > 34) foam.erase(foam.begin());
    }
    placeCamera(dt);
    const float rush = std::min(1.0f, own.apparentWind().length() / 14);
    audio().setTone(Wave::Noise, 350 + 1500 * rush, 0.03f + 0.10f * rush + (own.isLuffing() ? 0.05f * std::fabs(std::sin(clock * 20)) : 0));
    if (course == 0 || !fleet[0].isFinished) return;
    audio().setTone(Wave::Noise, 300, 0);
    audio().play(sounds::win);
    setScore(static_cast<int>(raceClock * 1000));
    static const char* const places[] = {"1st", "2nd", "3rd", "4th"};
    finish(fleet.size() > 1 ? std::string(places[std::min(3, place() - 1)]) + " of " + std::to_string(fleet.size()) : "Course completed");
  }

  void draw(Painter& painter) override {
    Scene3D::Look look;
    look.haze = rgb(0xBFD9E6);
    look.hazeFrom = 130;
    look.hazeTo = 900;
    look.sun = {0.4f, 0.8f, 0.4f};
    scene.begin(camera, width(), height(), look);
    scene.drawHorizon(painter, rgb(0x3C8AD0), water, camera.position.y);
    drawSea();
    for (const Island& island : islands) drawIsland(island);
    for (size_t index = 0; index < marks.size(); ++index) drawMark(index);
    for (const Entry& entry : fleet) drawBoat(entry);
    for (const Foam& piece : foam) {
      const float age = clock - piece.since;
      if (age > 4 || away(piece.at) < 5) continue;
      scene.disc({piece.at.x, waveAt(piece.at) + 0.1f, piece.at.y}, 0.25f + age * 0.25f, mixColors(paint::white, water, std::min(28, static_cast<int>(age * 6))), std::max(1.0f, away(piece.at) + 1.5f));
    }
    scene.draw(painter);
    drawPanel(painter);
  }

  void onPause() override { audio().setTone(Wave::Noise, 300, 0); }

  std::string statusLine() const override {
    char text[64];
    std::snprintf(text, sizeof(text), "Wind %.0f knots, own speed %.1f knots", static_cast<double>(wind.speed * 1.944f), static_cast<double>(fleet[0].boat.knots()));
    return text;
  }

 private:
  struct Entry {
    SailBoat boat;
    uint16_t color = 0;
    float skill = 1, tack = 1, tackedAt = -20;
    int nextMark = 0;
    bool isFinished = false;
    float finishedAt = 0;
  };
  struct Island {
    Vec2 center;
    float radius, height;
  };
  struct Foam {
    Vec2 at;
    float since;
  };

  // ---- The course ----

  void layCourse() {
    marks.clear();
    islands.clear();
    const Vec2 up = fromHeading(wind.from), side = {up.y, -up.x};
    const auto mark = [&](float upwind, float aside) { marks.push_back(up * upwind + side * aside); };
    if (course == 1) {
      mark(200, 0), mark(30, 0), mark(200, 0), mark(0, 0);
    } else if (course == 2) {
      mark(190, 15), mark(90, -150), mark(10, 0), mark(190, 15), mark(0, 0);
    } else if (course == 3) {
      mark(180, 130), mark(350, -40), mark(220, -220), mark(50, -130), mark(0, 0);
    }
    GameRandom dice(wind.seed + 5);
    const int count = course == 1 || course == 2 ? 3 : 12;
    for (int tries = 0; tries < 300 && static_cast<int>(islands.size()) < count; ++tries) {
      const Island island = {up * dice.between(-400, 700) + side * dice.between(-600, 600), dice.between(22, 60), dice.between(9, 34)};
      bool isFree = island.center.length() > island.radius + 75;
      for (size_t index = 0; index < marks.size(); ++index) {
        // Open water at the marks, and mostly between them
        const Vec2 from = index == 0 ? Vec2{} : marks[index - 1];
        isFree &= distance(island.center, marks[index]) > island.radius + 60 && distance(island.center, nearestOnSegment(island.center, from, marks[index])) > island.radius * 0.6f + (course == 3 ? 20.0f : 110.0f);
      }
      for (const Island& other : islands) isFree &= distance(other.center, island.center) > other.radius + island.radius + 60;
      if (isFree) islands.push_back(island);
    }
  }

  // ---- Sailing ----

  void steer(float dt) {
    const GameTouch& finger = touch();
    if (finger.tapped && Box{0, 176, 62, 60}.contains(finger.start)) {
      isReefed = !isReefed;
      audio().play(sounds::tick);
    }
    fleet[0].boat.sailShare = isReefed ? 0.65f : 1;
    float wanted = 0;
    if (option("control") == 1) {
      wanted = tilt().steer();
    } else if (finger.isDown) {
      wanted = std::clamp((finger.position.x - finger.start.x) / 42, -1.0f, 1.0f);
    }
    controls.rudder = approach(controls.rudder, wanted, dt * 5);
    if (option("sheet") == 2) {
      controls.sheet = approach(controls.sheet, fleet[0].boat.bestSheet(), dt * 0.7f);
    } else if (finger.isDown && !finger.pressed) {
      controls.sheet = std::clamp(controls.sheet - finger.moved.y / 85, 0.0f, 1.0f);
    }
  }

  void sail(Entry& entry, bool isPlayer, float dt) {
    if (entry.isFinished && isPlayer) return;
    SailBoat& boat = entry.boat;
    const Vec2 air = wind.at(boat.position, clock);
    if (isPlayer) {
      boat.step(controls, air, dt);
    } else {
      SailBoat::Controls own;
      own.rudder = helm(entry, air);
      own.sheet = boat.bestSheet();
      boat.sailShare = wind.speed > 9 ? 0.62f * entry.skill : entry.skill;
      boat.step(own, air, dt);
    }
    for (const Island& island : islands) {
      const Vec2 out = boat.position - island.center;
      const float room = out.length() - island.radius;
      if (room > 0) continue;
      boat.position -= out.normalized() * room;
      const float into = boat.velocity.dot(out.normalized());
      if (into < 0) boat.velocity -= out.normalized() * into;
      boat.velocity *= 1 - 1.5f * dt;
      if (isPlayer && messageLeft <= 0) say("Aground! Turn away from the shore", 2);
    }
    if (entry.nextMark < static_cast<int>(marks.size()) && distance(boat.position, marks[static_cast<size_t>(entry.nextMark)]) < markReach) {
      ++entry.nextMark;
      if (entry.nextMark == static_cast<int>(marks.size())) {
        entry.isFinished = true;
        entry.finishedAt = raceClock;
      } else if (isPlayer) {
        audio().play(sounds::coin);
        say("Next mark", 1.5f);
      }
    }
  }

  // How the others steer: straight to the mark if the wind allows it, otherwise in tacks until the mark can be reached.
  float helm(Entry& entry, Vec2 air) const {
    const SailBoat& boat = entry.boat;
    const Vec2 goal = entry.isFinished ? boat.position + fromHeading(wind.from + pi, 100) : marks[static_cast<size_t>(entry.nextMark)];
    const float windFrom = headingOf(-air), direct = headingOf(goal - boat.position), off = wrapAngle(direct - windFrom);
    constexpr float closest = 0.80f;
    float wanted = direct;
    if (std::fabs(off) < closest) {
      const float other = -entry.tack * closest;
      const bool canReachOnOther = entry.tack > 0 ? off < other + 0.10f : off > other - 0.10f, isFarOut = entry.tack * off < -0.55f;
      if ((canReachOnOther || isFarOut) && clock - entry.tackedAt > 7) entry.tack = -entry.tack, entry.tackedAt = clock;
      wanted = windFrom + entry.tack * closest;
    } else {
      entry.tack = off > 0 ? 1 : -1;
    }
    for (const Island& island : islands) {  // Around land that lies ahead
      const Vec2 way = island.center - boat.position;
      if (way.length() > island.radius + 55 || std::fabs(wrapAngle(headingOf(way) - wanted)) > std::asin(std::min(1.0f, (island.radius + 12) / way.length()))) continue;
      const float around = std::asin(std::min(1.0f, (island.radius + 16) / std::max(island.radius + 16, way.length())));
      wanted = headingOf(way) + (wrapAngle(wanted - headingOf(way)) > 0 ? around : -around);
    }
    return std::clamp(wrapAngle(wanted - boat.heading) * 2.6f - boat.turning * 1.3f, -1.0f, 1.0f);
  }

  void keepApart() {
    for (size_t first = 0; first < fleet.size(); ++first) {
      for (size_t second = first + 1; second < fleet.size(); ++second) {
        const Vec2 way = fleet[second].boat.position - fleet[first].boat.position;
        const float gap = way.length();
        if (gap >= 5 || gap <= 0) continue;
        const Vec2 push = way * ((5 - gap) / gap / 2);
        fleet[first].boat.position -= push;
        fleet[second].boat.position += push;
      }
    }
  }

  float progress(const Entry& entry) const {
    if (entry.isFinished) return 1e6f - entry.finishedAt;
    return static_cast<float>(entry.nextMark) * 1000 - distance(entry.boat.position, marks[static_cast<size_t>(entry.nextMark)]);
  }
  int place() const {
    int result = 1;
    for (size_t number = 1; number < fleet.size(); ++number) result += progress(fleet[number]) > progress(fleet[0]) ? 1 : 0;
    return result;
  }

  void say(std::string text, float seconds) {
    message = std::move(text);
    messageLeft = seconds;
  }

  // ---- Drawing ----

  float waveAt(Vec2 at) const {
    const float size = 0.035f * wind.speed;
    const Vec2 with = fromHeading(wind.from + pi), aside = {with.y, -with.x};
    return size * (std::sin(at.dot(with) * 0.42f - clock * 1.7f) + 0.5f * std::sin(at.dot(with) * 0.23f + at.dot(aside) * 0.31f - clock * 1.2f));
  }

  void placeCamera(float dt) {
    const SailBoat& own = fleet[0].boat;
    if (dt >= 1) lookingTo = own.heading;
    lookingTo = wrapAngle(lookingTo + wrapAngle(own.heading - lookingTo) * easing(dt, 0.45f));
    camera.focus = static_cast<float>(width()) * 0.95f;
    camera.center = {static_cast<float>(width()) / 2, static_cast<float>(height()) * 0.44f};
    camera.attitude = Rotation::fromAngles(lookingTo, -0.24f, 0);
    const Vec2 behind = own.position - fromHeading(lookingTo, 14.5f);
    camera.position = {behind.x, 6.8f, behind.y};
  }

  float away(Vec2 at) const { return (Vec3{at.x, 0, at.y} - camera.position).dot(camera.attitude.forward); }

  void drawSea() {
    // Large tiles show the gusts as dark patches that come closer; small ones around the boat form the waves.
    constexpr float large = 36, small = 5;
    const Vec2 eye = {camera.position.x, camera.position.z}, ahead = fromHeading(lookingTo);
    const auto tile = [&](Vec2 corner, float size, bool hasWaves, float extraDepth) {
      const Vec2 middle = corner + Vec2{size / 2, size / 2};
      if (!scene.canSee({middle.x, 0, middle.y}, size * 0.8f)) return;
      const float strength = wind.strength(middle, clock);
      uint16_t color = mixColors(water, rgb(0x0D3B5C), std::clamp(static_cast<int>((strength - 0.85f) * 34), 0, 20));
      const auto point = [&](float dx, float dy) {
        const Vec2 at = corner + Vec2{dx, dy};
        return Vec3{at.x, hasWaves ? waveAt(at) : -0.35f, at.y};
      };
      const Vec3 corners[] = {point(0, 0), point(0, size), point(size, size), point(size, 0)};
      if (hasWaves) {
        const float slope = (corners[0].y + corners[1].y - corners[2].y - corners[3].y) + (corners[1].y + corners[2].y - corners[0].y - corners[3].y);
        color = slope > 0 ? mixColors(color, paint::white, std::min(9, static_cast<int>(slope * 6))) : mixColors(color, 0, std::min(8, static_cast<int>(-slope * 6)));
      }
      scene.polygon(corners, 4, color, std::max(0.5f, away(middle)) + size * 0.7f + extraDepth);
    };
    const Vec2 center = eye + ahead * 250;
    const int column = static_cast<int>(std::floor(center.x / large)), row = static_cast<int>(std::floor(center.y / large));
    for (int y = row - 8; y <= row + 8; ++y) {
      for (int x = column - 8; x <= column + 8; ++x) tile({static_cast<float>(x) * large, static_cast<float>(y) * large}, large, false, 400);
    }
    const Vec2 near = eye + ahead * 26;
    const int left = static_cast<int>(std::floor(near.x / small)), low = static_cast<int>(std::floor(near.y / small));
    for (int y = low - 7; y <= low + 7; ++y) {
      for (int x = left - 7; x <= left + 7; ++x) tile({static_cast<float>(x) * small, static_cast<float>(y) * small}, small, true, 0);
    }
  }

  void drawIsland(const Island& island) {
    const Vec3 center = {island.center.x, 0, island.center.y};
    if (!scene.canSee(center, island.radius + island.height)) return;
    constexpr int sides = 9;
    GameRandom dice(static_cast<uint32_t>(std::fabs(island.center.x) * 10) + 7);
    Vec3 shore[sides], slope[sides];
    for (int index = 0; index < sides; ++index) {
      const Vec2 way = fromHeading(static_cast<float>(index) * 2 * pi / sides, 1);
      const float inner = island.radius * dice.between(0.5f, 0.72f);
      shore[index] = center + Vec3{way.x * island.radius, 0.2f, way.y * island.radius};
      slope[index] = center + Vec3{way.x * inner, island.height * dice.between(0.22f, 0.4f), way.y * inner};
    }
    const Vec3 top = center + Vec3{0, island.height, 0};
    for (int index = 0; index < sides; ++index) {
      const int next = (index + 1) % sides;
      const Vec3 beach[] = {shore[index], slope[index], slope[next], shore[next]};
      const Vec3 normal = (slope[index] - top).cross(slope[next] - top).normalized();
      const float light = scene.brightness(normal.y < 0 ? -normal : normal);
      scene.polygon(beach, 4, shade(rgb(0xD8C08C), std::min(1.0f, light + 0.1f)));
      scene.triangle(slope[index], top, slope[next], shade(rgb(0x4B8B47), std::min(1.0f, light)));
    }
    if (away(island.center) > 380) return;
    const Vec3 right = camera.attitude.right;
    for (int tree = 0; tree < 7; ++tree) {
      const Vec2 way = fromHeading(dice.between(-pi, pi), island.radius * dice.between(0.45f, 0.62f));
      const Vec3 foot = center + Vec3{way.x, island.height * 0.3f, way.y};
      const float size = dice.between(4, 7);
      scene.triangle(foot - right * (size * 0.35f), foot + Vec3{0, size, 0}, foot + right * (size * 0.35f), rgb(0x24602F));
    }
  }

  void drawMark(size_t index) {
    const int next = fleet[0].nextMark;
    const bool isNext = static_cast<int>(index) == next;
    if (static_cast<int>(index) < next || (!isNext && distance(marks[index], next < static_cast<int>(marks.size()) ? marks[static_cast<size_t>(next)] : Vec2{}) < 1)) return;
    const Vec3 foot = {marks[index].x, waveAt(marks[index]) - 0.3f, marks[index].y};
    const uint16_t color = isNext ? paint::orange : rgb(0x9A6A4A);
    static const Mesh buoy = [] {
      Mesh mesh;
      mesh.addTaper({0, 0, -1.3f}, {0.9f, 0.9f}, {0, 0, 1.3f}, {0.35f, 0.35f}, paint::orange);
      return mesh;
    }();
    scene.mesh(buoy, foot + Vec3{0, 1.2f, 0}, Rotation::fromAngles(0, pi / 2, 0), 1.3f);
    scene.line(foot, foot + Vec3{0, 6, 0}, paint::white, 1);
    const Vec3 way = Vec3{std::sin(wind.from + pi), 0, std::cos(wind.from + pi)};
    scene.triangle(foot + Vec3{0, 6, 0}, foot + Vec3{0, 5.2f, 0} + way * 2.4f, foot + Vec3{0, 4.4f, 0}, color);
  }

  static const Mesh& hull(uint16_t color) {
    static std::vector<std::pair<uint16_t, Mesh>> made;
    for (const auto& [known, mesh] : made) {
      if (known == color) return mesh;
    }
    Mesh mesh;
    // Stern, middle and bow, at the deck and at the waterline
    mesh.points = {{-0.85f, 0.75f, -3}, {0.85f, 0.75f, -3}, {1.1f, 0.75f, 0}, {-1.1f, 0.75f, 0}, {0, 0.95f, 3.3f}, {-0.5f, -0.2f, -2.8f}, {0.5f, -0.2f, -2.8f}, {0.7f, -0.35f, 0}, {-0.7f, -0.35f, 0}, {0, -0.1f, 2.9f}};
    const uint16_t deck = rgb(0xC79A62);
    mesh.addFace({0, 3, 2, 1}, deck, true);
    mesh.addFace({3, 4, 2}, deck, true);
    mesh.addFace({0, 1, 6, 5}, color, true);
    mesh.addFace({1, 2, 7, 6}, color, true);
    mesh.addFace({2, 4, 9, 7}, color, true);
    mesh.addFace({0, 5, 8, 3}, color, true);
    mesh.addFace({3, 8, 9, 4}, color, true);
    made.emplace_back(color, std::move(mesh));
    return made.back().second;
  }

  void drawBoat(const Entry& entry) {
    const SailBoat& boat = entry.boat;
    const Vec3 at = {boat.position.x, waveAt(boat.position) * 0.7f, boat.position.y};
    if (!scene.canSee(at, 9)) return;
    const Vec2 front = fromHeading(boat.heading, 2.5f);
    const float pitch = std::atan2(waveAt(boat.position + front) - waveAt(boat.position - front), 5.0f) * 0.6f;
    const Rotation attitude = Rotation::fromAngles(boat.heading, pitch, boat.heel);
    const float depth = std::max(1.0f, away(boat.position));
    scene.mesh(hull(entry.color), at, attitude);
    const auto body = [&](Vec3 local) { return at + attitude.toWorld(local); };
    const bool isReefedHere = boat.sailShare < 0.8f;
    const float tall = isReefedHere ? 5.6f : 7.6f, flutter = boat.isLuffing() ? 0.22f * std::sin(clock * 22) : 0;
    const float boom = boat.boomAngle() + flutter;
    const Vec3 mast = {0, 0.8f, 0.7f}, top = {0, 0.8f + tall, 0.55f};
    const Vec3 end = mast + Vec3{std::sin(boom) * 3.3f, 0.75f, -std::cos(boom) * 3.3f};
    // The sail bulges to the lee side.
    const float belly = boat.isLuffing() ? flutter : (boom > 0 ? 0.55f : -0.55f);
    const Vec3 middle = (top + end) * 0.5f + Vec3{std::cos(boom) * belly, 0, std::sin(boom) * belly * 0.3f};
    const uint16_t cloth = entry.color == paint::white ? rgb(0xF4F7F9) : mixColors(entry.color, paint::white, 14), shaded = shade(cloth, 0.86f);
    const Vec3 tack = mast + Vec3{0, 0.75f, 0};
    scene.triangle(body(tack), body(top), body(middle), cloth, depth - 0.3f);
    scene.triangle(body(tack), body(middle), body(end), shaded, depth - 0.3f);
    const Vec3 clew = {std::sin(boom) * 1.7f, 1.3f, 0.2f}, bow = {0, 1, 3.2f}, head = {0, 0.8f + tall * 0.8f, 0.6f};
    scene.triangle(body(bow), body(head), body(clew), shade(cloth, 0.93f), depth - 0.2f);
    scene.line(body({0, 0.8f, 0.7f}), body(top), rgb(0x55606A), 1, depth - 0.4f);
    scene.line(body(tack), body(end), rgb(0x55606A), 2, depth - 0.4f);
    // The sailor sits on the high side.
    const float seat = std::clamp(-boat.heel * 6, -1.0f, 1.0f);
    scene.disc(body({seat, 1.3f, -1.4f}), 0.36f, rgb(0xE5484D), depth - 0.5f);
    scene.disc(body({seat, 1.85f, -1.4f}), 0.24f, paint::sand, depth - 0.6f);
  }

  static void label(Painter& painter, int x, int y, const std::string& text, const lv_font_t* font, uint16_t color, Align align = Align::Left) {
    painter.text(x + 1, y + 1, text, font, paint::black, align);
    painter.text(x, y, text, font, color, align);
  }

  void drawPanel(Painter& painter) const {
    const SailBoat& own = fleet[0].boat;
    const int middle = width() / 2;
    char text[24];
    std::snprintf(text, sizeof(text), "%.1f", static_cast<double>(own.knots()));
    label(painter, 24, 46, text, fonts::caption, paint::white);
    label(painter, 24, 67, "knots", fonts::tiny, paint::fog);
    if (course > 0) {
      label(painter, 182, 46, std::to_string(place()) + "/" + std::to_string(fleet.size()), fonts::caption, paint::amber, Align::Right);
      label(painter, 182, 67, shortTime(raceClock), fonts::tiny, paint::fog, Align::Right);
      const Vec2 way = marks[static_cast<size_t>(std::min(fleet[0].nextMark, static_cast<int>(marks.size()) - 1))] - own.position;
      const float turn = wrapAngle(headingOf(way) - own.heading);
      drawArrow(painter, {static_cast<float>(middle), 40}, turn, 11, paint::orange);
      label(painter, middle, 53, std::to_string(static_cast<int>(way.length())) + " m", fonts::tiny, paint::orange, Align::Center);
    }
    drawDial(painter, middle, 217);
    // The sheet: further up means further out.
    const int top = 96, tall = 84, x = 190;
    painter.fillBox(x, top, 4, tall, paint::slate);
    if (option("sheet") != 1) painter.fillBox(x - 5, top + static_cast<int>((1 - own.bestSheet()) * static_cast<float>(tall)) - 1, 14, 3, paint::green);
    painter.fillCircle(static_cast<float>(x) + 2, static_cast<float>(top) + (1 - controls.sheet) * static_cast<float>(tall), 5, paint::white);
    label(painter, x + 6, top + tall + 6, "Sheet", fonts::tiny, paint::fog, Align::Right);
    painter.tintBox(16, 184, 38, 24, paint::black, 12);
    painter.text(35, 189, "Reef", fonts::tiny, isReefed ? paint::amber : paint::white, Align::Center);
    if (countdown > 0) label(painter, middle, 86, std::to_string(static_cast<int>(std::ceil(countdown))), fonts::title, paint::amber, Align::Center);
    if (messageLeft > 0) label(painter, middle, 74, message, fonts::tiny, paint::yellow, Align::Center);
  }

  static std::string shortTime(float seconds) {
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", static_cast<int>(seconds) / 60, static_cast<int>(seconds) % 60);
    return text;
  }

  static void drawArrow(Painter& painter, Vec2 at, float turn, float size, uint16_t color) {
    const Vec2 way = Vec2{0, -1}.rotated(turn), side = way.perpendicular();
    painter.fillTriangle(at + way * size, at - way * (size * 0.7f) + side * (size * 0.6f), at - way * (size * 0.7f) - side * (size * 0.6f), color);
  }

  // Seen from above with the bow up: where the wind comes from, how the boom stands and where one cannot sail.
  void drawDial(Painter& painter, int x, int y) const {
    const SailBoat& own = fleet[0].boat;
    const Vec2 center = {static_cast<float>(x), static_cast<float>(y)};
    painter.fillCircle(center.x, center.y, 27, rgb(0x0C1620));
    const float trueWind = wrapAngle(headingOf(-wind.at(own.position, clock)) - own.heading);
    const Vec2 left = center + Vec2{0, -26}.rotated(trueWind - 0.72f), right = center + Vec2{0, -26}.rotated(trueWind + 0.72f), tip = center + Vec2{0, -26}.rotated(trueWind);
    painter.fillTriangle(center, left, tip, rgb(0x4A1F24));
    painter.fillTriangle(center, tip, right, rgb(0x4A1F24));
    painter.drawCircle(center.x, center.y, 27, paint::steel, 1);
    const Vec2 boat[] = {center + Vec2{0, -13}, center + Vec2{5, -2}, center + Vec2{4, 11}, center + Vec2{-4, 11}, center + Vec2{-5, -2}};
    painter.fillPolygon(boat, 5, paint::fog);
    const Vec2 mast = center + Vec2{0, -4};
    painter.line(mast, mast + Vec2{std::sin(own.boomAngle()), std::cos(own.boomAngle())} * 15, own.isLuffing() ? paint::red : paint::white, 2);
    const Vec2 from = Vec2{0, -1}.rotated(own.apparentAngle());
    painter.line(center + from * 25, center + from * 15, paint::cyan, 2);
    drawArrow(painter, center + from * 15, own.apparentAngle() + pi, 5, paint::cyan);
  }

  static constexpr uint16_t water = rgb(0x1F6A9A);

  int course = 0;
  WindField wind;
  std::vector<Vec2> marks;
  std::vector<Island> islands;
  std::vector<Entry> fleet;  // The player's boat is the first.
  std::vector<Foam> foam;
  SailBoat::Controls controls;
  Scene3D scene;
  Camera camera;
  float lookingTo = 0, countdown = 0, clock = 0, raceClock = 0, messageLeft = 0, foamLeft = 0;
  bool isReefed = false;
  std::string message;
};

const GameRegistration registration({"sailing", "Fair Winds", icons::sailboat, GameCategory::Simulation, 30, "Sail a small boat in changing wind, alone or in a race against three others.",
                                     "Drag left and right to steer (or tilt the watch), up and down to let the sheet out or pull it in. The dial at the bottom shows the wind in cyan and, in red, where you cannot sail: "
                                     "to get there, zigzag along its edges. Let the sheet out until the sail flutters, then pull it in a little; the green mark shows the best place. Dark water is a gust: "
                                     "it is fast, but let the sheet out before the boat tips over, or reef the sail. Round the orange marks in turn.",
                                     ScoreKind::Time, {false, 2}, true, false,
                                     {{"course", "Course", {"Free sailing", "Up and down", "Triangle", "Between islands"}, 1}, {"wind", "Wind", {"Light", "Fresh", "Strong"}, 1}, {"control", "Steering", {"Drag", "Tilt"}},
                                      {"sheet", "Sheet", {"By hand, with a hint", "By hand", "Automatic"}}, {"rivals", "Other boats", {"None", "Three"}, 1}},
                                     [] { return std::make_unique<SailingGame>(); }, "course"});

}  // namespace

}  // namespace cyborg
