#include "Log.h"

#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <mutex>

#include "Platform.h"

namespace cyborg {

namespace {

constexpr size_t longestLine = 112, keptBytes = 1536;

std::atomic<bool> detailed{false};
std::mutex guard;
std::array<char, keptBytes> kept;  // A ring of lines, each ended by a line feed.
size_t writeAt = 0, keptSize = 0;
char latestError[longestLine] = "";

void keep(const char* line, size_t length) {
  for (size_t index = 0; index < length; ++index) {
    kept[writeAt] = line[index];
    writeAt = (writeAt + 1) % kept.size();
  }
  keptSize = std::min(keptSize + length, kept.size());
}

}  // namespace

void logLine(LogLevel level, const char* part, const char* format, ...) {
  char line[longestLine];
  const uint32_t now = uptimeMs();
  int length = std::snprintf(line, sizeof(line), "%lu.%03lu %c %s: ", static_cast<unsigned long>(now / 1000), static_cast<unsigned long>(now % 1000),
                             "EWID"[static_cast<int>(level)], part);
  va_list values;
  va_start(values, format);
  length += std::vsnprintf(line + length, sizeof(line) - 1 - static_cast<size_t>(length), format, values);
  va_end(values);
  length = std::min(length, static_cast<int>(sizeof(line)) - 2);
  line[length] = '\n';
  line[length + 1] = '\0';
  {
    const std::lock_guard<std::mutex> lock(guard);
    if (level != LogLevel::Detail) keep(line, static_cast<size_t>(length) + 1);
    if (level == LogLevel::Error) std::snprintf(latestError, sizeof(latestError), "%.*s", length, line);
  }
  if (detailed || level != LogLevel::Detail) writeToSerial(line);
}

namespace log {

void setDetailed(bool isOn) { detailed = isOn; }
bool isDetailed() { return detailed; }

std::string recentLines() {
  const std::lock_guard<std::mutex> lock(guard);
  std::string text;
  text.reserve(keptSize);
  for (size_t index = 0; index < keptSize; ++index) text += kept[(writeAt + kept.size() - keptSize + index) % kept.size()];
  if (keptSize == kept.size()) text.erase(0, text.find('\n') + 1);  // The oldest line is cut in two.
  return text;
}

std::string lastError() {
  const std::lock_guard<std::mutex> lock(guard);
  return latestError;
}

}  // namespace log

}  // namespace cyborg
