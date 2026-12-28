#include "../AppKit.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "water";
constexpr int dailyGoal = 8;

class WaterPage : public Page {
 public:
  explicit WaterPage(int& glasses) : count(glasses) {}
  std::string title() const override { return "Water"; }

  void build() override {
    lv_obj_t* column = ui::scrollColumn(content());
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    reading = ui::label(column, "", fonts::numberLarge);
    ui::label(column, "glasses today", fonts::caption, colors::muted);
    lv_obj_set_width(ui::button(column, "Drink one", ui::ButtonLook::Primary, [this] { drink(); }, icons::plus), LV_PCT(100));
    addAction(icons::trash, [this] {
      ui::dialogs::confirm("Start again?", "Today's count goes back to zero.", "Reset", true, [this] {
        count = 0;
        update();
      });
    });
    update();
  }

 private:
  void drink() {
    ++count;
    system().audio.playEffect(SoundEffect::Success);
    if (count == dailyGoal) system().notifications.post(icons::check, "Goal reached", std::to_string(dailyGoal) + " glasses today", "water");
    update();
  }

  void update() { ui::setText(reading, std::to_string(count)); }

  int& count;
  lv_obj_t* reading = nullptr;
};

class WaterApp : public App {
 public:
  void onOpen(const LaunchArguments&) override {
    JsonDocument document(LargeJsonAllocator::instance());
    if (system().store.load(storeName, document) && document["day"] == today()) glasses = document["glasses"] | 0;
    show<WaterPage>(glasses);
  }

  // Runs when the screen goes off, another application opens on top, or this one closes.
  void onSuspend() override {
    JsonDocument document(LargeJsonAllocator::instance());
    document["day"] = today();
    document["glasses"] = glasses;
    system().store.save(storeName, document);
  }

 private:
  std::string today() const { return system().time.formatDate(system().time.now()); }

  int glasses = 0;
};

const AppRegistration registration({"water", "Water", icons::activity, 200, [] { return std::make_unique<WaterApp>(); }});

}  // namespace

}  // namespace cyborg
