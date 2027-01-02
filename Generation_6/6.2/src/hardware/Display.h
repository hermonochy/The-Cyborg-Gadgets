#pragma once

#include <atomic>
#include <cstdint>
#include <functional>

#include "../core/Memory.h"
#include "../core/Rtos.h"
#include "PixelRotation.h"

class Arduino_ESP32QSPI;
class Arduino_CO5300;

namespace cyborg {

class Display {
 public:
  bool begin();

  // Pushes a rendered area on core 0 while the interface task renders the next one. The area counts in the turned
  // picture; its pixels are used as scratch space. The panel cannot turn pictures by itself.
  void startFlush(const PixelArea& area, uint16_t* pixels, ScreenOrientation orientation);
  void waitForFlush();

  // Pushes a picture that fills the screen, without going through the interface library. Its pixels must stay
  // unchanged until isFrameDone(). Both kinds of output run through the same task, so they cannot get in each other's way.
  void startFrame(const ScreenFrame& frame);
  bool isFrameDone() const { return !framePending; }

  void setBrightness(uint8_t percent);
  void sleep();
  // prepare draws what is to be seen first, while the screen is still dark.
  void wake(const std::function<void()>& prepare = nullptr);

 private:
  struct FlushJob {
    ScreenFrame frame;  // Without pixels for a rendered area.
    PixelArea area;
    uint16_t* pixels;
    ScreenOrientation orientation;
  };

  void runFlushes();
  void pushFrame(const ScreenFrame& frame);
  void push(const PixelArea& panelArea, uint16_t* swappedPixels);
  void writeBrightness(uint8_t percent);

  Arduino_ESP32QSPI* bus = nullptr;
  Arduino_CO5300* panel = nullptr;
  MessageQueue<FlushJob> jobs{1};
  Signal flushed;
  std::atomic<bool> framePending{false};
  Mutex panelMutex;
  HeapArray<uint16_t> turned;  // One block of a turned area.
  uint8_t brightness = 0;
  bool asleep = false;
};

}  // namespace cyborg
