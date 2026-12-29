#include "../../src/games/racing/DrivingControl.h"
#include "GameInsides.h"
#include "GamePictures.h"

namespace circuit {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/racing/Circuit.cpp"
}  // namespace circuit
namespace horizon {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/racing/Horizon.cpp"
}  // namespace horizon
namespace rush {
namespace cyborg { using namespace ::cyborg; }
#include "../../src/games/racing/RushHour.cpp"
}  // namespace rush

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

// Drives with one finger, the way a player does: steer and brake from -1 to 1 and from 0 to 1.
void useFinger(GameBench& bench, float steer, float brake) {
  bench.session.touches().move({205 + steer * 70, 250 + (brake > 0 ? 42 + brake * 70 : 0)});
}

}  // namespace

TEST(circuitRivalsAndPlayerCompleteTheRace) {
  const GameInfo info = insideOf<circuit::cyborg::CircuitGame>("circuit");
  for (int track = 0; track < 4; ++track) {
    GameBench bench(info, 5);
    bench.options["track"] = track;
    bench.session.start();
    auto& race = bench.as<circuit::cyborg::CircuitGame>();
    CHECK(race.track.size() > 100);
    EQUAL(static_cast<int>(race.cars.size()), 6);
    bench.press(205, 250);
    bench.run(3.4f);
    float offRoad = 0, played = 0;
    for (int step = 0; step < 60 * 400 && !race.isOver(); ++step) {
      const circuit::cyborg::Car& own = race.cars[0];
      const int ahead = 3 + static_cast<int>(own.speed.length() / 80);
      const float turn = wrapAngle((race.track.at(own.index + ahead) - own.at).angle() - own.heading);
      const float limit = race.track.speeds[static_cast<size_t>(race.track.wrap(own.index + 1))] * 0.93f;
      useFinger(bench, std::clamp(turn * 3, -1.0f, 1.0f), own.speed.length() > limit ? 1 : 0);
      bench.session.step();
      played += 1.0f / 60;
      if (step == 60 * 9) savePicture(bench, ("circuit" + std::to_string(track)).c_str());
      for (const circuit::cyborg::Car& car : race.cars) offRoad += distance(car.at, race.track.at(car.index)) > race.track.halfWidth ? 1.0f / 360 : 0;
    }
    int finished = 0;
    float best = 1e9f;
    for (const circuit::cyborg::Car& car : race.cars) {
      if (car.finishedAt > 0) ++finished, best = std::min(best, car.finishedAt);
    }
    printf("  %-12s length %5d  player %6.1f s, place %d, first %6.1f s, %d finished, off the road %4.1f%%\n", race.track.name.c_str(), race.track.size() * 24, static_cast<float>(race.score()) / 1000, race.place(), best, finished, 100 * offRoad / played);
    CHECK(race.isOver());
    CHECK(offRoad / played < 0.12f);
    CHECK(race.score() > 45000 && race.score() < 180000);
  }
}

TEST(circuitCannotBeCheated) {
  const GameInfo info = insideOf<circuit::cyborg::CircuitGame>("circuit");
  GameBench bench(info, 3);
  bench.options["rivals"] = 0;
  bench.session.start();
  auto& race = bench.as<circuit::cyborg::CircuitGame>();
  bench.run(3.3f);
  // Backwards over the line and forwards again: no lap is won by that.
  circuit::cyborg::Car& own = race.cars[0];
  for (int turn = 0; turn < 4; ++turn) {
    for (int step = 0; step < 200; ++step) {
      own.at = race.track.at(own.index) + race.track.way(own.index) * (turn % 2 ? 30.0f : -30.0f);
      race.follow(own, true);
      if (own.index == (turn % 2 ? 20 : race.track.size() - 20)) break;
    }
  }
  EQUAL(own.lap, 0);
  CHECK(!race.isOver());
}

