#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "../../media/AudioDecoder.h"
#include "LibraryPage.h"

namespace cyborg {

namespace {

constexpr int barCount = 24;

class NowPlayingPage : public Page {
 public:
  std::string title() const override { return "Music"; }

  void build() override {
    addAction(icons::more, [this] {
      ui::dialogs::choose("Music", {{icons::stop, "Stop", [this] {
                                       system().media.stop();
                                       back();
                                     }},
                                    {icons::folder, "Show in Files", [this] {
                                       LaunchArguments arguments;
                                       arguments.path = paths::parent(system().media.path());
                                       system().apps.openOnTop("files", arguments);
                                     }}});
    });
    lv_obj_t* column = ui::column(content(), 6);
    lv_obj_set_width(column, layout::width - 2 * 24);
    lv_obj_align(column, LV_ALIGN_TOP_MID, 0, 0);

    bars = ui::box(column);
    lv_obj_set_size(bars, LV_PCT(100), 62);
    ui::on(bars, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { drawBars(event); });
    name = centred(column, fonts::title, colors::text);
    artist = centred(column, fonts::caption, colors::muted);

    seekBar = ui::slider(column, 0, 1000, 0);
    lv_obj_set_width(seekBar, 340);
    lv_obj_set_style_margin_ver(seekBar, 14, 0);
    lv_obj_set_style_margin_hor(seekBar, 11, 0);
    ui::on(seekBar, LV_EVENT_RELEASED, [this](lv_event_t*) {
      system().media.seek(static_cast<uint32_t>(static_cast<uint64_t>(lv_slider_get_value(seekBar)) * player().track().durationMs / 1000));
    });
    lv_obj_t* times = ui::row(column);
    position = ui::label(times, "", fonts::caption, colors::muted);
    number = ui::label(times, "", fonts::caption, colors::faint);
    duration = ui::label(times, "", fonts::caption, colors::muted);

    lv_obj_t* controls = ui::row(column);
    repeat = ui::iconButton(controls, icons::repeatOff, ui::ButtonLook::Quiet, [this] {
      const RepeatMode next = player().repeat() == RepeatMode::Off ? RepeatMode::All : player().repeat() == RepeatMode::All ? RepeatMode::One : RepeatMode::Off;
      player().setRepeat(next);
      system().shell.toast(next == RepeatMode::Off ? "Plays the folder once" : next == RepeatMode::All ? "Repeats the folder" : "Repeats this track");
      update();
    });
    ui::iconButton(controls, icons::previous, ui::ButtonLook::Secondary, [this] { player().previous(); }, 66);
    toggle = ui::iconButton(controls, icons::play, ui::ButtonLook::Primary, [this] { player().togglePause(); }, 82);
    ui::iconButton(controls, icons::next, ui::ButtonLook::Secondary, [this] { player().next(); }, 66);
    mute = ui::iconButton(controls, icons::volume, ui::ButtonLook::Quiet, [this] { showVolume(); });
    every(100, [this] { updatePosition(); });
    update();
  }

  void onShow() override { update(); }
  void onEvent(const Event& event) override {
    if (event.type == EventType::MediaChanged || event.type == EventType::SettingsChanged) update();
  }

 private:
  MediaPlayer& player() { return system().media; }

