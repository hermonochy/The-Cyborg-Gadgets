#include "DrivingControl.h"

namespace cyborg {

namespace {

constexpr int lanes = 4;
constexpr float laneWidth = 62, roadHalf = laneWidth * lanes / 2, pixelsPerMetre = 7;

struct Scene {
  const char* name;
  uint32_t ground, groundLight, road, plant, plantLight;
  bool isDark;
};
constexpr Scene scenes[] = {{"Countryside", 0x2E6B34, 0x347A3B, 0x474D55, 0x1F5A3A, 0x3F9A5C, false},
                            {"Desert", 0xB98E55, 0xC49A60, 0x5A5550, 0x55753A, 0x7FA050, false},
                            {"City at night", 0x141B26, 0x182230, 0x262C35, 0x2A3648, 0x3C4D66, true},
                            {"Snow", 0xC9D6DF, 0xD8E3EA, 0x68727D, 0x2A5E4A, 0xF2F6F8, false}};
constexpr float sceneLength = 1500;  // Metres

class RushHourGame : public Game {
 public:
  void start() override {
    x = laneWidth / 2;
    aside = 0;
    speed = 18;
    travelled = 0;
    limit = 30;
    shield = 3;
    safeFor = 0;
    combo = 0;
    comboLeft = 0;
    overtaken = 0;
    bonus = 0;
    messageLeft = 0;
    nextTraffic = 40;
    nextCoin = 120;
    clock = 0;
    traffic.clear();
    coins.clear();
    particles.clear();
    control = {};
    audio().startTune(tunes::chase);
  }

  void update(float dt) override {
    clock += dt;
    control.update(touch(), tilt(), option("control") == 1, dt, 60);
    // The longer the ride, the faster it gets, but braking always helps.
    limit = std::min(62.0f, 30 + travelled / 260);
    speed = control.brake > 0.05f ? approach(speed, 12, control.brake * 26 * dt) : approach(speed, limit, 7 * dt);
    aside = mix(aside, control.steer * (110 + speed * 4.2f), easing(dt, 0.06f));
    x += aside * dt;
    travelled += speed * dt;
    safeFor = std::max(0.0f, safeFor - dt);
    if ((comboLeft -= dt) <= 0) combo = 0;
    const float edge = roadHalf - 12;
    if (std::fabs(x) > edge) {  // The verge
      speed = approach(speed, 16, 22 * dt);
      if (random().chance(0.4f)) particles.add({x + random().between(-8, 8), 22}, {random().between(-20, 20), 120}, paint::sand, 0.4f, 3);
      x = std::clamp(x, -roadHalf - 34, roadHalf + 34);
    }
    spawn();
    moveTraffic(dt);
    collect();
    particles.update(dt);
    audio().setTone(Wave::Saw, 50 + speed * 2.6f, 0.14f);
    setScore(static_cast<int>(travelled) + bonus);
  }

  void draw(Painter& painter) override {
    const int index = static_cast<int>(travelled / sceneLength) % 4;
    const Scene& scene = scenes[index];
    drawRoad(painter, scene);
    for (const Coin& coin : coins) {
      const Vec2 at = onScreen(coin.x, coin.at);
      painter.fillCircle(at.x, at.y, 9, paint::amber);
      painter.fillCircle(at.x, at.y, 5, paint::yellow);
    }
    for (const Vehicle& car : traffic) drawVehicle(painter, car, scene.isDark);
    const Vec2 own = onScreen(x, travelled);
    if (scene.isDark) drawBeam(painter, own, -1);
    if (safeFor <= 0 || std::fmod(clock, 0.2f) > 0.08f) drawCar(painter, own, aside * 0.0011f, paint::cyan, 22, 42, control.brake > 0.1f, scene.isDark);
    particles.draw(painter, {-own.x + x, -own.y});
    drawPanel(painter, scene);
  }

  void onPause() override { audio().setTone(Wave::Saw, 60, 0); }
  std::string statusLine() const override { return std::to_string(static_cast<int>(travelled)) + " m, " + std::to_string(overtaken) + " overtaken"; }

 private:
  struct Vehicle {
    float at = 0, x = 0, speed = 10;  // Metres along the road, pixels from its middle, metres per second
    float goal = 0;                   // The lane it drives in or moves to
    float halfWidth = 11, length = 42;  // Pixels
    uint16_t color = 0;
    bool isOncoming = false, isPassed = false, isTruck = false;
    float decides = 0;
  };
  struct Coin {
    float at = 0, x = 0;
  };

