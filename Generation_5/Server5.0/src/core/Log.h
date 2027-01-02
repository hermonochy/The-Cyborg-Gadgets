#pragma once

#include <cstdint>
#include <string>

namespace cyborg {

enum class LogLevel : uint8_t { Error, Warning, Info, Detail };

// Keeps the last lines for gadgets and the console. Usable from any task, not from interrupts.
void logLine(LogLevel level, const char* part, const char* format, ...) __attribute__((format(printf, 3, 4)));

#define logError(...) ::cyborg::logLine(::cyborg::LogLevel::Error, __VA_ARGS__)
#define logWarning(...) ::cyborg::logLine(::cyborg::LogLevel::Warning, __VA_ARGS__)
#define logInfo(...) ::cyborg::logLine(::cyborg::LogLevel::Info, __VA_ARGS__)
#define logDetail(...) \
  do { \
    if (::cyborg::log::isDetailed()) ::cyborg::logLine(::cyborg::LogLevel::Detail, __VA_ARGS__); \
  } while (false)

namespace log {

void setDetailed(bool isDetailed);  // Also writes every line to the serial port.
bool isDetailed();
std::string recentLines();
std::string lastError();

}  // namespace log

}  // namespace cyborg
