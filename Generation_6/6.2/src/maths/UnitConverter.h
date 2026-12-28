#pragma once

#include <cstddef>

namespace cyborg {

// value in the category's base unit = value * factor + offset
struct Unit {
  const char* name;
  const char* symbol;
  double factor;
  double offset;
};

struct UnitCategory {
  const char* name;
  const Unit* units;
  size_t count;
};

// To add a unit, add a line to its table in UnitConverter.cpp. The interface picks it up by itself.
extern const UnitCategory unitCategories[];
extern const size_t unitCategoryCount;

double convertUnit(double value, const Unit& from, const Unit& to);

}  // namespace cyborg
