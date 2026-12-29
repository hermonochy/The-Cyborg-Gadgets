#include "../../src/games/strategy/GalaxyModel.h"
#include "../../src/games/strategy/SettlementModel.h"
#include "../../src/games/strategy/TerritoryModel.h"

#include "Check.h"
#include "VillagePlanner.h"

using namespace cyborg;

TEST(galaxyWarsAreDecided) {
  int wins[4] = {}, played[4] = {}, undecided = 0;
  float longest = 0, total = 0;
  for (uint32_t seed = 1; seed <= 40; ++seed) {
    GalaxyModel model;
    const int stars = 16 + static_cast<int>(seed % 3) * 8, empires = 2 + static_cast<int>(seed % 4);
    model.create(seed, stars, empires, false, 1);
    EQUAL(static_cast<int>(model.stars.size()), stars);
    for (size_t a = 0; a < model.stars.size(); ++a) {
      for (size_t b = a + 1; b < model.stars.size(); ++b) CHECK(distance(model.stars[a].at, model.stars[b].at) > 34);
    }
    int changes = 0;
    std::vector<int> owners(model.stars.size(), -9);
    while (model.winner() < 0 && model.seconds < 3600) {
      model.step(0.1f);
      model.news.clear();
      for (size_t index = 0; index < model.stars.size(); ++index) {
        if (model.stars[index].owner != owners[index]) owners[index] = model.stars[index].owner, ++changes;
        CHECK(model.stars[index].ships >= 0 && model.stars[index].ships < 5000);
      }
    }
    for (const auto& empire : model.empires) ++played[static_cast<int>(empire.character)];
    if (model.winner() < 0) {
      ++undecided;
    } else {
      ++wins[static_cast<int>(model.empires[static_cast<size_t>(model.winner())].character)];
    }
    longest = std::max(longest, model.seconds);
    total += model.seconds;
    CHECK(changes > stars);
  }
  printf("  40 galaxies: %.0f minutes on average, longest %.0f, %d undecided after an hour; wins: conquerors %d of %d, settlers %d of %d, guardians %d of %d, diplomats %d of %d\n", total / 2400, longest / 60, undecided, wins[0], played[0], wins[1], played[1],
         wins[2], played[2], wins[3], played[3]);
  CHECK(undecided <= 4);
}

TEST(galaxyOrdersFollowTheRules) {
  GalaxyModel model;
  model.create(5, 16, 3, true, 1);
  const int home = model.empires[0].capital;
  int other = home == 0 ? 1 : 0;
  CHECK(!model.send(other, home, 1) || model.stars[static_cast<size_t>(other)].owner >= 0);
  const float before = model.stars[static_cast<size_t>(home)].ships;
  CHECK(model.send(home, other, 0.5f));
  NEAR(model.stars[static_cast<size_t>(home)].ships, before - std::floor(before / 2), 0.001);
  EQUAL(static_cast<int>(model.fleets.size()), 1);
  CHECK(!model.send(home, home, 1));
  model.empires[0].credits = 0;
  CHECK(!model.upgrade(home));
  model.empires[0].credits = 1000;
  CHECK(model.upgrade(home));
  EQUAL(model.stars[static_cast<size_t>(home)].level, 3);
  // Superior attackers win, and weaker ones do not.
  model.fleets.clear();
  auto& star = model.stars[static_cast<size_t>(other)];
  star.owner = 1;
  star.ships = 20;
  star.level = 1;
  star.attacker = 0;
  star.attackers = 60;
  for (int step = 0; step < 300 && star.attackers > 0; ++step) model.step(0.1f), model.empires[1].thinks = model.empires[2].thinks = 9;
  EQUAL(star.owner, 0);
  CHECK(star.ships > 40);
}

TEST(territoryMapsAreConnected) {
  for (uint32_t seed = 1; seed <= 60; ++seed) {
    TerritoryModel model;
    model.create(seed, 4, false, 1);
    CHECK(model.provinces.size() >= 20);
    std::vector<int> open = {0};
    std::vector<bool> seen(model.provinces.size(), false);
    seen[0] = true;
    size_t count = 1;
    while (!open.empty()) {
      const int index = open.back();
      open.pop_back();
      for (const int other : model.provinces[static_cast<size_t>(index)].neighbours) {
        if (!seen[static_cast<size_t>(other)]) seen[static_cast<size_t>(other)] = true, open.push_back(other), ++count;
        const auto& back = model.provinces[static_cast<size_t>(other)].neighbours;
        CHECK(std::find(back.begin(), back.end(), index) != back.end());
      }
    }
    EQUAL(count, model.provinces.size());
    for (const auto& province : model.provinces) CHECK(province.size >= 4);
  }
}

