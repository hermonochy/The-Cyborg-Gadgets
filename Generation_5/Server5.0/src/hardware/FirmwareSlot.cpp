#include "FirmwareSlot.h"

#include <esp_ota_ops.h>

#include "../core/Log.h"

// Without this the core would confirm every new firmware the moment it starts, whether it works or not.
extern "C" bool verifyRollbackLater() { return true; }

namespace cyborg {

bool FirmwareSlot::begin(uint32_t size) {
  abandon();
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  if (!target || size > target->size) return false;
  esp_ota_handle_t opened = 0;
  // Erased as it is written. Doing it all at once would stop everything else for seconds.
  if (esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &opened) != ESP_OK) return false;
  partition = target;
  handle = opened;
  return true;
}

bool FirmwareSlot::write(const void* data, size_t length) { return handle != 0 && esp_ota_write(handle, data, length) == ESP_OK; }

bool FirmwareSlot::finish(std::string& problem) {
  if (handle == 0) return false;
  const esp_err_t ended = esp_ota_end(handle);
  handle = 0;
  if (ended != ESP_OK) {
    problem = ended == ESP_ERR_OTA_VALIDATE_FAILED ? "The image is damaged" : esp_err_to_name(ended);
    return false;
  }
  const esp_err_t selected = esp_ota_set_boot_partition(static_cast<const esp_partition_t*>(partition));
  if (selected != ESP_OK) problem = esp_err_to_name(selected);
  return selected == ESP_OK;
}

void FirmwareSlot::abandon() {
  if (handle != 0) esp_ota_abort(handle);
  handle = 0;
}

uint32_t FirmwareSlot::capacity() const {
  const esp_partition_t* target = esp_ota_get_next_update_partition(nullptr);
  return target ? target->size : 0;
}

bool FirmwareSlot::isOnTrial() {
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}

void FirmwareSlot::confirm() { esp_ota_mark_app_valid_cancel_rollback(); }

std::string FirmwareSlot::runningSlot() {
  const esp_partition_t* running = esp_ota_get_running_partition();
  return running ? running->label : "";
}

}  // namespace cyborg
