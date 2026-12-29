#include "GalaxyModel.h"

namespace cyborg {

namespace {

constexpr float fleetSpeed = 17;
const char* const starNames[] = {"Altor", "Brin", "Cyra", "Dorn", "Elune", "Fenn", "Garo", "Hesti", "Ivar", "Juno", "Kesh", "Lyr", "Mira", "Nox", "Oona", "Prax", "Quor", "Rhea", "Sol", "Tyr", "Umbra", "Vael", "Wyn", "Xan", "Yris", "Zeth",
                                 "Arda", "Bael", "Corvi", "Dara", "Esk", "Fara"};
const char* const empireNames[] = {"You", "Korrin", "Ilari", "Vashti", "Mendor"};

}  // namespace

void GalaxyModel::create(uint32_t seed, int starCount, int empireCount, bool hasPlayer, float computerSkill) {
  random.seed(seed);
  skill = computerSkill;
  seconds = 0;
  stars.clear();
  fleets.clear();
  empires.clear();
  news.clear();
  offer = {};
  float apart = std::sqrt(width * height / static_cast<float>(starCount)) * 0.86f;
  for (int tries = 0; static_cast<int>(stars.size()) < starCount && tries < 20000; ++tries) {
    if (tries % 400 == 399) apart *= 0.96f;
    const Vec2 at = {random.between(16, width - 16), random.between(16, height - 16)};
    // Stars gather in two arms around the middle, loosely.
    const Vec2 out = at - Vec2{width / 2, height / 2};
    const float arm = std::fabs(std::sin(out.angle() + out.length() * 0.014f));
    if (random.unit() > 0.3f + 0.7f * arm) continue;
    if (std::any_of(stars.begin(), stars.end(), [&](const Star& other) { return distance(other.at, at) < apart; })) continue;
    Star star;
    star.at = at;
    star.name = starNames[stars.size() % std::size(starNames)];
    star.size = random.between(0.6f, 1.5f);
    star.ships = std::floor(random.between(4, 14) * star.size);
    stars.push_back(star);
  }
  for (int number = 0; number < empireCount; ++number) {
    // The home stars lie as far apart as possible.
    int best = 0;
    float farthest = -1;
    for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
      float nearest = 1e9f;
      for (const Empire& other : empires) nearest = std::min(nearest, distance(stars[static_cast<size_t>(other.capital)].at, stars[static_cast<size_t>(index)].at));
      if (empires.empty()) nearest = distance(stars[static_cast<size_t>(index)].at, {width / 2, height / 2});
      if (nearest > farthest) farthest = nearest, best = index;
    }
    Empire empire;
    empire.name = empireNames[number];
    if (number == 0 && !hasPlayer) empire.name = "Solari";
    empire.character = static_cast<Character>(random.below(4));
    empire.capital = best;
    empire.isPlayed = number == 0 && hasPlayer;
    empire.thinks = random.between(0.5f, 2);
    empire.trust.fill(0);
    empire.relations.fill(Relation::War);
    Star& home = stars[static_cast<size_t>(best)];
    home.owner = number;
    home.size = 1.6f;
    home.level = 2;
    home.ships = 30;
    empires.push_back(empire);
  }
}

// ---- Numbers ----

float GalaxyModel::shipRate(const Star& star) const { return 0.16f * star.size * (0.6f + 0.4f * static_cast<float>(star.level)) * (star.focus == Focus::Ships ? 1.35f : 0.35f); }

float GalaxyModel::income(int empire) const {
  float total = 0;
  for (const Star& star : stars) {
    if (star.owner == empire) total += 0.42f * star.size * (0.7f + 0.3f * static_cast<float>(star.level)) * (star.focus == Focus::Credits ? 1.6f : 0.55f);
  }
  // Every treaty brings trade.
  if (empire >= 0) {
    for (int other = 0; other < static_cast<int>(empires.size()); ++other) {
      if (other != empire && empires[static_cast<size_t>(other)].isAlive && relation(empire, other) != Relation::War) total *= relation(empire, other) == Relation::Alliance ? 1.12f : 1.07f;
    }
  }
  return total;
}

float GalaxyModel::strength(int empire) const {
  float total = 0;
  for (const Star& star : stars) total += (star.owner == empire ? star.ships : 0) + (star.attacker == empire ? star.attackers : 0);
  for (const Fleet& fleet : fleets) total += fleet.owner == empire ? fleet.ships : 0;
  return total;
}

