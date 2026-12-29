#include "GameInsides.h"
#include "GamePictures.h"

namespace golf {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/sports/Golf.cpp"
}  // namespace golf
namespace marble {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/sports/MarbleRun.cpp"
}  // namespace marble
namespace slalom {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/sports/Slalom.cpp"
}  // namespace slalom

#undef GameRegistration
#undef private

#include <deque>

using namespace cyborg;

namespace {

template <typename T>
GameInfo insideOf(const char* id) {
  GameInfo info = *GameRegistration::find(id);
  info.create = [] { return std::make_unique<T>(); };
  return info;
}

}  // namespace

TEST(golfClubsReachDifferentDistances) {
  using Golf = golf::cyborg::GolfGame;
  float before = 1e9f;
  printf("  full shots:");
  for (int club = 0; club < golf::cyborg::putter; ++club) {
    const float reach = Golf::reachOf(club);
    printf(" %s %.0f m,", golf::cyborg::clubs[club].name, reach);
    CHECK(reach < before - 12);
    before = reach;
  }
  printf("\n");
  CHECK(Golf::reachOf(0) > 170 && Golf::reachOf(0) < 260);
  CHECK(Golf::reachOf(5) > 25 && Golf::reachOf(5) < 70);
  // The preview must agree with what really happens.
  for (const float power : {0.3f, 0.6f, 0.9f}) {
    golf::cyborg::Ball ball;
    Golf::launch(ball, {1, 0}, 3, power);
    while (ball.speed.z > 0 || ball.at.z > 0) Golf::fly(ball, {}, 0.005f);
    NEAR(ball.at.x, Golf::reachOf(3) * Golf::flightShare(power), Golf::reachOf(3) * 0.05f);
  }
}

TEST(golfRoundsCanBePlayed) {
  using Golf = golf::cyborg::GolfGame;
  const GameInfo info = insideOf<Golf>("golf");
  for (int course = 0; course < 3; ++course) {
    GameBench bench(info, 3);
    bench.options["course"] = course;
    bench.options["wind"] = 1;
    bench.session.start();
    auto& game = bench.as<Golf>();
    int par = 0, holes = 0;
    for (int shots = 0; shots < 200 && !game.isOver(); ++shots) {
      if (game.isHoled) {
        par += game.hole.par;
        ++holes;
        bench.run(1);
        if (holes == 2) savePicture(bench, (std::string("golfcard") + std::to_string(course)).c_str());
        bench.tap(205, 100);
        bench.run(0.5f);
        if (holes == 3 && !game.isOver()) savePicture(bench, (std::string("golftee") + std::to_string(course)).c_str());
        continue;
      }
      // Aims at the pin, or along the way as far as the club carries, and pulls back like a finger does.
      const Vec2 at = game.flat();
      Vec2 goal = game.hole.pin;
      const float reach = Golf::reachOf(game.club) * Golf::lieFactor(game.hole.groundAt(at));
      if (game.club != golf::cyborg::putter && distance(at, goal) > reach) {
        float best = 1e9f;
        for (size_t index = 1; index < game.hole.way.size(); ++index) {
          for (float share = 0; share <= 1; share += 0.02f) {
            const Vec2 point = mix(game.hole.way[index - 1], game.hole.way[index], share);
            float value = distance(point, game.hole.pin) + (distance(at, point) > reach ? 1000.0f : 0.0f) + (game.hole.groundAt(point) == golf::cyborg::Ground::Fairway ? 0.0f : 60.0f);
            for (const float further : {8.0f, 16.0f, 24.0f, 32.0f}) value += game.hole.groundAt(point + (point - at).normalized() * further) == golf::cyborg::Ground::Water ? 90 : 0;  // It rolls on.
            if (value < best) best = value, goal = point;
          }
        }
      }
      const float away = distance(at, goal);
      float power;
      if (game.club == golf::cyborg::putter) {
        // Fast enough to arrive with a little speed left, corrected for the difference in height and the slope on the way
        const float rise = game.hole.height(goal) - game.hole.height(at);
        power = std::sqrt(std::max(0.2f, 2 * 0.75f * (away + 0.35f) + 2 * 9.81f * 0.72f * rise)) / golf::cyborg::clubs[golf::cyborg::putter].speed;
        const Vec2 way = (goal - at).normalized();
        const float fall = game.hole.slope(mix(at, goal, 0.5f)).dot(way.perpendicular());
        goal += way.perpendicular() * (fall * away * 3.2f);
      } else {
        power = std::pow(std::max(0.02f, (away - (away < reach ? std::min(6.0f, away * 0.08f) : 0)) / reach), 1 / 1.72f);
        goal -= game.wind * (away * 0.012f);
      }
      power = std::clamp(power, 0.04f, 1.0f);
      const Vec2 pull = (goal - at).rotated(game.turn).normalized() * -(14 + power * 150);
      bench.press(205, 250);
      bench.session.step();
      bench.session.touches().move(Vec2{205, 250} + pull);
      bench.run(0.15f);
      for (int wait = 0; wait < 200 && std::fabs(game.sway()) > 0.0015f; ++wait) bench.session.step();
      const int before = game.strokes;
      bench.release();
      bench.session.step();
      CHECK(game.strokes > before);
      for (int wait = 0; wait < 60 * 40 && game.ball.isMoving; ++wait) bench.session.step();
      CHECK(!game.ball.isMoving);
      bench.run(1.2f);
      if (game.club == golf::cyborg::putter && holes == 1) savePicture(bench, (std::string("golfgreen") + std::to_string(course)).c_str());
    }
    printf("  course %d: %s with %d strokes, par %d\n", course + 1, game.verdict().c_str(), game.score(), par);
    CHECK(game.isOver());
    CHECK(game.score() < par + 25);
  }
}

