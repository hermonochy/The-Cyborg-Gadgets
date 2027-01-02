#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace cyborg {

// Reads the head of an HTTP request as it comes in, and keeps the little of it that matters here.
class HttpRequest {
 public:
  enum class Method : uint8_t { Get, Head, Delete, Other };
  enum class State : uint8_t { Incomplete, Complete, Malformed };

  // Part of a file, both ends included.
  struct Range {
    uint32_t first = 0, last = 0;
    uint32_t length() const { return last - first + 1; }
  };
  enum class Extent : uint8_t { Whole, Part, Impossible };

  State take(const char* data, size_t length);

  Method method() const { return wantedMethod; }
  const std::string& path() const { return wantedPath; }
  // What was asked for of a file of this size.
  Extent extent(uint32_t size, Range& range) const;

 private:
  State takeLine();

  std::string line;
  size_t total = 0;
  bool hasFirstLine = false, isLineTooLong = false, hasCondition = false;
  State state = State::Incomplete;
  Method wantedMethod = Method::Other;
  std::string wantedPath, wantedRange;
};

}  // namespace cyborg
