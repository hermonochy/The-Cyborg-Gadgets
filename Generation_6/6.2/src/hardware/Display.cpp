#include "Display.h"

#include <Arduino_GFX_Library.h>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr uint8_t sleepOutCommand = 0x11;
constexpr uint8_t displayOnCommand = 0x29;
constexpr uint8_t brightnessCommand = 0x51;
constexpr uint32_t sleepOutMs = 120;
constexpr TaskConfig flushTask{"display", 4096, 6, Core::System};

}  // namespace

bool Display::begin() {
  bus = new Arduino_ESP32QSPI(board::lcdSelect, board::lcdClock, board::lcdData0, board::lcdData1, board::lcdData2, board::lcdData3);
  panel = new Arduino_CO5300(bus, board::lcdReset, 0, board::screenWidth, board::screenHeight, board::lcdColumnOffset, 0, 0, 0);
  if (!panel->begin()) {
    logError("display", "CO5300 did not start");
    return false;
  }
  writeBrightness(0);
  panel->fillScreen(RGB565_BLACK);
  return startTask(flushTask, [this] { runFlushes(); });
}

void Display::startFlush(int x, int y, int width, int height, const uint16_t* pixels) {
  jobs.send({static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(width), static_cast<int16_t>(height), pixels});
}

void Display::waitForFlush() { flushed.take(); }

void Display::runFlushes() {
  FlushJob job;
  for (;;) {
    jobs.receive(job);
    {
      LockGuard guard(panelMutex);
      panel->draw16bitRGBBitmap(job.x, job.y, const_cast<uint16_t*>(job.pixels), job.width, job.height);
    }
    flushed.give();
  }
}

void Display::writeBrightness(uint8_t percent) {
  // Squared so that equal slider steps look roughly equal; never fully dark while the screen is on.
  const uint32_t level = percent == 0 ? 0 : 6 + (249u * percent * percent) / 10000u;
  bus->beginWrite();
  bus->writeC8D8(brightnessCommand, static_cast<uint8_t>(level));
  bus->endWrite();
}

void Display::setBrightness(uint8_t percent) {
  LockGuard guard(panelMutex);
  brightness = percent;
  if (panel && !asleep) writeBrightness(percent);
}

void Display::sleep() {
  LockGuard guard(panelMutex);
  if (asleep || !panel) return;
  writeBrightness(0);
  panel->displayOff();
  asleep = true;
}

void Display::wake() {
  LockGuard guard(panelMutex);
  if (!asleep || !panel) return;
  bus->sendCommand(sleepOutCommand);
  sleepMs(sleepOutMs);
  bus->sendCommand(displayOnCommand);
  asleep = false;
  writeBrightness(brightness);
}

}  // namespace cyborg
