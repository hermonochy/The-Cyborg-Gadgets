#include "NimbleLink.h"

#include <Arduino.h>
#include <esp32-hal-alloc-ble-mem.h>
#include <esp_bt.h>
#include <sdkconfig.h>

#if !defined(CONFIG_BT_NIMBLE_ENABLED) && !defined(CONFIG_NIMBLE_ENABLED)
#error "CyborgServerClient needs an Arduino core whose Bluetooth stack is NimBLE: 3.3 or later, on any ESP32 but the first."
#endif

#include <freertos/stream_buffer.h>
#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

#include <algorithm>
#include <utility>

extern "C" void ble_store_config_init(void);  // Has no header.

namespace cyborg {

namespace {

using link::Status;

constexpr ble_uuid128_t uuidOf(uint16_t last) {
  return BLE_UUID128_INIT(static_cast<uint8_t>(last & 0xFF), static_cast<uint8_t>(last >> 8), 0x00, 0x6e, 0xb0, 0xc1, 0x52, 0x9a, 0x6e, 0x4c, 0x1d, 0x3b, 0x10, 0x5e, 0x0f, 0x7c);
}

constexpr ble_uuid128_t serverUuid = uuidOf(0x0100), requestUuid = uuidOf(0x0102), responseUuid = uuidOf(0x0103);
constexpr uint16_t wantedMtu = 517;
constexpr size_t longestAttribute = 512;
constexpr int buffersKeptFree = 6;
constexpr uint32_t connectLimitMs = 8'000, stepLimitMs = 5'000, pairLimitMs = 30'000;
constexpr uint32_t companyId = 0xFFFF;

SemaphoreHandle_t stackReady = nullptr;

}  // namespace

struct NimbleLink::Radio {
  explicit Radio(size_t room) : arrived(xStreamBufferCreate(room, 1)), step(xSemaphoreCreateBinary()) {}
  ~Radio() {
    vStreamBufferDelete(arrived);
    vSemaphoreDelete(step);
  }

  StreamBufferHandle_t arrived;  // Frames, each after two bytes with its length.
  SemaphoreHandle_t step;        // Given by the Bluetooth task when what was asked for has happened.
  volatile int result = 0;
  volatile uint16_t connection = BLE_HS_CONN_HANDLE_NONE;
  volatile bool isLinked = false;
  uint16_t serviceStart = 0, serviceEnd = 0, requestHandle = 0, responseHandle = 0;
  uint32_t pairingCode = 0, wantedServer = 0;
  bool wasCodeMissing = false;
  ble_addr_t found{};
  bool hasFound = false, hasStartedStack = false;
  int8_t bestSignal = -128;

  bool startStack();
  bool waitStep(uint32_t limitMs) { return xSemaphoreTake(step, pdMS_TO_TICKS(limitMs)) == pdTRUE; }
  void finishStep(int status) {
    result = status;
    xSemaphoreGive(step);
  }
  void prepareStep() { xSemaphoreTake(step, 0); }
  bool find(uint32_t limitMs);
  bool open(uint32_t limitMs);
  bool discover();
  Status secure();
  int handle(ble_gap_event* event);

  static int onGap(ble_gap_event* event, void* self) { return static_cast<Radio*>(self)->handle(event); }
};

// ---- The stack ----

bool NimbleLink::Radio::startStack() {
  // The gadget may use Bluetooth for something else too. The stack must not be asked before it exists.
  if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED && ble_hs_synced()) return true;
  if (!stackReady) stackReady = xSemaphoreCreateBinary();
  if (nimble_port_init() != ESP_OK) return false;
  ble_hs_cfg.sync_cb = [] { xSemaphoreGive(stackReady); };
  ble_svc_gap_init();
  ble_svc_gatt_init();
  ble_store_config_init();
  nimble_port_freertos_init([](void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
  });
  hasStartedStack = true;
  return xSemaphoreTake(stackReady, pdMS_TO_TICKS(stepLimitMs)) == pdTRUE && ble_hs_util_ensure_addr(0) == 0;
}

