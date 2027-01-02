#include "DrivingControl.h"

namespace cyborg {

namespace {

// Lengths are in metres, speeds in metres per second.
constexpr float pieceLength = 5, roadHalf = 6, topSpeed = 74, cameraBack = 5.5f, cameraHeight = 2.5f;
constexpr int stageCount = 5, stagePieces = 560, visiblePieces = 80;
constexpr float stageLength = pieceLength * stagePieces;

enum class Plant : uint8_t { Palm, Cactus, Pine, SnowPine, Tower };
struct Landscape {
  const char* name;
  uint32_t skyTop, skyLow, mountain, ground, groundLight, road, roadLight;
  Plant plant;
  float bends, hills;
};
constexpr Landscape landscapes[stageCount] = {{"Coast", 0x2A7FD0, 0xBFE6FF, 0x5D8FB8, 0xD9BE86, 0xE2C992, 0x555B63, 0x5C626A, Plant::Palm, 0.8f, 0.7f},
                                              {"Desert", 0xD9772E, 0xFFE0A0, 0xA5502A, 0xC4813F, 0xCE8C49, 0x5A5148, 0x625950, Plant::Cactus, 0.7f, 1.0f},
                                              {"Forest", 0x3E8FC9, 0xCFEAF5, 0x33604A, 0x2F7A38, 0x37863F, 0x4A5058, 0x515760, Plant::Pine, 1.15f, 1.3f},
                                              {"Mountains", 0x6F9FC4, 0xF1F7FB, 0xA7BFD2, 0xDCE7EE, 0xE8F0F5, 0x66707B, 0x6E7883, Plant::SnowPine, 1.3f, 1.6f},
                                              {"City at night", 0x05070F, 0x3B2A5C, 0x171C33, 0x12161F, 0x171C27, 0x262B34, 0x2D323C, Plant::Tower, 1.0f, 0.6f}};

uint16_t blend(uint32_t from, uint32_t to, float share) { return mixColors(rgb(from), rgb(to), static_cast<int>(std::clamp(share, 0.0f, 1.0f) * 32)); }

class HorizonGame : public Game {
 public:
  void start() override {
    layRoad();
    position = 30;
    across = 0;
    speed = 0;
    clock = 0;
    heading = 0;
    static constexpr float times[] = {78, 66, 57};
    timeLeft = times[option("time")];
    stage = 0;
    passed = 0;
    crashLeft = 0;
    messageLeft = 0;
    countdown = 3.2f;
    control = {};
    rivals.clear();
    for (int index = 0; index < 11; ++index) {
      Rival rival;
      rival.at = 48 + 16 * static_cast<float>(index);
      rival.across = (index % 3 - 1) * 3.4f;
      rival.goal = rival.across;
      rival.pace = 0.7f + 0.022f * static_cast<float>(index);
      rival.isRacing = true;
      static constexpr uint16_t colors[] = {paint::red, paint::amber, paint::green, paint::violet, paint::blue, paint::pink};
      rival.color = colors[index % 6];
      rivals.add(rival);
    }
    nextTraffic = 700;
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
    messageLeft = std::max(0.0f, messageLeft - dt);
    control.update(touch(), tilt(), option("control") == 1, dt, 70);
    drive(dt);
    moveRivals(dt);
    audio().setTone(Wave::Saw, 48 + std::fmod(speed, 19.0f) * 5 + speed * 0.9f, 0.15f);
    setScore(static_cast<int>(position) + passed * 200);
    const int reached = static_cast<int>(position / stageLength);
    if (reached > stage) {
      stage = reached;
      if (stage >= stageCount) return arrive();
      static constexpr float extra[] = {54, 46, 40};
      timeLeft += extra[option("time")];
      say("Checkpoint");
      audio().play(sounds::win);
    }
    if ((timeLeft -= dt) > 0) return;
    timeLeft = 0;
    if (speed > 1.5f) return;  // The car rolls out.
    end("Out of time in stage " + std::to_string(stage + 1));
  }

  void draw(Painter& painter) override {
    drawSky(painter);
    drawRoad(painter);
    drawOwnCar(painter);
    drawPanel(painter);
  }

  void onPause() override { audio().setTone(Wave::Saw, 60, 0); }
  std::string statusLine() const override { return std::string(landscapes[std::min(stage, stageCount - 1)].name) + ", stage " + std::to_string(std::min(stage + 1, stageCount)) + " of 5, position " + std::to_string(place()); }