int GalaxyModel::starsOf(int empire) const {
  return static_cast<int>(std::count_if(stars.begin(), stars.end(), [empire](const Star& star) { return star.owner == empire; }));
}

int GalaxyModel::winner() const {
  int strongest = -1, most = 0;
  for (int number = 0; number < static_cast<int>(empires.size()); ++number) {
    if (empires[static_cast<size_t>(number)].isAlive && starsOf(number) > most) most = starsOf(number), strongest = number;
  }
  if (strongest < 0) return -1;
  if (most * 5 >= static_cast<int>(stars.size()) * 4) return strongest;
  for (int number = 0; number < static_cast<int>(empires.size()); ++number) {
    if (empires[static_cast<size_t>(number)].isAlive && relation(strongest, number) != Relation::Alliance) return -1;
  }
  return strongest;
}

// ---- Orders ----

bool GalaxyModel::send(int from, int to, float share) {
  if (from == to || from < 0 || to < 0 || from >= static_cast<int>(stars.size()) || to >= static_cast<int>(stars.size()) || fleets.size() >= 160) return false;
  Star& source = stars[static_cast<size_t>(from)];
  const float ships = std::floor(source.ships * share);
  if (source.owner < 0 || ships < 1) return false;
  source.ships -= ships;
  fleets.push_back({source.owner, from, to, ships, 0, std::max(1.0f, distance(source.at, stars[static_cast<size_t>(to)].at))});
  return true;
}

bool GalaxyModel::upgrade(int index) {
  Star& star = stars[static_cast<size_t>(index)];
  if (star.owner < 0 || star.level >= 5) return false;
  Empire& owner = empires[static_cast<size_t>(star.owner)];
  const float cost = upgradeCost(index);
  if (owner.credits < cost) return false;
  owner.credits -= cost;
  ++star.level;
  star.loyalty = std::min(1.0f, star.loyalty + 0.3f);
  return true;
}

void GalaxyModel::setRelation(int a, int b, Relation relation) {
  empires[static_cast<size_t>(a)].relations[static_cast<size_t>(b)] = relation;
  empires[static_cast<size_t>(b)].relations[static_cast<size_t>(a)] = relation;
}

void GalaxyModel::declareWar(int from, int to) {
  const Relation before = relation(from, to);
  if (before == Relation::War) return;
  setRelation(from, to, Relation::War);
  empires[static_cast<size_t>(to)].trust[static_cast<size_t>(from)] = -1;
  // Everyone remembers who breaks treaties.
  for (Empire& other : empires) other.trust[static_cast<size_t>(from)] = std::max(-1.0f, other.trust[static_cast<size_t>(from)] - (before == Relation::Alliance ? 0.5f : 0.25f));
  report(from, empires[static_cast<size_t>(from)].name + " declares war on " + empires[static_cast<size_t>(to)].name);
}

// Whether an empire wants a treaty depends on its character, on trust and on how strong the other one is.
bool GalaxyModel::propose(int from, int to, Relation wanted) {
  if (from == to || relation(from, to) == wanted) return false;
  Empire& other = empires[static_cast<size_t>(to)];
  const float ratio = strength(from) / std::max(1.0f, strength(to));
  static constexpr float mood[] = {-0.35f, 0.1f, 0.2f, 0.45f};  // By character
  float will = mood[static_cast<int>(other.character)] + other.trust[static_cast<size_t>(from)] * 0.8f + std::clamp((ratio - 1) * 0.5f, -0.5f, 0.6f);
  if (wanted == Relation::Alliance) will -= relation(from, to) == Relation::Peace ? 0.35f : 1.2f;
  // An empire with nobody left to fight has little use for more friends.
  int enemies = 0;
  for (int number = 0; number < static_cast<int>(empires.size()); ++number) enemies += number != to && number != from && empires[static_cast<size_t>(number)].isAlive && relation(to, number) == Relation::War;
  if (enemies == 0) will -= 0.6f;
  if (will < 0) {
    other.trust[static_cast<size_t>(from)] -= 0.04f;
    return false;
  }
  setRelation(from, to, wanted);
  report(from, empires[static_cast<size_t>(from)].name + " and " + other.name + (wanted == Relation::Alliance ? " are allies now" : " make peace"));
  return true;
}

