#include "../../src/games/strategy/CommandBar.h"
#include "GameInsides.h"

namespace inside {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/strategy/LastGate.cpp"
}  // namespace inside

#undef GameRegistration
#undef private

using namespace cyborg;
using inside::cyborg::GateGame;
using inside::cyborg::Kind;

namespace {

// A plain builder: spends its gold between the waves where a tower covers most of the road.
void spend(GateGame& game, GameRandom& random, int variety) {
  for (int tries = 0; tries < 30; ++tries) {
    if (random.chance(0.45f) && !game.towers.isEmpty()) {
      auto& tower = game.towers[static_cast<size_t>(random.below(static_cast<int>(game.towers.size())))];
      const int cost = tower.level < 3 ? GateGame::costOf(tower.kind, tower.level + 1) : 1 << 20;
      if (game.gold >= cost) game.gold -= cost, ++tower.level;
      continue;
    }
    const Kind kind = static_cast<Kind>(random.below(variety));
    if (game.gold < GateGame::costOf(kind, 1)) continue;
    int bestX = -1, bestY = -1;
    float best = 0;
    for (int y = 0; y < 10; ++y) {
      for (int x = 0; x < 11; ++x) {
        if (!game.canBuildAt(x, y)) continue;
        float covered = 0;
        for (const auto& route : game.routes) {
          for (const Vec2 point : route) covered += distance(point, {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f}) < inside::cyborg::towerTypes[static_cast<int>(kind)].range ? 1 : 0;
        }
        covered *= random.between(0.8f, 1);
        if (covered > best) best = covered, bestX = x, bestY = y;
      }
    }
    if (bestX >= 0) game.build(kind, bestX, bestY);
  }
}

}  // namespace

TEST(gateCanBeHeldAndLost) {
  GameInfo info = *GameRegistration::find("gate");
  info.create = [] { return std::make_unique<GateGame>(); };
  for (int map = 0; map < 4; ++map) {
    int reached[2] = {}, held = 0;
    for (int strategy = 0; strategy < 2; ++strategy) {
      for (uint32_t seed = 1; seed <= 4; ++seed) {
        GameBench bench(info, seed);
        bench.options["map"] = map;
        bench.session.start();
        auto& game = bench.as<GateGame>();
        GameRandom random(seed * 31);
        CHECK(!game.routes.empty());
        for (const auto& route : game.routes) CHECK(route.size() >= 10);
        while (!game.isOver() && game.wave < 60) {
          if (strategy == 1) spend(game, random, 5);
          game.startWave();
          for (int step = 0; step < 60 * 400 && game.isFighting && !game.isOver(); ++step) game.advance(1.0f / 60);
          CHECK(!game.isFighting || game.isOver());
        }
        reached[strategy] += game.wave;
        held += game.lives > 0;
      }
    }
    printf("  map %d: without towers lost in wave %.1f; a plain builder got to wave %.1f and held the gate %d of 4 times\n", map + 1, static_cast<float>(reached[0]) / 4, static_cast<float>(reached[1]) / 4, held);
    CHECK(reached[0] <= 4 * 4);
    CHECK(reached[1] >= 4 * 13);
    if (map != 1) CHECK(held >= 1);  // Two Roads needs more thought than this builder has.
  }
}