 private:
  struct Piece {
    float bend = 0;    // Curvature: 1 / radius
    float height = 0;
  };
  struct Rival {
    float at = 0, across = 0, goal = 0, speed = 0, pace = 0.8f, thinks = 0;
    uint16_t color = 0;
    bool isRacing = false, wasAhead = true;
  };
  struct Edge {
    float x, y, half, scale;
  };

  // ---- The road ----

  void layRoad() {
    GameRandom dice(option("route") == 0 ? 20260 : random().next());
    road.assign(static_cast<size_t>(stageCount * stagePieces + visiblePieces + 4), {});
    float slope = 0, height = 0;
    size_t at = 0;
    while (at < road.size()) {
      const Landscape& land = landscapes[std::min(static_cast<int>(at) / stagePieces, stageCount - 1)];
      const int length = dice.whole(26, 64);
      const bool isStraight = at < 40 || dice.chance(0.25f);
      const float bend = isStraight ? 0 : (dice.chance(0.5f) ? 1.0f : -1.0f) * dice.between(0.0014f, 0.0046f) * land.bends;
      const float goal = at < 20 ? 0 : dice.between(-0.055f, 0.055f) * land.hills;
      for (int index = 0; index < length && at < road.size(); ++index, ++at) {
        const float share = static_cast<float>(index) / static_cast<float>(length);
        slope = mix(slope, height > 45 ? -0.04f : height < -45 ? 0.04f : goal, 0.06f);
        height += slope * pieceLength;
        road[at] = {bend * smoothStep(std::min({1.0f, share * 4, (1 - share) * 4})), height};
      }
    }
  }

  const Piece& piece(int index) const { return road[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(road.size()) - 1))]; }
  float heightAt(float metres) const {
    const float at = metres / pieceLength;
    const int index = static_cast<int>(at);
    return mix(piece(index).height, piece(index + 1).height, at - static_cast<float>(index));
  }

  // ---- Driving ----

  void drive(float dt) {
    const Piece& here = piece(static_cast<int>(position / pieceLength));
    const bool isOff = std::fabs(across) > roadHalf;
    const float slope = (heightAt(position + 5) - heightAt(position)) / 5;
    crashLeft = std::max(0.0f, crashLeft - dt);
    const bool hasPower = timeLeft > 0 && crashLeft <= 0;
    if (hasPower && control.brake < 0.1f) speed += (17 * (1 - speed / topSpeed) + 1.5f) * dt;
    if (!hasPower) speed = approach(speed, 0, 14 * dt);
    speed = approach(speed, 0, control.brake * 34 * dt);
    speed -= slope * 9.81f * dt;
    if (isOff && speed > 22) speed -= (speed - 18) * 1.3f * dt;
    speed = std::clamp(speed, 0.0f, topSpeed);
    // The bend pushes the car outwards with the square of its speed.
    const float push = speed * speed * here.bend * 0.6f;
    lateral = mix(lateral, control.steer * 14 * std::min(1.0f, speed / 24) - push, easing(dt, 0.05f));
    across = std::clamp(across + lateral * dt, position < stageLength ? -14.0f : -24.0f, 24.0f);  // The sea is on the left of the coast road.
    heading += here.bend * speed * dt;
    position += speed * dt;
    isSkidding = std::fabs(push) > 9 && !isOff;
    if (isSkidding && random().chance(0.1f)) audio().play({Wave::Noise, 3400, 3000, 0.07f, 0.13f});
    // Trees and rocks beside the road stop the car.
    if (!isOff || crashLeft > 0) return;
    const int index = static_cast<int>(position / pieceLength);
    Vec2 plant;
    if (hasPlant(index, plant) && std::fabs(plant.x - across) < 1.9f && speed > 8) crash(3);
  }

  void crash(float keptSpeed) {
    speed = std::min(speed, keptSpeed);
    crashLeft = 0.7f;
    audio().play(sounds::explosion);
    say("Crash!");
  }