void GalaxyModel::answerOffer(bool accepts) {
  if (offer.from < 0) return;
  if (accepts) {
    setRelation(offer.from, 0, offer.relation);
    report(0, std::string(offer.relation == Relation::Alliance ? "Alliance with " : "Peace with ") + empires[static_cast<size_t>(offer.from)].name);
  } else {
    empires[static_cast<size_t>(offer.from)].trust[0] -= 0.15f;
  }
  offer = {};
}

void GalaxyModel::report(int about, std::string text) {
  (void)about;
  if (news.size() < 6) news.push_back(std::move(text));
}

// ---- Time ----

void GalaxyModel::step(float dt) {
  seconds += dt;
  for (int number = 0; number < static_cast<int>(empires.size()); ++number) {
    Empire& empire = empires[static_cast<size_t>(number)];
    if (!empire.isAlive) continue;
    empire.credits += income(number) * dt;
    if (starsOf(number) == 0 && strength(number) < 1) {
      empire.isAlive = false;
      report(number, empire.name + (empire.isPlayed ? " have lost everything" : " is no more"));
      continue;
    }
    if (stars[static_cast<size_t>(empire.capital)].owner != number) {  // Another star becomes the capital.
      float largest = 0;
      for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
        const Star& star = stars[static_cast<size_t>(index)];
        if (star.owner == number && star.size * static_cast<float>(star.level) > largest) largest = star.size * static_cast<float>(star.level), empire.capital = index;
      }
    }
    if (!empire.isPlayed && (empire.thinks -= dt) <= 0) {
      empire.thinks = random.between(1.0f, 2.4f) / skill;
      think(number);
    }
  }
  if (offer.from >= 0 && ((offer.left -= dt) <= 0 || !empires[static_cast<size_t>(offer.from)].isAlive)) offer = {};

  for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
    Star& star = stars[static_cast<size_t>(index)];
    if (star.attackers > 0) {
      fight(star, index, dt);
      continue;
    }
    if (star.owner < 0) continue;
    const float room = 40 + 40 * star.size * static_cast<float>(star.level);
    star.ships += shipRate(star) * (star.owner == 0 || empires.size() == 1 ? 1 : 0.8f + 0.2f * skill) * std::clamp((room - star.ships) / (room * 0.25f), 0.0f, 1.0f) * dt;
    // Worlds far from the capital of a large empire grow restless; ships in orbit and higher levels keep them calm.
    const Empire& owner = empires[static_cast<size_t>(star.owner)];
    const float away = distance(star.at, stars[static_cast<size_t>(owner.capital)].at) / width, burden = std::max(0.0f, static_cast<float>(starsOf(star.owner)) / static_cast<float>(stars.size()) - 0.22f);
    const float drift = 0.011f - away * burden * 0.09f + std::min(0.012f, star.ships * 0.0003f) + 0.002f * static_cast<float>(star.level);
    star.loyalty = std::clamp(star.loyalty + (index == owner.capital ? 0.02f : drift) * dt, 0.0f, 1.0f);
    if (star.loyalty <= 0) {
      report(star.owner, star.name + " rises against " + (owner.isPlayed ? std::string("you") : owner.name));
      star.owner = neutral;
      star.ships = std::max(8.0f, star.ships * 0.8f);
      star.loyalty = 1;
    }
  }

  for (Fleet& fleet : fleets) fleet.travelled += fleetSpeed * dt;
  for (size_t index = 0; index < fleets.size();) {
    if (fleets[index].travelled < fleets[index].distance) {
      ++index;
      continue;
    }
    const Fleet arrived = fleets[index];
    fleets[index] = fleets.back();
    fleets.pop_back();
    arrive(arrived);
  }
}

void GalaxyModel::arrive(const Fleet& fleet) {
  Star& star = stars[static_cast<size_t>(fleet.to)];
  if (star.owner == fleet.owner) {
    star.ships += fleet.ships;
    return;
  }
  if (star.owner >= 0 && relation(star.owner, fleet.owner) != Relation::War) {
    // Friends are not attacked: allies are helped, others see the fleet turn back.
    if (relation(star.owner, fleet.owner) == Relation::Alliance) {
      star.ships += fleet.ships;
      empires[static_cast<size_t>(star.owner)].trust[static_cast<size_t>(fleet.owner)] = std::min(1.0f, empires[static_cast<size_t>(star.owner)].trust[static_cast<size_t>(fleet.owner)] + fleet.ships * 0.01f);
    } else if (stars[static_cast<size_t>(fleet.from)].owner == fleet.owner) {
      fleets.push_back({fleet.owner, fleet.to, fleet.from, fleet.ships, 0, fleet.distance});
    }
    return;
  }
  if (star.attackers <= 0) {
    star.attacker = fleet.owner;
    star.attackers = fleet.ships;
  } else if (star.attacker == fleet.owner) {
    star.attackers += fleet.ships;
  } else {  // Two attackers meet each other first.
    const float rest = fleet.ships - star.attackers;
    if (rest > 0) star.attacker = fleet.owner;
    star.attackers = std::fabs(rest);
  }
}

