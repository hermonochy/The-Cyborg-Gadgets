#include "UnitConverter.h"

namespace cyborg {

namespace {

constexpr double pi = 3.14159265358979323846;

constexpr Unit length[] = {
    {"Metre", "m", 1, 0},           {"Kilometre", "km", 1000, 0},      {"Centimetre", "cm", 0.01, 0},
    {"Millimetre", "mm", 0.001, 0}, {"Micrometre", "µm", 1e-6, 0},     {"Nanometre", "nm", 1e-9, 0},
    {"Inch", "in", 0.0254, 0},      {"Foot", "ft", 0.3048, 0},         {"Yard", "yd", 0.9144, 0},
    {"Mile", "mi", 1609.344, 0},    {"Nautical mile", "nmi", 1852, 0}, {"Astronomical unit", "au", 149597870700.0, 0},
    {"Light year", "ly", 9460730472580800.0, 0},
};

constexpr Unit area[] = {
    {"Square metre", "m²", 1, 0},         {"Square kilometre", "km²", 1e6, 0},    {"Square centimetre", "cm²", 1e-4, 0},
    {"Square millimetre", "mm²", 1e-6, 0}, {"Hectare", "ha", 1e4, 0},              {"Acre", "ac", 4046.8564224, 0},
    {"Square inch", "in²", 0.00064516, 0}, {"Square foot", "ft²", 0.09290304, 0},  {"Square yard", "yd²", 0.83612736, 0},
    {"Square mile", "mi²", 2589988.110336, 0},
};

constexpr Unit volume[] = {
    {"Litre", "L", 1, 0},                    {"Millilitre", "mL", 0.001, 0},          {"Cubic metre", "m³", 1000, 0},
    {"Cubic centimetre", "cm³", 0.001, 0},   {"UK teaspoon", "tsp", 0.00591938802083333, 0},
    {"UK tablespoon", "tbsp", 0.0177581640625, 0}, {"UK fluid ounce", "fl oz", 0.0284130625, 0}, {"UK pint", "pt", 0.56826125, 0},
    {"UK gallon", "gal", 4.54609, 0},        {"US teaspoon", "US tsp", 0.00492892159375, 0},
    {"US tablespoon", "US tbsp", 0.01478676478125, 0}, {"US fluid ounce", "US fl oz", 0.0295735295625, 0},
    {"US cup", "US cup", 0.2365882365, 0},   {"US pint", "US pt", 0.473176473, 0},    {"US gallon", "US gal", 3.785411784, 0},
    {"Cubic inch", "in³", 0.016387064, 0},   {"Cubic foot", "ft³", 28.316846592, 0},
};

constexpr Unit mass[] = {
    {"Kilogram", "kg", 1, 0},      {"Gram", "g", 0.001, 0},          {"Milligram", "mg", 1e-6, 0}, {"Microgram", "µg", 1e-9, 0},
    {"Tonne", "t", 1000, 0},       {"Ounce", "oz", 0.028349523125, 0}, {"Pound", "lb", 0.45359237, 0}, {"Stone", "st", 6.35029318, 0},
    {"US ton", "US ton", 907.18474, 0}, {"UK ton", "UK ton", 1016.0469088, 0}, {"Carat", "ct", 0.0002, 0},
};

constexpr Unit time[] = {
    {"Second", "s", 1, 0},      {"Millisecond", "ms", 0.001, 0}, {"Microsecond", "µs", 1e-6, 0}, {"Nanosecond", "ns", 1e-9, 0},
    {"Minute", "min", 60, 0},   {"Hour", "h", 3600, 0},          {"Day", "d", 86400, 0},          {"Week", "wk", 604800, 0},
    {"Month (average)", "mo", 2629746, 0}, {"Year (average)", "yr", 31556952, 0},
};

constexpr Unit speed[] = {
    {"Metre per second", "m/s", 1, 0},      {"Kilometre per hour", "km/h", 1 / 3.6, 0}, {"Mile per hour", "mph", 0.44704, 0},
    {"Knot", "kn", 1852.0 / 3600, 0},       {"Foot per second", "ft/s", 0.3048, 0},     {"Speed of light", "c", 299792458, 0},
};

constexpr Unit temperature[] = {
    {"Celsius", "°C", 1, 273.15},
    {"Fahrenheit", "°F", 5.0 / 9, 459.67 * 5 / 9},
    {"Kelvin", "K", 1, 0},
    {"Rankine", "°R", 5.0 / 9, 0},
};

constexpr Unit energy[] = {
    {"Joule", "J", 1, 0},          {"Kilojoule", "kJ", 1000, 0},      {"Megajoule", "MJ", 1e6, 0},
    {"Calorie", "cal", 4.184, 0},  {"Kilocalorie", "kcal", 4184, 0},  {"Watt hour", "Wh", 3600, 0},
    {"Kilowatt hour", "kWh", 3.6e6, 0}, {"Electronvolt", "eV", 1.602176634e-19, 0},
    {"British thermal unit", "BTU", 1055.05585262, 0}, {"Foot-pound", "ft·lb", 1.3558179483314, 0},
};

constexpr Unit power[] = {
    {"Watt", "W", 1, 0},        {"Milliwatt", "mW", 0.001, 0}, {"Kilowatt", "kW", 1000, 0}, {"Megawatt", "MW", 1e6, 0},
    {"Horsepower (UK)", "hp", 745.69987158227022, 0}, {"Horsepower (metric)", "PS", 735.49875, 0},
    {"BTU per hour", "BTU/h", 1055.05585262 / 3600, 0},
};

constexpr Unit pressure[] = {
    {"Pascal", "Pa", 1, 0},      {"Hectopascal", "hPa", 100, 0},    {"Kilopascal", "kPa", 1000, 0}, {"Megapascal", "MPa", 1e6, 0},
    {"Bar", "bar", 1e5, 0},      {"Millibar", "mbar", 100, 0},      {"Atmosphere", "atm", 101325, 0},
    {"Pound per square inch", "psi", 6894.757293168, 0}, {"Millimetre of mercury", "mmHg", 133.322387415, 0}, {"Torr", "Torr", 101325.0 / 760, 0},
};

constexpr Unit angle[] = {
    {"Degree", "°", pi / 180, 0},           {"Radian", "rad", 1, 0},           {"Gradian", "gon", pi / 200, 0},
    {"Arcminute", "′", pi / 10800, 0},      {"Arcsecond", "″", pi / 648000, 0}, {"Full turn", "turn", 2 * pi, 0},
};

template <size_t count>
constexpr UnitCategory category(const char* name, const Unit (&units)[count]) {
  return {name, units, count};
}

}  // namespace

const UnitCategory unitCategories[] = {
    category("Length", length), category("Area", area),     category("Volume", volume), category("Mass", mass),
    category("Time", time),     category("Speed", speed),   category("Temperature", temperature), category("Energy", energy),
    category("Power", power),   category("Pressure", pressure), category("Angle", angle),
};
const size_t unitCategoryCount = sizeof(unitCategories) / sizeof(unitCategories[0]);

double convertUnit(double value, const Unit& from, const Unit& to) { return (value * from.factor + from.offset - to.offset) / to.factor; }

}  // namespace cyborg
