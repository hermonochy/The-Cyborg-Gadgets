#include "GameInsides.h"
#include "GamePictures.h"

namespace station {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/action/Station.cpp"
}  // namespace station
namespace dungeon {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/adventure/Dungeon.cpp"
}  // namespace dungeon

#undef GameRegistration
#undef private

using namespace cyborg;

namespace {

template <typename T>
GameInfo insideOf(const char* id) {
  GameInfo info = *GameRegistration::find(id);
  info.create = [] { return std::make_unique<T>(); };
  return info;
}

// The next cell on the shortest way to any cell that is wanted, or -1
template <typename CanPass, typename IsGoal>
int nextStep(int columns, int start, CanPass&& canPass, IsGoal&& isGoal, int cells) {
  std::vector<int> from(static_cast<size_t>(cells), -1);
  std::deque<int> open = {start};
  from[static_cast<size_t>(start)] = start;
  while (!open.empty()) {
    int here = open.front();
    open.pop_front();
    if (isGoal(here)) {
      while (from[static_cast<size_t>(here)] != start && here != start) here = from[static_cast<size_t>(here)];
      return here;
    }
    for (const int way : {1, -1, columns, -columns}) {
      const int next = here + way;
      if (next < 0 || next >= cells || from[static_cast<size_t>(next)] >= 0 || (std::abs(way) == 1 && next / columns != here / columns) || !(canPass(next) || isGoal(next))) continue;
      from[static_cast<size_t>(next)] = here;
      open.push_back(next);
    }
  }
  return -1;
}

}  // namespace

TEST(stationCanBeCleared) {
  using Station = station::cyborg::StationGame;
  const GameInfo info = insideOf<Station>("station");
  int cleared = 0, decks = 0;
  for (uint32_t seed = 1; seed <= 4; ++seed) {
    GameBench bench(info, seed);
    bench.session.start();
    auto& game = bench.as<Station>();
    EQUAL(static_cast<int>(game.maps.size()), 5);
    int pictures = 0, deepest = 0;
    bench.press(60, 120);
    bench.session.step();
    for (int step = 0; step < 60 * 1500 && !game.isOver(); ++step) {
      deepest = std::max(deepest, game.deck);
      const int columns = game.map.width(), here = static_cast<int>(game.hero.y) * columns + static_cast<int>(game.hero.x);
      // Shoots at whoever is in sight, collects what is needed and walks on.
      const station::cyborg::StationGame::Enemy* foe = nullptr;
      float nearest = 7;
      for (const auto& other : game.foes) {
        const float away = distance(other.at, game.hero);
        if (other.health > 0 && away < nearest && game.sees(game.hero, other.at)) nearest = away, foe = &other;
      }
      if (foe && game.ammunition > 0) {
        const float off = wrapAngle((foe->at - game.hero).angle() - game.angle);
        game.angle = wrapAngle(game.angle + std::clamp(off, -0.06f, 0.06f));
        if (std::fabs(off) < 0.1f) game.wantsFire = true;
        bench.session.touches().move({60 + 20 * std::sin(static_cast<float>(step) * 0.05f), 120});
        if (seed == 1 && nearest < 4 && std::fabs(off) < 0.08f && pictures < 3 && step % 40 == 0) savePicture(bench, ("station" + std::to_string(pictures++)).c_str());
        bench.session.step();
        continue;
      }
      const auto canPass = [&](int cell) {
        const char kind = game.map.at(cell % columns, cell / columns);
        return kind == '.' || kind == 'D' || (kind == 'L' && game.hasKey);
      };
      const auto thingAt = [&](int cell, const char* kinds) {
        for (const auto& thing : game.things) {
          if (static_cast<int>(thing.at.y) * columns + static_cast<int>(thing.at.x) == cell && std::string(kinds).find(thing.kind) != std::string::npos && (thing.kind != 'h' || game.health < 100)) return true;
        }
        return false;
      };
      const char* wishes = game.health < 60 || game.ammunition < 25 ? "hasKp" : "Ksp";
      int next = nextStep(columns, here, canPass, [&](int cell) { return thingAt(cell, wishes); }, columns * game.map.height());
      if (next < 0) next = nextStep(columns, here, canPass, [&](int cell) { return game.map.at(cell % columns, cell / columns) == 'E'; }, columns * game.map.height());
      CHECK(next >= 0);
      if (next < 0) break;
      Vec2 goal = {static_cast<float>(next % columns) + 0.5f, static_cast<float>(next / columns) + 0.5f};
      for (const auto& thing : game.things) {
        if (next == here && thingAt(here, wishes) && distance(thing.at, game.hero) < 1) goal = thing.at;
      }
      const float off = wrapAngle((goal - game.hero).angle() - game.angle);
      game.angle = wrapAngle(game.angle + std::clamp(off, -0.08f, 0.08f));
      bench.session.touches().move({60, std::fabs(off) < 0.5f ? 94.0f : 120.0f});
      bench.session.step();
    }
    printf("  try %u: %s after deck %d, score %d\n", seed, game.verdict().c_str(), deepest + 1, game.score());
    cleared += game.deck >= 5;
    decks += deepest + 1;
  }
  CHECK(decks >= 12);
  CHECK(cleared >= 3);
}

