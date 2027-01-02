#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "../core/Rtos.h"

namespace cyborg {

// What a script has printed. Written by the script's task and read by the interface.
class ScriptConsole {
 public:
  enum class Kind : uint8_t { Output, Error, Input, Notice };
  struct Line {
    std::string text;
    Kind kind = Kind::Output;
  };

  void print(const char* text, size_t length, Kind kind);
  void printLine(const std::string& text, Kind kind) { print((text + "\n").data(), text.size() + 1, kind); }
  void clear();
  uint32_t revision() const { return changes; }  // Rises with every change.
  std::vector<Line> lines() const;
  std::string text() const;                      // Everything, for the clipboard.

 private:
  static constexpr size_t mostLines = 400, longestLine = 400, largestTotal = 48 * 1024;

  mutable Mutex mutex;
  std::deque<Line> kept;
  size_t total = 0;
  bool isOpen = false;  // The last line has not ended yet.
  std::atomic<uint32_t> changes{0};
};

}  // namespace cyborg
