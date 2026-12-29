#include "TerritoryModel.h"

#include <deque>

namespace cyborg {

namespace {

const char* const provinceNames[] = {"Arden", "Brask", "Calder", "Dunmere", "Eskel", "Farrow", "Glenn", "Harrow", "Isen", "Jorvi", "Kestrel", "Lorne", "Marsh", "Norden", "Orlin", "Penn", "Quay", "Rook", "Stane", "Tarn", "Ulver", "Vale", "Wick", "Yarrow",
                                     "Zell", "Ashby", "Birch", "Copse", "Dell", "Ember", "Fold", "Gorse", "Hale", "Inver", "Jute", "Knoll"};
const char* const realmNames[] = {"You", "Varrick", "Osmund", "Thessa", "Halvard"};
constexpr float marching = 0.16f;  // The share of the troops that sets out each second

}  // namespace

// Land rises out of noise; its cells go to the nearest of a number of spread-out seats.
void TerritoryModel::drawMap(uint32_t seed) {
  mapSeed = seed;
  GameRandom dice(seed);
  std::array<float, 100> lattice;
  for (int tries = 0; tries < 20; ++tries) {
    for (float& value : lattice) value = dice.unit();
    const auto land = [&](int x, int y) {
      const float px = static_cast<float>(x) / columns * 6.5f, py = static_cast<float>(y) / rows * 6.5f;
      const int ix = static_cast<int>(px), iy = static_cast<int>(py);
      const float sx = smoothStep(px - static_cast<float>(ix)), sy = smoothStep(py - static_cast<float>(iy));
      const auto at = [&](int a, int b) { return lattice[static_cast<size_t>(b * 10 + a)]; };
      const float noise = mix(mix(at(ix, iy), at(ix + 1, iy), sx), mix(at(ix, iy + 1), at(ix + 1, iy + 1), sx), sy);
      const Vec2 out = {(static_cast<float>(x) + 0.5f) / columns * 2 - 1, (static_cast<float>(y) + 0.5f) / rows * 2 - 1};
      return noise + 0.42f - 0.85f * out.lengthSquared() * out.lengthSquared() > 0.28f;
    };
    std::array<bool, columns * rows> isLand{};
    for (int y = 0; y < rows; ++y) {
      for (int x = 0; x < columns; ++x) isLand[static_cast<size_t>(y * columns + x)] = land(x, y);
    }
    // Only the largest connected piece counts, so that everyone can be reached.
    std::array<int8_t, columns * rows> piece{};
    int pieces = 0, largest = 0, largestSize = 0;
    for (int start = 0; start < columns * rows; ++start) {
      if (!isLand[static_cast<size_t>(start)] || piece[static_cast<size_t>(start)] != 0 || pieces >= 120) continue;
      ++pieces;
      int size = 0;
      std::deque<int> open = {start};
      piece[static_cast<size_t>(start)] = static_cast<int8_t>(pieces);
      while (!open.empty()) {
        const int cell = open.front(), x = cell % columns, y = cell / columns;
        open.pop_front();
        ++size;
        for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
          const int nx = x + dx, ny = y + dy, next = ny * columns + nx;
          if (nx < 0 || ny < 0 || nx >= columns || ny >= rows || !isLand[static_cast<size_t>(next)] || piece[static_cast<size_t>(next)] != 0) continue;
          piece[static_cast<size_t>(next)] = static_cast<int8_t>(pieces);
          open.push_back(next);
        }
      }
      if (size > largestSize) largestSize = size, largest = pieces;
    }
    if (largestSize < columns * rows * 11 / 20) continue;

    provinces.clear();
    float apart = 6.1f;
    for (int attempt = 0; attempt < 6000 && provinces.size() < 32; ++attempt) {
      if (attempt % 500 == 499) apart *= 0.96f;
      const int x = dice.below(columns), y = dice.below(rows);
      if (piece[static_cast<size_t>(y * columns + x)] != largest) continue;
      const Vec2 at = {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
      if (std::any_of(provinces.begin(), provinces.end(), [&](const Province& other) { return distance(other.center, at) < apart; })) continue;
      Province province;
      province.center = at;
      provinces.push_back(province);
    }
    // Growing outwards from the seats keeps every province in one piece.
    cells.fill(-1);
    std::deque<int> open;
    for (size_t index = 0; index < provinces.size(); ++index) {
      const int cell = static_cast<int>(provinces[index].center.y) * columns + static_cast<int>(provinces[index].center.x);
      cells[static_cast<size_t>(cell)] = static_cast<int8_t>(index);
      open.push_back(cell);
    }
    while (!open.empty()) {
      const size_t pick = dice.chance(0.3f) ? static_cast<size_t>(dice.below(static_cast<int>(std::min<size_t>(open.size(), 6)))) : 0;
      const int cell = open[pick], x = cell % columns, y = cell / columns;
      open.erase(open.begin() + static_cast<long>(pick));
      for (const auto& [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
        const int nx = x + dx, ny = y + dy, next = ny * columns + nx;
        if (nx < 0 || ny < 0 || nx >= columns || ny >= rows || piece[static_cast<size_t>(next)] != largest || cells[static_cast<size_t>(next)] >= 0) continue;
        cells[static_cast<size_t>(next)] = cells[static_cast<size_t>(cell)];
        open.push_back(next);
      }
    }
    break;
  }
  for (Province& province : provinces) province.size = 0, province.neighbours.clear();
  std::vector<Vec2> sums(provinces.size());
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < columns; ++x) {
      const int here = provinceAt(x, y);
      if (here < 0) continue;
      ++provinces[static_cast<size_t>(here)].size;
      sums[static_cast<size_t>(here)] += {static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f};
      for (const int there : {provinceAt(x + 1, y), provinceAt(x, y + 1)}) {
        if (there < 0 || there == here) continue;
        for (const auto& [a, b] : {std::pair{here, there}, {there, here}}) {
          std::vector<int>& list = provinces[static_cast<size_t>(a)].neighbours;
          if (std::find(list.begin(), list.end(), b) == list.end()) list.push_back(b);
        }
      }
    }
  }
  for (size_t index = 0; index < provinces.size(); ++index) {
    Province& province = provinces[index];
    // The label stands on the cell of the province that is closest to its middle.
    const Vec2 middle = sums[index] / static_cast<float>(std::max(1, province.size));
    float nearest = 1e9f;
    for (int cell = 0; cell < columns * rows; ++cell) {
      const Vec2 at = {static_cast<float>(cell % columns) + 0.5f, static_cast<float>(cell / columns) + 0.5f};
      if (cells[static_cast<size_t>(cell)] == static_cast<int>(index) && distance(at, middle) < nearest) nearest = distance(at, middle), province.center = at;
    }
    province.name = provinceNames[index % std::size(provinceNames)];
    const float kind = dice.unit();
    province.land = kind < 0.16f ? Land::City : kind < 0.38f ? Land::Hills : kind < 0.6f ? Land::Forest : Land::Plain;
    province.troops = std::floor(dice.between(9, 22)) + (province.land == Land::City ? 10 : 0);
    province.walls = province.works = province.unrest = 0;
    province.order = -1;
    province.owner = free;
  }
}

