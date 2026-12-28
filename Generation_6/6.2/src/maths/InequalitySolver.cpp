#include "InequalitySolver.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace cyborg {

namespace {

enum class Relation : uint8_t { Less, LessOrEqual, Greater, GreaterOrEqual, Equal, NotEqual };

struct RelationSymbol {
  const char* text;
  Relation relation;
};
constexpr RelationSymbol relationSymbols[] = {
    {"<=", Relation::LessOrEqual}, {">=", Relation::GreaterOrEqual}, {"!=", Relation::NotEqual}, {"≤", Relation::LessOrEqual},
    {"≥", Relation::GreaterOrEqual}, {"≠", Relation::NotEqual}, {"<", Relation::Less}, {">", Relation::Greater}, {"=", Relation::Equal}};

// numerator / denominator (relation) 0
struct Condition {
  Polynomial numerator;
  Polynomial denominator;
  Relation relation = Relation::Less;
  std::vector<RealValue> zeros;
  std::vector<RealValue> poles;
};

using Group = std::vector<Condition>;  // All must hold.

bool isSame(double a, double b) { return std::fabs(a - b) <= 1e-9 * std::max({1.0, std::fabs(a), std::fabs(b)}); }

bool contains(const std::vector<RealValue>& values, double x) {
  return std::any_of(values.begin(), values.end(), [x](const RealValue& value) { return isSame(value.value, x); });
}

bool holdsForSign(Relation relation, int sign) {
  switch (relation) {
    case Relation::Less:
      return sign < 0;
    case Relation::LessOrEqual:
      return sign <= 0;
    case Relation::Greater:
      return sign > 0;
    case Relation::GreaterOrEqual:
      return sign >= 0;
    case Relation::Equal:
      return sign == 0;
    case Relation::NotEqual:
      return sign != 0;
  }
  return false;
}

bool holdsAt(const Condition& condition, double x) {
  if (contains(condition.poles, x)) return false;
  if (contains(condition.zeros, x)) return holdsForSign(condition.relation, 0);
  const double top = condition.numerator.evaluate(x), bottom = condition.denominator.evaluate(x);
  if (condition.numerator.isZero()) return holdsForSign(condition.relation, 0);
  return holdsForSign(condition.relation, (top > 0) == (bottom > 0) ? 1 : -1);
}

bool holdsAt(const std::vector<Group>& alternatives, double x) {
  return std::any_of(alternatives.begin(), alternatives.end(), [x](const Group& group) {
    return std::all_of(group.begin(), group.end(), [x](const Condition& condition) { return holdsAt(condition, x); });
  });
}

// Splits at a word that stands alone, so the "or" in "floor" does not count.
std::vector<std::string> splitAtWord(const std::string& text, const std::string& word) {
  std::vector<std::string> parts;
  std::string lower = text;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  const auto isLetter = [&lower](size_t index) { return index < lower.size() && std::isalpha(static_cast<unsigned char>(lower[index])); };
  size_t start = 0;
  for (size_t found = lower.find(word); found != std::string::npos; found = lower.find(word, found + 1)) {
    if ((found > 0 && isLetter(found - 1)) || isLetter(found + word.size())) continue;
    parts.push_back(text.substr(start, found - start));
    start = found + word.size();
  }
  parts.push_back(text.substr(start));
  return parts;
}

bool addChain(const std::string& text, Group& group, std::string& error) {
  std::vector<std::string> sides{""};
  std::vector<Relation> relations;
  for (size_t index = 0; index < text.size();) {
    const RelationSymbol* matched = nullptr;
    for (const RelationSymbol& symbol : relationSymbols) {
      if (text.compare(index, std::char_traits<char>::length(symbol.text), symbol.text) == 0) {
        matched = &symbol;
        break;
      }
    }
    if (matched) {
      relations.push_back(matched->relation);
      sides.emplace_back();
      index += std::char_traits<char>::length(matched->text);
    } else {
      sides.back() += text[index++];
    }
  }
  if (relations.empty()) {
    error = "Use one of <  ≤  >  ≥ in each part";
    return false;
  }
  for (size_t index = 0; index < relations.size(); ++index) {
    for (const std::string* side : {&sides[index], &sides[index + 1]}) {
      const Expression parsed = Expression::parse(*side);
      if (!parsed.isValid()) {
        error = describe(parsed.error());
        return false;
      }
    }
    const Expression difference = Expression::parse("(" + sides[index] + ")-(" + sides[index + 1] + ")");
    RationalForm form;
    Condition condition;
    condition.relation = relations[index];
    if (!toRationalForm(difference, form) || !toPolynomialInX(form.numerator, condition.numerator) ||
        !toPolynomialInX(form.denominator, condition.denominator)) {
      error = "Only powers of x with plain numbers, and quotients of them, can be solved";
      return false;
    }
    if (condition.numerator.degree() > 0) condition.zeros = findRoots(condition.numerator).roots;
    if (condition.denominator.degree() > 0) condition.poles = findRoots(condition.denominator).roots;
    group.push_back(std::move(condition));
  }
  return true;
}

std::string toNotation(const std::vector<Interval>& intervals) {
  if (intervals.empty()) return "∅";
  std::string text;
  for (const Interval& interval : intervals) {
    if (!text.empty()) text += " ∪ ";
    if (interval.isPoint()) {
      text += "{" + interval.low.text + "}";
      continue;
    }
    text += interval.includesLow ? "[" : "(";
    text += interval.lowIsOpenEnded ? "−∞" : interval.low.text;
    text += ", ";
    text += interval.highIsOpenEnded ? "∞" : interval.high.text;
    text += interval.includesHigh ? "]" : ")";
  }
  return text;
}

}  // namespace

