#include "ScriptConsole.h"

namespace cyborg {

void ScriptConsole::print(const char* text, size_t length, Kind kind) {
  LockGuard guard(mutex);
  for (size_t at = 0; at < length; ++at) {
    const char character = text[at];
    if (character == '\n') {
      if (!isOpen) kept.push_back({"", kind});
      isOpen = false;
      continue;
    }
    if (character == '\r') continue;
    if (!isOpen || kept.empty() || kept.back().text.size() >= longestLine) {
      kept.push_back({"", kind});
      isOpen = true;
    }
    if (character == '\t') {
      kept.back().text.append(4 - kept.back().text.size() % 4, ' ');
      continue;
    }
    if (static_cast<uint8_t>(character) >= 0x20) kept.back().text += character;
    ++total;
  }
  while (kept.size() > mostLines || (total > largestTotal && kept.size() > 1)) {
    total -= std::min(total, kept.front().text.size());
    kept.pop_front();
  }
  ++changes;
}

void ScriptConsole::clear() {
  LockGuard guard(mutex);
  kept.clear();
  total = 0;
  isOpen = false;
  ++changes;
}

std::vector<ScriptConsole::Line> ScriptConsole::lines() const {
  LockGuard guard(mutex);
  return {kept.begin(), kept.end()};
}

std::string ScriptConsole::text() const {
  LockGuard guard(mutex);
  std::string all;
  for (const Line& line : kept) all += line.text + "\n";
  return all;
}

}  // namespace cyborg
