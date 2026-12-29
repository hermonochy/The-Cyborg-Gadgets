#include "DrivingControl.h"

namespace cyborg {

namespace {

constexpr float spacing = 24, runOff = 74, carRadius = 13;

// One line with the name, half the width of the road and the ground (g grass, s sand, n snow), then the points that the
// closed track runs through, in the direction of travel. It starts at the first point.
constexpr const char* builtInTracks =
    "Meadow Ring;66;g\n"
    "600,1500 1100,1510 1500,1420 1700,1130 1560,830 1650,480 1430,230 1090,300 930,600 640,640 420,420 200,560 170,940 260,1330\n"
    "Harbour;58;g\n"
    "900,1700 1500,1700 1840,1560 1850,1220 1560,1090 1240,1130 1130,900 1360,700 1750,720 1880,430 1640,200 1200,210 820,330 640,620 780,950 640,1200 330,1130 180,1330 330,1640\n"
    "Dune Run;62;s\n"
    "700,1800 1300,1790 1700,1880 2060,1660 2010,1300 1660,1180 1420,1360 1150,1290 1160,980 1500,820 1960,860 2150,560 1930,250 1500,330 1240,540 900,430 640,200 260,260 190,620 460,830 700,1030 520,1300 220,1460 300,1740\n"
    "Frost Pass;54;n\n"
    "800,2000 1400,2010 1800,1880 1770,1600 1450,1540 1120,1620 900,1430 1130,1210 1550,1250 1900,1140 1930,800 1640,650 1300,820 980,900 840,640 1100,430 1540,400 1650,170 1300,120 820,150 480,330 430,700 560,1010 330,1200 180,1500 330,1850\n";

struct Track {
  std::string name;
  float halfWidth = 60;
  char ground = 'g';
  std::vector<Vec2> points;    // Evenly spaced along the middle of the road.
  std::vector<float> speeds;   // How fast a perfect driver goes there.
  std::vector<Vec2> scenery;

  int size() const { return static_cast<int>(points.size()); }
  int wrap(int index) const { return (index % size() + size()) % size(); }
  Vec2 at(int index) const { return points[static_cast<size_t>(wrap(index))]; }
  Vec2 way(int index) const { return (at(index + 1) - at(index - 1)).normalized(); }
};

struct Car {
  Vec2 at, speed;
  float heading = 0;
  int index = 0;         // Of the nearest point of the track
  int lap = 0;           // Whole laps; the start is just before the line, so it begins at -1.
  float lane = 0, skill = 1, wander = 0;
  uint16_t color = 0;
  float finishedAt = 0;  // Seconds
  bool isBraking = false;
};

class CircuitGame : public Game {
 public:
  void start() override {
    tracks = parse(asset("tracks.txt", builtInTracks));
    if (tracks.empty()) tracks = parse(builtInTracks);
    track = tracks[static_cast<size_t>(option("track")) % tracks.size()];
    prepare();
    laps = std::clamp(static_cast<int>(std::lround(28000 / (spacing * static_cast<float>(track.size())))), 3, 6);  // About one and a half minutes
    static constexpr int opponents[] = {0, 3, 5};
    static constexpr uint16_t colors[] = {paint::cyan, paint::red, paint::amber, paint::violet, paint::green, paint::pink};
    cars.clear();
    const int count = 1 + opponents[option("rivals")];
    const float level = 0.86f + 0.07f * static_cast<float>(option("skill"));
    for (int place = 0; place < count; ++place) {
      const bool isPlayer = place == count - 1;  // The player starts at the back.
      Car car;
      car.index = track.wrap(-3 - 3 * place);
      car.lap = -1;
      car.lane = (place % 2 ? 0.42f : -0.42f);
      car.at = track.at(car.index) + track.way(car.index).perpendicular() * (car.lane * track.halfWidth);
      car.heading = track.way(car.index).angle();
      car.skill = level + 0.018f * static_cast<float>(count - place) + random().between(-0.01f, 0.01f);
      car.color = isPlayer ? colors[0] : colors[1 + place];
      cars.push_back(car);
    }
    std::swap(cars.front(), cars.back());
    countdown = 3.2f;
    clock = lapClock = bestLap = lastLap = 0;
    camera = cars[0].at;
    marks.fill({});
    control = {};
  }