TEST(everyDungeonFloorHasAWayDown) {
  using Dungeon = dungeon::cyborg::DungeonGame;
  const GameInfo info = insideOf<Dungeon>("dungeon");
  for (uint32_t seed = 1; seed <= 25; ++seed) {
    GameBench bench(info, seed);
    bench.session.start();
    auto& game = bench.as<Dungeon>();
    for (int depth = 1; depth <= 12; ++depth) {
      game.depth = depth;
      game.enterFloor();
      constexpr int columns = dungeon::cyborg::mapWidth, rows = dungeon::cyborg::mapHeight;
      const int start = static_cast<int>(game.hero.y) / dungeon::cyborg::tile * columns + static_cast<int>(game.hero.x) / dungeon::cyborg::tile;
      const auto canPass = [&](int cell) { return !Dungeon::isSolid(game.map.at(cell % columns, cell / columns)); };
      CHECK(nextStep(columns, start, canPass, [&](int cell) { return game.map.at(cell % columns, cell / columns) == '>'; }, columns * rows) >= 0);
      int wardens = 0;
      for (const auto& foe : game.foes) wardens += foe.kind == dungeon::cyborg::Monster::Warden;
      EQUAL(wardens, depth % 3 == 0 ? 1 : 0);
      CHECK(game.foes.size() >= 5);
    }
  }
}

TEST(dungeonHeroCanDescend) {
  using Dungeon = dungeon::cyborg::DungeonGame;
  const GameInfo info = insideOf<Dungeon>("dungeon");
  int total = 0, deepest = 0;
  for (uint32_t seed = 1; seed <= 6; ++seed) {
    GameBench bench(info, seed * 5);
    bench.session.start();
    auto& game = bench.as<Dungeon>();
    bench.press(205, 200);
    bench.session.step();
    for (int step = 0; step < 60 * 1800 && !game.isOver(); ++step) {
      constexpr int columns = dungeon::cyborg::mapWidth, rows = dungeon::cyborg::mapHeight, tile = dungeon::cyborg::tile;
      if (game.isLevelling) {
        bench.release();
        bench.session.step();
        const Box box = game.attributeBox(game.level % 3);
        bench.tap(box.center().x, box.center().y);
        bench.press(205, 200);
        bench.session.step();
        continue;
      }
      if (game.health * 2 < game.maximumHealth()) game.drink();
      // Fights what is close, clears the floor of loot and monsters nearby, then takes the stairs.
      Vec2 goal = game.hero;
      const auto cellOf = [](Vec2 at) { return static_cast<int>(at.y) / tile * columns + static_cast<int>(at.x) / tile; };
      const auto canPass = [&](int cell) { return !Dungeon::isSolid(game.map.at(cell % columns, cell / columns)) && game.map.at(cell % columns, cell / columns) != '>'; };
      const bool isWeak = game.health * 3 < game.maximumHealth();
      const auto isWanted = [&](int cell) {
        for (const auto& item : game.items) {
          if (cellOf(item.at) == cell && (item.kind != 'p' || game.potions < 9)) return true;
        }
        if (isWeak) return game.map.at(cell % columns, cell / columns) == 'F';
        for (const auto& foe : game.foes) {
          if (cellOf(foe.at) == cell) return true;
        }
        return false;
      };
      int next = nextStep(columns, cellOf(game.hero), canPass, isWanted, columns * rows);
      if (next < 0) next = nextStep(columns, cellOf(game.hero), canPass, [&](int cell) { return game.map.at(cell % columns, cell / columns) == '>'; }, columns * rows);
      if (next >= 0) goal = {(static_cast<float>(next % columns) + 0.5f) * tile, (static_cast<float>(next / columns) + 0.5f) * tile};
      const dungeon::cyborg::DungeonGame::Foe* close = nullptr;
      for (const auto& foe : game.foes) {
        if (distance(foe.at, game.hero) < 46 && (!close || distance(foe.at, game.hero) < distance(close->at, game.hero))) close = &foe;
      }
      Vec2 way = (goal - game.hero) * 0.1f;
      if (close) way = isWeak ? (game.hero - close->at).normalized() : (close->at - game.hero).normalized() * 0.25f;
      bench.session.touches().move(Vec2{205, 200} + way.limited(1) * 46);
      bench.session.step();
      if (seed == 2 && step == 60 * 40) savePicture(bench, "deep");
    }
    printf("  hero %u: floor %d, level %d, %d gold, score %d\n", seed, game.depth, game.level, game.gold, game.score());
    total += game.depth;
    deepest = std::max(deepest, game.depth);
  }
  CHECK(total >= 6 * 3);
  CHECK(deepest >= 4);
}
