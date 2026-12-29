#include "SystemInfo.h"

#include <Arduino.h>
#include <bootloader_random.h>
#include <esp_core_dump.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <algorithm>
#include <map>
#include <memory>

namespace cyborg::systeminfo {

namespace {

MemoryUsage usageOf(uint32_t capabilities) {
  MemoryUsage usage;
  usage.total = heap_caps_get_total_size(capabilities);
  usage.free = heap_caps_get_free_size(capabilities);
  usage.largestBlock = heap_caps_get_largest_free_block(capabilities);
  usage.lowestFree = heap_caps_get_minimum_free_size(capabilities);
  return usage;
}

}  // namespace

MemoryUsage internalMemory() { return usageOf(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT); }
MemoryUsage largeMemory() { return usageOf(MALLOC_CAP_SPIRAM); }
uint32_t cpuMegahertz() { return getCpuFrequencyMhz(); }
void setCpuMegahertz(uint32_t megahertz) {
  if (getCpuFrequencyMhz() != megahertz) setCpuFrequencyMhz(megahertz);
}
uint64_t flashBytes() { return ESP.getFlashChipSize(); }
uint32_t firmwareBytes() { return ESP.getSketchSize(); }
uint32_t firmwareSlotBytes() { return ESP.getSketchSize() + ESP.getFreeSketchSpace(); }

std::string chipDescription() {
  return std::string(ESP.getChipModel()) + " rev " + std::to_string(ESP.getChipRevision()) + ", " + std::to_string(ESP.getChipCores()) + " cores";
}

std::string frameworkVersion() { return std::string("Arduino ") + ESP_ARDUINO_VERSION_STR + ", IDF " + esp_get_idf_version(); }

const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return "power on";
    case ESP_RST_SW:
      return "restart";
    case ESP_RST_DEEPSLEEP:
      return "deep sleep";
    case ESP_RST_BROWNOUT:
      return "low voltage";
    case ESP_RST_PANIC:
      return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return "watchdog";
    default:
      return "other";
  }
}

bool lastResetWasLowVoltage() { return esp_reset_reason() == ESP_RST_BROWNOUT; }

std::string takeCrashReport() {
  if (esp_core_dump_image_check() != ESP_OK) return "";
  std::string report;
  char text[200];
  if (esp_core_dump_get_panic_reason(text, sizeof(text)) == ESP_OK) report = std::string(text) + "\n";
  const auto summary = std::make_unique<esp_core_dump_summary_t>();
  if (esp_core_dump_get_summary(summary.get()) == ESP_OK) {
    snprintf(text, sizeof(text), "Task %s, address 0x%08lx, cause %lu\nBacktrace:", summary->exc_task, static_cast<unsigned long>(summary->exc_pc),
             static_cast<unsigned long>(summary->ex_info.exc_cause));
    report += text;
    for (uint32_t index = 0; index < summary->exc_bt_info.depth; ++index) {
      snprintf(text, sizeof(text), " 0x%08lx", static_cast<unsigned long>(summary->exc_bt_info.bt[index]));
      report += text;
    }
  }
  esp_core_dump_image_erase();
  return report;
}

void watchThisTask() {
  const esp_task_wdt_config_t config = {.timeout_ms = 10000, .idle_core_mask = 1, .trigger_panic = true};
  esp_task_wdt_reconfigure(&config);
  esp_task_wdt_add(nullptr);
}

void feedWatchdog() { esp_task_wdt_reset(); }

void keepInternalMemoryFree() {
  constexpr size_t largestSmallBlock = 512;  // Anything larger goes to PSRAM unless it asks for internal memory.
  heap_caps_malloc_extmem_enable(largestSmallBlock);
}

std::vector<TaskUsage> tasks() {
  static std::map<TaskHandle_t, uint32_t> previousRunTimes;
  static uint32_t previousTotal = 0;

  std::vector<TaskStatus_t> states(uxTaskGetNumberOfTasks() + 4);
  uint32_t total = 0;
  states.resize(uxTaskGetSystemState(states.data(), states.size(), &total));
  const uint32_t elapsed = std::max<uint32_t>(1, total - previousTotal);
  previousTotal = total;

  std::vector<TaskUsage> result;
  std::map<TaskHandle_t, uint32_t> runTimes;
  for (const TaskStatus_t& state : states) {
    runTimes[state.xHandle] = state.ulRunTimeCounter;
    TaskUsage usage;
    usage.name = state.pcTaskName;
    usage.core = state.xCoreID == tskNO_AFFINITY ? 2 : static_cast<uint8_t>(state.xCoreID);
    usage.priority = static_cast<uint8_t>(state.uxCurrentPriority);
    usage.freeStackBytes = state.usStackHighWaterMark;
    const uint64_t busy = state.ulRunTimeCounter - previousRunTimes[state.xHandle];
    usage.cpuPercent = static_cast<uint8_t>(std::min<uint64_t>(100, busy * 100 / elapsed));
    result.push_back(std::move(usage));
  }
  previousRunTimes = std::move(runTimes);
  std::sort(result.begin(), result.end(), [](const TaskUsage& a, const TaskUsage& b) { return a.cpuPercent > b.cpuPercent; });
  return result;
}

// esp_random() is only truly random while a radio or this SAR ADC noise source is running, so its output is
// mixed into a seed at start-up, before Wi-Fi or Bluetooth claim the hardware.
namespace {
uint32_t startupNoise[8];
}

void seedRandom() {
  bootloader_random_enable();
  esp_fill_random(startupNoise, sizeof(startupNoise));
  bootloader_random_disable();
}

void fillRandom(void* buffer, size_t length) {
  static uint32_t position = 0;
  auto* bytes = static_cast<uint8_t*>(buffer);
  esp_fill_random(bytes, length);
  const auto* noise = reinterpret_cast<const uint8_t*>(startupNoise);
  for (size_t index = 0; index < length; ++index) bytes[index] ^= noise[position++ % sizeof(startupNoise)];
}

void restart() {
  ESP.restart();
  for (;;) {
  }
}

}  // namespace cyborg::systeminfo
