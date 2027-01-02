#include "../AppKit.h"

namespace cyborg {

namespace {

const char* signalIcon(int signal) { return signal > -60 ? icons::wifi : signal > -72 ? icons::wifi2 : icons::wifi1; }

class NetworkInfoPage : public Page {
 public:
  std::string title() const override { return "Connection"; }
  void build() override {
    list = ui::scrollColumn(content());
    every(4000, [this] { system().wifi.refreshLink(); });
  }
  void onShow() override { rebuild(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::WifiChanged || event.type == EventType::TimeChanged) rebuild();
  }

 private:
  void rebuild() {
    lv_obj_clean(list);
    if (!system().wifi.isConnected()) {
      ui::emptyState(list, icons::wifiOff, "Not connected", "");
      return;
    }
    const WifiLinkInfo link = system().wifi.linkInfo();
    ui::listRow(list, icons::wifi, "Network", link.name);
    ui::listRow(list, icons::activity, "Signal", std::to_string(link.signal) + " dBm, channel " + std::to_string(link.channel));
    ui::listRow(list, icons::link, "IP address", link.address);
    ui::listRow(list, icons::link, "Gateway", link.gateway);
    ui::listRow(list, icons::link, "Subnet mask", link.subnet);
    ui::listRow(list, icons::link, "DNS server", link.dns);
    ui::listRow(list, icons::shield, "Address of this watch", link.hardwareAddress + (isMadeUp(link.hardwareAddress) ? ", random" : ", factory"));
    const TimeService& time = system().time;
    std::string sync = "Tap to synchronise the clock";
    if (time.syncState() == TimeSyncState::Running) sync = "Asking the time servers...";
    if (time.syncState() == TimeSyncState::Failed) sync = "No time server answered";
    if (time.syncState() == TimeSyncState::Succeeded) sync = "Synchronised at " + time.formatTime(time.localAt(time.lastSyncUtc()));
    ui::listRow(list, icons::sync, "Network time", sync, [this] { system().time.startNetworkSync(); });
  }

  lv_obj_t* list = nullptr;
};

class SavedNetworksPage : public Page {
 public:
  std::string title() const override { return "Saved networks"; }
  void build() override {
    list = ui::scrollColumn(content());
    rebuild();
  }

 private:
  void rebuild() {
    lv_obj_clean(list);
    const std::vector<std::string> names = system().wifi.savedNames();
    if (names.empty()) ui::emptyState(list, icons::wifi, "None yet", "Networks are saved once they have connected.");
    for (const std::string& name : names) {
      ui::listRow(list, icons::wifi, name, "", [this, name] {
        ui::dialogs::confirm(name, "Forget this network and its password?", "Forget", true, [this, name] {
          system().wifi.forget(name);
          rebuild();
        });
      });
    }
  }

  lv_obj_t* list = nullptr;
};

class WifiPage : public Page {
 public:
  std::string title() const override { return "Wi-Fi"; }

  void build() override {
    addAction(icons::refresh, [this] {
      system().wifi.scan();
      update();
    });
    lv_obj_t* list = ui::scrollColumn(content());
    toggle = ui::toggleRow(list, icons::wifi, "Wi-Fi", service().isEnabled(), [this](bool enabled) {
      service().setEnabled(enabled);
      if (enabled) service().scan();
      update();
    });
    status = ui::listRow(list, icons::link, "Status", " ", [this] { app().show<NetworkInfoPage>(); });
    networks = ui::column(list);
    tools = ui::column(list);
    ui::sectionLabel(tools, "More");
    ui::listRow(tools, icons::plus, "Hidden network", "Enter its name", [this] {
      ui::dialogs::TextOptions options;
      options.longest = 32;
      ui::dialogs::enterText("Network name", options, [this](const std::string& name) {
        if (!name.empty()) askPassword(name, true);
      });
    });
    ui::listRow(tools, icons::lock, "Saved networks", "", [this] { app().show<SavedNetworksPage>(); });
    every(2000, [this] { updateStatus(); });
  }