void TerritoryModel::create(uint32_t seed, int realmCount, bool hasPlayer, float computerSkill) {
  skill = computerSkill;
  seconds = 0;
  news.clear();
  drawMap(seed);
  random.seed(seed * 7 + 3);
  realms.clear();
  for (int number = 0; number < realmCount; ++number) {
    int best = 0;
    float farthest = -1;
    for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
      float nearest = 1e9f;
      for (const Realm& other : realms) nearest = std::min(nearest, distance(provinces[static_cast<size_t>(other.capital)].center, provinces[static_cast<size_t>(index)].center));
      if (realms.empty()) nearest = distance(provinces[static_cast<size_t>(index)].center, {columns / 2.0f, rows / 2.0f});
      if (nearest > farthest) farthest = nearest, best = index;
    }
    Realm realm;
    realm.name = number == 0 && !hasPlayer ? "Edwin" : realmNames[number];
    realm.capital = best;
    realm.isPlayed = number == 0 && hasPlayer;
    realm.boldness = random.between(0.85f, 1.25f);
    realm.thinks = random.between(0.5f, 2.5f);
    Province& home = provinces[static_cast<size_t>(best)];
    home.owner = number;
    home.land = Land::City;
    home.troops = 32;
    home.walls = 1;
    realms.push_back(realm);
  }
}

