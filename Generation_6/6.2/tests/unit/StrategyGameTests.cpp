#include "../../src/games/strategy/CommandBar.h"
#include "../../src/games/strategy/SettlementModel.h"
#include "GameInsides.h"
#include "GamePictures.h"

namespace inside {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/strategy/Hearthvale.cpp"
}  // namespace inside

#undef GameRegistration
#undef private

#include "VillagePlanner.h"

using namespace cyborg;
using inside::cyborg::HearthvaleGame;

TEST(villageIsBuiltByTouch) {
  GameInfo info = *GameRegistration::find("village");
  info.create = [] { return std::make_unique<HearthvaleGame>(); };
  GameBench bench(info, 4);
  bench.session.start();
  auto& game = bench.as<HearthvaleGame>();
  // A free place next to the first house
  int x = 0, y = 0;
  for (int row = 0; row < Village::rows; ++row) {
    for (int column = 0; column < Village::columns; ++column) {
      if (game.model.canBuild(Village::Kind::Farm, column, row)) x = column, y = row;
    }
  }
  bench.tap(13 + (static_cast<float>(x) + 0.5f) * 32, 68 + (static_cast<float>(y) + 0.5f) * 32);
  CHECK(game.isChoosing);
  savePicture(bench, "choices");
  const Box farm = HearthvaleGame::choiceBox(1);
  bench.tap(farm.center().x, farm.center().y);
  CHECK(!game.isChoosing);
  EQUAL(static_cast<int>(game.model.buildings.back().kind), static_cast<int>(Village::Kind::Farm));
  const int before = game.model.tax;
  bench.tap(80, 446);
  CHECK(game.model.tax != before);
  GameRandom random(3);
  for (int step = 0; step < 10 * 60 * 14 && !game.isOver(); ++step) {
    if (step % 8 == 0) manage(game.model, random);
    game.model.step(0.1f);
    game.model.news.clear();
  }
  bench.run(1);
  savePicture(bench, "town");
  bench.tap(13 + 6.5f * 32, 68 + 5.5f * 32);
  bench.run(0.1f);
  savePicture(bench, "townhouse");
}