  void moveRivals(float dt) {
    if (position > nextTraffic && position < stageLength * stageCount - 500) {
      nextTraffic = position + random().between(110, 260);
      Rival car;
      car.at = position + 390;
      car.across = car.goal = (random().below(3) - 1) * 3.6f;
      car.pace = random().between(0.3f, 0.45f);
      car.speed = car.pace * topSpeed;
      car.color = random().chance(0.5f) ? paint::white : paint::steel;
      rivals.add(car);
    }
    for (Rival& car : rivals) {
      const float ahead = car.at - position;
      float wanted = car.pace * topSpeed;
      if (car.isRacing) {
        const float bend = std::fabs(piece(static_cast<int>(car.at / pieceLength) + 6).bend);
        wanted = std::min(wanted, std::sqrt(11 / std::max(bend, 0.0008f)));
        wanted *= ahead > 250 ? 0.86f : ahead < -60 ? 1.08f : 1;  // Keeps the field together.
      }
      if ((car.thinks -= dt) <= 0) {
        car.thinks = random().between(1.5f, 4.0f);
        if (car.isRacing || random().chance(0.2f)) car.goal = (random().below(3) - 1) * 3.6f;
      }
      const auto avoid = [&](float otherAt, float otherAcross, float otherSpeed) {
        const float gap = otherAt - car.at;
        if (gap <= 0 || gap > 24 || std::fabs(otherAcross - car.across) > 2.4f || otherSpeed > car.speed + 3) return;
        car.goal = otherAcross > 1 ? -3.6f : otherAcross < -1 ? 3.6f : car.across > otherAcross ? 3.6f : -3.6f;
        if (gap < 11) wanted = std::min(wanted, otherSpeed - 2);
      };
      for (const Rival& other : rivals) {
        if (&other != &car) avoid(other.at, other.across, other.speed);
      }
      avoid(position, across, speed);
      car.speed = approach(car.speed, wanted, (car.speed < wanted ? 15 : 24) * dt);
      car.across = approach(car.across, car.goal, 3.6f * dt);
      car.at += car.speed * dt;
      const float gap = car.at - position;
      if (std::fabs(gap) < 4.3f && std::fabs(car.across - across) < 1.95f && crashLeft <= 0) {
        if (gap > 0 && speed > car.speed) {
          speed = car.speed * 0.7f;
          car.speed += 5;
        } else {
          car.speed = std::max(0.0f, speed - 4);
        }
        lateral += across > car.across ? 5 : -5;
        audio().play(sounds::hit);
        crashLeft = 0.12f;
      }
      if (car.wasAhead && gap < -5) {
        car.wasAhead = false;
        if (car.isRacing) ++passed;
        audio().play({Wave::Triangle, 500, 900, 0.08f, 0.25f});
      } else if (!car.wasAhead && gap > 5) {
        car.wasAhead = true;
        if (car.isRacing) --passed;
      }
    }
    rivals.removeIf([this](const Rival& car) { return !car.isRacing && car.at < position - 60; });
  }

  int place() const {
    return 1 + static_cast<int>(std::count_if(rivals.begin(), rivals.end(), [this](const Rival& car) { return car.isRacing && car.at > position; }));
  }

  void arrive() {
    addScore(static_cast<int>(timeLeft) * 50 + (12 - place()) * 500);
    audio().play(sounds::win);
    end("Finished in position " + std::to_string(place()));
  }

  void end(std::string text) {
    audio().setTone(Wave::Saw, 60, 0);
    audio().stopTune();
    finish(std::move(text));
  }

  void say(std::string text) {
    message = std::move(text);
    messageLeft = 1.5f;
  }

  // Where something stands beside this piece of the road: metres to the side, size. The same every time it is asked.
  static bool hasPlant(int index, Vec2& plant) {
    GameRandom dice(static_cast<uint32_t>(index) * 2654435761u + 99);
    dice.next();
    const float side = dice.chance(0.5f) ? 1 : -1;
    plant = {side * dice.between(9.5f, 26), dice.between(0.8f, 1.25f)};
    return dice.chance(0.42f);
  }

  // ---- Drawing ----

  // Colours change gradually over the last part of each stage.
  void currentLook(int index, const Landscape*& from, const Landscape*& to, float& share) const {
    const int number = std::clamp(index / stagePieces, 0, stageCount - 1);
    from = &landscapes[number];
    to = &landscapes[std::min(number + 1, stageCount - 1)];
    share = std::clamp((static_cast<float>(index % stagePieces) - (stagePieces - 60)) / 60, 0.0f, 1.0f);
    if (index >= stagePieces * stageCount) share = 0;
  }

