#include "BleRadio.h"

#include <Arduino.h>
#include <esp_bt.h>
#include <host/ble_hs.h>
#include <host/ble_store.h>
#include <host/util/util.h>
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>

#include <algorithm>
#include <array>
#include <cstring>

#include "../core/Log.h"
#include "../link/Protocol.h"
#include "../services/TrustedGadgets.h"

// The Arduino core gives the memory of the Bluetooth controller away unless a sketch says that it wants it.
extern "C" bool bleInUse(void) { return true; }

// Part of the stack, but its public header leaves it out.
extern "C" void ble_gap_conn_foreach_handle(ble_gap_conn_foreach_handle_fn* callback, void* argument);

namespace cyborg {

namespace {

// 7c0f5e10-3b1d-4c6e-9a52-c1b06e00xxxx, the lowest byte first.
constexpr ble_uuid128_t uuidOf(uint16_t last) {
  return BLE_UUID128_INIT(static_cast<uint8_t>(last & 0xFF), static_cast<uint8_t>(last >> 8), 0x00, 0x6e, 0xb0, 0xc1, 0x52, 0x9a, 0x6e, 0x4c, 0x1d, 0x3b, 0x10, 0x5e, 0x0f, 0x7c);
}

constexpr ble_uuid128_t serverUuid = uuidOf(0x0100), infoUuid = uuidOf(0x0101), requestUuid = uuidOf(0x0102), responseUuid = uuidOf(0x0103), trustUuid = uuidOf(0x0104);
constexpr ble_uuid128_t seekingUuid = uuidOf(0x0110), gadgetUuid = uuidOf(0x0001);

constexpr uint16_t longestAttribute = 512;  // By the Bluetooth specification, whatever the packets could hold.
constexpr uint16_t wantedMtu = 517;
constexpr int buffersKeptFree = 6;  // For the stack itself: answers, pairing, connection updates.
constexpr uint32_t startLimitMs = 3'000;
// Between events the controller switches its radio off and keeps time with the crystal of the board. The libraries of
// the Arduino core leave this off. If connections turn out unstable on some board, this is the first thing to try.
constexpr bool controllerRests = true;

PeerAddress toPeer(const ble_addr_t& address) {
  PeerAddress peer;
  peer.type = address.type & 1;  // Whether resolved or not, only public or random matters.
  std::copy_n(address.val, 6, peer.bytes.begin());
  return peer;
}

uint16_t milliseconds(uint32_t value) { return static_cast<uint16_t>(value * 1000 / 625); }

}  // namespace

std::string PeerAddress::text() const {
  char buffer[18];
  std::snprintf(buffer, sizeof(buffer), "%02x:%02x:%02x:%02x:%02x:%02x", bytes[5], bytes[4], bytes[3], bytes[2], bytes[1], bytes[0]);
  return buffer;
}

struct BleRadio::Stack {
  Handlers handlers;
  TrustedGadgets* trusted = nullptr;
  SemaphoreHandle_t started = xSemaphoreCreateBinary();
  uint8_t ownAddressType = 0;
  uint16_t responseHandle = 0;
  // Only used on the Bluetooth task.
  struct Guest {
    uint16_t connection = noConnection;
    bool isSecured = false;
  };
  std::array<Guest, mostConnections> guests;
  uint8_t frame[longestAttribute];

  static Stack* active;  // The stack's callbacks for keys and attributes carry no context.

  static int onGap(ble_gap_event* event, void* self) { return static_cast<Stack*>(self)->handle(event); }
  static int onAttribute(uint16_t connection, uint16_t, ble_gatt_access_ctxt* access, void*) { return active->attribute(connection, access); }
  static void hostTask(void*) {
    nimble_port_run();
    nimble_port_freertos_deinit();
  }

  int handle(ble_gap_event* event);
  int attribute(uint16_t connection, ble_gatt_access_ctxt* access);
  bool secure(uint16_t connection, LinkSecurity& security) const;
  Guest* meet(uint16_t connection);
  void checkSecurity(Guest& guest);
  void seen(const ble_gap_disc_desc& report);

  static int readKeys(int type, const ble_store_key* key, ble_store_value* value);
  static int writeKeys(int type, const ble_store_value* value);
  static int deleteKeys(int type, const ble_store_key* key);
  static int mayStore(ble_store_status_event* event, void*);

