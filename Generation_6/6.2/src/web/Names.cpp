#include "Names.h"

#include <algorithm>
#include <array>

namespace cyborg::web {

namespace {

constexpr size_t knownCount = static_cast<size_t>(Name::knownCount);

const std::array<std::string_view, knownCount>& knownTexts() {
  static const std::array<std::string_view, knownCount> texts = [] {
    std::array<std::string_view, knownCount> list = {
        "",
#define CYBORG_WEB_NAME(name) #name,
        CYBORG_WEB_NAMES(CYBORG_WEB_NAME)
#undef CYBORG_WEB_NAME
            "http-equiv",
        "data-src", "data-srcset", "data-original", "data-lazy-src", "aria-hidden", "aria-label", "accept-charset"};
    for (std::string_view& text : list) {
      if (!text.empty() && text.back() == '_') text.remove_suffix(1);  // Words that C++ keeps for itself.
    }
    return list;
  }();
  return texts;
}

const std::array<uint16_t, knownCount>& sortedNames() {
  static const std::array<uint16_t, knownCount> sorted = [] {
    std::array<uint16_t, knownCount> order{};
    for (size_t index = 0; index < order.size(); ++index) order[index] = static_cast<uint16_t>(index);
    std::sort(order.begin(), order.end(), [](uint16_t first, uint16_t second) { return knownTexts()[first] < knownTexts()[second]; });
    return order;
  }();
  return sorted;
}

}  // namespace

Name NameTable::find(std::string_view text) const {
  const auto& order = sortedNames();
  const auto known = std::lower_bound(order.begin(), order.end(), text, [](uint16_t index, std::string_view wanted) { return knownTexts()[index] < wanted; });
  if (known != order.end() && knownTexts()[*known] == text) return static_cast<Name>(*known);
  const auto entry = added.find(text);
  return entry == added.end() ? Name::none : static_cast<Name>(entry->second);
}

Name NameTable::add(std::string_view text) {
  const Name existing = find(text);
  if (existing != Name::none || text.empty() || addedTexts.size() >= mostAdded) return existing;
  const std::string_view kept = texts.store(text);
  const auto number = static_cast<uint16_t>(knownCount + addedTexts.size());
  addedTexts.push_back(kept);
  added.emplace(kept, number);
  return static_cast<Name>(number);
}

std::string_view NameTable::textOf(Name name) const {
  const auto index = static_cast<size_t>(name);
  return index < knownCount ? knownTexts()[index] : addedTexts[index - knownCount];
}

}  // namespace cyborg::web
