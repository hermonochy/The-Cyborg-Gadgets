#include "../AppKit.h"

namespace cyborg {

namespace {

struct TorchLight {
  const char* name;
  uint32_t color;
  bool blinks;
};
constexpr TorchLight lights[] = {{"White", 0xFFFFFF, false}, {"Red, spares eyes in the dark", 0xFF0000, false}, {"Blinking", 0xFFFFFF, true}};
constexpr int lightCount = 3;
constexpr uint32_t blinkMs = 500;  // One flash a second: well below what can trigger seizures.

// The whole screen as a lamp, as bright as it goes. A tap changes the light.
class TorchPage : public Page {
 public:
  std::string title() const override { return "Torch"; }
  bool isFullscreen() const override { return true; }

  void build() override {
    lamp = ui::box(content());
    lv_obj_set_size(lamp, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_opa(lamp, LV_OPA_COVER, 0);
    lv_obj_add_flag(lamp, LV_OBJ_FLAG_CLICKABLE);
    ui::onClick(lamp, [this] {
      chosen = (chosen + 1) % lightCount;
      isLit = true;
      apply();
    });
    hint = ui::label(content(), "", fonts::body, 0x000000);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -40);
    ui::floatingBackButton(content(), [this] { back(); });
    every(blinkMs, [this] {
      if (!lights[chosen].blinks) return;
      isLit = !isLit;
      apply();
    });
    apply();
  }

  void onShow() override {
    awake = system().power.keepAwake(AwakeLock::Screen);
    system().display.setBrightness(100);
  }
  void onHide() override {
    awake.release();
    system().display.setBrightness(system().settings.get().brightness);
  }

 private:
  void apply() {
    lv_obj_set_style_bg_color(lamp, color(isLit ? lights[chosen].color : 0x000000), 0);
    ui::setText(hint, lights[chosen].blinks ? "" : lights[chosen].name);
  }

  PowerService::KeepAwake awake;
  lv_obj_t *lamp = nullptr, *hint = nullptr;
  int chosen = 0;
  bool isLit = true;
};

class TorchApp : public App {
 public:
  void onOpen(const LaunchArguments&) override { show<TorchPage>(); }
};

const AppRegistration registration({"torch", "Torch", icons::torch, 175, [] { return std::make_unique<TorchApp>(); }});

}  // namespace

}  // namespace cyborg