  static const ble_gatt_svc_def* attributes();
  static void isReady();
};

BleRadio::Stack* BleRadio::Stack::active = nullptr;

BleRadio::BleRadio() : stack(std::make_unique<Stack>()) {}
BleRadio::~BleRadio() = default;

void BleRadio::begin(Handlers handlers, TrustedGadgets& trusted) {
  stack->handlers = std::move(handlers);
  stack->trusted = &trusted;
  Stack::active = stack.get();
}

// ---- What gadgets can read and write ----

const ble_gatt_svc_def* BleRadio::Stack::attributes() {
  static const ble_gatt_chr_def characteristics[] = {
      {.uuid = &infoUuid.u, .access_cb = onAttribute, .flags = BLE_GATT_CHR_F_READ},
      {.uuid = &requestUuid.u, .access_cb = onAttribute, .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP},
      {.uuid = &responseUuid.u, .access_cb = onAttribute, .flags = BLE_GATT_CHR_F_NOTIFY, .val_handle = &active->responseHandle},
      {.uuid = &trustUuid.u, .access_cb = onAttribute, .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_READ_AUTHEN},
      {},
  };
  static const ble_gatt_svc_def services[] = {
      {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &serverUuid.u, .characteristics = characteristics},
      {},
  };
  return services;
}

int BleRadio::Stack::attribute(uint16_t connection, ble_gatt_access_ctxt* access) {
  if (access->op == BLE_GATT_ACCESS_OP_WRITE_CHR) {
    uint16_t length = 0;
    if (ble_hs_mbuf_to_flat(access->om, frame, sizeof(frame), &length) != 0) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    Guest* guest = meet(connection);
    if (!guest) return BLE_ATT_ERR_INSUFFICIENT_RES;
    if (!guest->isSecured) checkSecurity(*guest);
    handlers.received(connection, frame, length);
    return 0;
  }
  if (access->op != BLE_GATT_ACCESS_OP_READ_CHR) return BLE_ATT_ERR_UNLIKELY;
  if (ble_uuid_cmp(access->chr->uuid, &infoUuid.u) == 0) {
    const std::string info = handlers.info();
    return os_mbuf_append(access->om, info.data(), static_cast<uint16_t>(info.size())) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
  }
  LinkSecurity security;
  secure(connection, security);
  const uint8_t level = handlers.accessOf(security);
  return os_mbuf_append(access->om, &level, 1) == 0 ? 0 : BLE_ATT_ERR_INSUFFICIENT_RES;
}

// ---- Keys of trusted gadgets ----

int BleRadio::Stack::readKeys(int type, const ble_store_key* key, ble_store_value* value) {
  if (type != BLE_STORE_OBJ_TYPE_OUR_SEC && type != BLE_STORE_OBJ_TYPE_PEER_SEC) return BLE_HS_ENOENT;
  const auto side = type == BLE_STORE_OBJ_TYPE_OUR_SEC ? TrustedGadgets::Side::Ours : TrustedGadgets::Side::Theirs;
  constexpr ble_addr_t any{};
  const bool isAny = ble_addr_cmp(&key->sec.peer_addr, &any) == 0;
  const std::vector<uint8_t> found = isAny ? active->trusted->keysAt(side, key->sec.idx) : key->sec.idx == 0 ? active->trusted->keys(side, toPeer(key->sec.peer_addr)) : std::vector<uint8_t>();
  if (found.size() != sizeof(value->sec)) return BLE_HS_ENOENT;
  std::memcpy(&value->sec, found.data(), sizeof(value->sec));
  return 0;
}

int BleRadio::Stack::writeKeys(int type, const ble_store_value* value) {
  if (type != BLE_STORE_OBJ_TYPE_OUR_SEC && type != BLE_STORE_OBJ_TYPE_PEER_SEC) return 0;  // Gadgets subscribe anew each time.
  if (!value->sec.authenticated) return BLE_HS_EAUTHEN;  // Paired without the code. Such keys are worth nothing.
  const auto side = type == BLE_STORE_OBJ_TYPE_OUR_SEC ? TrustedGadgets::Side::Ours : TrustedGadgets::Side::Theirs;
  return active->trusted->keepKeys(side, toPeer(value->sec.peer_addr), &value->sec, sizeof(value->sec)) ? 0 : BLE_HS_ESTORE_CAP;
}

int BleRadio::Stack::deleteKeys(int type, const ble_store_key* key) {
  if (type != BLE_STORE_OBJ_TYPE_OUR_SEC && type != BLE_STORE_OBJ_TYPE_PEER_SEC) return BLE_HS_ENOENT;
  const PeerAddress peer = toPeer(key->sec.peer_addr);
  const auto side = type == BLE_STORE_OBJ_TYPE_OUR_SEC ? TrustedGadgets::Side::Ours : TrustedGadgets::Side::Theirs;
  if (key->sec.idx > 0 || active->trusted->keys(side, peer).empty()) return BLE_HS_ENOENT;
  active->trusted->dropKeys(side, peer);
  return 0;
}

// The stack asks before it pairs with a fourth gadget, because its own store would be full.
int BleRadio::Stack::mayStore(ble_store_status_event* event, void*) {
  LinkSecurity security;
  const bool isQuestion = event->event_code == BLE_STORE_EVENT_FULL && active->secure(event->full.conn_handle, security);
  return isQuestion && active->trusted->hasRoomFor(security.peer) ? 0 : BLE_HS_ESTORE_CAP;
}

// ---- Connections ----

bool BleRadio::Stack::secure(uint16_t connection, LinkSecurity& security) const {
  ble_gap_conn_desc link;
  if (ble_gap_conn_find(connection, &link) != 0) return false;
  security.isEncrypted = link.sec_state.encrypted;
  security.isAuthenticated = link.sec_state.encrypted && link.sec_state.authenticated;
  security.isBonded = link.sec_state.bonded;
  security.peer = toPeer(link.peer_id_addr);
  return true;
}

// The stack reports a connection only after it has asked the other side for its version. A quick gadget has sent its first
// request by then, so whatever comes first counts.
BleRadio::Stack::Guest* BleRadio::Stack::meet(uint16_t connection) {
  Guest* free = nullptr;
  for (Guest& guest : guests) {
    if (guest.connection == connection) return &guest;
    if (guest.connection == noConnection) free = &guest;
  }
  if (!free || !handlers.connected(connection)) return nullptr;
  *free = {connection, false};
  return free;
}

void BleRadio::Stack::checkSecurity(Guest& guest) {
  LinkSecurity security;
  if (!secure(guest.connection, security) || !security.isAuthenticated) return;
  guest.isSecured = true;
  handlers.secured(guest.connection, security);
}

int BleRadio::Stack::handle(ble_gap_event* event) {
  switch (event->type) {
    case BLE_GAP_EVENT_CONNECT: {
      if (event->connect.status != 0) break;
      const uint16_t connection = event->connect.conn_handle;
      if (!meet(connection)) return ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM), 0;
      ble_gap_set_data_len(connection, BLE_HCI_SET_DATALEN_TX_OCTETS_MAX, BLE_HCI_SET_DATALEN_TX_TIME_MAX);
      ble_gap_set_prefered_le_phy(connection, BLE_GAP_LE_PHY_2M_MASK | BLE_GAP_LE_PHY_1M_MASK, BLE_GAP_LE_PHY_2M_MASK | BLE_GAP_LE_PHY_1M_MASK, 0);
      break;
    }
    case BLE_GAP_EVENT_DISCONNECT:
      for (Guest& guest : guests) {
        if (guest.connection == event->disconnect.conn.conn_handle) guest = Guest();
      }
      handlers.disconnected(event->disconnect.conn.conn_handle);
      break;
    case BLE_GAP_EVENT_ENC_CHANGE: {
      const uint16_t connection = event->enc_change.conn_handle;
      if (event->enc_change.status != 0) {
        logWarning("ble", "pairing or encryption failed (%d)", event->enc_change.status);
        handlers.pairingFailed(connection);
        ble_gap_terminate(connection, BLE_ERR_AUTH_FAIL);
        break;
      }
      Guest* guest = meet(connection);
      if (guest && !guest->isSecured) checkSecurity(*guest);
      break;
    }
    case BLE_GAP_EVENT_PASSKEY_ACTION: {
      if (event->passkey.params.action != BLE_SM_IOACT_DISP || !handlers.mayPair()) {
        logWarning("ble", "pairing refused; hold the button first");
        ble_gap_terminate(event->passkey.conn_handle, BLE_ERR_AUTH_FAIL);
        break;
      }
      ble_sm_io answer{};
      answer.action = BLE_SM_IOACT_DISP;
      answer.passkey = handlers.pairingCode();
      ble_sm_inject_io(event->passkey.conn_handle, &answer);
      break;
    }
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
      // The gadget has lost its keys. It may only come back the way it came in.
      ble_gap_conn_desc link;
      if (!handlers.mayPair() || ble_gap_conn_find(event->repeat_pairing.conn_handle, &link) != 0) return BLE_GAP_REPEAT_PAIRING_IGNORE;
      ble_store_util_delete_peer(&link.peer_id_addr);
      return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    case BLE_GAP_EVENT_DISC:
      seen(event->disc);
      break;
    default:
      break;
  }
  return 0;
}