InequalityResult solveInequality(const std::string& text) {
  InequalityResult result;
  std::vector<Group> alternatives;
  for (const std::string& alternative : splitAtWord(text, "or")) {
    Group group;
    for (const std::string& part : splitAtWord(alternative, "and")) {
      if (!addChain(part, group, result.error)) return result;
    }
    alternatives.push_back(std::move(group));
  }

  // The truth can only change at a zero or a pole, so testing those points and one point in each gap settles everything.
  std::vector<RealValue> points;
  for (const Group& group : alternatives) {
    for (const Condition& condition : group) {
      for (const auto* values : {&condition.zeros, &condition.poles}) {
        for (const RealValue& value : *values) {
          if (!contains(points, value.value)) points.push_back(value);
        }
      }
    }
  }
  std::sort(points.begin(), points.end(), [](const RealValue& a, const RealValue& b) { return a.value < b.value; });

  Interval current;
  bool isInside = false;
  const auto open = [&](const Interval& start) {
    current = start;
    isInside = true;
  };
  const auto close = [&](const RealValue& end, bool included) {
    current.high = end;
    current.includesHigh = included;
    current.highIsOpenEnded = false;
    result.intervals.push_back(current);
    isInside = false;
  };

  const size_t count = points.size();
  for (size_t index = 0; index <= count; ++index) {
    const double probe = count == 0        ? 0
                         : index == 0      ? points.front().value - 1 - std::fabs(points.front().value)
                         : index == count  ? points.back().value + 1 + std::fabs(points.back().value)
                                           : (points[index - 1].value + points[index].value) / 2;
    const bool gapHolds = holdsAt(alternatives, probe);
    if (gapHolds && !isInside) {
      Interval start;
      start.lowIsOpenEnded = index == 0;
      if (index > 0) start.low = points[index - 1];
      open(start);
    } else if (!gapHolds && isInside) {
      close(points[index - 1], current.isPoint() || current.includesHigh);
    }
    if (index == count) break;

    const RealValue& point = points[index];
    const bool pointHolds = holdsAt(alternatives, point.value);
    if (isInside && !pointHolds) {
      close(point, false);
    } else if (isInside) {
      current.includesHigh = true;
      current.high = point;
    } else if (pointHolds) {
      Interval start;
      start.low = start.high = point;
      start.includesLow = start.includesHigh = true;
      open(start);
    }
  }
  if (isInside) {
    current.highIsOpenEnded = true;
    current.includesHigh = false;
    result.intervals.push_back(current);
  }

  result.isSolved = true;
  result.isExact = std::all_of(result.intervals.begin(), result.intervals.end(), [](const Interval& interval) {
    return (interval.lowIsOpenEnded || interval.low.isExact) && (interval.highIsOpenEnded || interval.high.isExact);
  });
  result.notation = toNotation(result.intervals);
  return result;
}

}  // namespace cyborg