  void update(float dt) override {
    if (countdown > 0) {
      const int before = static_cast<int>(std::ceil(countdown));
      countdown -= dt;
      const int now = static_cast<int>(std::ceil(countdown));
      if (now != before && now < 3) audio().play(now > 0 ? sounds::tick : Sound{Wave::Square, 1320, 1320, 0.35f, 0.4f});
      if (countdown > 0) return;
      audio().startTune(tunes::chase);
    }
    clock += dt;
    lapClock += dt;
    control.update(touch(), tilt(), option("control") == 1, dt, 70);
    for (size_t index = 0; index < cars.size(); ++index) {
      Car& car = cars[index];
      if (index == 0) {
        drive(car, control.steer, 1 - control.brake, control.brake, 1, dt);
      } else {
        steerItself(car, dt);
      }
      follow(car, index == 0);
      stayOnCourse(car, index == 0);
    }
    collide();
    const Car& own = cars[0];
    audio().setTone(Wave::Saw, 55 + own.speed.length() * 0.42f, 0.16f);
    camera = mix(camera, own.at + own.speed * 0.32f, easing(dt, 0.12f));
    particles.update(dt);
    if (own.lap < laps) return;
    audio().setTone(Wave::Saw, 60, 0);
    audio().stopTune();
    audio().play(sounds::win);
    setScore(static_cast<int>(clock * 1000));
    static const char* const places[] = {"1st", "2nd", "3rd", "4th", "5th", "6th"};
    finish(cars.size() > 1 ? std::string(places[place() - 1]) + " of " + std::to_string(cars.size()) + ". Best lap " + formatScore(ScoreKind::Time, static_cast<int>(bestLap * 1000))
                           : "Best lap " + formatScore(ScoreKind::Time, static_cast<int>(bestLap * 1000)));
  }

  void draw(Painter& painter) override {
    static constexpr uint32_t grounds[][2] = {{0x2E6B34, 0x347A3B}, {0xB98E55, 0xC49A60}, {0xC9D6DF, 0xD8E3EA}};
    const int theme = track.ground == 's' ? 1 : track.ground == 'n' ? 2 : 0;
    painter.clear(rgb(grounds[theme][0]));
    const Vec2 view = camera - Vec2{static_cast<float>(width()) / 2, static_cast<float>(height()) / 2};
    drawGround(painter, view, rgb(grounds[theme][1]));
    drawRoad(painter, view);
    for (const Mark& mark : marks) {
      if (mark.isUsed) painter.line(mark.from - view, mark.to - view, rgb(0x23272C), 3);
    }
    particles.draw(painter, view);
    for (auto car = cars.rbegin(); car != cars.rend(); ++car) drawCar(painter, *car, car->at - view);
    for (const Vec2& tree : track.scenery) drawTree(painter, tree - view, theme);
    drawPanel(painter);
  }

  void onPause() override { audio().setTone(Wave::Saw, 60, 0); }

  std::string statusLine() const override { return track.name + ", lap " + std::to_string(std::clamp(cars[0].lap + 1, 1, laps)) + " of " + std::to_string(laps); }