int NimbleLink::Radio::handle(ble_gap_event* event) {
  switch (event->type) {
    case BLE_GAP_EVENT_DISC: {
      ble_hs_adv_fields fields;
      if (ble_hs_adv_parse_fields(&fields, event->disc.data, event->disc.length_data) != 0) break;
      const bool isServer = std::any_of(fields.uuids128, fields.uuids128 + fields.num_uuids128, [](const ble_uuid128_t& uuid) { return ble_uuid_cmp(&uuid.u, &serverUuid.u) == 0; });
      if (!isServer) break;
      uint32_t id = 0;
      if (fields.mfg_data_len >= 7 && (fields.mfg_data[0] | fields.mfg_data[1] << 8) == companyId) {
        for (int index = 0; index < 4; ++index) id |= static_cast<uint32_t>(fields.mfg_data[3 + index]) << (8 * index);
      }
      if (wantedServer != 0 && id != wantedServer) break;
      if (hasFound && event->disc.rssi <= bestSignal) break;
      found = event->disc.addr;
      bestSignal = event->disc.rssi;
      // It may call for a third of a second only, so there is no time to look for a nearer one unless this is far away.
      if (!std::exchange(hasFound, true)) finishStep(0);
      break;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
      if (!hasFound) finishStep(BLE_HS_ETIMEOUT);
      break;
    case BLE_GAP_EVENT_CONNECT:
      if (event->connect.status == 0) {
        connection = event->connect.conn_handle;
        isLinked = true;
      }
      finishStep(event->connect.status);
      break;
    case BLE_GAP_EVENT_DISCONNECT:
      if (event->disconnect.conn.conn_handle != connection) break;
      isLinked = false;
      connection = BLE_HS_CONN_HANDLE_NONE;
      finishStep(event->disconnect.reason);
      break;
    case BLE_GAP_EVENT_ENC_CHANGE:
      finishStep(event->enc_change.status);
      break;
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
      ble_sm_io answer{};
      answer.action = event->passkey.params.action;
      answer.passkey = pairingCode;
      if (answer.action != BLE_SM_IOACT_INPUT || pairingCode == 0) {
        wasCodeMissing = true;
        ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_AUTH_FAIL);
        break;
      }
      ble_sm_inject_io(event->passkey.conn_handle, &answer);
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      ble_gap_conn_desc link;
      if (ble_gap_conn_find(event->repeat_pairing.conn_handle, &link) == 0) ble_store_util_delete_peer(&link.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_NOTIFY_RX: {
      if (event->notify_rx.attr_handle != responseHandle) break;
      uint8_t frame[2 + longestAttribute];
      uint16_t length = 0;
      if (ble_hs_mbuf_to_flat(event->notify_rx.om, frame + 2, longestAttribute, &length) != 0) break;
      frame[0] = static_cast<uint8_t>(length);
      frame[1] = static_cast<uint8_t>(length >> 8);
      // If it does not fit, the frame is missing in the count, and the client will begin anew.
      if (xStreamBufferSpacesAvailable(arrived) >= length + 2U) xStreamBufferSend(arrived, frame, length + 2U, 0);
      break;
    }
    default:
      break;
  }
  return 0;
}

// ---- Step by step to a connection ----

bool NimbleLink::Radio::find(uint32_t limitMs) {
  hasFound = false;
  bestSignal = -128;
  uint8_t own = 0;
  if (ble_hs_id_infer_auto(0, &own) != 0) return false;
  ble_gap_disc_params params{};
  params.passive = 1;  // Everything needed stands in the call itself.
  params.filter_duplicates = 0;
  params.itvl = params.window = 160;  // 100 ms, without a break.
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  prepareStep();
  if (ble_gap_disc(own, static_cast<int32_t>(limitMs), &params, onGap, this) != 0) return false;
  waitStep(limitMs + 500);
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  return hasFound;
}

bool NimbleLink::Radio::open(uint32_t limitMs) {
  uint8_t own = 0;
  if (ble_hs_id_infer_auto(0, &own) != 0) return false;
  ble_gap_conn_params params{};
  params.scan_itvl = params.scan_window = 160;
  params.itvl_min = BLE_GAP_CONN_ITVL_MS(15);
  params.itvl_max = BLE_GAP_CONN_ITVL_MS(30);
  params.supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(4000);
  prepareStep();
  if (ble_gap_connect(own, &found, static_cast<int32_t>(limitMs), &params, onGap, this) != 0) return false;
  return waitStep(limitMs + 1'000) && result == 0 && isLinked;
}

bool NimbleLink::Radio::discover() {
  const uint16_t link = connection;
  prepareStep();
  ble_att_set_preferred_mtu(wantedMtu);
  ble_gap_set_data_len(link, BLE_HCI_SET_DATALEN_TX_OCTETS_MAX, BLE_HCI_SET_DATALEN_TX_TIME_MAX);
  // A failure is no disaster: then the frames are short.
  ble_gattc_exchange_mtu(link, [](uint16_t, const ble_gatt_error* error, uint16_t, void* self) { return static_cast<Radio*>(self)->finishStep(error->status), 0; }, this);
  if (!waitStep(stepLimitMs) || !isLinked) return false;

  serviceStart = serviceEnd = requestHandle = responseHandle = 0;
  prepareStep();
  if (ble_gattc_disc_svc_by_uuid(link, &serverUuid.u, [](uint16_t, const ble_gatt_error* error, const ble_gatt_svc* service, void* self) {
        auto* radio = static_cast<Radio*>(self);
        if (error->status == 0) {
          radio->serviceStart = service->start_handle;
          radio->serviceEnd = service->end_handle;
        } else {
          radio->finishStep(error->status);
        }
        return 0;
      }, this) != 0) return false;
  if (!waitStep(stepLimitMs) || serviceStart == 0) return false;

  prepareStep();
  if (ble_gattc_disc_all_chrs(link, serviceStart, serviceEnd, [](uint16_t, const ble_gatt_error* error, const ble_gatt_chr* characteristic, void* self) {
        auto* radio = static_cast<Radio*>(self);
        if (error->status == 0) {
          if (ble_uuid_cmp(&characteristic->uuid.u, &requestUuid.u) == 0) radio->requestHandle = characteristic->val_handle;
          if (ble_uuid_cmp(&characteristic->uuid.u, &responseUuid.u) == 0) radio->responseHandle = characteristic->val_handle;
        } else {
          radio->finishStep(error->status);
        }
        return 0;
      }, this) != 0) return false;
  if (!waitStep(stepLimitMs) || requestHandle == 0 || responseHandle == 0) return false;

  // The descriptor that switches notifications on follows the value.
  const uint8_t on[2] = {1, 0};
  prepareStep();
  if (ble_gattc_write_flat(link, responseHandle + 1, on, sizeof(on), [](uint16_t, const ble_gatt_error* error, ble_gatt_attr*, void* self) { return static_cast<Radio*>(self)->finishStep(error->status), 0; }, this) != 0) return false;
  return waitStep(stepLimitMs) && result == 0;
}

Status NimbleLink::Radio::secure() {
  ble_gap_conn_desc link;
  if (ble_gap_conn_find(connection, &link) != 0) return Status::LinkLost;
  ble_store_key_sec key{};
  key.peer_addr = link.peer_id_addr;
  ble_store_value_sec known{};
  const bool isKnown = ble_store_read_peer_sec(&key, &known) == 0;
  if (!isKnown && pairingCode == 0) return Status::Ok;  // As a visitor, who may at least ask for the time.

  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_KEYBOARD_ONLY;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  wasCodeMissing = false;
  prepareStep();
  const int started = ble_gap_security_initiate(connection);
  if (started != 0 && started != BLE_HS_EALREADY) return Status::PairingFailed;
  if (!waitStep(pairLimitMs) || result != 0 || !isLinked) {
    // The server does not know the key any more. With the code, the next attempt pairs anew.
    if (isKnown && pairingCode != 0) ble_store_util_delete_peer(&link.peer_id_addr);
    return Status::PairingFailed;
  }
  return Status::Ok;
}

// ---- The link ----

NimbleLink::NimbleLink(size_t receiveBuffer) : radio(std::make_unique<Radio>(receiveBuffer)) {}
NimbleLink::~NimbleLink() { end(); }

Status NimbleLink::connect(const LinkOptions& options) {
  disconnect();
  if (!radio->startStack()) return Status::NotConnected;
  radio->pairingCode = options.pairingCode;
  radio->wantedServer = options.serverId;
  const uint32_t startedAt = nowMs();
  Status status = Status::ServerNotFound;
  while (nowMs() - startedAt < options.findMs) {
    if (!radio->find(options.findMs - (nowMs() - startedAt))) break;
    if (!radio->open(connectLimitMs)) {
      status = Status::NotConnected;
      continue;
    }
    xStreamBufferReset(radio->arrived);
    const bool isUsable = radio->discover();
    status = isUsable ? radio->secure() : Status::NotConnected;
    if (status == Status::Ok) return status;
    disconnect();
    if (status == Status::PairingFailed) break;
  }
  return status;
}

void NimbleLink::disconnect() {
  if (!radio->isLinked) return;
  radio->prepareStep();
  ble_gap_terminate(radio->connection, BLE_ERR_REM_USER_CONN_TERM);
  for (const uint32_t startedAt = nowMs(); radio->isLinked && nowMs() - startedAt < 2'000;) radio->waitStep(100);
  radio->isLinked = false;
}

bool NimbleLink::isConnected() const { return radio->isLinked; }

size_t NimbleLink::longestFrame() const {
  const uint16_t mtu = radio->isLinked ? ble_att_mtu(radio->connection) : 0;
  return mtu > 3 ? std::min<size_t>(mtu - 3, longestAttribute) : 20;
}

bool NimbleLink::send(const uint8_t* frame, size_t length) {
  if (!radio->isLinked || os_msys_num_free() < buffersKeptFree) return false;
  os_mbuf* buffer = ble_hs_mbuf_from_flat(frame, static_cast<uint16_t>(length));
  return buffer && ble_gattc_write_no_rsp(radio->connection, radio->requestHandle, buffer) == 0;
}

size_t NimbleLink::receive(uint8_t* frame, size_t room, uint32_t longestWaitMs) {
  if (!frame) {
    delay(longestWaitMs);
    return 0;
  }
  uint8_t size[2];
  if (xStreamBufferReceive(radio->arrived, size, sizeof(size), pdMS_TO_TICKS(longestWaitMs)) != sizeof(size)) return 0;
  const size_t length = size[0] | size[1] << 8;
  if (length > room) return 0;
  return xStreamBufferReceive(radio->arrived, frame, length, pdMS_TO_TICKS(100));
}

uint32_t NimbleLink::nowMs() const { return millis(); }
uint64_t NimbleLink::nowUs() const { return static_cast<uint64_t>(esp_timer_get_time()); }

int8_t NimbleLink::signal() const {
  int8_t value = 0;
  return radio->isLinked && ble_gap_conn_rssi(radio->connection, &value) == 0 ? value : 0;
}

void NimbleLink::end() {
  disconnect();
  if (!radio->hasStartedStack) return;
  radio->hasStartedStack = false;
  if (nimble_port_stop() == 0) nimble_port_deinit();
}

void NimbleLink::forgetServers() { ble_store_clear(); }

}  // namespace cyborg