void BleRadio::Stack::seen(const ble_gap_disc_desc& report) {
  ble_hs_adv_fields fields;
  if (ble_hs_adv_parse_fields(&fields, report.data, report.length_data) != 0) return;
  bool isGadget = false, isSeeking = false;
  for (int index = 0; index < fields.num_uuids128; ++index) {
    isSeeking |= ble_uuid_cmp(&fields.uuids128[index].u, &seekingUuid.u) == 0;
    isGadget |= ble_uuid_cmp(&fields.uuids128[index].u, &gadgetUuid.u) == 0;
  }
  if (!isGadget && !isSeeking) return;
  NearbyGadget gadget;
  gadget.address = toPeer(report.addr);
  if (fields.name) gadget.name.assign(reinterpret_cast<const char*>(fields.name), fields.name_len);
  gadget.signal = report.rssi;
  gadget.isSeekingServer = isSeeking;
  handlers.gadgetSeen(gadget);
}

// ---- On and off ----

void BleRadio::Stack::isReady() {
  // Not earlier: while it starts, the stack puts its own store in place, which has room for three gadgets only.
  ble_hs_cfg.store_read_cb = readKeys;
  ble_hs_cfg.store_write_cb = writeKeys;
  ble_hs_cfg.store_delete_cb = deleteKeys;
  ble_hs_cfg.store_status_cb = mayStore;
  xSemaphoreGive(active->started);
}

