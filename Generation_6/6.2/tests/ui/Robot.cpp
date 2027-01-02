#include "Robot.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <thread>
#include <vector>

#include "../../src/config/Board.h"
#include "../../src/AppKit.h"
#include "../host/shim/Arduino.h"
#include "../unit/Check.h"
#include "src/widgets/buttonmatrix/lv_buttonmatrix_private.h"

using cyborg::System;

extern "C" __attribute__((weak)) size_t __sanitizer_get_current_allocated_bytes();

namespace robot {

namespace {

constexpr int stepMs = 5;

uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc) {
  crc = ~crc;
  while (size--) {
    crc ^= *data++;
    for (int bit = 0; bit < 8; ++bit) crc = crc >> 1 ^ (0xEDB88320u & -(crc & 1));
  }
  return ~crc;
}

void chunk(std::FILE* file, const char* type, const std::vector<uint8_t>& data) {
  std::vector<uint8_t> body(type, type + 4);
  body.insert(body.end(), data.begin(), data.end());
  const uint32_t crc = crc32(body.data(), body.size(), 0), size = static_cast<uint32_t>(data.size());
  const uint8_t head[] = {uint8_t(size >> 24), uint8_t(size >> 16), uint8_t(size >> 8), uint8_t(size)};
  const uint8_t tail[] = {uint8_t(crc >> 24), uint8_t(crc >> 16), uint8_t(crc >> 8), uint8_t(crc)};
  std::fwrite(head, 1, 4, file);
  std::fwrite(body.data(), 1, body.size(), file);
  std::fwrite(tail, 1, 4, file);
}

bool isVisible(lv_obj_t* object) {
  for (; object; object = lv_obj_get_parent(object)) {
    if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return false;
  }
  return true;
}

// Topmost first, as a finger would find them.
std::vector<lv_obj_t*> roots() { return {lv_layer_sys(), lv_layer_top(), lv_screen_active()}; }

lv_obj_t* findIn(lv_obj_t* object, const std::function<bool(lv_obj_t*)>& matches, int& skip) {
  if (lv_obj_has_flag(object, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (matches(object) && skip-- == 0) return object;
  for (uint32_t index = 0; index < lv_obj_get_child_count(object); ++index) {
    if (lv_obj_t* found = findIn(lv_obj_get_child(object, static_cast<int32_t>(index)), matches, skip)) return found;
  }
  return nullptr;
}

lv_obj_t* find(const std::function<bool(lv_obj_t*)>& matches, int occurrence = 0) {
  for (lv_obj_t* root : roots()) {
    if (lv_obj_t* found = findIn(root, matches, occurrence)) return found;
  }
  return nullptr;
}

const char* textOf(lv_obj_t* object) {
  if (lv_obj_check_type(object, &lv_label_class)) return lv_label_get_text(object);
  return nullptr;
}

// The sensor is fixed to the panel, so the position has to be turned back.
void placeFinger(int x, int y) {
  const cyborg::PixelArea spot = cyborg::toPanel({x, y, 1, 1}, system().orientation.current(), cyborg::board::screenWidth, cyborg::board::screenHeight);
  host::state().touch = {static_cast<int16_t>(spot.x), static_cast<int16_t>(spot.y)};
}

bool pressMatrixKey(const std::string& key) {
  bool pressed = false;
  find([&](lv_obj_t* object) {
    if (pressed || !lv_obj_check_type(object, &lv_buttonmatrix_class) || !isVisible(object)) return false;
    for (uint32_t index = 0;; ++index) {
      const char* text = lv_buttonmatrix_get_button_text(object, index);
      if (!text) return false;
      if (key != text) continue;
      const lv_area_t& keyArea = reinterpret_cast<lv_buttonmatrix_t*>(object)->button_areas[index];
      lv_area_t area;
      lv_obj_get_coords(object, &area);
      tap(area.x1 + (keyArea.x1 + keyArea.x2) / 2, area.y1 + (keyArea.y1 + keyArea.y2) / 2);
      pressed = true;
      return true;
    }
  });
  return pressed;
}

}  // namespace

System& system() { return System::instance(); }

void run(int milliseconds) {
  for (int elapsed = 0; elapsed < milliseconds; elapsed += stepMs) {
    system().runOnce(0);
    host::state().clockOffsetUs += stepMs * 1000;
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
}

void runRealTime(int milliseconds) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(milliseconds);
  while (std::chrono::steady_clock::now() < end) system().runOnce(2);
}

bool waitFor(const std::function<bool()>& condition, int longestMs) {
  for (int elapsed = 0; elapsed < longestMs; elapsed += 20) {
    if (condition()) return true;
    run(20);
    std::this_thread::sleep_for(std::chrono::milliseconds(2));  // Lets background tasks make progress.
  }
  return condition();
}

void start() {
  static bool isStarted = false;
  if (!isStarted) {
    isStarted = true;
    for (const char* volume : {"/flash", "/sdcard"}) {
      std::filesystem::create_directories(volume);
      for (const auto& entry : std::filesystem::directory_iterator(volume)) std::filesystem::remove_all(entry);
    }
    system().begin();
  }
  home();
}

void turn(cyborg::ScreenOrientation orientation) {
  using cyborg::ScreenOrientation;
  static constexpr cyborg::Vector3 held[] = {{0.8f, 0, -0.6f}, {0, -0.8f, -0.6f}, {-0.8f, 0, -0.6f}, {0, 0.8f, -0.6f}};
  host::state().acceleration = held[static_cast<int>(orientation)];
  // The motion task samples in real time.
  for (int step = 0; step < 100 && system().orientation.current() != orientation; ++step) {
    run(20);
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
  }
  run(100);
}

void tap(int x, int y) { hold(x, y, 60); }

void tapTwice(int x, int y) {
  for (int number = 0; number < 2; ++number) {
    placeFinger(x, y);
    host::state().touching = true;
    run(60);
    host::state().touching = false;
    run(80);
  }
  run(300);
}

void hold(int x, int y, int milliseconds) {
  placeFinger(x, y);
  host::state().touching = true;
  run(milliseconds);
  host::state().touching = false;
  run(350);
}

void drag(int fromX, int fromY, int toX, int toY, int milliseconds) {
  const int steps = std::max(2, milliseconds / 20);
  host::state().touching = true;
  for (int step = 0; step <= steps; ++step) {
    placeFinger(fromX + (toX - fromX) * step / steps, fromY + (toY - fromY) * step / steps);
    run(20);
  }
  host::state().touching = false;
  run(500);
}

void carry(int fromX, int fromY, int toX, int toY) {
  host::state().touching = true;
  placeFinger(fromX, fromY);
  run(700);
  for (int step = 0; step <= 20; ++step) {
    placeFinger(fromX + (toX - fromX) * step / 20, fromY + (toY - fromY) * step / 20);
    run(20);
  }
  host::state().touching = false;
  run(500);
}

lv_obj_t* findText(const std::string& text, int occurrence) {
  int remaining = occurrence;
  const auto exact = [&](lv_obj_t* object) { return textOf(object) && text == textOf(object); };
  if (lv_obj_t* found = find(exact, remaining)) return found;
  return find([&](lv_obj_t* object) { return textOf(object) && std::string(textOf(object)).find(text) != std::string::npos; }, occurrence);
}

bool sees(const std::string& text) { return findText(text) != nullptr; }

void tapObject(lv_obj_t* object) {
  lv_obj_update_layout(object);
  lv_obj_scroll_to_view_recursive(object, LV_ANIM_OFF);
  run(30);
  lv_area_t area;
  lv_obj_get_coords(object, &area);
  tap((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
}

bool tapText(const std::string& text, int occurrence) {
  lv_obj_t* object = findText(text, occurrence);
  if (!object) {
    printf("  no \"%s\" on the screen\n", text.c_str());
    return false;
  }
  tapObject(object);
  return true;
}

bool holdText(const std::string& text) {
  lv_obj_t* object = findText(text);
  if (!object) return false;
  lv_obj_scroll_to_view_recursive(object, LV_ANIM_OFF);
  run(30);
  lv_area_t area;
  lv_obj_get_coords(object, &area);
  hold((area.x1 + area.x2) / 2, (area.y1 + area.y2) / 2);
  return true;
}

void pressKeypad(const std::string& key) {
  const bool pressed = pressMatrixKey(key);
  if (!pressed) printf("  no key \"%s\"\n", key.c_str());
  CHECK(pressed);
}

void typeText(const std::string& text) {
  using namespace cyborg;
  for (const char character : text) {
    const std::string key(1, character);
    if (std::isupper(static_cast<unsigned char>(character))) {
      pressMatrixKey("ABC");
      pressMatrixKey(icons::shift);
    } else if (std::islower(static_cast<unsigned char>(character))) {
      pressMatrixKey("ABC");
      pressMatrixKey(icons::shiftFilled);
    }
    if (pressMatrixKey(key)) continue;
    pressMatrixKey("123");
    if (pressMatrixKey(key)) continue;
    pressMatrixKey("#+=");
    CHECK(pressMatrixKey(key));
  }
}

void open(const std::string& appId, const std::string& path) {
  cyborg::LaunchArguments arguments;
  arguments.path = path;
  system().power.turnScreenOn();
  system().apps.open(appId, arguments);
  run(400);
}

void back() {
  if (!system().shell.closeOverlay()) system().apps.back();
  run(400);
}

void home() {
  system().power.turnScreenOn();
  system().shell.closeAllOverlays();
  system().apps.home();
  run(400);
}

void screenshot(const std::string& name) {
  const char* folder = std::getenv("CYBORG_SCREENSHOTS");
  if (!folder) return;
  const int width = cyborg::layout::width, height = cyborg::layout::height;
  constexpr int radius = 95;
  std::vector<uint8_t> raw;
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    for (int x = 0; x < width; ++x) {
      const cyborg::PixelArea spot = cyborg::toPanel({x, y, 1, 1}, system().orientation.current(), cyborg::board::screenWidth, cyborg::board::screenHeight);
      const uint16_t pixel = host::state().screen[static_cast<size_t>(spot.y * cyborg::board::screenWidth + spot.x)];
      // The real panel has rounded corners, so anything there would be lost.
      const int dx = std::max({radius - x, x - (width - 1 - radius), 0}), dy = std::max({radius - y, y - (height - 1 - radius), 0});
      const bool isOutside = dx * dx + dy * dy > radius * radius;
      raw.push_back(isOutside ? 58 : static_cast<uint8_t>((pixel >> 11) * 255 / 31));
      raw.push_back(isOutside ? 58 : static_cast<uint8_t>((pixel >> 5 & 63) * 255 / 63));
      raw.push_back(isOutside ? 58 : static_cast<uint8_t>((pixel & 31) * 255 / 31));
    }
  }
  std::vector<uint8_t> packed = {0x78, 0x01};
  uint32_t a = 1, b = 0;
  for (const uint8_t byte : raw) {
    a = (a + byte) % 65521;
    b = (b + a) % 65521;
  }
  for (size_t offset = 0; offset < raw.size(); offset += 65535) {
    const size_t size = std::min<size_t>(65535, raw.size() - offset);
    packed.insert(packed.end(), {uint8_t(offset + size == raw.size()), uint8_t(size), uint8_t(size >> 8), uint8_t(~size), uint8_t(~size >> 8)});
    packed.insert(packed.end(), raw.begin() + static_cast<long>(offset), raw.begin() + static_cast<long>(offset + size));
  }
  packed.insert(packed.end(), {uint8_t(b >> 8), uint8_t(b), uint8_t(a >> 8), uint8_t(a)});
  std::FILE* file = std::fopen((std::string(folder) + "/" + name + ".png").c_str(), "wb");
  if (!file) return;
  const uint8_t signature[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::fwrite(signature, 1, sizeof(signature), file);
  chunk(file, "IHDR", {0, 0, uint8_t(width >> 8), uint8_t(width), 0, 0, uint8_t(height >> 8), uint8_t(height), 8, 2, 0, 0, 0});
  chunk(file, "IDAT", packed);
  chunk(file, "IEND", {});
  std::fclose(file);
}

size_t otherMemory() { return __sanitizer_get_current_allocated_bytes ? __sanitizer_get_current_allocated_bytes() : 0; }

size_t interfaceMemory() {
  lv_mem_monitor_t monitor;
  lv_mem_monitor(&monitor);
  return monitor.total_size - monitor.free_size;
}

}  // namespace robot