// Both sides lose ships in proportion to the number of enemies, so that a clear superiority costs little.
void GalaxyModel::fight(Star& star, int index, float dt) {
  const float defence = defenceOf(star), pace = 0.55f * dt;
  const float lossOfAttackers = (star.ships * defence * 0.5f + 0.6f) * pace, lossOfDefenders = (star.attackers * 0.5f + 0.6f) * pace;
  star.attackers -= lossOfAttackers;
  star.ships -= lossOfDefenders;
  if (star.attackers <= 0) {
    star.attackers = 0;
    star.ships = std::max(0.0f, star.ships);
    star.attacker = neutral;
  } else if (star.ships <= 0) {
    capture(star, index, star.attacker, star.attackers);
  }
}

void GalaxyModel::capture(Star& star, int index, int owner, float ships) {
  const int before = star.owner;
  star.owner = owner;
  star.ships = ships;
  star.attackers = 0;
  star.attacker = neutral;
  star.level = std::max(1, star.level - 1);
  star.loyalty = before == neutral ? 0.8f : 0.55f;
  (void)index;
  if (before >= 0) {
    empires[static_cast<size_t>(before)].trust[static_cast<size_t>(owner)] = std::max(-1.0f, empires[static_cast<size_t>(before)].trust[static_cast<size_t>(owner)] - 0.12f);
    if (empires[static_cast<size_t>(before)].isPlayed) report(owner, star.name + " is lost to " + empires[static_cast<size_t>(owner)].name);
  }
}

// ---- The computer's empires ----

float GalaxyModel::threatTo(int index) const {
  const Star& star = stars[static_cast<size_t>(index)];
  float threat = star.attackers;
  for (const Fleet& fleet : fleets) {
    if (fleet.to == index && relation(fleet.owner, star.owner) == Relation::War) threat += fleet.ships;
  }
  return threat;
}