  static float laneX(int lane) { return (static_cast<float>(lane) + 0.5f) * laneWidth - roadHalf; }
  // The road winds; everything on it follows.
  static float bend(float metres) { return 46 * std::sin(metres * 0.011f) + 22 * std::sin(metres * 0.027f + 1); }
  Vec2 onScreen(float across, float metres) const {
    return {static_cast<float>(width()) / 2 + across + (bend(metres) - bend(travelled)) * 0.8f, static_cast<float>(height()) * 0.77f - (metres - travelled) * pixelsPerMetre};
  }

  void spawn() {
    if (travelled > nextTraffic) {
      const float density = std::clamp(1.3f - travelled / 9000, 0.55f, 1.3f);
      nextTraffic = travelled + random().between(20, 44) * density;
      // One lane always stays free, so there is a way through.
      const int free = random().below(lanes), count = random().chance(0.35f) ? 2 : 1;
      for (int index = 0; index < count; ++index) {
        const int lane = random().below(lanes);
        if (lane == free) continue;
        Vehicle car;
        car.at = travelled + 75 + random().between(0, 8);
        car.x = car.goal = laneX(lane);
        car.isOncoming = option("road") == 1 && lane < lanes / 2;
        car.isTruck = random().chance(0.22f);
        car.speed = car.isOncoming ? -random().between(12, 18) : random().between(car.isTruck ? 11 : 13, car.isTruck ? 15 : 21);
        car.halfWidth = car.isTruck ? 15 : 11;
        car.length = car.isTruck ? 92 : 42;
        static constexpr uint16_t colors[] = {paint::red, paint::amber, paint::white, paint::green, paint::violet, paint::blue, paint::pink};
        car.color = colors[random().below(7)];
        const bool isBlocked = std::any_of(traffic.begin(), traffic.end(), [&](const Vehicle& other) { return std::fabs(other.x - car.x) < 30 && std::fabs(other.at - car.at) < 17; });
        if (!isBlocked) traffic.add(car);
      }
    }
    if (travelled > nextCoin) {
      const float across = laneX(random().below(lanes));
      for (int index = 0; index < 5; ++index) coins.add({travelled + 76 + 5 * static_cast<float>(index), across});
      nextCoin = travelled + random().between(110, 240);
    }
  }

  void moveTraffic(float dt) {
    for (Vehicle& car : traffic) {
      float wanted = car.speed;
      for (const Vehicle& other : traffic) {  // Nobody drives into the one ahead.
        const float gap = other.at - car.at;
        if (&other != &car && !car.isOncoming && !other.isOncoming && gap > 0 && gap < 18 && std::fabs(other.x - car.x) < 28) wanted = std::min(wanted, other.speed - 1);
      }
      car.speed = approach(car.speed, wanted, 8 * dt);
      car.at += car.speed * dt;
      if ((car.decides -= dt) <= 0) {
        car.decides = random().between(1.5f, 4.0f);
        // Now and then one changes lanes; its indicator shows it first.
        const float ahead = car.at - travelled;
        if (!car.isOncoming && !car.isTruck && ahead > 24 && random().chance(std::min(0.45f, travelled / 9000))) {
          const float goal = car.goal + (random().chance(0.5f) ? laneWidth : -laneWidth);
          const float lowest = option("road") == 1 ? 0 : -roadHalf;
          const bool isFree = std::none_of(traffic.begin(), traffic.end(), [&](const Vehicle& other) { return &other != &car && std::fabs(other.goal - goal) < 30 && std::fabs(other.at - car.at) < 16; });
          if (goal > lowest && goal < roadHalf && isFree) car.goal = goal;
        }
      }
      car.x = approach(car.x, car.goal, 38 * dt);
      const float gap = (car.at - travelled) * pixelsPerMetre, reach = car.length / 2 + 21;
      if (!car.isPassed && gap < -reach) {
        car.isPassed = true;
        ++overtaken;
        const bool isClose = std::fabs(car.x - x) < car.halfWidth + 22;
        combo = comboLeft > 0 ? std::min(combo + 1, 9) : 1;
        comboLeft = 2.5f;
        bonus += (isClose ? 25 : 10) * combo;
        if (isClose) say("Close! x" + std::to_string(combo)), audio().play({Wave::Triangle, 700, 1100, 0.09f, 0.35f});
      }
      if (std::fabs(gap) < reach - 3 && std::fabs(car.x - x) < car.halfWidth + 10 && safeFor <= 0) crash(car);
    }
    traffic.removeIf([this](const Vehicle& car) { return car.at < travelled - 26 || car.at > travelled + 130; });
    messageLeft = std::max(0.0f, messageLeft - dt);
  }

