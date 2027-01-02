#include "Display.h"

#include <Arduino_GFX_Library.h>

#include <algorithm>

#include "../config/Board.h"
#include "../core/Log.h"

namespace cyborg {

namespace {

constexpr uint8_t sleepOutCommand = 0x11;
constexpr uint8_t displayOnCommand = 0x29;
constexpr uint8_t brightnessCommand = 0x51;
constexpr uint32_t sleepOutMs = 120;
constexpr int turnedPixels = 4096;
constexpr TaskConfig flushTask{"display", 4096, 6, Core::System};

}  // namespace

bool Display::begin() {
  bus = new Arduino_ESP32QSPI(board::lcdSelect, board::lcdClock, board::lcdData0, board::lcdData1, board::lcdData2, board::lcdData3);
  panel = new Arduino_CO5300(bus, board::lcdReset, 0, board::screenWidth, board::screenHeight, board::lcdColumnOffset, 0, 0, 0);
  if (!panel->begin()) {
    logError("display", "CO5300 did not start");
    return false;
  }
  turned = allocateFast<uint16_t>(turnedPixels);
  writeBrightness(0);
  panel->fillScreen(RGB565_BLACK);
  return startTask(flushTask, [this] { runFlushes(); });
}

void Display::startFlush(const PixelArea& area, uint16_t* pixels, ScreenOrientation orientation) { jobs.send({{}, area, pixels, orientation}); }

void Display::waitForFlush() { flushed.take(); }

void Display::startFrame(const ScreenFrame& frame) {
  framePending = true;
  jobs.send({frame, {}, nullptr, frame.orientation});
}

void Display::pushFrame(const ScreenFrame& frame) {
  constexpr int rowsAtOnce = turnedPixels / board::screenWidth & ~1;
  panel->startWrite();
  panel->writeAddrWindow(0, 0, board::screenWidth, board::screenHeight);
  for (int row = 0; row < board::screenHeight; row += rowsAtOnce) {
    const int count = std::min(rowsAtOnce, board::screenHeight - row);
    turnFrameRows(frame, row, count, board::screenWidth, board::screenHeight, turned.get());
    bus->writeBytes(reinterpret_cast<uint8_t*>(turned.get()), static_cast<uint32_t>(count) * board::screenWidth * 2);
  }
  panel->endWrite();
}

void Display::runFlushes() {
  FlushJob job;
  for (;;) {
    jobs.receive(job);
    LockGuard guard(panelMutex);
    if (job.frame.pixels) {
      if (!asleep) pushFrame(job.frame);
      framePending = false;
      breathe();  // Frame after frame would leave no time for the idle task that the watchdog listens to.
      continue;
    }
    const PixelArea& area = job.area;
    if (!isLandscape(job.orientation)) {
      turnPixels(job.pixels, area.width, area.height, area.width, job.orientation, job.pixels);
      push(toPanel(area, job.orientation, board::screenWidth, board::screenHeight), job.pixels);
    } else {
      // In blocks as wide as the scratch buffer allows, and even, because the panel only accepts even positions.
      const int blockWidth = turnedPixels / area.height & ~1;
      for (int offset = 0; offset < area.width; offset += blockWidth) {
        const PixelArea block = {area.x + offset, area.y, std::min(blockWidth, area.width - offset), area.height};
        turnPixels(job.pixels + offset, block.width, block.height, area.width, job.orientation, turned.get());
        push(toPanel(block, job.orientation, board::screenWidth, board::screenHeight), turned.get());
      }
    }
    flushed.give();
  }
}

void Display::push(const PixelArea& panelArea, uint16_t* swappedPixels) {
  panel->startWrite();
  panel->writeAddrWindow(static_cast<int16_t>(panelArea.x), static_cast<int16_t>(panelArea.y), static_cast<uint16_t>(panelArea.width),
                         static_cast<uint16_t>(panelArea.height));
  // Sent straight from this memory, which therefore has to be internal.
  bus->writeBytes(reinterpret_cast<uint8_t*>(swappedPixels), static_cast<uint32_t>(panelArea.width) * panelArea.height * 2);
  panel->endWrite();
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

void Display::wake(const std::function<void()>& prepare) {
  {
    LockGuard guard(panelMutex);
    if (!asleep || !panel) return;
    bus->sendCommand(sleepOutCommand);
    sleepMs(sleepOutMs);
  }
  if (prepare) prepare();  // Without the lock, because the display task needs it to draw.
  LockGuard guard(panelMutex);
  bus->sendCommand(displayOnCommand);
  asleep = false;
  writeBrightness(brightness);
}

}  // namespace cyborg
