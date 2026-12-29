#pragma once

#include "../../src/games/strategy/SettlementModel.h"

using Village = cyborg::SettlementModel;
using cyborg::GameRandom;


// Plans like a sensible beginner: whatever is short gets built next.
inline void manage(Village& village, GameRandom& random) {
  using Kind = Village::Kind;
  using Good = Village::Good;
  if (village.question.id >= 0) village.answer(village.question.id == 4 ? (village.defence() >= static_cast<float>(village.question.amount) ? 0 : 1) : (village.question.id == 0 && village.housing() < village.people + 4) || (village.question.id == 2 && village.stock[0] > 80) ? 1 : 0);
  const auto stock = [&](Good good) { return village.stock[static_cast<size_t>(good)]; };
  for (const auto& building : village.buildings) {
    if (!building.isDone()) return;
  }
  const int farms = village.count(Kind::Farm), fishers = village.count(Kind::Fisher), cutters = village.count(Kind::Woodcutter);
  std::vector<Kind> wishes;
  if (cutters == 0) wishes.push_back(Kind::Woodcutter);
  if (static_cast<float>(farms * 7 + fishers * 5) < static_cast<float>(village.people) * 0.9f) wishes.push_back(fishers * 2 < farms ? Kind::Fisher : Kind::Farm), wishes.push_back(Kind::Farm);
  if (village.count(Kind::Quarry) == 0 && village.people > 7) wishes.push_back(Kind::Quarry);
  if (cutters * 16 < village.people) wishes.push_back(Kind::Woodcutter);
  if (village.housing() - village.people < 3 && village.idle() < village.people / 3 + 6) wishes.push_back(Kind::House);
  if (village.count(Kind::Granary) * 26 < village.people) wishes.push_back(Kind::Granary);
  if (village.levels(Kind::Tavern) * 30 < village.people && village.happiness < 0.6f) wishes.push_back(Kind::Tavern);
  if (village.count(Kind::Workshop) * 40 < village.people) wishes.push_back(Kind::Workshop);
  if (village.levels(Kind::Healer) * 26 < village.people) wishes.push_back(Kind::Healer);
  if (village.count(Kind::Watchtower) * 24 < village.people) wishes.push_back(Kind::Watchtower);
  if (village.count(Kind::Market) == 0) wishes.push_back(Kind::Market);
  if (village.count(Kind::School) * 60 < village.people) wishes.push_back(Kind::School);
  for (const Kind wish : wishes) {
    if (village.mostPeople < Village::infoOf(wish).needsPeople) continue;
    int places = 0, chosenX = -1, chosenY = -1, best = -1;
    for (int y = 0; y < Village::rows; ++y) {
      for (int x = 0; x < Village::columns; ++x) {
        if (!village.canBuild(wish, x, y)) continue;
        const bool isFertile = village.ground[static_cast<size_t>(y * Village::columns + x)] == Village::Ground::Fertile;
        const int value = (wish == Kind::Farm) == isFertile ? 2 : 1;
        if (value > best || (value == best && random.below(++places) == 0)) best = value, chosenX = x, chosenY = y;
      }
    }
    if (chosenX >= 0) {
      if (village.build(wish, chosenX, chosenY)) return;
      if (!village.canPay(village.costOf(wish, 1))) return;  // Saves for it
    } else {
      for (int index = 0; index < static_cast<int>(village.buildings.size()); ++index) {
        if (village.buildings[static_cast<size_t>(index)].kind == wish && village.improve(index)) return;
      }
    }
  }
  if (stock(Good::Gold) > village.landCost() + 25) village.buyLand();
}