bool BleRadio::on() {
  if (isRunning) return true;
  esp_bt_controller_config_t controller = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
  if (controllerRests) {
    controller.sleep_mode = ESP_BT_SLEEP_MODE_1;
    controller.sleep_clock = ESP_BT_SLEEP_CLOCK_MAIN_XTAL;
  }
  if (esp_bt_controller_init(&controller) != ESP_OK) return false;
  if (esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK || esp_nimble_init() != ESP_OK) return false;

  ble_hs_cfg.sync_cb = Stack::isReady;
  ble_hs_cfg.reset_cb = [](int reason) { logError("ble", "the stack was reset (%d)", reason); };
  // The server has nothing to type on and nothing to show, but its code is known to its owner. So it takes the part of
  // the side that displays a code, and the gadget has to enter it.
  ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
  ble_hs_cfg.sm_bonding = 1;
  ble_hs_cfg.sm_mitm = 1;
  ble_hs_cfg.sm_sc = 1;
  ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
  ble_att_set_preferred_mtu(wantedMtu);
  ble_svc_gap_init();
  ble_svc_gatt_init();
  const ble_gatt_svc_def* attributes = Stack::attributes();
  if (ble_gatts_count_cfg(attributes) != 0 || ble_gatts_add_svcs(attributes) != 0) return false;

  xSemaphoreTake(stack->started, 0);
  nimble_port_freertos_init(Stack::hostTask);
  if (xSemaphoreTake(stack->started, pdMS_TO_TICKS(startLimitMs)) != pdTRUE) return false;
  if (ble_hs_util_ensure_addr(0) != 0 || ble_hs_id_infer_auto(0, &stack->ownAddressType) != 0) return false;
  isRunning = true;
  return true;
}

void BleRadio::off() {
  if (!isRunning) return;
  isRunning = false;
  if (nimble_port_stop() == 0) nimble_port_deinit();
  stack->guests.fill({});
}

// ---- Being found, and finding ----

