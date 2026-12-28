#pragma once

#include <cstdint>

#include "../core/Rtos.h"

class Arduino_ESP32QSPI;
class Arduino_CO5300;

namespace cyborg {

class Display {
 public:
  bool begin();

  // Pushes a rendered area on core 0 while the interface task renders the next one.
  void startFlush(int x, int y, int width, int height, const uint16_t* pixels);
  void waitForFlush();

  void setBrightness(uint8_t percent);
  void sleep();
  void wake();

 private:
  struct FlushJob {
    int16_t x, y, width, height;
    const uint16_t* pixels;
  };

  void runFlushes();
  void writeBrightness(uint8_t percent);

  Arduino_ESP32QSPI* bus = nullptr;
  Arduino_CO5300* panel = nullptr;
  MessageQueue<FlushJob> jobs{1};
  Signal flushed;
  Mutex panelMutex;
  uint8_t brightness = 0;
  bool asleep = false;
};

}  // namespace cyborg
