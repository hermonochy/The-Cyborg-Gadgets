#include <algorithm>
#include <utility>

#include "../../AppKit.h"
#include "LibraryPage.h"

namespace cyborg {

namespace {

constexpr uint32_t controlsMs = 3500;
constexpr uint32_t skipMs = 10000;
constexpr const char* videoExtensions[] = {"avi", nullptr};

class VideoPage : public Page {
 public:
  explicit VideoPage(std::string filePath) : path(std::move(filePath)) {}
  ~VideoPage() override {
    if (picture) lv_obj_delete(picture);  // It points into the player's buffers.
    lv_image_cache_drop(&source);
    system().video.close();
  }

  std::string title() const override { return paths::stem(path); }
  bool isFullscreen() const override { return true; }

  void build() override {
    lv_obj_t* stage = ui::box(content());
    lv_obj_set_size(stage, layout::width, layout::height);
    ui::onClick(stage, [this] { setControlsVisible(lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN)); });
    picture = lv_image_create(stage);
    lv_obj_center(picture);
    lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);

    controls = ui::box(content());
    lv_obj_set_size(controls, layout::width, layout::height);
    lv_obj_t* top = ui::row(controls, 8);
    lv_obj_set_width(top, 310);
    lv_obj_align(top, LV_ALIGN_TOP_MID, 0, 14);
    tool(top, icons::chevronLeft, [this] { back(); });
    lv_obj_t* name = ui::label(top, title(), fonts::caption);
    ui::grow(name);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(name, lv_font_get_line_height(fonts::caption));
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    tool(top, icons::more, [this] { showMenu(); });

    lv_obj_t* bottom = ui::column(controls, 8);
    lv_obj_set_width(bottom, 334);
    lv_obj_set_style_bg_color(bottom, color(colors::background), 0);
    lv_obj_set_style_bg_opa(bottom, LV_OPA_50, 0);
    lv_obj_set_style_radius(bottom, 40, 0);
    lv_obj_set_style_pad_hor(bottom, 10, 0);
    lv_obj_set_style_pad_top(bottom, 8, 0);
    lv_obj_align(bottom, LV_ALIGN_BOTTOM_MID, 0, -14);
    lv_obj_t* times = ui::row(bottom);
    position = ui::label(times, "", fonts::caption);
    duration = ui::label(times, "", fonts::caption, colors::muted);
    seekBar = ui::slider(bottom, 0, 1000, 0);
    lv_obj_set_width(seekBar, 280);
    lv_obj_set_style_margin_hor(seekBar, 17, 0);
    lv_obj_set_style_margin_bottom(seekBar, 10, 0);
    ui::on(seekBar, LV_EVENT_PRESSING, [this](lv_event_t*) { shownAtMs = lv_tick_get(); });
    ui::on(seekBar, LV_EVENT_RELEASED, [this](lv_event_t*) {
      player().seek(static_cast<uint32_t>(static_cast<uint64_t>(lv_slider_get_value(seekBar)) * player().durationMs() / 1000));
    });
    lv_obj_t* buttons = ui::row(bottom, 4);
    mute = tool(buttons, icons::volume, [this] {
      system().audio.setMediaMuted(!system().audio.isMediaMuted());
      update();
    });
    tool(buttons, icons::rewind, [this] { skip(-static_cast<int64_t>(skipMs)); });
    toggle = ui::iconButton(buttons, icons::pause, ui::ButtonLook::Primary, [this] {
      player().state() == VideoState::Playing ? player().pause() : player().resume();
    }, 76);
    tool(buttons, icons::forward, [this] { skip(skipMs); });
    tool(buttons, icons::expand, [this] {
      isTurned = !isTurned;
      open(player().positionMs());
    });
    every(200, [this] { tick(); });
    open(0);
  }

  void onHide() override {
    player().pause();
    awake.release();
  }

  void onEvent(const Event& event) override {
    if (event.type != EventType::VideoChanged) return;
    if (resumeAtMs > 0 && player().state() == VideoState::Playing) player().seek(std::exchange(resumeAtMs, 0));
    update();
  }

 private:
  VideoPlayer& player() { return system().video; }

  static lv_obj_t* tool(lv_obj_t* parent, const char* icon, ui::Action action) {
    lv_obj_t* button = ui::iconButton(parent, icon, ui::ButtonLook::Secondary, std::move(action), 54);
    lv_obj_set_style_bg_opa(button, LV_OPA_80, 0);
    return button;
  }