  void onShow() override {
    radio = service().use();  // It is of no use to rest while someone looks for networks.
    if (service().isEnabled() && service().networks().empty()) service().scan();
    update();
  }

  void onHide() override { radio.reset(); }

  void onEvent(const Event& event) override {
    if (event.type == EventType::WifiChanged || event.type == EventType::WifiScanFinished || event.type == EventType::SettingsChanged) update();
  }

 private:
  WifiService& service() { return system().wifi; }

  void askPassword(const std::string& name, bool mayBeOpen) {
    ui::dialogs::TextOptions options;
    options.isPassword = true;
    options.longest = 63;
    options.placeholder = mayBeOpen ? "Password, empty if open" : "Password";
    ui::dialogs::enterText(name, options, [this, name](const std::string& password) { service().connect(name, password); });
  }

  void choose(const WifiNetwork& network) {
    if (service().isConnected() && service().targetName() == network.name) {
      app().show<NetworkInfoPage>();
    } else if (service().isSaved(network.name)) {
      ui::dialogs::choose(network.name, {{icons::link, "Connect", [this, name = network.name] { service().connectSaved(name); }},
                                         {icons::edit, "New password", [this, name = network.name] { askPassword(name, false); }},
                                         {icons::trash, "Forget", [this, name = network.name] { service().forget(name); update(); }, true}});
    } else if (network.security == WifiSecurity::Open) {
      service().connect(network.name, "");
    } else if (network.security == WifiSecurity::Enterprise) {
      system().shell.toast("Enterprise networks need a user name, which is not supported");
    } else {
      askPassword(network.name, false);
    }
  }

  void updateStatus() {
    std::string text;
    switch (service().state()) {
      case WifiState::Off:
        text = "Off";
        break;
      case WifiState::Idle:
        text = service().problem().empty() ? "Not connected" : service().problem();
        break;
      case WifiState::Connecting:
        text = "Connecting to " + service().targetName();
        break;
      case WifiState::Connected:
        text = service().linkInfo().name + ", " + service().linkInfo().address;
        break;
    }
    ui::setDetail(status, text);
  }

  void update() {
    const bool isOn = service().isEnabled();
    ui::setToggle(toggle, isOn);
    updateStatus();
    for (lv_obj_t* part : {status.root, networks, tools}) lv_obj_set_flag(part, LV_OBJ_FLAG_HIDDEN, !isOn);
    lv_obj_clean(networks);
    if (!isOn) return;
    if (service().state() == WifiState::Connected || service().state() == WifiState::Connecting) {
      ui::button(networks, "Disconnect", ui::ButtonLook::Secondary, [this] { service().disconnect(); });
      lv_obj_set_width(lv_obj_get_child(networks, 0), LV_PCT(100));
    }
    lv_obj_t* heading = ui::row(networks);
    ui::sectionLabel(heading, "Networks nearby");
    if (service().isScanning()) ui::busySpinner(heading, 30);
    if (service().networks().empty() && !service().isScanning()) ui::paragraph(networks, "None found. Tap the arrows above to search again.", fonts::caption);
    for (const WifiNetwork& network : service().networks()) {
      const bool isCurrent = service().isConnected() && service().targetName() == network.name;
      std::string detail = isCurrent ? "Connected" : service().isSaved(network.name) ? "Saved" : describe(network.security);
      detail += ", " + std::to_string(network.signal) + " dBm";
      const ui::ListRow row = ui::listRow(networks, signalIcon(network.signal), network.name, detail, [this, network] { choose(network); },
                                          isCurrent ? icons::check : network.security == WifiSecurity::Open ? " " : icons::lock);
      if (!isCurrent) ui::setColor(row.trailing, colors::faint);
    }
  }

  WifiService::Use radio;
  lv_obj_t *toggle = nullptr, *networks = nullptr, *tools = nullptr;
  ui::ListRow status;
};

class WifiApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<WifiPage>(); }
};

const AppRegistration registration({"wifi", "Wi-Fi", icons::wifi, 160, [] { return std::make_unique<WifiApp>(); }});

}  // namespace

}  // namespace cyborg