// ---- Numbers ----

float TerritoryModel::income(int realm) const {
  float total = 0;
  for (const Province& province : provinces) {
    if (province.owner != realm || province.unrest > 0) continue;
    const float ground = province.land == Land::City ? 1.5f : province.land == Land::Plain ? 0.75f : 0.45f;
    total += ground * (0.6f + 0.012f * static_cast<float>(province.size)) * (1 + 0.45f * province.works);
  }
  const Doctrine doctrine = realm >= 0 ? realms[static_cast<size_t>(realm)].doctrine : Doctrine::Balance;
  return total * (doctrine == Doctrine::Economy ? 1.4f : doctrine == Doctrine::Balance ? 1 : 0.85f);
}

float TerritoryModel::upkeep(int realm) const { return troops(realm) * 0.009f; }

float TerritoryModel::training(const Province& province) const {
  if (province.owner < 0 || province.unrest > 0) return 0;
  const Realm& realm = realms[static_cast<size_t>(province.owner)];
  const float base = (province.land == Land::City ? 0.52f : 0.19f) + 0.05f * province.works;
  const float share = realm.gold > 0 ? 1 : 0.25f;  // Without money, few are willing.
  return base * share * (realm.doctrine == Doctrine::Economy ? 0.75f : 1) * (realm.isPlayed ? 1 : 0.75f + 0.25f * skill);
}

float TerritoryModel::defence(const Province& province) const {
  float value = (province.land == Land::Hills ? 1.4f : province.land == Land::Forest ? 1.2f : 1.0f) + 0.28f * province.walls;
  if (province.owner >= 0 && realms[static_cast<size_t>(province.owner)].doctrine == Doctrine::Defence) value *= 1.25f;
  return value;
}

float TerritoryModel::attack(int realm) const { return realms[static_cast<size_t>(realm)].doctrine == Doctrine::Assault ? 1.25f : 1; }

float TerritoryModel::troops(int realm) const {
  float total = 0;
  for (const Province& province : provinces) total += province.owner == realm ? province.troops : 0;
  return total;
}

int TerritoryModel::provincesOf(int realm) const {
  return static_cast<int>(std::count_if(provinces.begin(), provinces.end(), [realm](const Province& province) { return province.owner == realm; }));
}

int TerritoryModel::winner() const {
  int alive = 0, last = -1;
  for (int number = 0; number < static_cast<int>(realms.size()); ++number) {
    if (provincesOf(number) * 3 >= static_cast<int>(provinces.size()) * 2) return number;
    if (realms[static_cast<size_t>(number)].isAlive) ++alive, last = number;
  }
  return alive == 1 ? last : -1;
}

// ---- Orders ----

bool TerritoryModel::setOrder(int from, int to) {
  Province& province = provinces[static_cast<size_t>(from)];
  if (std::find(province.neighbours.begin(), province.neighbours.end(), to) == province.neighbours.end()) return false;
  province.order = province.order == to ? -1 : to;
  // Two provinces cannot supply each other at the same time.
  Province& other = provinces[static_cast<size_t>(to)];
  if (province.order == to && other.owner == province.owner && other.order == from) other.order = -1;
  return true;
}

float TerritoryModel::buildCost(int index, bool isWall) const {
  const Province& province = provinces[static_cast<size_t>(index)];
  const float level = isWall ? province.walls : province.works;
  return (isWall ? 35.0f : 45.0f) * (1 + level) * (1 + 0.4f * level);
}

bool TerritoryModel::build(int index, bool isWall) {
  Province& province = provinces[static_cast<size_t>(index)];
  float& level = isWall ? province.walls : province.works;
  if (province.owner < 0 || level >= 3 || province.unrest > 0) return false;
  Realm& realm = realms[static_cast<size_t>(province.owner)];
  const float cost = buildCost(index, isWall);
  if (realm.gold < cost) return false;
  realm.gold -= cost;
  level += 1;
  return true;
}