  // Turned by a quarter, wide pictures fill the length of the screen.
  void open(uint32_t startMs) {
    lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);
    lv_image_cache_drop(&source);
    resumeAtMs = startMs;
    if (status) lv_obj_delete(status);
    status = ui::busySpinner(content());
    lv_obj_center(status);
    player().open(path, layout::width, layout::height, isTurned, whileAlive([this] { showFrame(); }));
    shownAtMs = lv_tick_get();
  }

  void showFrame() {
    const VideoFrame frame = player().currentFrame();
    if (!frame.pixels) return;
    lv_image_cache_drop(&source);
    source.header.magic = LV_IMAGE_HEADER_MAGIC;
    source.header.cf = LV_COLOR_FORMAT_RGB565;
    source.header.w = static_cast<uint16_t>(frame.width);
    source.header.h = static_cast<uint16_t>(frame.height);
    source.header.stride = static_cast<uint16_t>(frame.width * 2);
    source.data_size = static_cast<uint32_t>(frame.width) * frame.height * 2;
    source.data = reinterpret_cast<const uint8_t*>(frame.pixels);
    if (lv_image_get_src(picture) != &source || lv_obj_get_width(picture) != frame.width) lv_image_set_src(picture, &source);
    lv_obj_remove_flag(picture, LV_OBJ_FLAG_HIDDEN);
    lv_obj_invalidate(picture);
  }

  void skip(int64_t amountMs) {
    if (!player().canSeek()) return system().shell.toast("This file has no index, so it can only play through");
    const int64_t target = std::clamp<int64_t>(player().positionMs() + amountMs, 0, player().durationMs());
    player().seek(static_cast<uint32_t>(target));
    shownAtMs = lv_tick_get();
  }

  void setControlsVisible(bool visible) {
    lv_obj_set_flag(controls, LV_OBJ_FLAG_HIDDEN, !visible);
    shownAtMs = lv_tick_get();
  }

  void showMenu() {
    const std::string volume = "Volume " + std::to_string(system().settings.get().mediaVolume) + "%";
    ui::dialogs::choose(title(), {{icons::plus, volume + ", louder", [this] { changeVolume(10); }},
                                  {icons::minus, volume + ", quieter", [this] { changeVolume(-10); }},
                                  {icons::stop, "Stop", [this] { back(); }},
                                  {icons::info, "Playback details", [this] { showDetails(); }}});
  }

  void changeVolume(int amount) {
    system().settings.change([amount](SystemSettings& s) { s.mediaVolume = static_cast<uint8_t>(std::clamp(s.mediaVolume + amount, 0, 100)); });
    showMenu();
  }

  void showDetails() {
    const AviInfo info = player().info();
    const VideoStatistics played = player().statistics();
    char text[200];
    snprintf(text, sizeof(text), "%d × %d, %.1f pictures per second\n%s\nShown %u, skipped %u\n%u ms to decode one", info.width, info.height,
             info.microsecondsPerFrame > 0 ? 1e6 / info.microsecondsPerFrame : 0.0, info.hasAudio ? "With sound" : "No sound", static_cast<unsigned>(played.shown),
             static_cast<unsigned>(played.dropped), static_cast<unsigned>(played.averageDecodeMs));
    ui::dialogs::message(title(), text);
  }

  void tick() {
    updatePosition();
    const bool isPlaying = player().state() == VideoState::Playing;
    if (isPlaying && !lv_obj_has_flag(controls, LV_OBJ_FLAG_HIDDEN) && lv_tick_elaps(shownAtMs) > controlsMs && !ui::dialogs::isOpen()) {
      lv_obj_add_flag(controls, LV_OBJ_FLAG_HIDDEN);
    }
  }

  void updatePosition() {
    const uint32_t length = player().durationMs(), now = player().positionMs();
    if (!lv_slider_is_dragged(seekBar)) lv_slider_set_value(seekBar, length > 0 ? static_cast<int32_t>(static_cast<uint64_t>(now) * 1000 / length) : 0, LV_ANIM_OFF);
    ui::setText(position, formatDuration(now));
    ui::setText(duration, formatDuration(length));
  }

  void update() {
    const VideoState state = player().state();
    const bool isPlaying = state == VideoState::Playing;
    if (isPlaying) {
      awake = system().power.keepAwake(AwakeLock::Screen);
    } else {
      awake.release();
    }
    if (status && state != VideoState::Opening) {
      lv_obj_delete(status);
      status = nullptr;
    }
    if (state == VideoState::Failed) {
      lv_obj_add_flag(picture, LV_OBJ_FLAG_HIDDEN);
      status = ui::emptyState(content(), icons::movie, "Cannot play this video", player().problem());
      lv_obj_center(status);
      lv_obj_move_to_index(status, 0);
    }
    if (!isPlaying) setControlsVisible(true);
    ui::setButtonText(toggle, "", isPlaying ? icons::pause : state == VideoState::Ended ? icons::restart : icons::play);
    ui::setButtonText(mute, "", system().audio.isMediaMuted() ? icons::volumeOff : icons::volume);
    updatePosition();
  }

  std::string path;
  bool isTurned = false;
  uint32_t resumeAtMs = 0;
  uint32_t shownAtMs = 0;
  lv_image_dsc_t source{};
  PowerService::KeepAwake awake;
  lv_obj_t *picture = nullptr, *controls = nullptr, *status = nullptr, *position = nullptr, *duration = nullptr, *seekBar = nullptr;
  lv_obj_t *toggle = nullptr, *mute = nullptr;
};

class VideoApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!arguments.path.empty()) {
      show<VideoPage>(arguments.path);
      return;
    }
    show<LibraryPage>("Videos", FileKind::Video, videoExtensions, [this](const std::string& path) { show<VideoPage>(path); });
  }
};

const AppRegistration registration({"video", "Videos", icons::movie, 140, [] { return std::make_unique<VideoApp>(); }, {{"avi", FileKind::Video}}});

}  // namespace

}  // namespace cyborg
