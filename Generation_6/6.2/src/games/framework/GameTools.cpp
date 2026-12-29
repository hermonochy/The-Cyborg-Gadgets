#include "GameTools.h"

namespace cyborg {

void Particles::add(Vec2 position, Vec2 velocity, uint16_t color, float seconds, float size) { pool.add({position, velocity, seconds, seconds, size, color}); }

void Particles::burst(GameRandom& random, Vec2 center, uint16_t color, int number, float speed, float seconds) {
  for (int index = 0; index < number; ++index) {
    add(center, Vec2::fromAngle(random.between(-pi, pi), speed * random.between(0.3f, 1)), color, seconds * random.between(0.5f, 1), random.between(1.5f, 4));
  }
}

void Particles::update(float dt, float gravity) {
  for (Particle& particle : pool) {
    particle.position += particle.velocity * dt;
    particle.velocity.y += gravity * dt;
    particle.left -= dt;
  }
  pool.removeIf([](const Particle& particle) { return particle.left <= 0; });
}

void Particles::draw(Painter& painter, Vec2 camera) const {
  for (const Particle& particle : pool) {
    const float life = particle.left / particle.total;
    const int size = std::max(1, static_cast<int>(particle.size * (0.4f + 0.6f * life) + 0.5f));
    painter.fillBox(static_cast<int>(particle.position.x - camera.x) - size / 2, static_cast<int>(particle.position.y - camera.y) - size / 2, size, size,
                    shade(particle.color, 0.3f + 0.7f * life));
  }
}

TileMap TileMap::fromText(const std::string& text) {
  std::vector<std::string> lines(1);
  for (const char character : text) {
    if (character == '\n') {
      lines.emplace_back();
    } else if (character != '\r') {
      lines.back() += character;
    }
  }
  while (!lines.empty() && lines.back().empty()) lines.pop_back();
  size_t longest = 0;
  for (const std::string& line : lines) longest = std::max(longest, line.size());
  TileMap map(static_cast<int>(longest), static_cast<int>(lines.size()), ' ');
  for (size_t y = 0; y < lines.size(); ++y) std::copy(lines[y].begin(), lines[y].end(), map.tiles.begin() + static_cast<long>(y * longest));
  return map;
}

bool TileMap::find(char tile, int& x, int& y) const {
  const size_t position = tiles.find(tile);
  if (position == std::string::npos) return false;
  x = static_cast<int>(position) % columns;
  y = static_cast<int>(position) / columns;
  return true;
}

SpatialGrid::SpatialGrid(float worldWidth, float worldHeight, float cell)
    : cellSize(cell), columns(std::max(1, static_cast<int>(std::ceil(worldWidth / cell)))), rows(std::max(1, static_cast<int>(std::ceil(worldHeight / cell)))),
      heads(static_cast<size_t>(columns) * rows, -1) {}

void SpatialGrid::clear() {
  std::fill(heads.begin(), heads.end(), -1);
  links.clear();
}

void SpatialGrid::add(Vec2 position, uint16_t index) {
  int& head = heads[static_cast<size_t>(row(position.y) * columns + column(position.x))];
  links.push_back({index, head});
  head = static_cast<int>(links.size()) - 1;
}

}  // namespace cyborg