bool TerritoryModel::setDoctrine(int number, Doctrine doctrine) {
  Realm& realm = realms[static_cast<size_t>(number)];
  if (realm.changing > 0 || realm.doctrine == doctrine) return false;
  realm.doctrine = doctrine;
  realm.changing = 25;
  return true;
}

// ---- Time ----

void TerritoryModel::step(float dt) {
  seconds += dt;
  for (int number = 0; number < static_cast<int>(realms.size()); ++number) {
    Realm& realm = realms[static_cast<size_t>(number)];
    if (!realm.isAlive) continue;
    realm.gold = std::max(-20.0f, realm.gold + (income(number) - upkeep(number)) * dt);
    realm.changing = std::max(0.0f, realm.changing - dt);
    if (provincesOf(number) == 0) {
      realm.isAlive = false;
      if (news.size() < 6) news.push_back(realm.name + (realm.isPlayed ? " have been driven out" : " has been driven out"));
      continue;
    }
    if (!realm.isPlayed && (realm.thinks -= dt) <= 0) {
      realm.thinks = random.between(1.0f, 2.2f) / skill;
      think(number);
    }
  }
  for (Province& province : provinces) {
    province.unrest = std::max(0.0f, province.unrest - dt);
    const float room = province.land == Land::City ? 170 : 110;
    if (province.owner >= 0 && province.troops < room) province.troops += training(province) * dt;
    if (province.owner >= 0 && realms[static_cast<size_t>(province.owner)].gold <= -19 && province.troops > 6) province.troops -= province.troops * 0.012f * dt;  // Unpaid troops desert.
  }
  // Everybody marches at once: first who sets out, then what happens where they arrive.
  marches.clear();
  for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
    Province& province = provinces[static_cast<size_t>(index)];
    if (province.owner < 0 || province.order < 0 || province.troops < 3) continue;
    const float leaving = std::min((province.troops - 2) * marching * dt, 5 * dt);
    if (leaving > 0) marches.push_back({index, province.order, leaving});
  }
  for (const March& march : marches) {
    Province &source = provinces[static_cast<size_t>(march.from)], &goal = provinces[static_cast<size_t>(march.to)];
    if (goal.owner == source.owner) {
      source.troops -= march.troops;
      goal.troops += march.troops;
      continue;
    }
    // At the border the two sides wear each other down.
    source.troops -= march.troops;
    goal.troops -= march.troops * attack(source.owner) / defence(goal);
    if (goal.troops > 0) continue;
    const int before = goal.owner;
    goal.owner = source.owner;
    goal.troops = std::max(2.0f, -goal.troops * defence(goal));
    goal.order = -1;
    goal.unrest = before < 0 ? 9 : 16;
    goal.walls = std::max(0.0f, goal.walls - 1);
    // The army moves in.
    const float moving = source.troops * 0.5f;
    source.troops -= moving;
    goal.troops += moving;
    source.order = -1;
    if (before >= 0 && realms[static_cast<size_t>(before)].isPlayed && news.size() < 6) news.push_back(goal.name + " is lost to " + realms[static_cast<size_t>(goal.owner)].name);
    if (before >= 0 && realms[static_cast<size_t>(before)].capital == march.to) {
      Realm &loser = realms[static_cast<size_t>(before)], &victor = realms[static_cast<size_t>(goal.owner)];
      const float loot = std::max(0.0f, loser.gold) * 0.5f;
      loser.gold -= loot;
      victor.gold += loot;
      if (news.size() < 6) news.push_back(victor.name + (victor.isPlayed ? " take " : " takes ") + goal.name + ", a capital");
      for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
        if (provinces[static_cast<size_t>(index)].owner == before) loser.capital = index;
      }
    }
  }
}

// ---- The computer's realms ----

