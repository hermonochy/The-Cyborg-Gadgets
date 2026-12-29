#include "FlightWorld.h"

#include "../../framework/Game.h"

namespace cyborg {

namespace {

constexpr float noiseAt(uint32_t seed, int x, int z) {
  uint32_t value = seed ^ static_cast<uint32_t>(x) * 374761393u ^ static_cast<uint32_t>(z) * 668265263u;
  value = (value ^ value >> 13) * 1274126177u;
  return static_cast<float>((value ^ value >> 16) & 0xFFFF) / 65535.0f;
}

// Smooth noise from 0 to 1 that repeats after "period" lattice points.
float smoothNoise(uint32_t seed, float x, float z, int period) {
  const int left = static_cast<int>(std::floor(x)), low = static_cast<int>(std::floor(z));
  const float shareX = smoothStep(x - static_cast<float>(left)), shareZ = smoothStep(z - static_cast<float>(low));
  const auto at = [&](int ix, int iz) { return noiseAt(seed, ix & (period - 1), iz & (period - 1)); };
  return mix(mix(at(left, low), at(left + 1, low), shareX), mix(at(left, low + 1), at(left + 1, low + 1), shareX), shareZ);
}

const char* const airportNames[] = {"Oakfield", "Port Linden", "Highmoor", "Cedar Lake", "Sandwick", "Falcon Ridge"};

const Mesh& houseMesh(int kind) {
  static const std::vector<Mesh> meshes = [] {
    std::vector<Mesh> result(4);
    const uint32_t walls[] = {0xE8DCC8, 0xD8C3A5}, roofs[] = {0xA5472F, 0x7A4A3A};
    for (size_t kind = 0; kind < 2; ++kind) {
      Mesh& house = result[kind];
      house.addBox({0, 3, 0}, {6, 3, 8}, rgb(walls[kind]));
      const auto first = static_cast<uint8_t>(house.points.size());
      for (const Vec3& point : {Vec3{-7, 6, -9}, Vec3{7, 6, -9}, Vec3{7, 6, 9}, Vec3{-7, 6, 9}, Vec3{0, 11, -9}, Vec3{0, 11, 9}}) house.points.push_back(point);
      const auto corner = [first](int index) { return static_cast<uint8_t>(first + index); };
      house.addFace({corner(0), corner(3), corner(5), corner(4)}, rgb(roofs[kind]));
      house.addFace({corner(1), corner(4), corner(5), corner(2)}, rgb(roofs[kind]));
      house.addFace({corner(0), corner(4), corner(1)}, rgb(walls[kind]));
      house.addFace({corner(3), corner(2), corner(5)}, rgb(walls[kind]));
    }
    Mesh& hangar = result[2];
    hangar.addBox({0, 5, 0}, {14, 5, 18}, rgb(0xB8C4CC));
    hangar.addBox({0, 11, 0}, {10, 1.5f, 18}, rgb(0x6F8290));
    hangar.addBox({0, 4, 18.3f}, {9, 4, 0.3f}, rgb(0x33414C));
    Mesh& tower = result[3];
    tower.addBox({0, 8, 0}, {3, 8, 3}, rgb(0xE4E8EA));
    tower.addTaper({0, 18, -4.5f}, {4.5f, 2.2f}, {0, 18, 4.5f}, {4.5f, 2.2f}, rgb(0x2F6E8E));
    tower.addBox({0, 20.7f, 0}, {5, 0.6f, 5}, rgb(0xC8443A));
    return result;
  }();
  return meshes[static_cast<size_t>(kind)];
}

}  // namespace

const std::vector<Weather>& weatherTypes() {
  static const std::vector<Weather> types = {{"Fair", 2, 0.25f, 9000, 0x2F78C8, 0xC4DEEF, 1, 4, {0.5f, 0.75f, 0.35f}},
                                             {"Windy", 9, 1.3f, 9500, 0x3A83CE, 0xCFE3EE, 1, 5, {0.4f, 0.8f, -0.3f}},
                                             {"Stormy", 13, 3.2f, 5200, 0x4C5866, 0x8794A0, 0.72f, 9, {0.1f, 1, 0.1f}},
                                             {"Haze", 1, 0.1f, 2600, 0x9DB2C0, 0xCDD6DA, 0.92f, 0, {0.3f, 0.9f, 0.2f}},
                                             {"Evening", 3, 0.3f, 8500, 0x2B3F78, 0xF2A25C, 0.8f, 4, {0.9f, 0.3f, 0.2f}}};
  return types;
}

void FlightWorld::build(uint32_t seed, int weatherChoice) {
  weatherIndex = std::clamp(weatherChoice, 0, static_cast<int>(weatherTypes().size()) - 1);
  GameRandom random(seed * 31 + 17);
  if (heights.empty() || builtFrom != seed) {
    builtFrom = seed;
    raiseLand(seed);
    placeAirports(random);
  }
  paintLand(seed);
  GameRandom sky(seed * 13 + static_cast<uint32_t>(weatherIndex) * 7 + 3);
  const float direction = sky.between(-pi, pi);
  windSpeed = Vec3{std::sin(direction), 0, std::cos(direction)} * weather().wind;
  clouds.clear();
  for (int index = 0; index < weather().clouds * 9; ++index) {
    clouds.push_back({{sky.between(0, period), sky.between(1150, 1700) * (weather().clouds > 8 ? 0.7f : 1), sky.between(0, period)}, sky.between(150, 330), sky.between(1.8f, 4.2f)});
  }
}

void FlightWorld::raiseLand(uint32_t seed) {
  heights.assign(static_cast<size_t>(cells * cells), 0);
  for (int z = 0; z < cells; ++z) {
    for (int x = 0; x < cells; ++x) {
      float height = 0, share = 0.5f, total = 0;
      for (int octave = 0; octave < 5; ++octave) {
        const int points = 8 << octave;
        const float scale = static_cast<float>(points) / cells;
        height += share * smoothNoise(seed + static_cast<uint32_t>(octave) * 101, static_cast<float>(x) * scale, static_cast<float>(z) * scale, points);
        total += share;
        share *= 0.47f;
      }
      height = height / total - 0.44f;  // A third or so lies under water.
      const float ruggedness = smoothStep(std::clamp(smoothNoise(seed + 999, static_cast<float>(x) / 32, static_cast<float>(z) / 32, 8) * 1.7f - 0.45f, 0.0f, 1.0f));
      const float land = std::max(0.0f, height);
      heights[static_cast<size_t>(index(x, z))] = land * 420 + land * land * 7600 * ruggedness;
    }
  }
}

void FlightWorld::placeAirports(GameRandom& random) {
  fields.clear();
  for (int tries = 0; tries < 6000 && fields.size() < std::size(airportNames); ++tries) {
    const float allowance = 1 + static_cast<float>(tries) / 900;  // Less picky the longer it takes
    Airport field;
    field.center = {random.between(0, period), 0, random.between(0, period)};
    field.heading = toRadians(static_cast<float>(random.below(18)) * 10);
    field.length = 900 + 200 * static_cast<float>(fields.size() % 4);
    field.width = fields.size() % 3 == 2 ? 24 : 34;
    field.center.y = heightAt(field.center.x, field.center.z);
    if (field.center.y < 6 || field.center.y > 420) continue;
    bool isUsable = true;
    for (const Airport& other : fields) isUsable &= (nearestCopy(other.center, field.center) - field.center).length() > 6500 / std::sqrt(allowance);
    const Vec3 along = field.along(), side = {along.z, 0, -along.x};
    for (int step = -4; step <= 4 && isUsable; ++step) {
      for (int lane = -1; lane <= 1; ++lane) {
        const Vec3 at = field.center + along * (static_cast<float>(step) * 200) + side * (static_cast<float>(lane) * 220);
        const float height = heightAt(at.x, at.z);
        isUsable &= height > 2 && std::fabs(height - field.center.y) < 45 * allowance;
      }
    }
    if (!isUsable) continue;
    field.name = airportNames[fields.size()];
    fields.push_back(field);
    levelGround(field);
  }
  for (const Airport& field : fields) clearApproach(field);
}

// Visits the land around a runway; tells how far each point lies beyond its ends and beside it.
template <typename Visit>
void FlightWorld::aroundRunway(const Airport& field, Visit&& visit) {
  const Vec3 along = field.along(), side = {along.z, 0, -along.x};
  const int middleX = static_cast<int>(field.center.x / cellSize), middleZ = static_cast<int>(field.center.z / cellSize), reach = 40;
  for (int z = middleZ - reach; z <= middleZ + reach; ++z) {
    for (int x = middleX - reach; x <= middleX + reach; ++x) {
      const Vec3 way = {static_cast<float>(x) * cellSize - field.center.x, 0, static_cast<float>(z) * cellSize - field.center.z};
      visit(heights[static_cast<size_t>(index(x, z))], std::max(0.0f, std::fabs(way.dot(along)) - field.length / 2 - 260), std::max(0.0f, std::fabs(way.dot(side)) - 230), way);
    }
  }
}

void FlightWorld::levelGround(const Airport& field) {
  aroundRunway(field, [&field](float& height, float beyond, float aside, Vec3) { height = mix(field.center.y, height, smoothStep(std::min(1.0f, std::hypot(beyond, aside) / 900))); });
}

// Lowers hills that would stand in the way of an approach, but leaves the ground of other airports alone.
void FlightWorld::clearApproach(const Airport& field) {
  aroundRunway(field, [this, &field](float& height, float beyond, float aside, Vec3 way) {
    const float away = std::hypot(beyond, aside);
    const float highest = field.center.y + 6 + away * (aside < beyond * 0.22f ? 0.030f : 0.30f);
    if (height <= highest) return;
    for (const Airport& other : fields) {
      const Vec3 apart = nearestCopy(field.center + way, other.center) - other.center;
      if (&other != &field && std::hypot(apart.x, apart.z) < other.length / 2 + 420) return;
    }
    height = highest;
  });
}

void FlightWorld::paintLand(uint32_t seed) {
  colors.assign(heights.size(), 0);
  covers.assign(heights.size(), Cover::Water);
  const Vec3 sun = weather().sun.normalized();
  long red = 0, green = 0, blue = 0, counted = 0;
  for (int z = 0; z < cells; ++z) {
    for (int x = 0; x < cells; ++x) {
      const float a = heights[static_cast<size_t>(index(x, z))], b = heights[static_cast<size_t>(index(x + 1, z))], c = heights[static_cast<size_t>(index(x, z + 1))], d = heights[static_cast<size_t>(index(x + 1, z + 1))];
      const float height = (a + b + c + d) / 4, slope = std::max({a, b, c, d}) - std::min({a, b, c, d});
      const float forest = smoothNoise(seed + 5, static_cast<float>(x) / 4, static_cast<float>(z) / 4, cells / 4), patch = noiseAt(seed + 6, x / 2 * 7 + z / 3, z / 3 * 5), village = smoothNoise(seed + 8, static_cast<float>(x) / 8, static_cast<float>(z) / 8, cells / 8);
      Cover cover = Cover::Meadow;
      uint32_t color = 0x4E8B45;
      if (std::max({a, b, c, d}) <= 0.05f) {
        cover = Cover::Water, color = patch > 0.5f ? 0x2B6E9E : 0x2A6A98;
      } else if (height < 5) {
        cover = Cover::Beach, color = 0xCDB98A;
      } else if (height > 1050 || (height > 850 && slope < 60)) {
        cover = Cover::Snow, color = 0xEDF3F7;
      } else if (slope > 62 || height > 720) {
        cover = Cover::Rock, color = patch > 0.5f ? 0x857B70 : 0x7A7167;
      } else if (village > 0.74f && height < 260 && slope < 30) {
        cover = Cover::Village, color = 0x7F9B62;
      } else if (forest > 0.56f) {
        cover = Cover::Forest, color = forest > 0.66f ? 0x2C5E34 : 0x356A3A;
      } else if (height < 330 && slope < 26) {
        static constexpr uint32_t crops[] = {0x6FA04C, 0xC2AE55, 0x5B9147, 0x9FB35A, 0xB08F4E, 0x4F8A43};
        cover = Cover::Field, color = crops[static_cast<int>(patch * 5.99f)];
      } else {
        color = patch > 0.5f ? 0x5B8F4A : 0x548547;
      }
      // Runways need clear surroundings.
      for (const Airport& field : fields) {
        const Vec3 middle = {(static_cast<float>(x) + 0.5f) * cellSize, 0, (static_cast<float>(z) + 0.5f) * cellSize}, way = nearestCopy(middle, field.center) - field.center;
        if (cover != Cover::Water && std::hypot(way.x, way.z) < field.length / 2 + 330) cover = Cover::Meadow, color = 0x5E9A4C;
      }
      const Vec3 normal = Vec3{(a - b + c - d) / 2, cellSize, (a + b - c - d) / 2}.normalized();
      const float light = (cover == Cover::Water ? 0.95f : std::clamp(0.45f + 0.75f * normal.dot(sun), 0.35f, 1.12f)) * weather().light;
      const uint16_t shaded = light > 1 ? mixColors(rgb(color), 0xFFFF, static_cast<int>((light - 1) * 60)) : shade(rgb(color), light);
      colors[static_cast<size_t>(index(x, z))] = shaded;
      covers[static_cast<size_t>(index(x, z))] = cover;
      if ((x & 7) == 0 && (z & 7) == 0) red += shaded >> 11, green += shaded >> 5 & 63, blue += shaded & 31, ++counted;
    }
  }
  average = static_cast<uint16_t>(red / counted << 11 | green / counted << 5 | blue / counted);
}

float FlightWorld::heightAt(float x, float z) const {
  const float column = x / cellSize, row = z / cellSize;
  const int left = static_cast<int>(std::floor(column)), low = static_cast<int>(std::floor(row));
  const float shareX = column - static_cast<float>(left), shareZ = row - static_cast<float>(low);
  const float a = heights[static_cast<size_t>(index(left, low))], b = heights[static_cast<size_t>(index(left + 1, low))], c = heights[static_cast<size_t>(index(left, low + 1))], d = heights[static_cast<size_t>(index(left + 1, low + 1))];
  // The same two triangles that are drawn
  return shareX > shareZ ? a + (b - a) * shareX + (d - b) * shareZ : a + (c - a) * shareZ + (d - c) * shareX;
}

Vec3 FlightWorld::nearestCopy(Vec3 place, Vec3 seenFrom) {
  return {seenFrom.x + std::remainder(place.x - seenFrom.x, period), place.y, seenFrom.z + std::remainder(place.z - seenFrom.z, period)};
}

int FlightWorld::nearestAirport(Vec3 position, int except) const {
  int best = -1;
  float nearest = 1e12f;
  for (int number = 0; number < static_cast<int>(fields.size()); ++number) {
    const float away = (nearestCopy(fields[static_cast<size_t>(number)].center, position) - position).lengthSquared();
    if (number != except && away < nearest) nearest = away, best = number;
  }
  return best;
}

const Airport* FlightWorld::runwayAt(float x, float z) const {
  for (const Airport& field : fields) {
    const Vec3 way = Vec3{x, 0, z} - nearestCopy({field.center.x, 0, field.center.z}, {x, 0, z}), along = field.along();
    if (std::fabs(way.dot(along)) < field.length / 2 && std::fabs(way.x * along.z - way.z * along.x) < field.width / 2 + 2) return &field;
  }
  return nullptr;
}

float FlightWorld::updraft(Vec3 position) const {
  float total = 0;
  for (const Cloud& cloud : clouds) {
    const Vec3 center = nearestCopy(cloud.center, position);
    const float away = std::hypot(center.x - position.x, center.z - position.z) / (cloud.size * 1.1f);
    if (away > 2 || position.y > cloud.center.y + 60) continue;
    // Strong in the middle, sinking around it.
    total += cloud.lift * (std::exp(-away * away * 2.2f) * 1.25f - 0.28f * std::exp(-(away - 1.35f) * (away - 1.35f) * 5));
  }
  const float ground = heightAt(position.x, position.z);
  return total * std::clamp((position.y - ground) / 120, 0.0f, 1.0f);
}

Surroundings FlightWorld::surroundings() const {
  Surroundings around;
  around.groundHeight = [this](float x, float z) { return heightAt(x, z); };
  around.isHard = [this](float x, float z) { return runwayAt(x, z) != nullptr; };
  around.isWater = [this](float x, float z) { return isWater(x, z); };
  around.wind = windSpeed;
  around.turbulence = weather().turbulence;
  return around;
}

Scene3D::Look FlightWorld::look() const {
  Scene3D::Look result;
  result.haze = rgb(weather().haze);
  result.hazeFrom = weather().sight * 0.12f;
  result.hazeTo = weather().sight;
  result.sun = weather().sun;
  return result;
}

// ---- Drawing ----

void FlightWorld::draw(Scene3D& scene, float seconds) const {
  constexpr int largest = 16;
  const Vec3 eye = scene.view().position;
  const int reach = static_cast<int>(weather().sight / (largest * cellSize)) + 1;
  const int middleX = static_cast<int>(std::floor(eye.x / (largest * cellSize))), middleZ = static_cast<int>(std::floor(eye.z / (largest * cellSize)));
  for (int z = middleZ - reach; z <= middleZ + reach; ++z) {
    for (int x = middleX - reach; x <= middleX + reach; ++x) drawTile(scene, x * largest, z * largest, largest);
  }
  drawCover(scene);
  for (const Airport& field : fields) drawAirport(scene, field, seconds);
  drawClouds(scene);
}

// Tiles are divided into four as long as they are close, so that distant land needs few triangles.
void FlightWorld::drawTile(Scene3D& scene, int x, int z, int size) const {
  const Vec3 eye = scene.view().position;
  const float width = static_cast<float>(size) * cellSize, left = static_cast<float>(x) * cellSize, low = static_cast<float>(z) * cellSize;
  const float ground = heights[static_cast<size_t>(index(x + size / 2, z + size / 2))];
  const Vec3 center = {left + width / 2, ground, low + width / 2};
  if (!scene.canSee(center, width * 0.75f + 260)) return;
  const float away = std::max(std::fabs(center.x - eye.x), std::fabs(center.z - eye.z)) - width / 2;
  if (size > 1 && away < width * 3.2f) {
    const int half = size / 2;
    drawTile(scene, x, z, half);
    drawTile(scene, x + half, z, half);
    drawTile(scene, x, z + half, half);
    drawTile(scene, x + half, z + half, half);
    return;
  }
  const auto corner = [&](int dx, int dz) { return Vec3{left + static_cast<float>(dx) * cellSize, heights[static_cast<size_t>(index(x + dx, z + dz))], low + static_cast<float>(dz) * cellSize}; };
  const Vec3 a = corner(0, 0), b = corner(size, 0), c = corner(0, size), d = corner(size, size), ahead = scene.view().attitude.forward;
  const float depth = std::max(0.0f, std::max({a.dot(ahead), b.dot(ahead), c.dot(ahead), d.dot(ahead)}) - eye.dot(ahead));
  const uint16_t color = colors[static_cast<size_t>(index(x + size / 2, z + size / 2))];
  if (a.y + d.y == b.y + c.y) {
    const Vec3 corners[] = {a, c, d, b};
    scene.polygon(corners, 4, color, depth);
    return;
  }
  scene.triangle(a, d, b, color, depth);
  scene.triangle(a, c, d, mixColors(color, 0, 1), depth);
}

void FlightWorld::drawCover(Scene3D& scene) const {
  const Vec3 eye = scene.view().position, right = scene.view().attitude.right;
  const Vec3 side = Vec3{right.x, 0, right.z}.normalized();
  constexpr int reach = 9;
  const int middleX = static_cast<int>(std::floor(eye.x / cellSize)), middleZ = static_cast<int>(std::floor(eye.z / cellSize));
  const float light = weather().light;
  const uint16_t bright = shade(rgb(0x3F7D45), light), dark = shade(rgb(0x27542F), light);
  int shown = 0;
  for (int z = middleZ - reach; z <= middleZ + reach; ++z) {
    for (int x = middleX - reach; x <= middleX + reach; ++x) {
      const Cover cover = covers[static_cast<size_t>(index(x, z))];
      const bool hasTrees = cover == Cover::Forest || cover == Cover::Meadow || cover == Cover::Field, isVillage = cover == Cover::Village;
      if (!hasTrees && !isVillage) continue;
      const Vec3 center = {(static_cast<float>(x) + 0.5f) * cellSize, heights[static_cast<size_t>(index(x, z))], (static_cast<float>(z) + 0.5f) * cellSize};
      if (!scene.canSee(center, cellSize)) continue;
      const float away = (center - eye).length();
      GameRandom dice(static_cast<uint32_t>(index(x, z)) * 2654435761u + 11);
      dice.next();
      const int count = isVillage ? 4 : cover == Cover::Forest ? (away < 500 ? 9 : 4) : dice.below(2);
      for (int number = 0; number < count && shown < 260; ++number, ++shown) {
        Vec3 at = {(static_cast<float>(x) + dice.unit()) * cellSize, 0, (static_cast<float>(z) + dice.unit()) * cellSize};
        at.y = heightAt(at.x, at.z);
        const float size = dice.between(9, 17), turn = dice.between(-pi, pi);
        if (isVillage && away < 1000) {
          scene.mesh(houseMesh(number & 1), at, Rotation::fromAngles(turn, 0, 0));
        } else {
          const Vec3 top = at + Vec3{0, size, 0};
          scene.triangle(at - side * (size * 0.33f), top, at, bright);
          scene.triangle(at, top, at + side * (size * 0.33f), dark);
        }
      }
    }
  }
  // Tufts close by show how fast and how high one flies.
  if (eye.y - heightAt(eye.x, eye.z) > 90) return;
  constexpr float grid = 14;
  const int column = static_cast<int>(std::floor(eye.x / grid)), row = static_cast<int>(std::floor(eye.z / grid));
  for (int z = row - 11; z <= row + 11; ++z) {
    for (int x = column - 11; x <= column + 11; ++x) {
      const float px = (static_cast<float>(x) + noiseAt(3, x, z)) * grid, pz = (static_cast<float>(z) + noiseAt(4, x, z)) * grid;
      const Vec3 at = {px, heightAt(px, pz) + 0.1f, pz};
      if (!scene.canSee(at, 2) || at.y < 0.3f || runwayAt(px, pz)) continue;
      const uint16_t ground = colors[static_cast<size_t>(index(static_cast<int>(std::floor(px / cellSize)), static_cast<int>(std::floor(pz / cellSize))))];
      scene.line(at, at + Vec3{0, 0.9f, 0} + side * 0.5f, mixColors(ground, 0, 9), 1);
    }
  }
}

void FlightWorld::drawAirport(Scene3D& scene, const Airport& field, float seconds) const {
  const Vec3 eye = scene.view().position, center = nearestCopy(field.center, eye) + Vec3{0, 0.06f, 0};
  const float away = (center - eye).length();
  if (away > std::min(weather().sight, 8500.0f) || !scene.canSee(center, field.length / 2 + 200)) return;
  const Vec3 along = field.along(), side = {along.z, 0, -along.x}, ahead = scene.view().attitude.forward;
  const float light = weather().light;
  const uint16_t surface = shade(rgb(0x5A6068), light), marking = shade(paint::white, light);
  const auto strip = [&](float from, float to, float left, float right, uint16_t color, float depth) {
    const Vec3 corners[] = {center + along * from + side * left, center + along * to + side * left, center + along * to + side * right, center + along * from + side * right};
    scene.polygon(corners, 4, color, depth);
  };
  const int pieces = away < 3000 ? 10 : 4;
  const float piece = field.length / static_cast<float>(pieces), half = field.width / 2;
  for (int number = 0; number < pieces; ++number) {
    const float from = -field.length / 2 + piece * static_cast<float>(number), to = from + piece;
    const float depth = std::max(0.5f, std::min((center + along * from - eye).dot(ahead), (center + along * to - eye).dot(ahead)) - half - 6);
    strip(from, to, -half, half, surface, depth);
    if (away > 3500) continue;
    for (float dash = from + piece * 0.1f; dash < to - 20; dash += 50) strip(dash, dash + 22, -0.6f, 0.6f, marking, depth - 0.2f);
    if (number == 0 || number == pieces - 1) {
      const float start = number == 0 ? from + 8 : to - 38;
      for (int bar = 0; bar < 6; ++bar) {
        const float left = -half + 2 + (field.width - 4) / 6 * static_cast<float>(bar);
        strip(start, start + 30, left + 0.8f, left + (field.width - 4) / 6 - 0.8f, marking, depth - 0.2f);
      }
    }
    // Lights along the edges
    for (const float edge : {-half - 1, half + 1}) scene.disc(center + along * from + side * edge + Vec3{0, 0.5f, 0}, 0.5f, paint::yellow, depth - 0.3f);
  }
  // A row of lights leads to each threshold; a flash runs along it.
  const float dot = std::max(0.8f, away * 0.0016f);
  for (const float end : {-1.0f, 1.0f}) {
    for (int lamp = 1; lamp <= 8; ++lamp) {
      const bool isFlash = static_cast<int>(seconds * 14) % 16 == 8 - lamp;
      const Vec3 at = center + along * (end * (field.length / 2 + 55 * static_cast<float>(lamp)));
      scene.disc({at.x, heightAt(at.x, at.z) + 1, at.z}, isFlash ? dot * 2 : dot, isFlash ? paint::white : rgb(0xFFE7B0), std::max(1.0f, (at - eye).dot(ahead) - 90));
    }
  }
  // Four lights beside each threshold: two white and two red ones mean that the approach has the right slope.
  for (const float end : {-1.0f, 1.0f}) {
    const Vec3 base = center + along * (end * (field.length / 2 - 180)) - side * (end * -(half + 14));
    const Vec3 way = eye - base;
    if (way.dot(along * end) < 0 || away > 6500) continue;
    const float slope = toDegrees(std::atan2(way.y, std::hypot(way.x, way.z)));
    for (int lamp = 0; lamp < 4; ++lamp) {
      const bool isWhite = slope > 2.6f + 0.45f * static_cast<float>(lamp);
      scene.disc(base - side * (end * -9.0f * static_cast<float>(lamp)) + Vec3{0, 1.2f, 0}, std::max(1.3f, away * 0.0020f), isWhite ? paint::white : paint::red, std::max(1.0f, away - 60));
    }
  }
  if (away > 4500) return;
  const Rotation facing = Rotation::fromAngles(field.heading - pi / 2, 0, 0);
  const Vec3 apron = center + side * (half + 95);
  scene.mesh(houseMesh(2), apron + along * 60, facing);
  scene.mesh(houseMesh(2), apron + along * 110, facing);
  scene.mesh(houseMesh(3), apron - along * 10, facing);
  // The wind sock points where the wind blows to.
  const Vec3 mast = center + side * (half + 40) + along * (field.length * 0.3f), top = mast + Vec3{0, 8, 0};
  const float strength = std::min(1.0f, windSpeed.length() / 11);
  const Vec3 sock = top + windSpeed.normalized() * (7 * strength) + Vec3{0, -5 * (1 - strength) + std::sin(seconds * 5) * 0.3f, 0};
  scene.line(mast, top, paint::white, 1);
  scene.line(top, sock, paint::orange, 2);
}

void FlightWorld::drawClouds(Scene3D& scene) const {
  const Vec3 eye = scene.view().position;
  const uint16_t bright = shade(mixColors(rgb(weather().haze), paint::white, 24), 0.6f + 0.4f * weather().light), dark = mixColors(bright, rgb(0x6C7C8C), 12);
  for (const Cloud& cloud : clouds) {
    const Vec3 center = nearestCopy(cloud.center, eye);
    if (!scene.canSee(center, cloud.size * 2) || (center - eye).length() < cloud.size * 0.8f) continue;
    const float size = cloud.size;
    const float depth = std::max(1.0f, (center - eye).dot(scene.view().attitude.forward));
    scene.disc(center + Vec3{size * 0.2f, -size * 0.12f, 0}, size * 0.62f, dark, depth);
    scene.disc(center + Vec3{-size * 0.75f, -size * 0.02f, size * 0.3f}, size * 0.48f, dark, depth);
    scene.disc(center + Vec3{size * 0.8f, 0, -size * 0.4f}, size * 0.45f, bright, depth);
    scene.disc(center + Vec3{-size * 0.6f, size * 0.12f, size * 0.2f}, size * 0.42f, bright, depth);
    scene.disc(center + Vec3{0, size * 0.18f, 0}, size * 0.56f, bright, depth);
  }
}

// ---- Aircraft ----

const Mesh& aircraftMesh(int type, bool hasGearDown) {
  static const std::vector<Mesh> meshes = [] {
    std::vector<Mesh> result;
    static constexpr uint32_t colors[] = {0xF2F6F8, 0xF2B632, 0xE5484D, 0xB9C6D0, 0xF7FAFC}, accents[] = {0x2F7FD0, 0x2F6B3C, 0xF2F6F8, 0x2B4F7F, 0xE5484D};
    for (size_t number = 0; number < aircraftTypes().size(); ++number) {
      for (const bool hasGear : {false, true}) {
        const AircraftType& type = aircraftTypes()[number];
        const uint16_t body = rgb(colors[number]), accent = rgb(accents[number]), glass = rgb(0x1D3B52), metal = rgb(0x5C6B76);
        const float length = type.length, half = type.span / 2, thick = length * 0.075f;
        const bool isJet = type.power == 0 && type.hasEngine(), isHigh = number == 0 || number == 1, isGlider = !type.hasEngine();
        Mesh mesh;
        // Fuselage: tail, middle and nose
        mesh.addTaper({0, thick * 0.5f, -length * 0.5f}, {thick * 0.25f, thick * 0.35f}, {0, 0, -length * 0.02f}, {thick, thick * 1.1f}, body);
        mesh.addTaper({0, 0, -length * 0.02f}, {thick, thick * 1.1f}, {0, 0, length * 0.24f}, {thick, thick}, accent);
        mesh.addTaper({0, 0, length * 0.24f}, {thick, thick}, {0, -thick * 0.15f, length * 0.5f}, {thick * (isJet || isGlider ? 0.15f : 0.55f), thick * (isJet || isGlider ? 0.15f : 0.55f)}, body);
        mesh.addTaper({0, thick * 1.1f, -length * 0.06f}, {thick * 0.7f, thick * 0.3f}, {0, thick * 1.05f, length * 0.17f}, {thick * 0.55f, thick * 0.2f}, glass);
        // Wings, as thin plates that can be seen from both sides
        const auto plate = [&mesh](std::vector<Vec3> corners, uint16_t color) {
          Mesh::Face face;
          face.color = color;
          face.isTwoSided = true;
          for (const Vec3& corner : corners) {
            face.corners.push_back(static_cast<uint8_t>(mesh.points.size()));
            mesh.points.push_back(corner);
          }
          mesh.faces.push_back(std::move(face));
        };
        const float chord = type.wingArea / type.span, height = isHigh ? thick * 1.35f : -thick * 0.4f, rise = half * (isHigh ? 0.02f : 0.07f), sweep = isJet ? chord * 1.0f : 0, tip = isJet ? 0.35f : isGlider ? 0.5f : 0.8f;
        for (const float way : {-1.0f, 1.0f}) {
          const float root = way * thick * 0.8f, end = way * half, inner = way * half * 0.72f;
          const Vec3 a = {root, height, chord * 0.45f}, b = {inner, height + rise * 0.72f, chord * 0.45f - sweep * 0.72f}, c = {end, height + rise, chord * 0.45f * tip - sweep}, d = {end, height + rise, -chord * 0.55f * tip - sweep};
          const Vec3 e = {inner, height + rise * 0.72f, -chord * 0.55f - sweep * 0.72f * 0.6f}, f = {root, height, -chord * 0.55f};
          plate({a, b, e, f}, body);
          plate({b, c, d, e}, accent);
          plate({{way * thick * 0.2f, thick * 0.7f, -length * 0.38f}, {way * half * 0.36f, thick * 0.75f, -length * 0.42f}, {way * half * 0.36f, thick * 0.75f, -length * 0.49f}, {way * thick * 0.2f, thick * 0.7f, -length * 0.49f}}, body);
        }
        plate({{0, thick * 0.6f, -length * 0.34f}, {0, length * 0.19f, -length * 0.46f}, {0, length * 0.19f, -length * 0.52f}, {0, thick * 0.4f, -length * 0.5f}}, accent);
        if (hasGear) {
          const FlightModel model(type);
          const float below = -model.wheelsBelow(), track = model.wheelTrack();
          for (const Vec3 wheel : {Vec3{-track, below + 0.35f, -length * 0.06f}, Vec3{track, below + 0.35f, -length * 0.06f}, Vec3{0, below + 0.35f, length * 0.24f}}) {
            plate({{wheel.x * 0.4f - 0.07f, -thick, wheel.z}, {wheel.x * 0.4f + 0.07f, -thick, wheel.z}, {wheel.x + 0.07f, wheel.y, wheel.z}, {wheel.x - 0.07f, wheel.y, wheel.z}}, metal);
            mesh.addBox(wheel, {0.12f, 0.35f, 0.35f}, rgb(0x15191D));
          }
        }
        result.push_back(std::move(mesh));
      }
    }
    return result;
  }();
  return meshes[static_cast<size_t>(type * 2 + (hasGearDown ? 1 : 0))];
}

}  // namespace cyborg