  int horizonLine() const { return static_cast<int>(static_cast<float>(height()) * 0.4f); }

  void drawSky(Painter& painter) const {
    const Landscape *from, *to;
    float share;
    currentLook(static_cast<int>(position / pieceLength), from, to, share);
    const int horizon = horizonLine() + 26;
    painter.gradient(0, horizon, blend(from->skyTop, to->skyTop, share), blend(from->skyLow, to->skyLow, share));
    const bool isNight = std::min(stage, stageCount - 1) == stageCount - 1;
    const float turn = heading * 260;
    if (isNight) {
      GameRandom dice(5);
      for (int star = 0; star < 50; ++star) {
        const float x = std::fmod(std::fmod(dice.between(0, 700) - turn * 0.5f, 700.0f) + 700, 700.0f);
        painter.dot(static_cast<int>(x), dice.below(horizon - 40), paint::fog);
      }
    }
    const float sun = std::fmod(std::fmod(330 - turn * 0.6f, 1100.0f) + 1100, 1100.0f);
    painter.fillCircle(sun, 74, isNight ? 15 : 22, isNight ? paint::white : rgb(0xFFF3C4));
    const uint16_t mountain = blend(from->mountain, to->mountain, share);
    for (int column = 0; column < width(); column += 2) {
      const float angle = (static_cast<float>(column) + turn) * 0.012f;
      const float rise = isNight ? 10 + 34 * std::fabs(std::sin(std::floor(angle * 6) * 12.9f)) : 20 + 15 * std::sin(angle * 1.9f) + 9 * std::sin(angle * 4.7f + 1) + 4 * std::sin(angle * 11);
      painter.fillBox(column, horizon - static_cast<int>(rise), 2, static_cast<int>(rise) + 2, mountain);
    }
  }

  void drawRoad(Painter& painter) {
    const float focus = static_cast<float>(width()) * 0.62f, from = position - cameraBack, eye = heightAt(position) + cameraHeight, middle = static_cast<float>(width()) / 2;
    const auto horizon = static_cast<float>(horizonLine());
    const int first = static_cast<int>(std::floor(from / pieceLength));
    const float bump = std::fabs(across) > roadHalf && speed > 5 ? std::sin(clock * 47) * 2 : 0;
    float offset = -across * 0.93f, direction = 0;
    // The bend of the piece the car is on counts from the car on, not from where the piece begins.
    direction -= piece(first).bend * (from - static_cast<float>(first) * pieceLength);
    int covered = height();  // Rows from here down are finished.
    Edge near = {}, far;
    for (int index = 0; index <= visiblePieces; ++index) {
      const float depth = std::max(0.9f, static_cast<float>(first + index) * pieceLength - from);
      const float scale = focus / depth;
      far = {middle + offset * scale, horizon - (piece(first + index).height - eye) * scale + bump, roadHalf * scale, scale};
      direction += piece(first + index).bend * pieceLength;
      offset += direction * pieceLength;
      edges[index] = far;
      covers[index] = covered;
      if (index > 0) covered = drawPiece(painter, near, far, first + index - 1, covered);
      near = far;
    }
    // The sky that shows below the highest hill is covered already; what stands on the road is drawn from far to near.
    for (int index = visiblePieces - 1; index >= 0; --index) {
      const int number = first + index;
      Painter clipped(painter.row(0), width(), std::clamp(covers[index], 0, height()));
      if (edges[index].scale < focus / (cameraBack + 1)) drawBeside(clipped, edges[index], number);  // Nothing between the camera and the car
      for (const Rival& car : rivals) {
        if (static_cast<int>(std::floor(car.at / pieceLength)) != number) continue;
        const float share = car.at / pieceLength - static_cast<float>(number);
        const float depth = car.at - from;
        if (depth < 1.5f) continue;
        // Between two edges, perspective is linear in 1 / depth, which scale already is.
        const float scale = focus / depth, along = edges[index + 1].scale == edges[index].scale ? share : (scale - edges[index].scale) / (edges[index + 1].scale - edges[index].scale);
        const float x = mix(edges[index].x, edges[index + 1].x, along) + car.across * scale, y = mix(edges[index].y, edges[index + 1].y, along);
        drawCar(clipped, x, y, scale, car.color, (car.across - across) * 0.02f, false, std::min(number / stagePieces, stageCount - 1) == stageCount - 1);
      }
    }
  }