  void crash(Vehicle& car) {
    --shield;
    combo = 0;
    safeFor = 2.2f;
    aside = x > car.x ? 180 : -180;
    car.goal += x > car.x ? -8 : 8;
    car.speed *= 0.6f;
    speed = car.isOncoming ? 6 : std::min(speed, 13.0f);
    particles.burst(random(), {x, -20}, paint::orange, 26, 190, 0.6f);
    audio().play(sounds::explosion);
    if (shield > 0) return say("Watch out!");
    audio().setTone(Wave::Saw, 60, 0);
    audio().stopTune();
    finish(std::to_string(static_cast<int>(travelled)) + " m, " + std::to_string(overtaken) + " overtaken");
  }

  void collect() {
    for (Coin& coin : coins) {
      if (std::fabs(coin.x - x) > 24 || std::fabs(coin.at - travelled) > 4) continue;
      coin.at = -100;
      bonus += 20;
      audio().play(sounds::coin);
    }
    coins.removeIf([this](const Coin& coin) { return coin.at < travelled - 20; });
  }

  void say(std::string text) {
    message = std::move(text);
    messageLeft = 0.9f;
  }

  // ---- Drawing ----

  void drawRoad(Painter& painter, const Scene& scene) const {
    const uint16_t ground = rgb(scene.ground), light = rgb(scene.groundLight), road = rgb(scene.road), marking = scene.isDark ? rgb(0x7D8894) : paint::white;
    const float line = static_cast<float>(height()) * 0.77f;
    for (int y = 0; y < height(); ++y) {
      const float metres = travelled + (line - static_cast<float>(y)) / pixelsPerMetre;
      const int middle = static_cast<int>(static_cast<float>(width()) / 2 + (bend(metres) - bend(travelled)) * 0.8f), half = static_cast<int>(roadHalf);
      const auto step = static_cast<int>(std::floor(metres));
      painter.fillBox(0, y, width(), 1, (step / 8) % 2 ? ground : light);
      painter.fillBox(middle - half - 8, y, 2 * half + 16, 1, (step / 3) % 2 ? paint::white : paint::red);
      painter.fillBox(middle - half, y, 2 * half, 1, road);
      if (step % 9 < 4) {
        for (int lane = 1; lane < lanes; ++lane) {
          if (lane * 2 != lanes || option("road") == 0) painter.fillBox(middle - half + lane * static_cast<int>(laneWidth) - 2, y, 4, 1, marking);
        }
      }
      if (option("road") == 1) {
        painter.fillBox(middle - 4, y, 3, 1, paint::amber);
        painter.fillBox(middle + 2, y, 3, 1, paint::amber);
      }
    }
    // Trees and houses beside the road; their places follow from the distance alone.
    const int first = static_cast<int>((travelled - 24) / 9);
    for (int post = first; post < first + 11; ++post) {
      GameRandom dice(static_cast<uint32_t>(post + 50) * 2654435761u);
      dice.next();
      const float side = dice.chance(0.5f) ? 1 : -1;
      const Vec2 at = onScreen(side * dice.between(roadHalf + 34, roadHalf + 80), static_cast<float>(post) * 9);
      if (scene.isDark) {
        painter.fillBox(static_cast<int>(at.x) - 26, static_cast<int>(at.y) - 26, 52, 52, rgb(scene.plant));
        painter.fillBox(static_cast<int>(at.x) - 22, static_cast<int>(at.y) - 22, 44, 44, rgb(scene.plantLight));
        for (int window = 0; window < 4; ++window) painter.fillBox(static_cast<int>(at.x) - 14 + window % 2 * 18, static_cast<int>(at.y) - 14 + window / 2 * 18, 9, 9, dice.chance(0.6f) ? paint::amber : rgb(scene.plant));
      } else {
        const float size = dice.between(14, 24);
        painter.fillCircle(at.x, at.y, size, rgb(scene.plant));
        painter.fillCircle(at.x - size * 0.2f, at.y - size * 0.2f, size * 0.6f, rgb(scene.plantLight));
      }
    }
  }

  // Everyone is drawn upright; direction is 1 for those who come towards the player.
  static void drawBeam(Painter& painter, Vec2 at, int direction) {
    for (int step = 0; step < 90; step += 2) {
      const int half = 12 + step / 5;
      painter.tintBox(static_cast<int>(at.x) - half, static_cast<int>(at.y) + direction * (24 + step), 2 * half, 2, paint::yellow, 7 - step * 7 / 90);
    }
  }