float TerritoryModel::pressure(int index) const {
  const Province& province = provinces[static_cast<size_t>(index)];
  float total = 0;
  for (const int other : province.neighbours) {
    const Province& there = provinces[static_cast<size_t>(other)];
    if (there.owner >= 0 && there.owner != province.owner) total += there.troops * (there.order == index ? 1.2f : 0.5f);
  }
  return total;
}

void TerritoryModel::think(int number) {
  Realm& realm = realms[static_cast<size_t>(number)];
  // How many provinces lie between each one and the border; supplies follow the numbers down.
  std::array<int, 64> steps;
  steps.fill(99);
  std::deque<int> open;
  for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
    const Province& province = provinces[static_cast<size_t>(index)];
    if (province.owner != number) continue;
    if (std::any_of(province.neighbours.begin(), province.neighbours.end(), [&](int other) { return provinces[static_cast<size_t>(other)].owner != number; })) steps[static_cast<size_t>(index)] = 0, open.push_back(index);
  }
  while (!open.empty()) {
    const int index = open.front();
    open.pop_front();
    for (const int other : provinces[static_cast<size_t>(index)].neighbours) {
      if (provinces[static_cast<size_t>(other)].owner == number && steps[static_cast<size_t>(other)] > steps[static_cast<size_t>(index)] + 1) steps[static_cast<size_t>(other)] = steps[static_cast<size_t>(index)] + 1, open.push_back(other);
    }
  }
  float threat = 0, worst = 0;
  int weakest = -1;
  for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
    Province& province = provinces[static_cast<size_t>(index)];
    if (province.owner != number) continue;
    province.order = -1;
    const float danger = pressure(index) / std::max(4.0f, province.troops * defence(province));
    threat = std::max(threat, danger);
    if (danger > worst) worst = danger, weakest = index;
    if (steps[static_cast<size_t>(index)] > 0) {
      int best = -1;
      for (const int other : province.neighbours) {
        if (steps[static_cast<size_t>(other)] < steps[static_cast<size_t>(index)] && (best < 0 || pressure(other) > pressure(best))) best = other;
      }
      if (best >= 0 && province.troops > 6) province.order = best;
      continue;
    }
    // At the border: the weakest neighbour whose conquest leaves enough behind
    int target = -1;
    float highest = 0;
    for (const int other : province.neighbours) {
      const Province& there = provinces[static_cast<size_t>(other)];
      if (there.owner == number) continue;
      float helpers = 0;
      for (const int near : there.neighbours) helpers += provinces[static_cast<size_t>(near)].owner == number && near != index ? provinces[static_cast<size_t>(near)].troops * 0.5f : 0;
      const float needed = there.troops * defence(there) / attack(number) * realm.boldness * 1.15f + 3;
      if (province.troops + helpers < needed || (danger > 1.6f && there.owner < 0)) continue;
      const float worth = (there.land == Land::City ? 2.4f : 1) * (there.owner >= 0 && realms[static_cast<size_t>(there.owner)].capital == other ? 1.8f : 1) / (needed + 6) * random.between(0.75f, 1.25f);
      if (worth > highest) highest = worth, target = other;
    }
    province.order = target;
  }
  if (realm.changing <= 0) {
    const Doctrine wanted = threat > 2 ? Doctrine::Defence : provincesOf(number) < 5 || realm.gold < 10 ? Doctrine::Economy : realm.boldness < 1.05f ? Doctrine::Assault : Doctrine::Balance;
    setDoctrine(number, wanted);
  }
  if (realm.gold < 60) return;
  if (weakest >= 0 && worst > 1.3f && random.chance(0.6f)) {
    build(weakest, true);
    return;
  }
  int best = -1;
  float value = 0;
  for (int index = 0; index < static_cast<int>(provinces.size()); ++index) {
    const Province& province = provinces[static_cast<size_t>(index)];
    if (province.owner != number || province.works >= 3) continue;
    const float worth = (province.land == Land::City ? 2 : 1) * (steps[static_cast<size_t>(index)] > 0 ? 1.4f : 1) / buildCost(index, false);
    if (worth > value) value = worth, best = index;
  }
  if (best >= 0) build(best, false);
}

}  // namespace cyborg