  int drawPiece(Painter& painter, const Edge& near, const Edge& far, int number, int covered) const {
    const int top = std::max(0, static_cast<int>(std::ceil(far.y))), bottom = std::min(covered, static_cast<int>(std::ceil(near.y)));
    if (top >= bottom) return covered;
    const Landscape *from, *to;
    float share;
    currentLook(number, from, to, share);
    const bool isLight = (number / 3) % 2;
    const uint16_t ground = isLight ? blend(from->groundLight, to->groundLight, share) : blend(from->ground, to->ground, share);
    const uint16_t road = isLight ? blend(from->roadLight, to->roadLight, share) : blend(from->road, to->road, share);
    const uint16_t kerb = isLight ? paint::white : paint::red;
    const bool isCoast = number < stagePieces, isLine = number % stagePieces < 2 && number > 5, hasDash = number % 4 < 2;
    const float step = 1 / (near.y - far.y);
    for (int y = top; y < bottom; ++y) {
      const float along = std::clamp((static_cast<float>(y) - far.y) * step, 0.0f, 1.0f);
      const float x = mix(far.x, near.x, along), half = mix(far.half, near.half, along);
      const int left = static_cast<int>(x - half), right = static_cast<int>(x + half), edge = std::max(1, static_cast<int>(half * 0.09f));
      painter.fillBox(0, y, left - edge, 1, ground);
      painter.fillBox(right + edge, y, width() - right - edge, 1, ground);
      if (isCoast) painter.fillBox(0, y, static_cast<int>(x - half * 2.6f), 1, (y + static_cast<int>(clock * 6)) % 9 < 1 ? rgb(0x7CC4E8) : rgb(0x2E86C1));
      painter.fillBox(left - edge, y, edge, 1, kerb);
      painter.fillBox(right, y, edge, 1, kerb);
      painter.fillBox(left, y, right - left, 1, isLine ? paint::white : road);
      if (hasDash && half > 14) {
        const int mark = std::max(1, static_cast<int>(half * 0.022f));
        painter.fillBox(static_cast<int>(x - half / 3) - mark, y, 2 * mark, 1, paint::fog);
        painter.fillBox(static_cast<int>(x + half / 3) - mark, y, 2 * mark, 1, paint::fog);
      }
    }
    return top;
  }

