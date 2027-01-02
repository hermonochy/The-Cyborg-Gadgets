#include "HttpRequest.h"

#include <algorithm>
#include <charconv>
#include <optional>

namespace cyborg {

namespace {

constexpr size_t longestLine = 200;  // Longer header lines exist, but none that matters here.
constexpr size_t longestHead = 8 * 1024;

bool isSameWord(std::string_view text, std::string_view lowerCase) {
  return std::equal(text.begin(), text.end(), lowerCase.begin(), lowerCase.end(), [](char a, char b) { return (a >= 'A' && a <= 'Z' ? a + 32 : a) == b; });
}

std::string_view trimmed(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.remove_suffix(1);
  return text;
}

std::optional<uint64_t> numberOf(std::string_view text) {
  uint64_t number = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
  if (text.empty() || end != text.data() + text.size()) return std::nullopt;
  return error == std::errc::result_out_of_range ? UINT64_MAX : number;
}

}  // namespace

HttpRequest::State HttpRequest::take(const char* data, size_t length) {
  for (size_t index = 0; index < length && state == State::Incomplete; ++index) {
    if (++total > longestHead) return state = State::Malformed;
    if (data[index] == '\n') {
      state = takeLine();
      line.clear();
      isLineTooLong = false;
    } else if (line.size() < longestLine) {
      line += data[index];
    } else {
      isLineTooLong = true;
    }
  }
  return state;
}

HttpRequest::State HttpRequest::takeLine() {
  std::string_view text = line;
  if (!text.empty() && text.back() == '\r') text.remove_suffix(1);
  if (!hasFirstLine) {
    if (text.empty() && !isLineTooLong) return State::Incomplete;  // Some clients begin with an empty line.
    const size_t first = text.find(' '), second = text.find(' ', first + 1);
    if (isLineTooLong || first == std::string_view::npos || second == std::string_view::npos || text.substr(second + 1, 7) != "HTTP/1.") return State::Malformed;
    const std::string_view name = text.substr(0, first);
    wantedMethod = name == "GET" ? Method::Get : name == "HEAD" ? Method::Head : name == "DELETE" ? Method::Delete : Method::Other;
    wantedPath = text.substr(first + 1, second - first - 1);
    hasFirstLine = true;
    return State::Incomplete;
  }
  if (text.empty() && !isLineTooLong) return State::Complete;
  const size_t colon = text.find(':');
  if (colon == std::string_view::npos || isLineTooLong) return State::Incomplete;
  const std::string_view name = text.substr(0, colon);
  if (isSameWord(name, "range")) wantedRange = trimmed(text.substr(colon + 1));
  // Asks for a part only if the file still has the mark that an earlier answer gave it. These answers give none.
  if (isSameWord(name, "if-range")) hasCondition = true;
  return State::Incomplete;
}

HttpRequest::Extent HttpRequest::extent(uint32_t size, Range& range) const {
  range = {0, size - 1};
  constexpr std::string_view unit = "bytes=";
  const std::string_view text = wantedRange;
  const size_t dash = text.find('-');
  // Whatever is no single range of bytes may be answered with the whole file.
  if (hasCondition || dash == std::string_view::npos || text.size() < unit.size() || !isSameWord(text.substr(0, unit.size()), unit)) return Extent::Whole;
  const std::string_view before = text.substr(unit.size(), dash - unit.size()), after = text.substr(dash + 1);
  const auto first = numberOf(before), last = numberOf(after);
  if (before.empty() && last) {  // So many from the end.
    if (*last == 0 || size == 0) return Extent::Impossible;
    range.first = *last >= size ? 0 : size - static_cast<uint32_t>(*last);
    return Extent::Part;
  }
  if (!first || (!after.empty() && !last) || (last && *last < *first)) return Extent::Whole;
  if (*first >= size) return Extent::Impossible;
  range.first = static_cast<uint32_t>(*first);
  if (last && *last < size) range.last = static_cast<uint32_t>(*last);
  return Extent::Part;
}

}  // namespace cyborg