  static std::vector<Track> parse(const std::string& text) {
    std::vector<Track> result;
    for (size_t at = 0; at < text.size();) {
      const size_t middle = text.find('\n', at), end = middle == std::string::npos ? middle : text.find('\n', middle + 1);
      if (middle == std::string::npos) break;
      const std::string head = text.substr(at, middle - at), body = text.substr(middle + 1, end == std::string::npos ? end : end - middle - 1);
      at = end == std::string::npos ? text.size() : end + 1;
      Track track;
      const size_t first = head.find(';'), second = head.find(';', first + 1);
      if (first == std::string::npos || second == std::string::npos) continue;
      track.name = head.substr(0, first);
      track.halfWidth = std::clamp(static_cast<float>(std::atof(head.c_str() + first + 1)), 30.0f, 120.0f);
      track.ground = head[std::min(second + 1, head.size() - 1)];
      std::vector<Vec2> corners;
      for (const char* cursor = body.c_str(); *cursor;) {
        char* next = nullptr;
        const float x = std::strtof(cursor, &next);
        if (next == cursor || *next != ',') break;
        cursor = next + 1;
        const float y = std::strtof(cursor, &next);
        if (next == cursor || !(std::fabs(x) < 20000) || !(std::fabs(y) < 20000)) break;
        corners.push_back({x, y});
        cursor = next;
        while (*cursor == ' ' || *cursor == '\r') ++cursor;
      }
      if (corners.size() < 4 || corners.size() > 200) continue;
      track.points = smoothed(corners);
      if (track.size() >= 40 && track.size() <= 3000) result.push_back(std::move(track));  // About 1000 to 70000 pixels long
    }
    return result;
  }

 private:
  struct Mark {
    Vec2 from, to;
    bool isUsed = false;
  };

  // A closed Catmull-Rom curve through the corners, in steps of equal length.
  static std::vector<Vec2> smoothed(const std::vector<Vec2>& corners) {
    std::vector<Vec2> fine;
    const size_t count = corners.size();
    for (size_t index = 0; index < count; ++index) {
      const Vec2 a = corners[(index + count - 1) % count], b = corners[index], c = corners[(index + 1) % count], d = corners[(index + 2) % count];
      for (int step = 0; step < 40; ++step) {
        const float t = static_cast<float>(step) / 40;
        fine.push_back((b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) + (b * 3 - a - c * 3 + d) * (t * t * t)) * 0.5f);
      }
    }
    float length = 0;
    for (size_t index = 0; index < fine.size(); ++index) length += distance(fine[index], fine[(index + 1) % fine.size()]);
    const int pieces = std::max(8, static_cast<int>(length / spacing));
    const float step = length / static_cast<float>(pieces);
    std::vector<Vec2> points;
    if (!(length > 0)) return points;
    float carried = 0;
    for (size_t index = 0; index < fine.size() && static_cast<int>(points.size()) < pieces; ++index) {
      const Vec2 from = fine[index], to = fine[(index + 1) % fine.size()];
      const float piece = distance(from, to);
      while (carried <= piece && static_cast<int>(points.size()) < pieces) {
        points.push_back(mix(from, to, piece > 0 ? carried / piece : 0));
        carried += step;
      }
      carried -= piece;
    }
    return points;
  }

  void prepare() {
    const int count = track.size();
    track.speeds.assign(static_cast<size_t>(count), 0);
    for (int index = 0; index < count; ++index) {
      const float bend = std::fabs(wrapAngle(track.way(index + 3).angle() - track.way(index - 3).angle())) / (6 * spacing);
      track.speeds[static_cast<size_t>(index)] = std::min(430.0f, std::sqrt(620 / std::max(bend, 0.0005f)));
    }
    // Braking has to begin before the bend: 330 pixels per second squared, worked out backwards.
    for (int index = 2 * count; index > 0; --index) {
      const auto here = static_cast<size_t>(track.wrap(index - 1)), after = static_cast<size_t>(track.wrap(index));
      track.speeds[here] = std::min(track.speeds[here], std::sqrt(track.speeds[after] * track.speeds[after] + 2 * 330 * spacing));
    }
    GameRandom dice(static_cast<uint32_t>(count) * 31 + 7);
    track.scenery.clear();
    Vec2 low = track.points[0], high = low;
    for (const Vec2 point : track.points) low = {std::min(low.x, point.x), std::min(low.y, point.y)}, high = {std::max(high.x, point.x), std::max(high.y, point.y)};
    for (int tries = 0; tries < 500 && track.scenery.size() < 130; ++tries) {
      const Vec2 spot = {dice.between(low.x - 320, high.x + 320), dice.between(low.y - 320, high.y + 320)};
      const bool isFree = std::none_of(track.points.begin(), track.points.end(), [&](Vec2 point) { return (point - spot).lengthSquared() < (track.halfWidth + runOff + 30) * (track.halfWidth + runOff + 30); });
      if (isFree) track.scenery.push_back(spot);
    }
  }