TEST(territoryWarsAreDecided) {
  float total = 0, longest = 0;
  int undecided = 0, wins[4] = {};
  for (uint32_t seed = 1; seed <= 40; ++seed) {
    TerritoryModel model;
    const int realms = 2 + static_cast<int>(seed % 3);
    model.create(seed, realms, false, 1);
    while (model.winner() < 0 && model.seconds < 3600) {
      model.step(0.1f);
      model.news.clear();
      for (const auto& province : model.provinces) CHECK(province.troops >= 0 && province.troops < 2000);
      for (const auto& realm : model.realms) CHECK(realm.gold >= -21);
    }
    if (model.winner() < 0) ++undecided;
    if (model.winner() >= 0) ++wins[model.winner()];
    total += model.seconds;
    longest = std::max(longest, model.seconds);
  }
  printf("  40 wars: %.0f minutes on average, longest %.0f, %d undecided after an hour; won by realm 1 to 4: %d %d %d %d\n", total / 2400, longest / 60, undecided, wins[0], wins[1], wins[2], wins[3]);
  CHECK(undecided <= 4);
}

TEST(territoryOrdersFollowTheRules) {
  TerritoryModel model;
  model.create(3, 3, true, 1);
  const int home = model.realms[0].capital;
  auto& province = model.provinces[static_cast<size_t>(home)];
  const int neighbour = province.neighbours.front();
  int stranger = 0;
  while (stranger == home || std::find(province.neighbours.begin(), province.neighbours.end(), stranger) != province.neighbours.end()) ++stranger;
  CHECK(!model.setOrder(home, stranger));
  CHECK(model.setOrder(home, neighbour));
  EQUAL(province.order, neighbour);
  CHECK(model.setOrder(home, neighbour));
  EQUAL(province.order, -1);
  model.setOrder(home, neighbour);
  province.troops = 100;
  model.provinces[static_cast<size_t>(neighbour)].troops = 10;
  for (int step = 0; step < 100 && model.provinces[static_cast<size_t>(neighbour)].owner != 0; ++step) {
    for (auto& realm : model.realms) realm.thinks = 9;
    model.step(0.1f);
  }
  EQUAL(model.provinces[static_cast<size_t>(neighbour)].owner, 0);
  model.realms[0].gold = 0;
  CHECK(!model.build(home, true));
  model.realms[0].gold = 500;
  CHECK(model.build(home, true));
  EQUAL(static_cast<int>(province.walls), 2);
  CHECK(model.setDoctrine(0, TerritoryModel::Doctrine::Assault));
  CHECK(!model.setDoctrine(0, TerritoryModel::Doctrine::Economy));  // Not again right away
}


TEST(villagesThriveWithCareOnly) {
  int thriving = 0, sum = 0;
  for (uint32_t seed = 1; seed <= 20; ++seed) {
    Village village;
    village.create(seed, 1);
    GameRandom random(seed);
    int winters = 0;
    float worst = 1;
    for (int step = 0; step < 10 * 60 * 25 && village.people > 0; ++step) {  // 25 minutes, almost 12 years
      if (step % 8 == 0) manage(village, random);
      village.step(0.1f);
      village.news.clear();
      worst = std::min(worst, village.happiness);
      winters += village.season() == Village::Season::Winter;
      for (const float amount : village.stock) CHECK(amount >= 0 && std::isfinite(amount));
      CHECK(village.happiness >= 0 && village.happiness <= 1 && village.health >= 0 && village.health <= 1);
      CHECK(village.people < 1000);
    }
    sum += village.mostPeople;
    if (village.mostPeople >= 60) ++thriving;
    if (seed <= 4) printf("  village %u: %d people in year %d, at most %d, %d buildings, happiness %.2f\n", seed, village.people, village.year(), village.mostPeople, static_cast<int>(village.buildings.size()), village.happiness);
  }
  printf("  %d of 20 villages reach 60 people; %d at most on average\n", thriving, sum / 20);
  CHECK(thriving >= 12);
  // Without anybody in charge the first winter is hard.
  int abandoned = 0;
  for (uint32_t seed = 1; seed <= 10; ++seed) {
    Village village;
    village.create(seed, 1);
    for (int step = 0; step < 10 * 400 && village.people > 0; ++step) village.step(0.1f), village.news.clear();
    abandoned += village.people <= 2;
  }
  CHECK(abandoned >= 8);
}