void GalaxyModel::think(int number) {
  Empire& empire = empires[static_cast<size_t>(number)];
  static constexpr float boldness[] = {1.15f, 1.35f, 1.8f, 1.5f};     // How superior an attack has to be
  static constexpr float reserve[] = {0.12f, 0.2f, 0.45f, 0.3f};      // What stays at home
  const int kind = static_cast<int>(empire.character);
  if (random.chance(0.16f)) beDiplomatic(number);

  // Money: worlds behind the front trade, those at the front build ships. Upgrades go to the best worlds first.
  int best = -1;
  float bestValue = 0;
  for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
    Star& star = stars[static_cast<size_t>(index)];
    if (star.owner != number) continue;
    float nearestEnemy = 1e9f;
    for (const Star& other : stars) {
      if (other.owner != number && (other.owner < 0 || relation(number, other.owner) == Relation::War)) nearestEnemy = std::min(nearestEnemy, distance(other.at, star.at));
    }
    star.focus = nearestEnemy > (empire.character == Character::Settler ? 90 : 115) || (empire.credits < 30 && threatTo(index) == 0 && random.chance(0.3f)) ? Focus::Credits : Focus::Ships;
    const float value = star.size / upgradeCost(index) * (star.loyalty < 0.4f ? 2 : 1);
    if (star.level < 5 && value > bestValue) bestValue = value, best = index;
  }
  if (best >= 0) upgrade(best);

  // Help where an attack is under way and can still be stopped.
  for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
    const Star& star = stars[static_cast<size_t>(index)];
    if (star.owner != number) continue;
    const float missing = threatTo(index) * 1.05f - star.ships * defenceOf(star);
    if (missing <= 0) continue;
    int helper = -1;
    float nearest = 130;
    for (int other = 0; other < static_cast<int>(stars.size()); ++other) {
      const Star& candidate = stars[static_cast<size_t>(other)];
      if (other != index && candidate.owner == number && candidate.ships * 0.7f > missing && threatTo(other) == 0 && distance(candidate.at, star.at) < nearest) nearest = distance(candidate.at, star.at), helper = other;
    }
    if (helper >= 0) {
      send(helper, index, std::min(0.9f, missing * 1.2f / stars[static_cast<size_t>(helper)].ships));
      return;
    }
  }

  // Attack the target with the best return: large, close and weakly held. Several stars join in if one is not enough.
  int target = -1;
  float highest = 0;
  for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
    const Star& star = stars[static_cast<size_t>(index)];
    if (star.owner == number || (star.owner >= 0 && relation(number, star.owner) != Relation::War)) continue;
    float nearest = 1e9f;
    for (const Star& own : stars) {
      if (own.owner == number) nearest = std::min(nearest, distance(own.at, star.at));
    }
    float under = 0;
    for (const Fleet& fleet : fleets) under += fleet.owner == number && fleet.to == index ? fleet.ships : 0;
    if (under > star.ships * defenceOf(star)) continue;
    const float appeal = (star.size * (1 + 0.25f * static_cast<float>(star.level)) + (star.owner == neutral && empire.character == Character::Settler ? 0.8f : 0)) / ((nearest + 25) * (star.ships * defenceOf(star) + 8)) * random.between(0.8f, 1.25f);
    if (appeal > highest) highest = appeal, target = index;
  }
  if (target < 0) return;
  const Star& goal = stars[static_cast<size_t>(target)];
  float needed = (goal.ships + (goal.owner >= 0 ? shipRate(goal) * 8 : 0)) * defenceOf(goal) * boldness[kind] + 3;
  std::vector<std::pair<float, int>> near;
  for (int index = 0; index < static_cast<int>(stars.size()); ++index) {
    const Star& star = stars[static_cast<size_t>(index)];
    if (star.owner == number && threatTo(index) == 0 && star.ships > 5) near.emplace_back(distance(star.at, goal.at), index);
  }
  std::sort(near.begin(), near.end());
  float available = 0;
  size_t joined = 0;
  for (; joined < near.size() && joined < 4 && available < needed; ++joined) available += std::floor(stars[static_cast<size_t>(near[joined].second)].ships * (1 - reserve[kind]));
  if (available >= needed) {
    for (size_t index = 0; index < joined && needed > 0; ++index) {
      const float ships = stars[static_cast<size_t>(near[index].second)].ships, part = std::min(needed + 1, ships * (1 - reserve[kind]));
      if (send(near[index].second, target, part / ships)) needed -= part;
    }
    return;
  }
  // Not strong enough yet: ships from the rear move up to the front.
  for (const auto& [away, index] : near) {
    const Star& star = stars[static_cast<size_t>(index)];
    if (away > near.front().first + 60 && star.ships > 20 && near.front().second != index) {
      send(index, near.front().second, 0.6f);
      return;
    }
  }
}

void GalaxyModel::beDiplomatic(int number) {
  Empire& empire = empires[static_cast<size_t>(number)];
  const int other = random.below(static_cast<int>(empires.size()));
  if (other == number || !empires[static_cast<size_t>(other)].isAlive) return;
  float& trust = empire.trust[static_cast<size_t>(other)];
  if (relation(number, other) != Relation::War) trust = std::min(1.0f, trust + 0.03f);
  const float ratio = strength(number) / std::max(1.0f, strength(other));
  int enemies = 0;
  for (int index = 0; index < static_cast<int>(empires.size()); ++index) enemies += index != number && empires[static_cast<size_t>(index)].isAlive && relation(number, index) == Relation::War;
  if (relation(number, other) != Relation::War) {
    // Treaties end when they no longer pay: with nobody else left, or when a conqueror sees weakness.
    const bool isGreedy = empire.character == Character::Conqueror && ratio > 1.7f && trust < 0.6f && random.chance(0.25f);
    if ((enemies == 0 && random.chance(0.35f)) || isGreedy) declareWar(number, other);
    return;
  }
  const bool isInTrouble = ratio < 0.7f || enemies >= 3;
  if (!isInTrouble && !(empire.character == Character::Diplomat && random.chance(0.4f))) return;
  if (enemies <= 1 && !isInTrouble) return;
  if (empires[static_cast<size_t>(other)].isPlayed) {
    if (offer.from < 0 && trust > -0.6f) offer = {number, relation(number, other) == Relation::Peace ? Relation::Alliance : Relation::Peace, 18};
  } else {
    propose(number, other, Relation::Peace);
  }
}

}  // namespace cyborg