  static void drawCar(Painter& painter, Vec2 at, float lean, uint16_t color, int broad, int tall, bool isBraking, bool isDark) {
    const Vec2 up = Vec2{0, -1}.rotated(lean), side = up.perpendicular();
    const auto box = [&](float back, float front, float half, uint16_t paintColor) {
      const Vec2 corners[] = {at + up * front + side * half, at + up * front - side * half, at + up * back - side * half, at + up * back + side * half};
      painter.fillPolygon(corners, 4, paintColor);
    };
    const float half = static_cast<float>(broad) / 2, reach = static_cast<float>(tall) / 2;
    box(-reach + 5, -reach + 13, half + 2, paint::black);
    box(reach - 14, reach - 6, half + 2, paint::black);
    box(-reach, reach - 3, half, color);
    box(reach - 3, reach, half - 3, color);
    box(-reach * 0.55f, reach * 0.35f, half - 3, rgb(0x10202C));
    box(-reach * 0.35f, reach * 0.1f, half - 3, shade(color, 0.82f));
    box(-reach, -reach + 3, half - 1, isBraking ? paint::red : isDark ? rgb(0xB03038) : shade(color, 0.6f));
  }

  void drawVehicle(Painter& painter, const Vehicle& car, bool isDark) const {
    const Vec2 at = onScreen(car.x, car.at);
    if (at.y < -60 || at.y > height() + 60) return;
    if (isDark) drawBeam(painter, at, car.isOncoming ? 1 : -1);
    if (car.isTruck) {
      const int left = static_cast<int>(at.x) - 15, top = static_cast<int>(at.y) - 46;
      painter.fillBox(left, top + (car.isOncoming ? 0 : 26), 30, 66, rgb(0xC9D2D8));
      painter.fillBox(left + 3, top + (car.isOncoming ? 3 : 29), 24, 60, rgb(0xAEB9C1));
      painter.fillBox(left + 2, top + (car.isOncoming ? 69 : 0), 26, 23, car.color);
      painter.fillBox(left + 5, top + (car.isOncoming ? 81 : 5), 20, 6, rgb(0x10202C));
    } else {
      drawCar(painter, at, car.isOncoming ? pi : 0, car.color, 22, 42, false, isDark);
    }
    if (std::fabs(car.goal - car.x) > 2 && std::fmod(clock, 0.4f) < 0.22f) {
      const float side = car.goal > car.x ? 1 : -1;
      painter.fillCircle(at.x + side * 10, at.y - 17, 4, paint::orange);
      painter.fillCircle(at.x + side * 10, at.y + 17, 4, paint::orange);
    }
  }

  void drawPanel(Painter& painter, const Scene& scene) const {
    drawHud(painter, std::to_string(score()), std::to_string(static_cast<int>(travelled)) + " m", paint::white);
    for (int index = 0; index < 3; ++index) painter.text(width() / 2 - 30 + index * 30, 50, icons::shield, fonts::iconSmall, index < shield ? paint::cyan : paint::steel, Align::Center);
    painter.text(width() / 2, height() - 36, std::to_string(static_cast<int>(speed * 3.6f)) + " km/h", fonts::caption, paint::white, Align::Center);
    if (messageLeft > 0) painter.text(width() / 2, 96, message, fonts::body, paint::amber, Align::Center);
    const float into = std::fmod(travelled, sceneLength);
    if (into < 90) painter.text(width() / 2, 130, scene.name, fonts::title, paint::white, Align::Center);
  }

  DrivingControl control;
  Pool<Vehicle, 28> traffic;
  Pool<Coin, 24> coins;
  Particles particles;
  float x = 0, aside = 0, speed = 0, travelled = 0, limit = 0, safeFor = 0, comboLeft = 0, nextTraffic = 0, nextCoin = 0, clock = 0, messageLeft = 0;
  int shield = 3, combo = 0, overtaken = 0, bonus = 0;
  std::string message;
};

const GameRegistration registration({"rushhour", "Rush Hour", icons::car, GameCategory::Racing, 20, "Weave through endless traffic that gets faster and faster.",
                                     "Drag left and right to steer and slide down to brake, or steer by tilting the watch and touch the screen to brake. Every overtaken car counts, more so in quick "
                                     "succession and when it was close. An orange light shows who is about to change lanes. The third crash ends the ride.",
                                     ScoreKind::Points, {}, true, false, {drivingOption(), {"road", "Road", {"One way", "Oncoming traffic"}}}, [] { return std::make_unique<RushHourGame>(); }, "road", drivingTilt});

}  // namespace

}  // namespace cyborg