  static lv_obj_t* centred(lv_obj_t* parent, const lv_font_t* font, uint32_t textColor) {
    lv_obj_t* text = ui::label(parent, "", font, textColor);
    lv_obj_set_width(text, LV_PCT(100));
    lv_label_set_long_mode(text, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(text, lv_font_get_line_height(font));
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    return text;
  }

  void showVolume() {
    const bool isMuted = system().audio.isMediaMuted();
    ui::dialogs::choose("Volume " + std::to_string(system().settings.get().mediaVolume) + "%",
                        {{icons::plus, "Louder", [this] { changeVolume(10); }},
                         {icons::minus, "Quieter", [this] { changeVolume(-10); }},
                         {isMuted ? icons::volume : icons::volumeOff, isMuted ? "Sound on" : "Mute", [this, isMuted] {
                            system().audio.setMediaMuted(!isMuted);
                            update();
                          }}});
  }

  void changeVolume(int amount) {
    system().audio.setMediaMuted(false);
    system().settings.change([amount](SystemSettings& s) { s.mediaVolume = static_cast<uint8_t>(std::clamp(s.mediaVolume + amount, 0, 100)); });
    showVolume();
  }

  void update() {
    const AudioInfo& track = player().track();
    const PlaybackState state = player().state();
    ui::setText(name, !track.title.empty() ? track.title : player().path().empty() ? "Nothing playing" : paths::stem(player().path()));
    std::string detail = track.artist;
    if (track.sampleRate > 0) {
      detail += (detail.empty() ? "" : ", ") + std::to_string(track.sampleRate / 1000) + "." + std::to_string(track.sampleRate % 1000 / 100) + " kHz";
    }
    ui::setText(artist, !player().problem().empty() ? player().problem() : detail);
    ui::setColor(artist, player().problem().empty() ? colors::muted : colors::danger);
    ui::setButtonText(toggle, "", state == PlaybackState::Playing || state == PlaybackState::Loading ? icons::pause : icons::play);
    ui::setButtonText(mute, "", system().audio.isMediaMuted() ? icons::volumeOff : icons::volume);
    const RepeatMode mode = player().repeat();
    ui::setButtonText(repeat, "", mode == RepeatMode::Off ? icons::repeatOff : mode == RepeatMode::All ? icons::repeat : icons::repeatOnce);
    ui::setText(number, player().trackCount() > 0 ? std::to_string(player().trackNumber()) + " of " + std::to_string(player().trackCount()) : "");
    ui::setText(duration, formatDuration(track.durationMs));
    updatePosition();
  }

  void updatePosition() {
    const uint32_t length = player().track().durationMs, now = player().positionMs();
    const bool isDragged = lv_slider_is_dragged(seekBar);
    if (!isDragged) lv_slider_set_value(seekBar, length > 0 ? static_cast<int32_t>(static_cast<uint64_t>(now) * 1000 / length) : 0, LV_ANIM_OFF);
    const uint64_t shown = isDragged ? static_cast<uint64_t>(lv_slider_get_value(seekBar)) * length / 1000 : now;
    ui::setText(position, formatDuration(static_cast<int64_t>(shown)));
    if (player().state() == PlaybackState::Playing) lv_obj_invalidate(bars);
  }

  // An ornament that moves while music plays; it does not follow the sound.
  void drawBars(lv_event_t* event) const {
    lv_area_t area;
    lv_obj_get_coords(bars, &area);
    lv_draw_rect_dsc_t shape;
    lv_draw_rect_dsc_init(&shape);
    shape.radius = 3;
    shape.bg_color = Theme::instance().accent();
    const bool isPlaying = System::instance().media.state() == PlaybackState::Playing;
    const int middle = (area.y1 + area.y2) / 2, pitch = lv_area_get_width(&area) / barCount;
    for (int index = 0; index < barCount; ++index) {
      const float time = static_cast<float>(lv_tick_get()) / 1000.0f;
      const float wave = isPlaying ? 0.55f + 0.45f * std::sin(time * (3.1f + static_cast<float>(index % 5)) + static_cast<float>(index) * 1.7f) : 0.1f;
      const float envelope = std::sin((static_cast<float>(index) + 0.5f) * 3.1416f / barCount);
      const int reach = std::max(2, static_cast<int>(wave * envelope * 28));
      const int x = area.x1 + index * pitch + pitch / 2;
      const lv_area_t bar = {x - 3, middle - reach, x + 3, middle + reach};
      lv_draw_rect(lv_event_get_layer(event), &shape, &bar);
    }
  }

  lv_obj_t *bars = nullptr, *name = nullptr, *artist = nullptr, *seekBar = nullptr, *position = nullptr, *number = nullptr, *duration = nullptr;
  lv_obj_t *repeat = nullptr, *toggle = nullptr, *mute = nullptr;
};

class MusicApp : public App {
 public:
  void onOpen(const LaunchArguments& arguments) override {
    if (!arguments.path.empty()) {
      system().media.play(arguments.path);
      show<NowPlayingPage>();
      return;
    }
    show<LibraryPage>("Music", FileKind::Audio, supportedAudioExtensions, [this](const std::string& path) {
      system().media.play(path);
      show<NowPlayingPage>();
    });
    if (system().media.state() != PlaybackState::Stopped) show<NowPlayingPage>();
  }
};

const AppRegistration registration({"music", "Music", icons::music, 130, [] { return std::make_unique<MusicApp>(); }, {{"mp3", FileKind::Audio}, {"wav", FileKind::Audio}}});

}  // namespace

}  // namespace cyborg
