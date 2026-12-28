#include "RandomGenerator.h"

#include <cmath>
#include <unordered_map>

#include "../hardware/SystemInfo.h"

namespace cyborg {

namespace {

constexpr double largestScaled = 9e15;

uint64_t randomBelow(uint64_t limit) {  // Zero stands for 2^64.
  uint64_t value;
  if (limit == 0) {
    systeminfo::fillRandom(&value, sizeof(value));
    return value;
  }
  const uint64_t rejectBelow = (0 - limit) % limit;
  do {
    systeminfo::fillRandom(&value, sizeof(value));
  } while (value < rejectBelow);
  return value % limit;
}

}  // namespace

const char* describe(RandomError error) {
  switch (error) {
    case RandomError::None:
      return "";
    case RandomError::EmptyRange:
      return "The minimum must not be above the maximum";
    case RandomError::TooFewValues:
      return "The range holds fewer different values than that";
    case RandomError::TooMany:
      return "Ask for between 1 and 1000 values";
  }
  return "";
}

RandomError randomIntegers(int64_t lowest, int64_t highest, int count, bool unique, std::vector<int64_t>& values) {
  values.clear();
  if (lowest > highest) return RandomError::EmptyRange;
  if (count < 1 || count > maximumRandomCount) return RandomError::TooMany;
  const uint64_t range = static_cast<uint64_t>(highest) - static_cast<uint64_t>(lowest) + 1;
  const auto toValue = [lowest](uint64_t offset) { return static_cast<int64_t>(static_cast<uint64_t>(lowest) + offset); };
  if (!unique) {
    for (int index = 0; index < count; ++index) values.push_back(toValue(randomBelow(range)));
    return RandomError::None;
  }
  if (range != 0 && range < static_cast<uint64_t>(count)) return RandomError::TooFewValues;
  // A Fisher-Yates shuffle of the whole range that stores only the positions it has touched.
  std::unordered_map<uint64_t, uint64_t> moved;
  const auto at = [&moved](uint64_t position) {
    const auto entry = moved.find(position);
    return entry == moved.end() ? position : entry->second;
  };
  for (uint64_t index = 0; index < static_cast<uint64_t>(count); ++index) {
    const uint64_t chosen = index + randomBelow(range - index);
    values.push_back(toValue(at(chosen)));
    moved[chosen] = at(index);
  }
  return RandomError::None;
}

RandomError randomDecimals(double lowest, double highest, int places, int count, bool unique, std::vector<double>& values) {
  values.clear();
  const double scale = std::pow(10.0, places);
  const double first = std::ceil(lowest * scale - 1e-9), last = std::floor(highest * scale + 1e-9);
  if (!(first <= last) || std::fabs(first) > largestScaled || std::fabs(last) > largestScaled) return RandomError::EmptyRange;
  std::vector<int64_t> steps;
  const RandomError error = randomIntegers(static_cast<int64_t>(first), static_cast<int64_t>(last), count, unique, steps);
  for (const int64_t step : steps) values.push_back(static_cast<double>(step) / scale);
  return error;
}

}  // namespace cyborg
