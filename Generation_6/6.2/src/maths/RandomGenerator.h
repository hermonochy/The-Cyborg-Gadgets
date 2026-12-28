#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cyborg {

enum class RandomError : uint8_t { None, EmptyRange, TooFewValues, TooMany };
const char* describe(RandomError error);

inline constexpr int maximumRandomCount = 1000;

// Every integer in the range is equally likely: draws that would favour small values are thrown away and repeated.
RandomError randomIntegers(int64_t lowest, int64_t highest, int count, bool unique, std::vector<int64_t>& values);

// Evenly spread decimals with the given number of places, both ends included.
RandomError randomDecimals(double lowest, double highest, int places, int count, bool unique, std::vector<double>& values);

}  // namespace cyborg