TEST(marbleLevelsCanBeSolved) {
  using Marble = marble::cyborg::MarbleGame;
  const GameInfo info = insideOf<Marble>("marble");
  GameBench bench(info, 1);
  bench.options["control"] = 1;
  bench.session.start();
  auto& game = bench.as<Marble>();
  EQUAL(static_cast<int>(game.levels.size()), 8);
  bench.press(205, 250);
  bench.session.step();
  // Follows the shortest way around the holes: to the keys first, then to the goal.
  int solved = 0, longest = 0;
  for (int step = 0; step < 60 * 1200 && !game.isOver(); ++step) {
    const int level = game.level;
    const auto cellOf = [](Vec2 at) { return std::pair{static_cast<int>((at.x - 18) / 34), static_cast<int>((at.y - 50) / 34)}; };
    const auto [bx, by] = cellOf(game.ball);
    int x, y;
    const char wanted = game.map.find('k', x, y) ? 'k' : 'E';
    std::vector<int> from(132, -1);
    std::deque<int> open = {by * 11 + bx};
    from[static_cast<size_t>(open.front())] = open.front();
    int found = -1;
    while (!open.empty() && found < 0) {
      const int here = open.front();
      open.pop_front();
      if (game.map.at(here % 11, here / 11) == wanted) found = here;
      for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const int nx = here % 11 + dx, ny = here / 11 + dy, next = ny * 11 + nx;
        const char kind = game.map.at(nx, ny);
        if (kind == '#' || kind == 'D' || kind == 'O' || from[static_cast<size_t>(next)] >= 0) continue;
        from[static_cast<size_t>(next)] = here;
        open.push_back(next);
      }
    }
    CHECK(found >= 0);
    if (found < 0) break;
    int next = found;
    while (from[static_cast<size_t>(next)] != by * 11 + bx && next != by * 11 + bx) next = from[static_cast<size_t>(next)];
    const Vec2 goal = Marble::middleOf(next % 11, next / 11), force = ((goal - game.ball) * 0.055f - game.speed * 0.022f).limited(1);
    bench.session.touches().move(Vec2{205, 250} + force * 60);
    if (step == 200) savePicture(bench, "marble1");
    bench.session.step();
    if (game.level != level) ++solved, longest = std::max(longest, step), printf("  level %d done after %.0f s in all, %d falls so far\n", level + 1, static_cast<float>(step) / 60, game.falls), savePicture(bench, (std::string("marble") + std::to_string(level + 2)).c_str());
  }
  printf("  %s, score %d\n", game.verdict().c_str(), game.score());
  CHECK(game.isOver());
}

TEST(slalomRewardsCleanRuns) {
  using Slalom = slalom::cyborg::SlalomGame;
  const GameInfo info = insideOf<Slalom>("slalom");
  for (int slope = 0; slope < 3; ++slope) {
    float times[2] = {};
    int misses[2] = {};
    for (const bool isSkilled : {false, true}) {
      GameBench bench(info, 2);
      bench.options["slope"] = slope;
      bench.options["control"] = 1;
      bench.session.start();
      auto& game = bench.as<Slalom>();
      bench.press(205, 250);
      for (int step = 0; step < 60 * 200 && !game.isOver(); ++step) {
        float wanted = 0;
        if (isSkilled && game.nextGate < static_cast<int>(game.gates.size())) {
          const Vec2 goal = game.gates[static_cast<size_t>(game.nextGate)].at, way = goal - game.skier;
          wanted = std::atan2(way.x - game.speed.x * 0.15f, std::max(2.5f, way.y)) / 1.25f * 1.35f;
        }
        bench.session.touches().move({205 + std::clamp(wanted, -1.0f, 1.0f) * 75, 250});
        bench.session.step();
        if (isSkilled && step == 60 * 12) savePicture(bench, (std::string("slalom") + std::to_string(slope)).c_str());
      }
      CHECK(game.isOver());
      times[isSkilled] = static_cast<float>(game.score()) / 1000;
      misses[isSkilled] = game.missed;
    }
    printf("  slope %d: straight down %.1f s with %d gates missed, a good skier %.1f s with %d missed\n", slope + 1, times[0], misses[0], times[1], misses[1]);
    CHECK(times[1] < times[0]);
    CHECK(misses[1] <= 7);
    CHECK(times[1] > 25 && times[1] < 120);
  }
}
