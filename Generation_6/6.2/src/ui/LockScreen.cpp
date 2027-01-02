#include "LockScreen.h"

#include <algorithm>

#include "../core/System.h"
#include "Widgets.h"

namespace cyborg {

namespace {

constexpr uint32_t backToFaceMs = 30000;
constexpr uint32_t holdToEraseMs = 3000;

}  // namespace

LockScreen::LockScreen(System& owner) : system(owner) {
  root = ui::box(lv_layer_sys());
  lv_obj_set_size(root, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(root, color(colors::background), 0);
  lv_obj_set_style_bg_opa(root, LV_OPA_COVER, 0);
  lv_obj_add_flag(root, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_move_to_index(root, 0);  // Below alarms and the sign that the microphone is on.
  showFace();
}

LockScreen::~LockScreen() {
  lv_obj_add_flag(root, LV_OBJ_FLAG_HIDDEN);
  lv_obj_delete_async(root);  // The last key pressed belongs to it.
}

void LockScreen::clean() {
  if (view) {
    lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(view);
  }
  face.reset();
  pad.reset();
  news = countdown = nullptr;
  view = ui::box(root);
  lv_obj_set_size(view, LV_PCT(100), LV_PCT(100));
  openedAtMs = uptimeMs();
}

void LockScreen::showFace() {
  if (face) return;
  clean();
  face = watchFaces[std::min<int>(system.settings.get().watchFace, watchFaceCount - 1)].create();
  face->build(view, system);
  face->update(system);
  lv_obj_t* cover = ui::box(view);
  lv_obj_set_size(cover, LV_PCT(100), LV_PCT(100));
  lv_obj_add_flag(cover, LV_OBJ_FLAG_CLICKABLE);
  ui::onClick(cover, [this] { askPin(); });
  news = ui::label(view, "", fonts::caption, colors::muted);
  lv_obj_set_style_max_width(news, 320, 0);
  lv_obj_set_style_max_height(news, 24, 0);
  lv_label_set_long_mode(news, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_align(news, LV_ALIGN_TOP_MID, 0, 12);
  refreshNews();
}

void LockScreen::refreshNews() {
  if (!news) return;
  const auto& waiting = system.notifications.all();
  std::string text = icons::lock;
  if (!waiting.empty()) {
    text += "   " + std::string(icons::bell) + " ";
    text += system.settings.get().showsMessagesWhenLocked ? waiting.front().title : std::to_string(waiting.size());
  }
  ui::setText(news, text);
}

void LockScreen::askPin() {
  if (system.lock.secondsToWait() > 0) return makeWait();
  clean();
  pad = std::make_unique<ui::PinPad>(view, "Enter the PIN", [this](const std::string& pin) {
    if (system.lock.isChecking()) return;
    pad->setMessage("Checking...");
    pad->setEnabled(false);
    // Unlocking ends this object, before the answer arrives.
    system.lock.tryPin(pin, [&system = system](bool isRight) {
      if (!isRight) system.shell.refusePin();
    });
  });
}

void LockScreen::refuse() {
  if (!pad) return;
  pad->clear();
  pad->setEnabled(true);
  pad->setMessage("Wrong PIN", true);
  if (system.lock.secondsToWait() > 0) makeWait();
}

void LockScreen::makeWait() {
  clean();
  lv_obj_t* column = ui::column(view, 18);
  lv_obj_set_size(column, LV_PCT(100), LV_PCT(100));
  lv_obj_set_flex_align(column, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  ui::accentLabel(column, icons::shieldLock, fonts::iconLarge);
  ui::label(column, "Too many wrong PINs");
  countdown = ui::label(column, "", fonts::body, colors::muted);
  ui::button(column, "Forgot it?", ui::ButtonLook::Secondary, [this] { offerErasing(); });
  update();
}

void LockScreen::offerErasing() {
  clean();
  lv_obj_t* list = ui::scrollColumn(view, 14);
  lv_obj_set_style_pad_top(list, 40, 0);
  ui::paragraph(list, "Nobody can tell you the PIN. The watch can be used again after erasing it: settings, the mail account, saved networks, alarms, events, application data and the files in internal "
                      "storage. The SD card is not touched.",
                fonts::body, colors::text);
  lv_obj_t* erase = ui::button(list, "Hold to erase", ui::ButtonLook::Danger, nullptr, icons::trash);
  lv_obj_set_width(erase, LV_PCT(100));
  const auto pressedAtMs = std::make_shared<uint32_t>(0);
  ui::on(erase, LV_EVENT_PRESSED, [pressedAtMs](lv_event_t*) { *pressedAtMs = uptimeMs(); });
  ui::on(erase, LV_EVENT_PRESSING, [this, pressedAtMs, erase](lv_event_t*) {
    if (*pressedAtMs == 0 || uptimeMs() - *pressedAtMs < holdToEraseMs) return;
    *pressedAtMs = 0;
    ui::setButtonText(erase, "Erasing...", icons::trash);
    system.factoryReset(false);
  });
  lv_obj_set_width(ui::button(list, "Back", ui::ButtonLook::Secondary, [this] { askPin(); }), LV_PCT(100));
}

void LockScreen::update() {
  if (face) return face->update(system);
  if (countdown) {
    const uint32_t left = system.lock.secondsToWait();
    if (left == 0) return askPin();
    ui::setText(countdown, "Next try in " + (left > 90 ? std::to_string((left + 59) / 60) + " minutes" : std::to_string(left) + " s"));
    return;
  }
  if (uptimeMs() - openedAtMs > backToFaceMs && lv_display_get_inactive_time(nullptr) > backToFaceMs && !system.lock.isChecking()) showFace();
}

}  // namespace cyborg