  void drawBeside(Painter& painter, const Edge& edge, int number) const {
    if (number % stagePieces == 0 && number > 0) {  // The gate at the end of a stage
      const float half = edge.half * 1.15f, tall = 5.2f * edge.scale, thick = std::max(1.0f, 0.5f * edge.scale);
      painter.fillBox({edge.x - half - thick, edge.y - tall, thick, tall}, paint::white);
      painter.fillBox({edge.x + half, edge.y - tall, thick, tall}, paint::white);
      painter.fillBox({edge.x - half, edge.y - tall, 2 * half, thick * 2.2f}, number / stagePieces == stageCount ? paint::green : paint::amber);
    }
    const float bend = piece(number + 4).bend;
    if (std::fabs(bend) > 0.0026f && number % 5 == 0) {  // Arrows on the outside of tight bends
      const float side = bend > 0 ? -1 : 1, size = 1.5f * edge.scale, x = edge.x + side * edge.half * 1.28f;
      painter.fillBox({x - size * 0.6f, edge.y - size * 1.7f, size * 1.2f, size}, paint::amber);
      const Vec2 tip = {x - side * size * 0.4f, edge.y - size * 1.2f};
      painter.fillTriangle(tip, tip + Vec2{side * size * 0.7f, -size * 0.35f}, tip + Vec2{side * size * 0.7f, size * 0.35f}, paint::black);
      painter.fillBox({x - size * 0.06f, edge.y - size * 0.7f, std::max(1.0f, size * 0.12f), size * 0.7f}, paint::steel);
    }
    Vec2 plant;
    if (!hasPlant(number, plant)) return;
    if (number < stagePieces && plant.x < 0) plant.x = std::max(plant.x, -13.0f);  // Not in the water.
    const float x = edge.x + plant.x * edge.scale, y = edge.y, size = plant.y * edge.scale;
    if (x < -8 * size || x > static_cast<float>(width()) + 8 * size) return;
    switch (landscapes[std::clamp(number / stagePieces, 0, stageCount - 1)].plant) {
      case Plant::Palm:
        painter.line(x, y, x + size * 0.5f, y - size * 5, rgb(0x8B6A43), std::max(1, static_cast<int>(size * 0.35f)));
        for (int leaf = 0; leaf < 6; ++leaf) {
          const float turn = -pi * 1.1f + static_cast<float>(leaf) * pi * 1.2f / 5;
          const Vec2 crown = {x + size * 0.5f, y - size * 5}, tip = crown + Vec2{std::cos(turn) * size * 2.2f, std::sin(turn) * size * 1.4f + size * 0.7f}, bow = (crown + tip) * 0.5f - Vec2{0, size * 0.75f};
          painter.fillTriangle(crown, tip, bow, leaf % 2 ? rgb(0x2C8A4B) : rgb(0x3FA85E));
        }
        break;
      case Plant::Cactus: {
        const uint16_t green = rgb(0x4E8A3C);
        painter.fillRounded(static_cast<int>(x - size * 0.35f), static_cast<int>(y - size * 3.4f), static_cast<int>(size * 0.7f) + 1, static_cast<int>(size * 3.4f) + 1, static_cast<int>(size * 0.35f), green);
        painter.fillBox({x - size * 1.1f, y - size * 1.9f, size * 2.2f, size * 0.45f}, green);
        painter.fillBox({x - size * 1.1f, y - size * 2.8f, size * 0.45f, size * 1.1f}, green);
        painter.fillBox({x + size * 0.65f, y - size * 2.5f, size * 0.45f, size * 0.9f}, green);
        break;
      }
      case Plant::Pine:
      case Plant::SnowPine: {
        const bool isWhite = number / stagePieces == 3;
        painter.fillBox({x - size * 0.2f, y - size, size * 0.4f, size}, rgb(0x5B4028));
        for (int layer = 0; layer < 3; ++layer) {
          const float base = y - size * (0.7f + 1.25f * static_cast<float>(layer)), half = size * (1.5f - 0.35f * static_cast<float>(layer));
          painter.fillTriangle({x - half, base}, {x + half, base}, {x, base - size * 2}, rgb(0x1F5E3C));
          if (isWhite) painter.fillTriangle({x - half * 0.5f, base - size}, {x + half * 0.5f, base - size}, {x, base - size * 2}, paint::white);
        }
        break;
      }
      case Plant::Tower: {
        const float half = size * 2.6f, tall = size * (6 + 5 * (plant.y - 0.8f));
        painter.fillBox({x - half, y - tall, 2 * half, tall}, rgb(0x202842));
        if (size < 2.5f) break;
        for (int window = 0; window < 15; ++window) {
          if ((window * 7 + number * 3) % 5 < 2) continue;
          painter.fillBox({x - half + half * (0.25f + 0.6f * static_cast<float>(window % 3)), y - tall + tall * (0.08f + 0.18f * static_cast<float>(window / 3)), half * 0.35f, tall * 0.09f}, window % 4 ? paint::amber : paint::cyan);
        }
        break;
      }
    }
  }

  // The car from behind; y is where its wheels touch the road.
  static void drawCar(Painter& painter, float x, float y, float scale, uint16_t color, float lean, bool isBraking, bool isDark) {
    const float half = 0.95f * scale;
    const auto box = [&](float left, float top, float right, float bottom, uint16_t fill, int radius = 0) {
      const int px = static_cast<int>(x + left * half), py = static_cast<int>(y - top * half), w = std::max(1, static_cast<int>((right - left) * half)), h = std::max(1, static_cast<int>((top - bottom) * half));
      radius > 0 ? painter.fillRounded(px, py, w, h, radius, fill) : painter.fillBox(px, py, w, h, fill);
    };
    if (half < 2) return box(-1, 1.1f, 1, 0, color);
    const int corner = static_cast<int>(half * 0.2f);
    box(-1.05f, 0.12f, 1.05f, -0.04f, shade(paint::black, 1));
    box(-1, 0.5f, -0.6f, 0, rgb(0x0A0C0F), corner / 2);
    box(0.6f, 0.5f, 1, 0, rgb(0x0A0C0F), corner / 2);
    box(-0.72f - lean, 1.32f, 0.72f - lean, 0.6f, shade(color, 0.75f), corner);
    box(-0.6f - lean, 1.22f, 0.6f - lean, 0.8f, rgb(0x15232F), corner / 2);
    box(-1, 0.86f, 1, 0.22f, color, corner);
    box(-1.05f, 0.98f, 1.05f, 0.87f, shade(color, 0.6f));
    const uint16_t light = isBraking ? paint::red : isDark ? rgb(0xC8323A) : rgb(0x9A2A30);
    box(-0.88f, 0.7f, -0.5f, 0.52f, light);
    box(0.5f, 0.7f, 0.88f, 0.52f, light);
    box(-0.26f, 0.48f, 0.26f, 0.32f, paint::fog);
  }

