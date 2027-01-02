#pragma once

#include <atomic>
#include <memory>

#include "../../core/App.h"
#include "../../services/FileService.h"
#include "../../services/MotionService.h"
#include "../../services/PowerService.h"
#include "../../ui/Widgets.h"

namespace cyborg {

struct SystemSettings;

// Shared by the pages: a list, and rows that read and change one setting each.
class SettingsPage : public Page {
 public:
  explicit SettingsPage(const char* pageTitle) : name(pageTitle) {}
  std::string title() const override { return name; }

 protected:
  using Change = std::function<void(SystemSettings&, int)>;

  lv_obj_t* addList();
  const SystemSettings& settings() const;
  void addToggle(const char* icon, const std::string& caption, bool value, Change apply);
  void addSlider(const char* icon, const std::string& caption, const ui::SliderOptions& options, Change apply);
  // Shows the chosen option as the row's second line.
  void addChoice(const char* icon, const std::string& caption, const std::vector<std::string>& options, int selected, Change apply);
  // The row's second line comes from describe() and is refreshed by refreshDetails().
  ui::ListRow addRow(const char* icon, const std::string& caption, std::function<std::string()> describe, ui::Action action = nullptr);
  void refreshDetails();
  void forgetDetails() { described.clear(); }  // Before the list is emptied.

  lv_obj_t* list = nullptr;

 private:
  const char* name;
  std::vector<std::pair<ui::ListRow, std::function<std::string()>>> described;
};

class DisplayPage : public SettingsPage {
 public:
  DisplayPage() : SettingsPage("Display") {}
  void build() override;
};

class SoundPage : public SettingsPage {
 public:
  SoundPage() : SettingsPage("Sound") {}
  void build() override;
};

class DateTimePage : public SettingsPage {
 public:
  DateTimePage() : SettingsPage("Date and time") {}
  void build() override;
  void onEvent(const Event& event) override;
};

class ConnectionPage : public SettingsPage {
 public:
  ConnectionPage() : SettingsPage("Connections") {}
  void build() override;
  void onEvent(const Event& event) override;
};

class PrivacyPage : public SettingsPage {
 public:
  PrivacyPage() : SettingsPage("Privacy") {}
  void build() override;
  void onShow() override;
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  std::function<void()> later(std::function<void()> action);
};

class VisibilityPage : public SettingsPage {
 public:
  VisibilityPage() : SettingsPage("What stays visible") {}
  void build() override;
};

class LockPage : public SettingsPage {
 public:
  LockPage() : SettingsPage("Screen lock") {}
  void build() override;
  void onShow() override;

 private:
  void rebuild();
  void choosePin();
};

class GadgetsPage : public SettingsPage {
 public:
  GadgetsPage() : SettingsPage("Gadgets") {}
  void build() override;
  void onShow() override;
  void onHide() override;
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  std::vector<std::string> received;
};

class MotionPage : public SettingsPage {
 public:
  MotionPage() : SettingsPage("Motion") {}
  void build() override;
  void onShow() override;
  void onHide() override;

 private:
  void calibrate();

  MotionService::Stream stream;
  lv_obj_t* readings = nullptr;
  lv_obj_t* level = nullptr;
  bool isCalibrating = false;
};

class PowerPage : public SettingsPage {
 public:
  PowerPage() : SettingsPage("Power") {}
  void build() override;
  void onEvent(const Event& event) override;
};

class ButtonsPage : public SettingsPage {
 public:
  ButtonsPage() : SettingsPage("Buttons") {}
  void build() override;
};

class StoragePage : public SettingsPage {
 public:
  StoragePage() : SettingsPage("Storage") {}
  void build() override;
  void onShow() override;
  void onEvent(const Event& event) override;

 private:
  void rebuild();
  void confirmErase(const std::string& root, const std::string& volumeName);
};

class AboutPage : public SettingsPage {
 public:
  AboutPage() : SettingsPage("About") {}
  void build() override;
};

class TasksPage : public SettingsPage {
 public:
  TasksPage() : SettingsPage("Running tasks") {}
  void build() override;

 private:
  void update();
};

class ResetPage : public SettingsPage {
 public:
  ResetPage() : SettingsPage("Restart and reset") {}
  void build() override;
};

}  // namespace cyborg