TEST(horizonCanBeWon) {
  const GameInfo info = insideOf<horizon::cyborg::HorizonGame>("horizon");
  for (int limit = 0; limit < 3; ++limit) {
    GameBench bench(info, 9);
    bench.options["time"] = limit;
    bench.session.start();
    auto& ride = bench.as<horizon::cyborg::HorizonGame>();
    bench.press(205, 250);
    bench.run(3.4f);
    float fastest = 0;
    int crashes = 0;
    for (int step = 0; step < 60 * 500 && !ride.isOver(); ++step) {
      // Keeps to a free lane and slows down for bends.
      float goal = 0, best = -1e9f;
      for (const float lane : {-3.6f, 0.0f, 3.6f}) {
        float room = 140;
        for (const auto& car : ride.rivals) {
          const float gap = car.at - ride.position, closing = ride.speed - car.speed;
          if (gap > -5 && gap < 140 && (std::fabs(car.across - lane) < 2.4f || std::fabs(car.goal - lane) < 2.4f) && closing > -5) room = std::min(room, gap);
        }
        const float value = room - std::fabs(lane - ride.across) * 3 - std::fabs(lane) * 0.5f;
        if (value > best) best = value, goal = lane;
      }
      float bend = 0;
      for (int ahead = 0; ahead < 16; ++ahead) bend = std::max(bend, std::fabs(ride.piece(static_cast<int>(ride.position / horizon::cyborg::pieceLength) + ahead).bend));
      const float safe = std::sqrt(11.5f / (0.6f * std::max(bend, 0.0005f)));
      const float push = ride.speed * ride.speed * ride.piece(static_cast<int>(ride.position / horizon::cyborg::pieceLength)).bend * 0.6f;
      useFinger(bench, std::clamp((goal - ride.across) * 0.35f + push / 14, -1.0f, 1.0f), ride.speed > safe ? 1 : 0);
      const float before = ride.crashLeft;
      bench.session.step();
      if (ride.crashLeft > before) ++crashes;
      if (limit == 0 && step % (60 * 24) == 60 * 21) savePicture(bench, ("horizon" + std::to_string(step / (60 * 24))).c_str());
      fastest = std::max(fastest, ride.speed);
    }
    printf("  time limit %d: %s, %.0f m in %.0f s, fastest %.0f km/h, %d collisions, score %d\n", limit, ride.verdict().c_str(), ride.position, ride.clock, fastest * 3.6f, crashes, ride.score());
    if (limit < 2) CHECK(ride.stage == horizon::cyborg::stageCount);
  }
}

TEST(rushHourLeavesAWayThrough) {
  const GameInfo info = insideOf<rush::cyborg::RushHourGame>("rushhour");
  for (int road = 0; road < 2; ++road) {
    float total = 0;
    for (uint32_t seed = 1; seed <= 6; ++seed) {
      GameBench bench(info, seed);
      bench.options["road"] = road;
      bench.session.start();
      auto& ride = bench.as<rush::cyborg::RushHourGame>();
      bench.press(205, 250);
      for (int step = 0; step < 60 * 240 && !ride.isOver(); ++step) {
        float best = -1e9f, goal = ride.x;
        for (int lane = 0; lane < rush::cyborg::lanes; ++lane) {
          const float x = rush::cyborg::RushHourGame::laneX(lane);
          float room = 60;
          for (const auto& car : ride.traffic) {
            const float gap = car.at - ride.travelled;
            if (gap > -7 && (std::fabs(car.x - x) < 34 || std::fabs(car.goal - x) < 34)) room = std::min(room, gap / (car.isOncoming ? 2 : 1));
          }
          const float value = room - std::fabs(x - ride.x) * 0.12f;
          if (value > best) best = value, goal = x;
        }
        useFinger(bench, std::clamp((goal - ride.x) * 0.02f, -1.0f, 1.0f), best < 16 ? 1 : 0);
        bench.session.step();
      }
      total += ride.travelled;
    }
    printf("  %s: a simple driver comes %.0f m far on average\n", road ? "oncoming traffic" : "one way", total / 6);
    CHECK(total / 6 > 1200);
  }
}

TEST(exampleTrackFromTheGuideWorks) {
  const auto tracks = circuit::cyborg::CircuitGame::parse("My Oval;64;g\n700,1300 1300,1300 1600,1000 1300,700 700,700 400,1000\n");
  EQUAL(tracks.size(), size_t{1});
  CHECK(tracks[0].size() > 100);
  EQUAL(tracks[0].name, std::string("My Oval"));
  CHECK(circuit::cyborg::CircuitGame::parse("A;60;g\r\n0,0 900,0 900,900 0,900\r\nB;60;s\r\n0,0 900,0 900,900 0,900\r\n").size() == 2);
}
