#pragma once

namespace cyborg {

// Serial diagnostics in the form "[   1234] I power: message".
void logInfo(const char* module, const char* format, ...) __attribute__((format(printf, 2, 3)));
void logWarning(const char* module, const char* format, ...) __attribute__((format(printf, 2, 3)));
void logError(const char* module, const char* format, ...) __attribute__((format(printf, 2, 3)));

}  // namespace cyborg