  // ---- Driving ----

  void drive(Car& car, float steer, float gas, float brake, float engine, float dt) {
    const Vec2 forward = Vec2::fromAngle(car.heading), side = forward.perpendicular();
    float along = car.speed.dot(forward), across = car.speed.dot(side);
    const float off = distance(car.at, track.at(car.index)) - track.halfWidth;
    const bool isOff = off > 4;
    // The engine pulls less the faster the car is, and soft ground holds it back.
    const float top = (isOff ? 170 : 430) * engine;
    if (gas > 0 && along < top) along += gas * 300 * (1 - 0.75f * std::max(0.0f, along) / top) * dt;
    if (along > top) along -= (along - top) * 2.2f * dt;
    if (brake > 0) along = approach(along, 0, brake * 520 * dt);
    along -= along * 0.12f * dt;
    car.isBraking = brake > 0.2f;
    const float turn = steer * 3.1f * std::clamp(along / 90, 0.3f, 1.0f) / (1 + std::max(0.0f, along - 160) / 300);
    car.heading = wrapAngle(car.heading + turn * dt);
    // Tyres hold a sideways slide up to their limit; beyond it the car drifts.
    const float grip = (isOff || track.ground == 'n' ? 430.0f : 760.0f) * dt;
    const bool isSliding = std::fabs(across) > 55;
    across = approach(across * (1 - 2.0f * dt), 0, grip);
    car.speed = forward * along + side * across;
    if (isSliding && !isOff) {
      const Vec2 rear = car.at - forward * 11;
      for (const float wheel : {-7.0f, 7.0f}) {
        marks[nextMark] = {rear + side * wheel, rear + side * wheel + car.speed * dt * 1.5f, true};
        nextMark = (nextMark + 1) % marks.size();
      }
      if (&car == &cars[0] && random().chance(0.2f)) audio().play({Wave::Noise, 3200, 2800, 0.06f, 0.12f});
    }
    if (isOff && along > 60 && random().chance(0.25f)) particles.add(car.at - forward * 12, {random().between(-20, 20), random().between(-20, 20)}, track.ground == 'n' ? paint::white : paint::sand, 0.4f, 3);
    car.at += car.speed * dt;
  }

  void steerItself(Car& car, float dt) {
    if ((car.wander -= dt) <= 0) {
      car.wander = random().between(1.0f, 2.6f);
      car.lane = random().between(-0.55f, 0.55f);
    }
    const float speed = car.speed.length();
    // Whoever is slower ahead gets passed on the freer side.
    for (const Car& other : cars) {
      const Vec2 gap = other.at - car.at;
      const Vec2 ahead = Vec2::fromAngle(car.heading);
      if (&other == &car || gap.dot(ahead) < 0 || gap.length() > 95 || std::fabs(gap.cross(ahead)) > 30) continue;
      const float where = (other.at - track.at(other.index)).dot(track.way(other.index).perpendicular());
      car.lane = where > 0 ? -0.6f : 0.6f;
      car.wander = 0.8f;
    }
    const int ahead = 3 + static_cast<int>(speed / 85);
    const Vec2 goal = track.at(car.index + ahead) + track.way(car.index + ahead).perpendicular() * (car.lane * track.halfWidth);
    const float turn = wrapAngle((goal - car.at).angle() - car.heading);
    // A gentle pull that keeps the race close, on both sides.
    const float gap = progress(cars[0]) - progress(car);
    const float effort = car.skill * std::clamp(1 + gap * 0.0016f, 0.93f, 1.06f);
    const float wanted = track.speeds[static_cast<size_t>(track.wrap(car.index + 1))] * effort;
    drive(car, std::clamp(turn * 3.2f, -1.0f, 1.0f), speed < wanted ? 1 : 0, speed > wanted + 12 ? 0.8f : 0, car.skill * 1.02f, dt);
  }

