#include "Log.h"

#include <Arduino.h>

#include <cstdarg>
#include <cstdio>

namespace cyborg {

namespace {

void write(char level, const char* module, const char* format, va_list arguments) {
  char line[224];
  const int prefix = snprintf(line, sizeof(line), "[%8lu] %c %s: ", static_cast<unsigned long>(millis()), level, module);
  vsnprintf(line + prefix, sizeof(line) - prefix, format, arguments);
  Serial.println(line);
}

}  // namespace

void logInfo(const char* module, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  write('I', module, format, arguments);
  va_end(arguments);
}

void logWarning(const char* module, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  write('W', module, format, arguments);
  va_end(arguments);
}

void logError(const char* module, const char* format, ...) {
  va_list arguments;
  va_start(arguments, format);
  write('E', module, format, arguments);
  va_end(arguments);
}

}  // namespace cyborg
