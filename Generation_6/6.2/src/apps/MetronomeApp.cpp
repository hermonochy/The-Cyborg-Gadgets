#include <algorithm>

#include "../AppKit.h"

namespace cyborg {

namespace {

constexpr const char* storeName = "metronome";
constexpr uint32_t flashMs = 110;

class MetronomePage : public Page {
 public:
  std::string title() const override { return "Metronome"; }

  void build() override {
    addAction(icons::tuner, [this] { system().apps.openOnTop("tuner"); });
    lv_obj_t* column = ui::column(content(), 12);
    lv_obj_set_style_pad_hor(column, layout::margin, 0);
    lv_obj_set_flex_align(column, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);

    lights = ui::row(column, 8);
    lv_obj_set_flex_align(lights, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_height(lights, 40);

    lv_obj_t* tempoRow = ui::row(column, 4);
    const auto nudge = [this](lv_obj_t* button, int amount) {
      const auto apply = [this, amount](lv_event_t*) { setTempo(service().settings().beatsPerMinute + amount); };
      ui::on(button, LV_EVENT_SHORT_CLICKED, apply);
      ui::on(button, LV_EVENT_LONG_PRESSED_REPEAT, [this, amount](lv_event_t*) { setTempo(service().settings().beatsPerMinute + amount * 2); });
    };
    nudge(ui::iconButton(tempoRow, icons::minus, ui::ButtonLook::Secondary, nullptr, 72), -1);
    lv_obj_t* display = ui::column(tempoRow, 0);
    ui::grow(display);
    lv_obj_set_flex_align(display, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    tempo = ui::label(display, "", fonts::numberLarge);
    ui::label(display, "beats per minute", fonts::caption, colors::muted);
    ui::onClick(display, [this] {
      ui::dialogs::enterNumber("Tempo", {static_cast<double>(service().settings().beatsPerMinute), slowestTempo, fastestTempo, 0, ""},
                               [this](double value) { setTempo(static_cast<int>(value)); });
    });
    nudge(ui::iconButton(tempoRow, icons::plus, ui::ButtonLook::Secondary, nullptr, 72), 1);

    slider = ui::slider(column, slowestTempo, fastestTempo, service().settings().beatsPerMinute);
    lv_obj_set_width(slider, 320);
    lv_obj_set_style_margin_ver(slider, 12, 0);
    ui::on(slider, LV_EVENT_VALUE_CHANGED, [this](lv_event_t*) { setTempo(static_cast<int>(lv_slider_get_value(slider))); });

    lv_obj_t* controls = ui::row(column, 10);
    ui::grow(ui::button(controls, "Tap", ui::ButtonLook::Secondary, [this] {
      if (const int beats = taps.tap(lv_tick_get())) setTempo(beats);
    }));
    toggle = ui::iconButton(controls, icons::play, ui::ButtonLook::Primary, [this] {
      service().isRunning() ? service().stop() : service().start();
      update();
    }, 84);
    bar = ui::button(controls, "", ui::ButtonLook::Secondary, [this] {
      std::vector<std::string> names;
      for (int beats = 1; beats <= longestBar; ++beats) names.push_back(std::to_string(beats) + (beats == 1 ? " beat" : " beats"));
      ui::dialogs::pick("Beats per bar", names, service().settings().beatsPerBar - 1, [this](int index) {
        MetronomeSettings changed = service().settings();
        changed.beatsPerBar = index + 1;
        apply(changed);
      });
    });
    ui::grow(bar);
    ui::toggleRow(column, icons::bell, "Accent first beat", service().settings().accentFirstBeat, [this](bool accent) {
      MetronomeSettings changed = service().settings();
      changed.accentFirstBeat = accent;
      apply(changed);
    });
    every(20, [this] {
      if (litBeat >= 0 && lv_tick_elaps(litSinceMs) > flashMs) light(-1);
    });
    update();
  }

  void onShow() override { update(); }

  void onEvent(const Event& event) override {
    if (event.type != EventType::MetronomeBeat || !service().isRunning()) return;
    light(event.value);
    litSinceMs = lv_tick_get();
  }

 private:
  MetronomeService& service() { return system().metronome; }

  void setTempo(int beatsPerMinute) {
    MetronomeSettings changed = service().settings();
    changed.beatsPerMinute = std::clamp(beatsPerMinute, slowestTempo, fastestTempo);
    apply(changed);
  }

  void apply(const MetronomeSettings& changed) {
    service().configure(changed);
    update();
  }

  void light(int beat) {
    litBeat = beat;
    for (uint32_t index = 0; index < lv_obj_get_child_count(lights); ++index) {
      lv_obj_t* dot = lv_obj_get_child(lights, static_cast<int32_t>(index));
      const bool isLit = static_cast<int>(index) == beat;
      const bool isAccent = index == 0 && service().settings().accentFirstBeat;
      lv_obj_set_style_bg_color(dot, isLit ? isAccent ? color(colors::warning) : Theme::instance().accent() : color(colors::raised), 0);
      lv_obj_set_style_transform_scale(dot, isLit ? 330 : 256, 0);
    }
  }

  void update() {
    const MetronomeSettings& now = service().settings();
    ui::setText(tempo, std::to_string(now.beatsPerMinute));
    if (!lv_slider_is_dragged(slider)) lv_slider_set_value(slider, now.beatsPerMinute, LV_ANIM_OFF);
    ui::setButtonText(toggle, "", service().isRunning() ? icons::stop : icons::play);
    ui::setButtonText(bar, std::to_string(now.beatsPerBar) + (now.beatsPerBar == 1 ? " beat" : " beats"));
    if (static_cast<int>(lv_obj_get_child_count(lights)) == now.beatsPerBar) return;
    lv_obj_clean(lights);
    const int size = now.beatsPerBar > 8 ? 18 : 24;
    for (int beat = 0; beat < now.beatsPerBar; ++beat) {
      lv_obj_t* dot = ui::box(lights);
      lv_obj_set_size(dot, size, size);
      lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
      lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
      lv_obj_set_style_transform_pivot_x(dot, size / 2, 0);
      lv_obj_set_style_transform_pivot_y(dot, size / 2, 0);
    }
    light(-1);
  }

  TapTempo taps;
  lv_obj_t *lights = nullptr, *tempo = nullptr, *slider = nullptr, *toggle = nullptr, *bar = nullptr;
  int litBeat = -1;
  uint32_t litSinceMs = 0;
};

class MetronomeApp : public App {
 public:
  void onOpen(const LaunchArguments&) override {
    // Coming back to a metronome that is still ticking must not change it.
    JsonDocument document(LargeJsonAllocator::instance());
    if (!system().metronome.isRunning() && system().store.load(storeName, document)) {
      MetronomeSettings saved;
      saved.beatsPerMinute = std::clamp(document["tempo"] | saved.beatsPerMinute, slowestTempo, fastestTempo);
      saved.beatsPerBar = std::clamp(document["beats"] | saved.beatsPerBar, 1, longestBar);
      saved.accentFirstBeat = document["accent"] | true;
      system().metronome.configure(saved);
    }
    show<MetronomePage>();
  }

  void onSuspend() override {
    const MetronomeSettings& now = system().metronome.settings();
    JsonDocument document(LargeJsonAllocator::instance());
    document["tempo"] = now.beatsPerMinute;
    document["beats"] = now.beatsPerBar;
    document["accent"] = now.accentFirstBeat;
    system().store.save(storeName, document);
  }
};

const AppRegistration registration({"metronome", "Metronome", icons::metronome, 50, [] { return std::make_unique<MetronomeApp>(); }});

}  // namespace

}  // namespace cyborg