  // Looks for the nearest point around the last one only, so that no part of the track can be skipped.
  void follow(Car& car, bool isPlayer) {
    int best = car.index;
    float nearest = 1e12f;
    for (int offset = -4; offset <= 6; ++offset) {
      const float away = (track.at(car.index + offset) - car.at).lengthSquared();
      if (away < nearest) nearest = away, best = car.index + offset;
    }
    if (best >= track.size()) {
      ++car.lap;
      if (car.lap >= laps && car.finishedAt == 0) car.finishedAt = clock;
      if (isPlayer && car.lap > 0 && car.lap > reachedLap) {
        reachedLap = car.lap;
        lastLap = lapClock;
        if (bestLap == 0 || lapClock < bestLap) bestLap = lapClock;
        audio().play(sounds::coin);
      }
      if (isPlayer && car.lap == 0) reachedLap = 0;
      if (isPlayer) lapClock = 0;
    } else if (best < 0) {
      --car.lap;
    }
    car.index = track.wrap(best);
    if (isPlayer) {
      const float along = car.speed.dot(track.way(car.index));
      isWrongWay = along < -40;
    }
  }

  void stayOnCourse(Car& car, bool isPlayer) {
    const Vec2 middle = track.at(car.index), out = car.at - middle;
    const float limit = track.halfWidth + runOff;
    if (out.length() < limit) return;
    const Vec2 normal = out.normalized();
    car.at = middle + normal * limit;
    const float into = car.speed.dot(normal);
    if (into <= 0) return;
    car.speed -= normal * (into * 1.35f);
    car.speed *= 0.86f;
    // The barrier turns the car along the track, so that nobody is stuck with the nose in it.
    const float along = track.way(car.index).angle(), off = wrapAngle(along - car.heading);
    if (std::fabs(off) < 2) car.heading = wrapAngle(car.heading + off * 0.12f);
    if (isPlayer && into > 40) {
      audio().play(sounds::hit);
      particles.burst(random(), car.at, paint::amber, 8, 120, 0.3f);
    }
  }

  void collide() {
    for (size_t first = 0; first < cars.size(); ++first) {
      for (size_t second = first + 1; second < cars.size(); ++second) {
        const Vec2 way = cars[second].at - cars[first].at;
        const float away = way.length();
        if (away >= 2 * carRadius || away <= 0) continue;
        const Vec2 normal = way / away;
        const float overlap = 2 * carRadius - away, closing = (cars[first].speed - cars[second].speed).dot(normal);
        cars[first].at -= normal * (overlap / 2);
        cars[second].at += normal * (overlap / 2);
        if (closing <= 0) continue;
        cars[first].speed -= normal * (closing * 0.75f);
        cars[second].speed += normal * (closing * 0.75f);
        if (first == 0 && closing > 25) audio().play({Wave::Noise, 1800, 500, 0.1f, std::min(0.6f, closing / 200)});
      }
    }
  }

  float progress(const Car& car) const { return static_cast<float>(car.lap * track.size() + car.index) + (car.at - track.at(car.index)).dot(track.way(car.index)) / spacing; }

  int place() const {
    int result = 1;
    for (size_t index = 1; index < cars.size(); ++index) {
      const Car& other = cars[index];
      const bool isAhead = other.finishedAt > 0 || (cars[0].finishedAt == 0 && progress(other) > progress(cars[0]));
      if (isAhead) ++result;
    }
    return result;
  }

  // ---- Drawing ----