bool BleRadio::startAdvertising(const Advertisement& advertisement) {
  if (!isRunning) return false;
  if (ble_gap_adv_active()) ble_gap_adv_stop();
  uint8_t data[31] = {2, BLE_HS_ADV_TYPE_FLAGS, BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP, 17, BLE_HS_ADV_TYPE_COMP_UUIDS128};
  std::copy_n(serverUuid.value, 16, data + 5);
  // Company 0xFFFF: not registered. Gadgets look at it only after the identifier above has matched.
  const uint8_t extra[] = {8, BLE_HS_ADV_TYPE_MFG_DATA, 0xFF, 0xFF, advertisement.flags};
  std::copy(std::begin(extra), std::end(extra), data + 21);
  for (int index = 0; index < 4; ++index) data[26 + index] = static_cast<uint8_t>(advertisement.shortId >> (8 * index));
  uint8_t answer[31];
  const size_t nameLength = std::min<size_t>(advertisement.name.size(), sizeof(answer) - 2);
  answer[0] = static_cast<uint8_t>(nameLength + 1);
  answer[1] = BLE_HS_ADV_TYPE_COMP_NAME;
  std::copy_n(advertisement.name.data(), nameLength, answer + 2);
  ble_svc_gap_device_name_set(advertisement.name.c_str());

  ble_gap_adv_params params{};
  params.conn_mode = BLE_GAP_CONN_MODE_UND;
  params.disc_mode = BLE_GAP_DISC_MODE_GEN;
  params.itvl_min = milliseconds(advertisement.intervalMs);
  params.itvl_max = static_cast<uint16_t>(params.itvl_min + params.itvl_min / 8 + 1);
  if (ble_gap_adv_set_data(data, 30) != 0 || ble_gap_adv_rsp_set_data(answer, static_cast<int>(nameLength + 2)) != 0) return false;
  return ble_gap_adv_start(stack->ownAddressType, nullptr, BLE_HS_FOREVER, &params, Stack::onGap, stack.get()) == 0;
}

void BleRadio::stopAdvertising() {
  if (isRunning) ble_gap_adv_stop();
}

bool BleRadio::isAdvertising() const { return isRunning && ble_gap_adv_active(); }

bool BleRadio::startListening(uint32_t durationMs) {
  if (!isRunning || ble_gap_disc_active()) return false;
  ble_gap_disc_params params{};
  params.passive = 1;
  params.filter_duplicates = 1;
  params.itvl = milliseconds(100);
  params.window = milliseconds(70);  // The rest of the time the server is still calling itself.
  return ble_gap_disc(stack->ownAddressType, static_cast<int32_t>(durationMs), &params, Stack::onGap, stack.get()) == 0;
}

void BleRadio::stopListening() {
  if (isRunning && ble_gap_disc_active()) ble_gap_disc_cancel();
}

bool BleRadio::isListening() const { return isRunning && ble_gap_disc_active(); }

// ---- Data ----

size_t BleRadio::longestFrame(uint16_t connection) const {
  const uint16_t mtu = isRunning ? ble_att_mtu(connection) : 0;
  return mtu > 3 ? std::min<size_t>(mtu - 3, longestAttribute) : 0;
}

bool BleRadio::send(uint16_t connection, const uint8_t* frame, size_t length) {
  if (!isRunning || os_msys_num_free() < buffersKeptFree) return false;
  os_mbuf* buffer = ble_hs_mbuf_from_flat(frame, static_cast<uint16_t>(length));
  return buffer && ble_gatts_notify_custom(connection, stack->responseHandle, buffer) == 0;
}

void BleRadio::setPace(uint16_t connection, LinkPace pace) {
  if (!isRunning) return;
  ble_gap_upd_params params{};
  const bool isFast = pace == LinkPace::Fast;
  params.itvl_min = BLE_GAP_CONN_ITVL_MS(isFast ? 15 : 180);
  params.itvl_max = BLE_GAP_CONN_ITVL_MS(isFast ? 30 : 240);
  params.latency = isFast ? 0 : 2;
  params.supervision_timeout = BLE_GAP_SUPERVISION_TIMEOUT_MS(isFast ? 4000 : 6000);
  ble_gap_update_params(connection, &params);  // A wish. The gadget may keep its own.
}

void BleRadio::disconnect(uint16_t connection) {
  if (isRunning) ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
}

int BleRadio::connections() const {
  int count = 0;
  const auto add = [](uint16_t, void* counter) { return ++*static_cast<int*>(counter), 0; };
  if (isRunning) ble_gap_conn_foreach_handle(add, &count);
  return count;
}

void BleRadio::endUnreported() {
  const auto end = [](uint16_t connection, void*) {
    const auto& guests = Stack::active->guests;
    const bool isKnown = std::any_of(guests.begin(), guests.end(), [connection](const Stack::Guest& guest) { return guest.connection == connection; });
    if (!isKnown) ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    return 0;
  };
  if (isRunning) ble_gap_conn_foreach_handle(end, nullptr);
}

int8_t BleRadio::signalOf(uint16_t connection) const {
  int8_t signal = 0;
  return isRunning && ble_gap_conn_rssi(connection, &signal) == 0 ? signal : 0;
}

}  // namespace cyborg
