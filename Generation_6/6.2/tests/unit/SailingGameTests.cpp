#include "../../src/graphics/Scene3D.h"
#include "../../src/games/simulation/sailing/SailModel.h"
#include "GameInsides.h"

namespace inside {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/simulation/SailingGame.cpp"
}  // namespace inside

#undef GameRegistration
#undef private

using namespace cyborg;
using inside::cyborg::SailingGame;

TEST(sailingRacesCanBeCompleted) {
  GameInfo info = *GameRegistration::find("sailing");
  info.create = [] { return std::make_unique<SailingGame>(); };
  for (int course = 1; course < 4; ++course) {
    for (int wind = 0; wind < 3; ++wind) {
      GameBench bench(info, static_cast<uint32_t>(course * 10 + wind));
      bench.options["course"] = course;
      bench.options["wind"] = wind;
      bench.options["sheet"] = 2;
      bench.session.start();
      auto& game = bench.as<SailingGame>();
      bench.press(100, 120);
      bench.session.step();
      if (wind == 2) game.isReefed = true;
      auto pilot = game.fleet[0];  // Steers like the others, but with a finger.
      int tacks = 0;
      for (int step = 0; step < 60 * 900 && !game.isOver(); ++step) {
        pilot.boat = game.fleet[0].boat;
        pilot.nextMark = game.fleet[0].nextMark;
        const float before = pilot.tack;
        const float rudder = game.helm(pilot, game.wind.at(pilot.boat.position, game.clock));
        tacks += pilot.tack != before;
        bench.session.touches().move({100 + rudder * 42, 120});
        bench.session.step();
      }
      int finished = 0, capsizes = 0;
      for (const auto& entry : game.fleet) finished += entry.isFinished, capsizes += entry.boat.capsizes;
      printf("  course %d, wind %.0f m/s: %s after %d s with %d tacks; %d boats in, %d capsizes\n", course, game.wind.speed, game.verdict().c_str(), game.score() / 1000, tacks, finished, capsizes);
      CHECK(game.isOver());
      CHECK(tacks >= 1);
      CHECK(game.fleet[0].boat.capsizes == 0);
      CHECK(capsizes <= (wind == 2 ? 3 : 0));
      CHECK(game.score() > 60000 && game.score() < 800000);
    }
  }
}
