#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "../../graphics/Painter.h"

// Reusable parts of game worlds. Each game picks what it needs.
namespace cyborg {

// Small, quick and repeatable: the same seed always gives the same world.
class GameRandom {
 public:
  explicit GameRandom(uint32_t startSeed = 1) { seed(startSeed); }
  void seed(uint32_t value) { state = value ? value : 0x9E3779B9; }
  uint32_t next() {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
  }
  float unit() { return static_cast<float>(next() >> 8) / 16777216.0f; }  // 0 up to but not including 1
  float between(float low, float high) { return low + (high - low) * unit(); }
  int below(int count) { return static_cast<int>(static_cast<uint64_t>(next()) * static_cast<uint32_t>(count) >> 32); }
  int whole(int low, int high) { return low + below(high - low + 1); }  // Both included.
  bool chance(float share) { return unit() < share; }

 private:
  uint32_t state = 1;
};

// A fixed number of objects without any memory being allocated during play. Loop over it to see the living ones.
template <typename T, size_t capacity>
class Pool {
 public:
  // Null when all are in use.
  T* add(T value = {}) {
    if (count == capacity) return nullptr;
    items[count] = std::move(value);
    return &items[count++];
  }
  template <typename Condition>
  void removeIf(Condition&& condition) {
    size_t kept = 0;
    for (size_t index = 0; index < count; ++index) {
      if (condition(items[index])) continue;
      if (kept != index) items[kept] = std::move(items[index]);
      ++kept;
    }
    count = kept;
  }
  void clear() { count = 0; }
  size_t size() const { return count; }
  bool isEmpty() const { return count == 0; }
  bool isFull() const { return count == capacity; }
  T* begin() { return items.data(); }
  T* end() { return items.data() + count; }
  const T* begin() const { return items.data(); }
  const T* end() const { return items.data() + count; }
  T& operator[](size_t index) { return items[index]; }
  const T& operator[](size_t index) const { return items[index]; }

 private:
  std::array<T, capacity> items{};
  size_t count = 0;
};

// Sparks, smoke and debris.
class Particles {
 public:
  void burst(GameRandom& random, Vec2 center, uint16_t color, int number, float speed, float seconds = 0.5f);
  void add(Vec2 position, Vec2 velocity, uint16_t color, float seconds, float size = 2);
  void update(float dt, float gravity = 0);
  void draw(Painter& painter, Vec2 camera = {}) const;
  void clear() { pool.clear(); }

 private:
  struct Particle {
    Vec2 position, velocity;
    float left = 0, total = 1, size = 2;
    uint16_t color = 0;
  };
  Pool<Particle, 160> pool;
};

// A world of square tiles, written as text with one character per tile.
class TileMap {
 public:
  TileMap() = default;
  TileMap(int mapWidth, int mapHeight, char fill) : columns(mapWidth), rows(mapHeight), tiles(static_cast<size_t>(mapWidth) * mapHeight, fill) {}
  static TileMap fromText(const std::string& text);  // Lines separated by \n; shorter ones are filled with spaces.

  int width() const { return columns; }
  int height() const { return rows; }
  char at(int x, int y, char outside = '#') const { return x >= 0 && y >= 0 && x < columns && y < rows ? tiles[static_cast<size_t>(y) * columns + x] : outside; }
  void set(int x, int y, char tile) {
    if (x >= 0 && y >= 0 && x < columns && y < rows) tiles[static_cast<size_t>(y) * columns + x] = tile;
  }
  const std::string& text() const { return tiles; }
  bool find(char tile, int& x, int& y) const;

  // Moves a box through the map and stops it at tiles for which isSolid is true. One axis after the other, in pieces
  // shorter than a tile, so that nothing slips through however fast it is.
  struct Contact {
    bool left = false, right = false, top = false, bottom = false;
  };
  template <typename IsSolid>
  Contact move(Box& box, Vec2 way, float tileSize, IsSolid&& isSolid) const;

 private:
  template <typename IsSolid>
  bool hits(const Box& box, float tileSize, IsSolid&& isSolid) const;

  int columns = 0;
  int rows = 0;
  std::string tiles;
};

// Finds neighbours among many objects without comparing each with every other.
class SpatialGrid {
 public:
  SpatialGrid(float worldWidth, float worldHeight, float cell);
  void clear();
  void add(Vec2 position, uint16_t index);
  template <typename Visit>  // visit(index); may include objects a little further away.
  void nearby(Vec2 position, float radius, Visit&& visit) const {
    const int left = column(position.x - radius), right = column(position.x + radius), top = row(position.y - radius), bottom = row(position.y + radius);
    for (int y = top; y <= bottom; ++y) {
      for (int x = left; x <= right; ++x) {
        for (int at = heads[static_cast<size_t>(y * columns + x)]; at >= 0; at = links[static_cast<size_t>(at)].next) visit(links[static_cast<size_t>(at)].index);
      }
    }
  }

 private:
  struct Link {
    uint16_t index;
    int next;
  };
  int column(float x) const { return std::clamp(static_cast<int>(x / cellSize), 0, columns - 1); }
  int row(float y) const { return std::clamp(static_cast<int>(y / cellSize), 0, rows - 1); }

  float cellSize;
  int columns, rows;
  std::vector<int> heads;
  std::vector<Link> links;
};

// ---- Templates ----

template <typename IsSolid>
bool TileMap::hits(const Box& box, float tileSize, IsSolid&& isSolid) const {
  constexpr float skin = 0.01f;
  const int left = static_cast<int>(std::floor(box.x / tileSize)), right = static_cast<int>(std::floor((box.x + box.width - skin) / tileSize));
  const int top = static_cast<int>(std::floor(box.y / tileSize)), bottom = static_cast<int>(std::floor((box.y + box.height - skin) / tileSize));
  for (int y = top; y <= bottom; ++y) {
    for (int x = left; x <= right; ++x) {
      if (isSolid(at(x, y))) return true;
    }
  }
  return false;
}

template <typename IsSolid>
TileMap::Contact TileMap::move(Box& box, Vec2 way, float tileSize, IsSolid&& isSolid) const {
  Contact contact;
  const float longest = std::max(std::fabs(way.x), std::fabs(way.y));
  const int pieces = std::max(1, static_cast<int>(std::ceil(longest / (std::min({box.width, box.height, tileSize}) * 0.9f))));
  const Vec2 piece = way / static_cast<float>(pieces);
  for (int index = 0; index < pieces; ++index) {
    if (piece.x != 0 && !contact.left && !contact.right) {
      Box moved = box;
      moved.x += piece.x;
      if (!hits(moved, tileSize, isSolid)) {
        box.x = moved.x;
      } else if (piece.x > 0) {
        box.x = std::max(box.x, std::floor((moved.x + box.width) / tileSize) * tileSize - box.width);
        contact.right = true;
      } else {
        box.x = std::min(box.x, (std::floor(moved.x / tileSize) + 1) * tileSize);
        contact.left = true;
      }
    }
    if (piece.y != 0 && !contact.top && !contact.bottom) {
      Box moved = box;
      moved.y += piece.y;
      if (!hits(moved, tileSize, isSolid)) {
        box.y = moved.y;
      } else if (piece.y > 0) {
        box.y = std::max(box.y, std::floor((moved.y + box.height) / tileSize) * tileSize - box.height);
        contact.bottom = true;
      } else {
        box.y = std::min(box.y, (std::floor(moved.y / tileSize) + 1) * tileSize);
        contact.top = true;
      }
    }
  }
  return contact;
}

}  // namespace cyborg
