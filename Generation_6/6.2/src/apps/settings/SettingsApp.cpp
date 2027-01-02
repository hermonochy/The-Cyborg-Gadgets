#include "../../AppKit.h"
#include "SettingsPages.h"

namespace cyborg {

lv_obj_t* SettingsPage::addList() { return list = ui::scrollColumn(content()); }

const SystemSettings& SettingsPage::settings() const { return system().settings.get(); }

void SettingsPage::addToggle(const char* icon, const std::string& caption, bool value, Change apply) {
  ui::toggleRow(list, icon, caption, value, [this, apply = std::move(apply)](bool enabled) {
    system().settings.change([&](SystemSettings& s) { apply(s, enabled); });
  });
}

void SettingsPage::addSlider(const char* icon, const std::string& caption, const ui::SliderOptions& options, Change apply) {
  ui::sliderRow(list, icon, caption, options, [this, apply = std::move(apply)](int value) {
    system().settings.change([&](SystemSettings& s) { apply(s, value); });
  });
}

void SettingsPage::addChoice(const char* icon, const std::string& caption, const std::vector<std::string>& options, int selected, Change apply) {
  const auto current = std::make_shared<int>(selected);
  const ui::ListRow row = ui::listRow(list, icon, caption, selected >= 0 ? options[selected] : "", [] {});
  ui::onClick(row.root, [this, row, caption, options, current, apply = std::move(apply)] {
    ui::dialogs::pick(caption, options, *current, [this, row, options, current, apply](int index) {
      *current = index;
      ui::setDetail(row, options[index]);
      system().settings.change([&](SystemSettings& s) { apply(s, index); });
    });
  });
}

ui::ListRow SettingsPage::addRow(const char* icon, const std::string& caption, std::function<std::string()> describe, ui::Action action) {
  const ui::ListRow row = ui::listRow(list, icon, caption, describe(), std::move(action));
  described.emplace_back(row, std::move(describe));
  return row;
}

void SettingsPage::refreshDetails() {
  for (const auto& [row, describe] : described) ui::setDetail(row, describe());
}

namespace {

class SettingsMenuPage : public Page {
 public:
  std::string title() const override { return "Settings"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    ui::listRow(list, icons::sun, "Display", "Brightness, colours, watch face", [this] { app().show<DisplayPage>(); });
    ui::listRow(list, icons::volume, "Sound", "Volume, feedback, microphone", [this] { app().show<SoundPage>(); });
    ui::listRow(list, icons::clock, "Date and time", "Zone, format, synchronisation", [this] { app().show<DateTimePage>(); });
    ui::listRow(list, icons::broadcast, "Connections", "Wi-Fi, Bluetooth, gadgets", [this] { app().show<ConnectionPage>(); });
    ui::listRow(list, icons::shield, "Privacy", "Tracking, addresses, traces", [this] { app().show<PrivacyPage>(); });
    ui::listRow(list, icons::lock, "Screen lock", "PIN", [this] { app().show<LockPage>(); });
    ui::listRow(list, icons::compass, "Motion", "Raise to wake, calibration", [this] { app().show<MotionPage>(); });
    ui::listRow(list, icons::battery3, "Power", "Battery and sleep", [this] { app().show<PowerPage>(); });
    ui::listRow(list, icons::watch, "Buttons", "What BOOT and PWR do", [this] { app().show<ButtonsPage>(); });
    ui::listRow(list, icons::database, "Storage", "Space, card, erase", [this] { app().show<StoragePage>(); });
    ui::listRow(list, icons::info, "About", "Hardware, memory, tasks", [this] { app().show<AboutPage>(); });
    ui::listRow(list, icons::restart, "Restart and reset", "", [this] { app().show<ResetPage>(); });
  }
};

class SettingsApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<SettingsMenuPage>(); }
};

const AppRegistration registration({"settings", "Settings", icons::settings, 170, [] { return std::make_unique<SettingsApp>(); }});

}  // namespace

}  // namespace cyborg