  void drawOwnCar(Painter& painter) const {
    const float scale = static_cast<float>(width()) * 0.62f / cameraBack, y = static_cast<float>(horizonLine()) + cameraHeight * scale;
    const float shake = crashLeft > 0 ? std::sin(clock * 60) * 5 : speed > 10 ? std::sin(clock * 31) * 0.8f : 0;
    const float x = static_cast<float>(width()) / 2 + across * 0.07f * scale;
    if (isSkidding || (std::fabs(across) > roadHalf && speed > 12)) {
      for (const float side : {-0.8f, 0.8f}) painter.fillCircle(x + side * scale, y, 6 + 5 * std::fabs(std::sin(clock * 23 + side)), isSkidding ? paint::fog : paint::sand);
    }
    drawCar(painter, x, y + shake, scale * 0.92f, paint::cyan, control.steer * 0.12f, control.brake > 0.1f, stage >= stageCount - 1);
  }

  void drawPanel(Painter& painter) const {
    drawHud(painter, std::to_string(score()), std::to_string(place()) + ". of 12", paint::white);
    painter.text(width() / 2, 46, std::to_string(static_cast<int>(std::ceil(timeLeft))), fonts::number, timeLeft < 10 ? paint::red : paint::amber, Align::Center);
    painter.text(width() - 72, height() - 52, std::to_string(static_cast<int>(speed * 3.6f)) + " km/h", fonts::caption, paint::white, Align::Right);
    const int bar = 130, left = 74, top = height() - 40;
    painter.fillRounded(left, top, bar, 8, 4, paint::slate);
    painter.fillRounded(left, top, std::max(8, static_cast<int>(static_cast<float>(bar) * std::min(1.0f, position / (stageLength * stageCount)))), 8, 4, paint::cyan);
    for (int gate = 1; gate < stageCount; ++gate) painter.fillBox(left + bar * gate / stageCount, top, 2, 8, paint::white);
    if (messageLeft > 0) painter.text(width() / 2, 108, message, fonts::title, paint::white, Align::Center);
    const float into = position - static_cast<float>(stage) * stageLength;
    if (into < 150 && stage < stageCount && countdown <= 0 && messageLeft <= 0) painter.text(width() / 2, 108, landscapes[stage].name, fonts::title, paint::white, Align::Center);
    if (countdown > 0) painter.text(width() / 2, 104, std::to_string(static_cast<int>(std::ceil(std::min(3.0f, countdown)))), fonts::numberLarge, paint::amber, Align::Center);
  }

  std::vector<Piece> road;
  Pool<Rival, 28> rivals;
  std::array<Edge, visiblePieces + 1> edges{};
  std::array<int, visiblePieces + 1> covers{};
  DrivingControl control;
  float position = 0, across = 0, lateral = 0, speed = 0, heading = 0, clock = 0, timeLeft = 0, countdown = 0, crashLeft = 0, messageLeft = 0, nextTraffic = 0;
  int stage = 0, passed = 0;
  bool isSkidding = false;
  std::string message;
};

const GameRegistration registration({"horizon", "Horizon Rally", icons::road, GameCategory::Racing, 30, "Five stages from the coast to the city at night, against eleven rivals and the clock.",
                                     "Hold the watch sideways. The car accelerates by itself: drag left and right to steer, slide down to brake. With tilt steering, turn the watch like a wheel and "
                                     "touch the screen to brake. Slow down for bends with arrows. Each checkpoint adds time; when it runs out, the ride is over.",
                                     ScoreKind::Points, {true, 1}, true, false,
                                     {drivingOption(), {"time", "Time limit", {"Relaxed", "Normal", "Tight"}, 1}, {"route", "Route", {"Always the same", "New each time"}}}, [] { return std::make_unique<HorizonGame>(); }, nullptr, drivingTilt});

}  // namespace

}  // namespace cyborg
