#include "SettlementModel.h"

#include <algorithm>
#include <cmath>

namespace cyborg {

namespace {

float& at(std::array<float, SettlementModel::goodCount>& stock, SettlementModel::Good good) { return stock[static_cast<size_t>(good)]; }

}  // namespace

const SettlementModel::KindInfo& SettlementModel::infoOf(Kind kind) {
  // Costs: food, wood, stone, tools, gold
  static const KindInfo infos[kindCount] = {{"", "", {0, 0, 0, 0, 0}, 0, 0},
                                            {"House", "homes for 5", {0, 14, 0, 0, 0}, 0, 0},
                                            {"Farm", "food, not in winter", {0, 12, 0, 0, 0}, 3, 0},
                                            {"Fisher", "food, needs water", {0, 16, 0, 0, 0}, 2, 0},
                                            {"Woodcutter", "wood, needs forest", {0, 8, 0, 0, 0}, 2, 0},
                                            {"Quarry", "stone, needs rock", {0, 20, 0, 0, 0}, 3, 0},
                                            {"Workshop", "tools from wood, stone", {0, 24, 16, 0, 0}, 3, 14},
                                            {"Market", "gold from tools", {0, 26, 14, 0, 0}, 2, 18},
                                            {"Granary", "room for stores", {0, 24, 8, 0, 0}, 0, 0},
                                            {"Healer", "keeps people well", {0, 20, 16, 4, 0}, 1, 20},
                                            {"School", "better work", {0, 30, 24, 8, 30}, 2, 32},
                                            {"Tavern", "makes people happy", {0, 28, 12, 0, 20}, 1, 16},
                                            {"Watchtower", "against raids and fire", {0, 16, 28, 4, 0}, 2, 12}};
  return infos[static_cast<size_t>(kind)];
}

void SettlementModel::create(uint32_t seed, float hardness) {
  mapSeed = seed;
  difficulty = hardness;
  random.seed(seed);
  buildings.clear();
  news.clear();
  question = {};
  // Water runs along one side, forests and rocks lie in patches.
  ground.fill(Ground::Grass);
  const auto patch = [&](Ground kind, int x, int y, int size) {
    for (int step = 0; step < size; ++step) {
      if (x >= 0 && y >= 0 && x < columns && y < rows && ground[static_cast<size_t>(y * columns + x)] == Ground::Grass) ground[static_cast<size_t>(y * columns + x)] = kind;
      random.chance(0.5f) ? x += random.chance(0.5f) ? 1 : -1 : y += random.chance(0.5f) ? 1 : -1;
    }
  };
  const bool isLeft = random.chance(0.5f);
  int shore = random.whole(1, 2);
  for (int y = 0; y < rows; ++y) {
    for (int x = 0; x < shore; ++x) ground[static_cast<size_t>(y * columns + (isLeft ? x : columns - 1 - x))] = Ground::Water;
    shore = std::clamp(shore + random.whole(-1, 1), 1, 3);
  }
  // One of each within reach of the first houses, the others anywhere
  const int middleX = columns / 2, middleY = rows / 2;
  patch(Ground::Forest, middleX - 3, middleY - 2 + random.below(4), 9);
  patch(Ground::Rock, middleX + 2, middleY - 2 + random.below(4), 5);
  patch(Ground::Fertile, middleX - 1 + random.below(3), middleY + 1, 8);
  for (int number = 0; number < 4; ++number) patch(random.chance(0.6f) ? Ground::Forest : Ground::Rock, random.below(columns), random.below(rows), random.whole(5, 10));
  for (int number = 0; number < 3; ++number) patch(Ground::Fertile, random.below(columns), random.below(rows), 7);
  ground[static_cast<size_t>(middleY * columns + middleX)] = Ground::Grass;

  stock = {70, 80, 20, 5, 30};
  making = {};
  people = mostPeople = 6;
  happiness = 0.65f;
  health = 0.9f;
  tax = 1;
  land = 1;
  seconds = growth = hunger = cold = mood = burning = 0;
  nextEvent = 55;
  Building first;
  first.x = middleX;
  first.y = middleY;
  first.kind = Kind::House;
  first.progress = 1;
  buildings.push_back(first);
  first.x = middleX - 1;
  if (ground[static_cast<size_t>(middleY * columns + middleX - 1)] == Ground::Water) first.x = middleX + 1;
  ground[static_cast<size_t>(middleY * columns + first.x)] = Ground::Grass;
  buildings.push_back(first);
}

// ---- Questions about the present state ----

int SettlementModel::buildingAt(int x, int y) const {
  for (size_t index = 0; index < buildings.size(); ++index) {
    if (buildings[index].x == x && buildings[index].y == y) return static_cast<int>(index);
  }
  return -1;
}

bool SettlementModel::isOpen(int x, int y) const { return x >= 0 && y >= 0 && x < columns && y < rows && std::abs(x - columns / 2) <= land + 2 && std::abs(y - rows / 2) <= land + 1; }

int SettlementModel::near(int x, int y, Ground kind) const {
  int total = 0;
  for (int dy = -1; dy <= 1; ++dy) {
    for (int dx = -1; dx <= 1; ++dx) {
      const int nx = x + dx, ny = y + dy;
      total += nx >= 0 && ny >= 0 && nx < columns && ny < rows && ground[static_cast<size_t>(ny * columns + nx)] == kind ? 1 : 0;
    }
  }
  return total;
}

bool SettlementModel::canBuild(Kind kind, int x, int y) const {
  if (!isOpen(x, y) || buildingAt(x, y) >= 0 || mostPeople < infoOf(kind).needsPeople) return false;
  const Ground here = ground[static_cast<size_t>(y * columns + x)];
  if (here == Ground::Water || here == Ground::Rock) return false;
  if (here == Ground::Forest) return kind == Kind::Woodcutter;
  if (kind == Kind::Woodcutter) return near(x, y, Ground::Forest) > 0;
  if (kind == Kind::Quarry) return near(x, y, Ground::Rock) > 0;
  if (kind == Kind::Fisher) return near(x, y, Ground::Water) > 0;
  return true;
}

std::array<float, SettlementModel::goodCount> SettlementModel::costOf(Kind kind, int level) const {
  std::array<float, goodCount> cost{};
  for (size_t good = 0; good < goodCount; ++good) cost[good] = static_cast<float>(infoOf(kind).cost[good]) * (level == 1 ? 1 : level == 2 ? 1.6f : 2.6f);
  if (level > 1) cost[static_cast<size_t>(Good::Stone)] += 10.0f * static_cast<float>(level), cost[static_cast<size_t>(Good::Tools)] += 6.0f * static_cast<float>(level - 1);
  return cost;
}

bool SettlementModel::canPay(const std::array<float, goodCount>& cost) const {
  for (size_t good = 0; good < goodCount; ++good) {
    if (stock[good] < cost[good]) return false;
  }
  return true;
}

int SettlementModel::housing() const {
  int total = 0;
  for (const Building& building : buildings) total += building.kind == Kind::House && building.isDone() ? 2 + 3 * building.level : 0;
  return total;
}
int SettlementModel::storage() const { return 100 + 80 * levels(Kind::Granary); }
int SettlementModel::count(Kind kind) const {
  return static_cast<int>(std::count_if(buildings.begin(), buildings.end(), [kind](const Building& building) { return building.kind == kind && building.isDone(); }));
}
int SettlementModel::levels(Kind kind) const {
  int total = 0;
  for (const Building& building : buildings) total += building.kind == kind && building.isDone() ? building.level : 0;
  return total;
}
int SettlementModel::idle() const {
  int working = 0;
  for (const Building& building : buildings) working += building.workers;
  return people - working;
}

// ---- Orders ----

bool SettlementModel::build(Kind kind, int x, int y) {
  const std::array<float, goodCount> cost = costOf(kind, 1);
  if (!canBuild(kind, x, y) || !canPay(cost)) return false;
  for (size_t good = 0; good < goodCount; ++good) stock[good] -= cost[good];
  Building building;
  building.x = x;
  building.y = y;
  building.kind = kind;
  buildings.push_back(building);
  return true;
}

bool SettlementModel::improve(int index) {
  Building& building = buildings[static_cast<size_t>(index)];
  if (!building.isDone() || building.level >= 3) return false;
  const std::array<float, goodCount> cost = costOf(building.kind, building.level + 1);
  if (!canPay(cost)) return false;
  for (size_t good = 0; good < goodCount; ++good) stock[good] -= cost[good];
  ++building.level;
  return true;
}

void SettlementModel::remove(int index) {
  const Building& building = buildings[static_cast<size_t>(index)];
  at(stock, Good::Wood) += static_cast<float>(infoOf(building.kind).cost[1]) * 0.5f;
  buildings.erase(buildings.begin() + index);
}

bool SettlementModel::buyLand() {
  if (land >= 4 || at(stock, Good::Gold) < landCost()) return false;
  at(stock, Good::Gold) -= landCost();
  ++land;
  return true;
}

// ---- Time ----

void SettlementModel::step(float dt) {
  if (people <= 0) return;
  const Season before = season();
  seconds += dt;
  if (season() != before) {
    if (season() == Season::Winter) say("Winter: farms rest, stoves burn wood");
    if (season() == Season::Spring) say("Spring of year " + std::to_string(year()));
  }
  assignWorkers();
  work(dt);
  live(dt);
  if (question.id >= 0 && (question.left -= dt) <= 0) answer(1);
  if ((nextEvent -= dt) <= 0) {
    nextEvent = random.between(26, 48) / (0.7f + 0.3f * difficulty);
    happen();
  }
}

// Food comes first, then what is needed to live through the winter, then everything else.
void SettlementModel::assignWorkers() {
  int left = people;
  for (Building& building : buildings) building.workers = 0;
  const bool isHungry = at(stock, Good::Food) < static_cast<float>(people) * 3.5f, isCold = at(stock, Good::Wood) < 30;
  static constexpr Kind usual[] = {Kind::Farm, Kind::Fisher, Kind::Woodcutter, Kind::Healer, Kind::Watchtower, Kind::Quarry, Kind::Tavern, Kind::Workshop, Kind::Market, Kind::School};
  const auto serve = [&](Kind kind) {
    for (Building& building : buildings) {
      if (building.kind != kind || !building.isDone() || building.workers > 0) continue;
      if (kind == Kind::Farm && season() == Season::Winter) continue;
      building.workers = std::min(left, infoOf(kind).workers);
      left -= building.workers;
    }
  };
  if (isHungry) serve(Kind::Fisher), serve(Kind::Farm);
  if (isCold) serve(Kind::Woodcutter);
  for (const Kind kind : usual) serve(kind);
}

void SettlementModel::work(float dt) {
  std::array<float, goodCount> made{};
  const float learning = 1 + 0.12f * static_cast<float>(std::min(4, levels(Kind::School))), eagerness = (0.6f + 0.6f * happiness) * (0.6f + 0.45f * health) * learning;
  const auto room = static_cast<float>(storage());
  bool isBuilding = false;
  for (Building& building : buildings) {
    if (!building.isDone()) {
      if (!isBuilding) building.progress = std::min(1.0f, building.progress + dt * 0.16f * (0.6f + 0.05f * static_cast<float>(std::min(10, people))));
      isBuilding = true;  // One after the other
      if (building.isDone()) say(std::string(infoOf(building.kind).name) + " finished");
      continue;
    }
    if (building.workers == 0) continue;
    const float effort = static_cast<float>(building.workers) * eagerness * (0.75f + 0.25f * static_cast<float>(building.level)) * dt;
    switch (building.kind) {
      case Kind::Farm: {
        static constexpr float seasons[] = {0.9f, 1.25f, 1.6f, 0};
        const bool isFertile = ground[static_cast<size_t>(building.y * columns + building.x)] == Ground::Fertile;
        at(made, Good::Food) += effort * 0.23f * seasons[static_cast<int>(season())] * (isFertile ? 1.5f : 1);
        break;
      }
      case Kind::Fisher:
        at(made, Good::Food) += effort * 0.17f * (season() == Season::Winter ? 0.7f : 1);
        break;
      case Kind::Woodcutter:
        at(made, Good::Wood) += effort * 0.20f * (0.7f + 0.1f * static_cast<float>(std::min(5, near(building.x, building.y, Ground::Forest))));
        break;
      case Kind::Quarry:
        at(made, Good::Stone) += effort * 0.062f;
        break;
      case Kind::Workshop: {
        const float most = std::min(at(stock, Good::Wood) / 1.0f, at(stock, Good::Stone) / 0.5f), amount = std::min(effort * 0.040f, most);
        at(made, Good::Wood) -= amount;
        at(made, Good::Stone) -= amount * 0.5f;
        at(made, Good::Tools) += amount;
        break;
      }
      case Kind::Market: {
        // Sells what is above a reserve for one's own needs.
        const float amount = std::min(effort * 0.075f, std::max(0.0f, at(stock, Good::Tools) - 15));
        at(made, Good::Tools) -= amount;
        at(made, Good::Gold) += amount * 5 + effort * 0.022f * static_cast<float>(people) * 0.1f;
        break;
      }
      default:
        break;
    }
  }
  static constexpr float taxes[] = {0.35f, 1, 1.9f};
  at(made, Good::Gold) += taxes[tax] * static_cast<float>(people) * 0.015f * dt;
  for (size_t good = 0; good < goodCount; ++good) {
    stock[good] = std::max(0.0f, stock[good] + made[good]);
    if (good != static_cast<size_t>(Good::Gold)) stock[good] = std::min(stock[good], std::max(room, stock[good] - made[good]));
    making[good] += (made[good] / dt - making[good]) * std::min(1.0f, dt * 0.6f);
  }
}

void SettlementModel::live(float dt) {
  const auto souls = static_cast<float>(people);
  float& food = at(stock, Good::Food);
  const float eaten = foodNeeded() * dt;
  const bool isHungry = food < eaten;
  food = std::max(0.0f, food - eaten);
  hunger = std::clamp(hunger + (isHungry ? dt / 16 : -dt / 6), 0.0f, 1.0f);
  float& wood = at(stock, Good::Wood);
  const float burnt = season() == Season::Winter ? souls * 0.0135f * dt * difficulty : 0;
  const bool isCold = burnt > 0 && wood < burnt;
  wood = std::max(0.0f, wood - burnt);
  cold = std::clamp(cold + (isCold ? dt / 18 : -dt / 6), 0.0f, 1.0f);

  const float crowding = std::max(0.0f, souls / std::max(1.0f, static_cast<float>(housing())) - 1);
  const float care = std::min(1.0f, static_cast<float>(levels(Kind::Healer)) * 26 / std::max(1.0f, souls));
  const float healthGoal = std::clamp(0.72f + 0.3f * care - 0.0022f * souls * (1 - care) - 0.5f * hunger - 0.35f * cold - 0.3f * crowding, 0.05f, 1.0f);
  health += (healthGoal - health) * dt * 0.05f;

  static constexpr float burden[] = {0.08f, 0, -0.15f};
  const float fun = std::min(1.0f, static_cast<float>(levels(Kind::Tavern)) * 30 / std::max(1.0f, souls));
  mood *= 1 - 0.022f * dt;
  // The larger a village is, the more its people expect.
  const float happyGoal = std::clamp(0.62f + burden[tax] + 0.22f * fun - 0.0017f * souls * (1 - fun * 0.7f) + 0.2f * (health - 0.7f) - 0.6f * hunger - 0.4f * cold - 0.35f * crowding + mood, 0.0f, 1.0f);
  happiness += (happyGoal - happiness) * dt * 0.07f;

  // People come when there is room, food and a good life, and leave or die when there is not.
  const int room = housing() - people;
  if (hunger > 0.8f || cold > 0.85f || health < 0.25f) {
    growth -= dt * (0.05f + souls * 0.0035f);
  } else if (happiness < 0.28f) {
    growth -= dt * (0.03f + souls * 0.002f);
  } else if (room > 0 && food > souls * 1.2f) {
    growth += dt * (0.07f + 0.006f * souls) * std::max(0.0f, (happiness - 0.35f) * 2.2f);
  }
  while (growth >= 1 && housing() > people) --growth, ++people;
  growth = std::min(growth, 1.0f);
  while (growth <= -1 && people > 0) {
    ++growth;
    --people;
    if (random.chance(0.35f)) say(hunger > 0.8f ? "People starve" : cold > 0.85f ? "People freeze" : health < 0.25f ? "The sick are dying" : "Unhappy people leave");
  }
  mostPeople = std::max(mostPeople, people);

  // Fire spreads from house to house until it is put out.
  if (burning > 0) {
    burning -= dt * (1 + 0.5f * static_cast<float>(levels(Kind::Watchtower)));
    if (burning <= 0) {
      const auto isLost = [](const Building& building) { return building.isBurning; };
      if (std::any_of(buildings.begin(), buildings.end(), isLost)) say("Lost to the fire");
      buildings.erase(std::remove_if(buildings.begin(), buildings.end(), isLost), buildings.end());
    }
  }
}

// ---- Events ----

void SettlementModel::ask(int id, std::string text, std::string first, std::string second, int amount) {
  question.id = id;
  question.text = std::move(text);
  question.answers = {std::move(first), std::move(second)};
  question.amount = amount;
  question.left = 28;
}

void SettlementModel::happen() {
  if (question.id >= 0) return;
  const float gold = at(stock, Good::Gold), food = at(stock, Good::Food);
  for (int tries = 0; tries < 12; ++tries) {
    switch (random.below(9)) {
      case 0:
        if (people < 10) break;
        return ask(0, "Six refugees ask for shelter", "Let them in", "Send away", 6);
      case 1: {
        if (at(stock, Good::Wood) < 45) break;
        return ask(1, "A trader pays 35 gold for 30 wood", "Sell", "Keep it");
      }
      case 2:
        if (gold < 30) break;
        return ask(2, "A trader offers 50 food for 25 gold", "Buy", "No, thanks");
      case 3:
        if (people < 14 || food < 60) break;
        return ask(3, "The people want a feast (40 food)", "Celebrate", "Not now");
      case 4: {
        if (year() < 2 || people < 14) break;
        const int strength = static_cast<int>((5 + 3.2f * static_cast<float>(year()) + 0.05f * static_cast<float>(people)) * difficulty * random.between(0.7f, 1.3f));
        return ask(4, "Raiders, strength " + std::to_string(strength) + ". Ours: " + std::to_string(static_cast<int>(defence())), "Fight", "Pay " + std::to_string(20 + strength * 2) + " gold", strength);
      }
      case 5: {
        if (buildings.size() < 7) break;
        Building& victim = buildings[static_cast<size_t>(random.below(static_cast<int>(buildings.size())))];
        if (!victim.isDone()) break;
        if (random.chance(std::min(0.8f, 0.3f * static_cast<float>(levels(Kind::Watchtower))))) return say("The watch put out a fire in time");
        victim.isBurning = true;
        burning = 6;
        mood -= 0.05f;
        return say(std::string("Fire! The ") + infoOf(victim.kind).name + " burns");
      }
      case 6:
        if (people < 20 || random.chance(0.4f * static_cast<float>(levels(Kind::Healer)))) break;
        health = std::max(0.1f, health - 0.35f);
        return say("A fever goes round");
      case 7:
        if (season() != Season::Autumn) break;
        at(stock, Good::Food) = std::min(static_cast<float>(storage()), food + static_cast<float>(people) * 1.5f);
        mood += 0.08f;
        return say("A rich harvest");
      default:
        if (people < 24 || tax == 0) break;
        return ask(5, "The council calls for lower taxes", "Lower them", "Refuse");
    }
  }
}

void SettlementModel::answer(int choice) {
  const Question asked = question;
  question = {};
  if (asked.id < 0) return;
  const bool isYes = choice == 0;
  float &food = at(stock, Good::Food), &wood = at(stock, Good::Wood), &gold = at(stock, Good::Gold);
  switch (asked.id) {
    case 0:
      if (isYes) people += asked.amount, mostPeople = std::max(mostPeople, people), mood += 0.03f, say("They thank you");
      if (!isYes) mood -= 0.05f;
      break;
    case 1:
      if (isYes && wood >= 30) wood -= 30, gold += 35;
      break;
    case 2:
      if (isYes && gold >= 25) gold -= 25, food = std::min(static_cast<float>(storage()), food + 50);
      break;
    case 3:
      if (isYes && food >= 40) food -= 40, mood += 0.2f, say("A night to remember");
      if (!isYes) mood -= 0.06f;
      break;
    case 4: {
      const auto price = static_cast<float>(20 + asked.amount * 2);
      if (!isYes && gold >= price) {
        gold -= price;
        say("The raiders take the gold and leave");
        break;
      }
      if (defence() * random.between(0.8f, 1.3f) >= static_cast<float>(asked.amount)) {
        mood += 0.12f;
        gold += static_cast<float>(asked.amount);
        say("The raiders are beaten back!");
      } else {
        const int lost = std::min(people - 1, 1 + people / 12);
        people -= lost;
        food *= 0.55f, wood *= 0.6f, gold *= 0.5f;
        mood -= 0.18f;
        say("The raiders plunder the village");
      }
      break;
    }
    case 5:
      if (isYes) {
        tax = std::max(0, tax - 1);
        mood += 0.08f;
      } else {
        mood -= 0.14f;
      }
      break;
    default:
      break;
  }
}

}  // namespace cyborg
