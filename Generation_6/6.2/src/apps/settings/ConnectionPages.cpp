#include "../../AppKit.h"
#include "SettingsPages.h"

namespace cyborg {

namespace {

constexpr size_t shownMessages = 6;

// Messages come from other devices, so anything that is not plain text is shown as bytes.
std::string readable(const std::vector<uint8_t>& message) {
  std::string text(message.begin(), message.end());
  if (std::all_of(message.begin(), message.end(), [](uint8_t byte) { return byte >= 0x20 && byte < 0x7F; })) return text;
  text.clear();
  char pair[4];
  for (const uint8_t byte : message) {
    snprintf(pair, sizeof(pair), "%02X ", byte);
    text += pair;
  }
  return text;
}

}  // namespace

void ConnectionPage::build() {
  addList();
  addRow(icons::wifi, "Wi-Fi", [this]() -> std::string {
    return !system().wifi.isEnabled() ? "Off" : system().wifi.isResting() ? "Resting until it is needed" : system().wifi.isConnected() ? system().wifi.linkInfo().name : "Not connected";
  }, [this] { system().apps.openOnTop("wifi"); });
  addToggle(icons::moon, "Wi-Fi off with screen", settings().wifiOffWithScreen, [](SystemSettings& s, int on) { s.wifiOffWithScreen = on; });
  ui::toggleRow(list, icons::bluetooth, "Bluetooth", settings().bluetoothEnabled, [this](bool on) { system().bluetooth.setEnabled(on); });
  addRow(icons::link, "Gadgets", [this]() -> std::string {
    return !system().bluetooth.isEnabled() ? "Bluetooth is off" : system().bluetooth.isLinked() ? "Linked to " + system().bluetooth.peerName() : "Find and link";
  }, [this] { app().show<GadgetsPage>(); });
  addRow(icons::watch, "Name of this watch", [this] { return settings().deviceName; }, [this] {
    ui::dialogs::TextOptions options;
    options.initial = settings().deviceName;
    options.longest = 24;
    ui::dialogs::enterText("Name", options, [this](const std::string& name) {
      if (name.empty()) return;
      system().settings.change([&name](SystemSettings& s) { s.deviceName = name; });
      refreshDetails();
      system().shell.toast("Gadgets see it. Networks only if you allow that under Privacy.");
    });
  });
}

void ConnectionPage::onEvent(const Event& event) {
  if (event.type == EventType::WifiChanged || event.type == EventType::BluetoothChanged) refreshDetails();
}

void GadgetsPage::build() {
  addList();
  addAction(icons::refresh, [this] {
    system().bluetooth.scan();
    rebuild();
  });
}

void GadgetsPage::onHide() { system().bluetooth.setWantsToBeFound(false); }

void GadgetsPage::onShow() {
  system().bluetooth.setWantsToBeFound(true);
  if (system().bluetooth.isReady() && system().bluetooth.devices().empty()) system().bluetooth.scan();
  rebuild();
}

void GadgetsPage::onEvent(const Event& event) {
  if (event.type == EventType::BluetoothMessage) {
    std::vector<uint8_t> message;
    while (system().bluetooth.takeMessage(message)) {
      received.insert(received.begin(), readable(message));
      if (received.size() > shownMessages) received.pop_back();
    }
    rebuild();
  } else if (event.type == EventType::BluetoothChanged || event.type == EventType::BluetoothDeviceFound) {
    rebuild();
  }
}

void GadgetsPage::rebuild() {
  BluetoothService& bluetooth = system().bluetooth;
  const int position = lv_obj_get_scroll_y(list);
  lv_obj_clean(list);
  if (!bluetooth.isEnabled()) {
    ui::emptyState(list, icons::bluetooth, "Bluetooth is off", "");
    lv_obj_set_width(ui::button(list, "Switch on", ui::ButtonLook::Primary, [this] { system().bluetooth.setEnabled(true); }), LV_PCT(100));
    return;
  }
  if (bluetooth.isLinked()) {
    ui::listRow(list, icons::link, bluetooth.peerName().empty() ? "Linked gadget" : bluetooth.peerName(), "Linked", [this] {
      ui::dialogs::choose("Gadget", {{icons::edit, "Send text", [this] {
                                        ui::dialogs::TextOptions options;
                                        options.longest = BleRadio::longestMessage;
                                        ui::dialogs::enterText("Message", options, [this](const std::string& text) {
                                          const bool sent = system().bluetooth.send({text.begin(), text.end()});
                                          system().shell.toast(sent ? "Sent" : "Not sent");
                                        });
                                      }},
                                     {icons::close, "Disconnect", [this] { system().bluetooth.disconnect(); }}});
    });
    if (!received.empty()) ui::sectionLabel(list, "Received");
    for (const std::string& text : received) ui::paragraph(list, text, fonts::monoSmall, colors::text);
  }
  if (bluetooth.isVisible()) ui::paragraph(list, "Others can find this watch as \"" + settings().deviceName + "\" " + (settings().isAlwaysDiscoverable ? "at any time." : "while this page is open."), fonts::caption);
  lv_obj_t* heading = ui::row(list);
  ui::sectionLabel(heading, "Nearby");
  if (bluetooth.isScanning() || bluetooth.isConnecting()) ui::busySpinner(heading, 30);
  if (bluetooth.devices().empty() && !bluetooth.isScanning()) ui::paragraph(list, "Nothing found. Tap the arrows above to search again.", fonts::caption);
  for (const BleDevice& device : bluetooth.devices()) {
    const std::string kind = device.isCyborgGadget ? "Cyborg gadget, " : "Other device, ";
    ui::listRow(list, device.isCyborgGadget ? icons::cpu : icons::bluetooth, device.name.empty() ? device.address : device.name,
                kind + std::to_string(device.signal) + " dBm", [this, device] {
                  if (!device.isCyborgGadget) return system().shell.toast("Only gadgets with the Cyborg Link service can be linked");
                  system().bluetooth.connect(device);
                });
  }
  lv_obj_update_layout(list);
  lv_obj_scroll_to_y(list, position, LV_ANIM_OFF);
}

}  // namespace cyborg