  void drawGround(Painter& painter, Vec2 view, uint16_t color) const {
    constexpr int cell = 96;
    const int left = static_cast<int>(std::floor(view.x / cell)), top = static_cast<int>(std::floor(view.y / cell));
    for (int y = top; y <= top + height() / cell + 1; ++y) {
      for (int x = left; x <= left + width() / cell + 1; ++x) {
        if ((x + y) & 1) painter.fillBox(static_cast<int>(std::floor(x * cell - view.x)), static_cast<int>(std::floor(y * cell - view.y)), cell, cell, color);
      }
    }
  }

  void drawRoad(Painter& painter, Vec2 view) const {
    const Vec2 middle = {static_cast<float>(width()) / 2, static_cast<float>(height()) / 2};
    const float reach = middle.length() + track.halfWidth + 40;
    const auto strip = [&](int index, float from, float to, uint16_t color) {
      const Vec2 a = track.at(index) - view, b = track.at(index + 1) - view, sideA = track.way(index).perpendicular(), sideB = track.way(index + 1).perpendicular();
      const Vec2 corners[] = {a + sideA * from, b + sideB * from, b + sideB * to, a + sideA * to};
      painter.fillPolygon(corners, 4, color);
    };
    const uint16_t asphalt = track.ground == 'n' ? rgb(0x6E7A86) : rgb(0x474D55);
    const float half = track.halfWidth;
    for (int pass = 0; pass < 2; ++pass) {
      for (int index = 0; index < track.size(); ++index) {
        if (distance(track.at(index) - view, middle) > reach) continue;
        if (pass == 0) {
          strip(index, -half - 9, half + 9, index / 2 % 2 ? paint::white : paint::red);
        } else {
          strip(index, -half, half, asphalt);
          if (index % 4 < 2) strip(index, -2, 2, rgb(0x8B939B));
        }
      }
    }
    // The start line
    const Vec2 line = track.at(0) - view, way = track.way(0), side = way.perpendicular();
    for (int row = 0; row < 2; ++row) {
      for (int column = 0; column < 10; ++column) {
        const float size = half / 5;
        const Vec2 corner = line + side * (-half + size * static_cast<float>(column)) + way * (size * static_cast<float>(row));
        const Vec2 corners[] = {corner, corner + side * size, corner + side * size + way * size, corner + way * size};
        painter.fillPolygon(corners, 4, (row + column) % 2 ? paint::white : paint::black);
      }
    }
  }

  void drawCar(Painter& painter, const Car& car, Vec2 at) const {
    if (at.x < -30 || at.y < -30 || at.x > width() + 30 || at.y > height() + 30) return;
    const Vec2 forward = Vec2::fromAngle(car.heading), side = forward.perpendicular();
    const auto box = [&](float back, float front, float half, uint16_t color) {
      const Vec2 corners[] = {at + forward * front + side * half, at + forward * front - side * half, at + forward * back - side * half, at + forward * back + side * half};
      painter.fillPolygon(corners, 4, color);
    };
    for (const float wheel : {-11.0f, 11.0f}) box(wheel - 4, wheel + 4, 10.5f, paint::black);
    box(-17, 14, 8, car.color);
    box(14, 19, 5, car.color);
    box(-19, -15, 10, shade(car.color, 0.6f));
    box(-7, 4, 6, rgb(0x10202C));
    box(-5, 0, 5, shade(car.color, 0.8f));
    if (car.isBraking) box(-20, -18, 8, paint::red);
  }

  void drawTree(Painter& painter, Vec2 at, int theme) const {
    if (at.x < -40 || at.y < -40 || at.x > width() + 40 || at.y > height() + 40) return;
    if (theme == 1) {
      painter.fillCircle(at.x, at.y, 13, rgb(0x8A6A3F));
      painter.fillCircle(at.x - 3, at.y - 3, 9, rgb(0xA98553));
      return;
    }
    painter.fillCircle(at.x + 6, at.y + 8, 22, theme == 2 ? rgb(0xA9B8C4) : rgb(0x1F4E26));
    painter.fillCircle(at.x, at.y, 22, rgb(0x1F5A3A));
    painter.fillCircle(at.x - 4, at.y - 4, 15, theme == 2 ? paint::white : rgb(0x2F7D4C));
    painter.fillCircle(at.x - 7, at.y - 7, 7, theme == 2 ? paint::white : rgb(0x49A066));
  }

  void drawPanel(Painter& painter) const {
    const uint16_t ink = track.ground == 'n' ? paint::night : paint::white;  // Readable on snow too
    const int lap = std::clamp(cars[0].lap + 1, 1, laps);
    drawHud(painter, "Lap " + std::to_string(lap) + "/" + std::to_string(laps), formatScore(ScoreKind::Time, static_cast<int>(clock * 1000)), ink);
    if (cars.size() > 1) painter.text(70, 50, std::to_string(place()) + "/" + std::to_string(cars.size()), fonts::title, track.ground == 'n' ? rgb(0xB45309) : paint::amber);
    if (bestLap > 0) painter.text(width() - 60, 56, formatScore(ScoreKind::Time, static_cast<int>(bestLap * 1000)), fonts::caption, track.ground == 'n' ? rgb(0x0E5A78) : paint::cyan, Align::Right);
    painter.text(width() / 2, height() - 40, std::to_string(static_cast<int>(cars[0].speed.length() * 0.6f)) + " km/h", fonts::caption, ink, Align::Center);
    drawMiniature(painter);
    if (countdown > 0) painter.text(width() / 2, 170, std::to_string(static_cast<int>(std::ceil(std::min(3.0f, countdown)))), fonts::numberLarge, paint::amber, Align::Center);
    if (countdown <= 0 && clock < 0.8f) painter.text(width() / 2, 170, "GO!", fonts::numberLarge, paint::green, Align::Center);
    if (isWrongWay && clock > 2) painter.text(width() / 2, 190, "Wrong way", fonts::title, paint::red, Align::Center);
  }

  void drawMiniature(Painter& painter) const {
    constexpr float scale = 0.036f;
    const Vec2 corner = {46, static_cast<float>(height()) - 124};
    for (int index = 0; index < track.size(); ++index) {
      const Vec2 at = corner + track.at(index) * scale;
      painter.fillBox(static_cast<int>(at.x), static_cast<int>(at.y), 3, 3, index < 2 ? paint::white : rgb(0x101418));
    }
    for (auto car = cars.rbegin(); car != cars.rend(); ++car) {
      const Vec2 at = corner + car->at * scale;
      painter.fillCircle(at.x + 1, at.y + 1, 3.4f, car->color);
    }
  }

  std::vector<Track> tracks;
  Track track;
  std::vector<Car> cars;  // The player's is the first.
  std::array<Mark, 220> marks;
  size_t nextMark = 0;
  DrivingControl control;
  Particles particles;
  Vec2 camera;
  float countdown = 0, clock = 0, lapClock = 0, bestLap = 0, lastLap = 0;
  int laps = 3, reachedLap = 0;
  bool isWrongWay = false;
};

const GameRegistration registration({"circuit", "Grand Circuit", icons::flag, GameCategory::Racing, 10, "Races against up to five rivals on four tracks, seen from above.",
                                     "The car accelerates by itself. Drag left and right to steer and slide down to brake. With tilt steering, turn the watch like a wheel and touch the "
                                     "screen to brake. Brake before tight bends: too fast and the car slides, and beyond the kerbs it gets stuck in soft ground. Your best race times are kept for each track.",
                                     ScoreKind::Time, {}, true, false,
                                     {{"track", "Track", {"Meadow Ring", "Harbour", "Dune Run", "Frost Pass"}}, drivingOption(), {"rivals", "Rivals", {"None", "Three", "Five"}, 2}, {"skill", "Their skill", {"Easy", "Normal", "Hard"}, 1}},
                                     [] { return std::make_unique<CircuitGame>(); }, "track"});

}  // namespace

}  // namespace cyborg
