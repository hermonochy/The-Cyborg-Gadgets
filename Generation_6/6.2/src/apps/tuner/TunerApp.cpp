#include <algorithm>
#include <cmath>

#include "../../AppKit.h"
#include "TunerSession.h"

namespace cyborg {

namespace {

constexpr double lowestReference = 400, highestReference = 480;

std::string withDecimals(double value, int decimals) {
  char text[24];
  std::snprintf(text, sizeof(text), "%.*f", decimals, value);
  return text;
}

std::string centsText(double cents) {
  const int rounded = static_cast<int>(std::lround(cents));
  return (rounded > 0 ? "+" : rounded < 0 ? "−" : "") + std::to_string(std::abs(rounded));
}

// ---- Dial ----

// A quarter tone to each side on an arc, with the zone that counts as in tune.
class Dial {
 public:
  static constexpr int needleEnd = 92;  // Where the needle stops at 0 cents, from the top.

  explicit Dial(lv_obj_t* parent) : object(ui::box(parent)) {
    ui::on(object, LV_EVENT_DRAW_MAIN, [this](lv_event_t* event) { draw(event); });
  }
  void setRadius(int wanted) {
    radius = wanted;
    lv_obj_set_size(object, radius * 9 / 5, radius * 4 / 5);
  }
  void set(double wanted, bool isActive, int toleranceCents) {
    target = std::clamp(wanted, -50.0, 50.0);
    if (!active && isActive) shown = target;
    if (active != isActive || tolerance != toleranceCents) lv_obj_invalidate(object);
    active = isActive;
    tolerance = toleranceCents;
  }
  // The needle glides, so that it can be followed although results only come twenty times a second.
  void glide() {
    const double before = shown;
    shown += (target - shown) * 0.3;
    if (active && std::fabs(shown - before) > 0.02) lv_obj_invalidate(object);
  }
  lv_obj_t* root() const { return object; }

 private:
  static constexpr double spread = 1.05;  // Radians from the middle to 50 cents.

  lv_point_precise_t place(const lv_area_t& area, double cents, double distance) const {
    const double angle = cents / 50 * spread;
    return {static_cast<lv_value_precise_t>((area.x1 + area.x2) / 2 + std::sin(angle) * distance), static_cast<lv_value_precise_t>(area.y1 + radius + 8 - std::cos(angle) * distance)};
  }

  void draw(lv_event_t* event) const {
    lv_layer_t* layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(object, &area);
    const bool isInTune = active && std::fabs(target) <= tolerance;
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.round_start = line.round_end = true;
    for (int cents = -50; cents <= 50; cents += 5) {
      const bool isLong = cents % 25 == 0;
      line.color = color(std::abs(cents) <= tolerance ? colors::success : isLong ? colors::muted : colors::outline);
      line.width = isLong ? 5 : 3;
      line.p1 = place(area, cents, radius);
      line.p2 = place(area, cents, radius - (isLong ? 26 : 16));
      lv_draw_line(layer, &line);
    }
    if (!active) return;
    line.color = isInTune ? color(colors::success) : Theme::instance().accent();
    line.width = 7;
    line.p1 = place(area, shown, radius - 34);
    line.p2 = place(area, shown, radius + 8 - needleEnd);
    lv_draw_line(layer, &line);
  }

  lv_obj_t* object;
  double target = 0, shown = 0;
  int tolerance = 5, radius = 190;
  bool active = false;
};

// ---- Reference tones ----

class TonePage : public Page {
 public:
  explicit TonePage(TunerSession& shared) : session(shared) {}
  std::string title() const override { return "Reference tone"; }

  void build() override {
    list = ui::scrollColumn(content());
    lv_obj_t* noteRow = ui::row(list, 6);
    addStepper(noteRow, icons::minus, -1);
    lv_obj_t* display = ui::column(noteRow, 0);
    ui::grow(display);
    lv_obj_set_flex_align(display, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    name = ui::label(display, "", fonts::title);
    detail = ui::label(display, "", fonts::caption, colors::muted);
    addStepper(noteRow, icons::plus, 1);

    lv_obj_t* controls = ui::row(list, 8);
    ui::grow(ui::button(controls, "Octave −", ui::ButtonLook::Secondary, [this] { move(-12); }));
    toggle = ui::iconButton(controls, icons::play, ui::ButtonLook::Primary, [this] {
      session.isTonePlaying() ? session.stopTone() : session.playTone(frequency());
      update();
    }, 76);
    ui::grow(ui::button(controls, "Octave +", ui::ButtonLook::Secondary, [this] { move(12); }));

    const Instrument& instrument = session.instrument();
    if (!instrument.strings.empty()) {
      ui::sectionLabel(list, "Open strings");
      lv_obj_t* row = ui::row(list, 6);
      for (const int note : instrument.strings) {
        lv_obj_t* chip = ui::button(row, noteName(note), ui::ButtonLook::Secondary, [this, note] {
          session.options.toneNote = note;
          session.playTone(frequency());
          update();
        });
        lv_obj_set_style_pad_hor(chip, 2, 0);
        ui::grow(chip);
      }
    }
    ui::SliderOptions volume;
    volume.value = session.options.toneVolume;
    volume.suffix = "%";
    ui::sliderRow(list, icons::volume, "Volume", volume, [this](int value) {
      session.options.toneVolume = value;
      session.changeTone(frequency());
    });
    length = ui::listRow(list, icons::clock, "Length", "", [this] {
      static constexpr int seconds[] = {0, 2, 5, 10, 30, 60};
      std::vector<std::string> names;
      int chosen = 0;
      for (int index = 0; index < 6; ++index) {
        names.push_back(describe(seconds[index]));
        if (seconds[index] == session.options.toneSeconds) chosen = index;
      }
      ui::dialogs::pick("Length", names, chosen, [this](int index) {
        session.options.toneSeconds = seconds[index];
        update();
      });
    });
    reference = ui::listRow(list, icons::tune, "Pitch of A4", "", [this] {
      ui::dialogs::enterNumber("Pitch of A4", {session.options.referenceA, lowestReference, highestReference, 1, "Hz"}, [this](double value) {
        session.options.referenceA = value;
        session.changeTone(frequency());
        update();
      });
    });
    every(100, [this] {
      session.tick();
      update();
    });
    update();
  }
  void onHide() override {
    session.stopTone();
    session.save();
  }

 private:
  static std::string describe(int seconds) { return seconds == 0 ? "Until stopped" : std::to_string(seconds) + " seconds"; }

  double frequency() const {
    const Instrument& instrument = session.instrument();
    const auto string = std::find(instrument.strings.begin(), instrument.strings.end(), session.options.toneNote);
    if (string != instrument.strings.end()) return stringFrequency(instrument, static_cast<size_t>(string - instrument.strings.begin()), session.options.referenceA, session.options.usesPureFifths);
    return frequencyOf(session.options.toneNote, session.options.referenceA);
  }

  void addStepper(lv_obj_t* row, const char* icon, int step) {
    lv_obj_t* button = ui::iconButton(row, icon, ui::ButtonLook::Secondary, nullptr, 72);
    ui::on(button, LV_EVENT_SHORT_CLICKED, [this, step](lv_event_t*) { move(step); });
    ui::on(button, LV_EVENT_LONG_PRESSED_REPEAT, [this, step](lv_event_t*) { move(step); });
  }

  void move(int semitones) {
    const int wanted = session.options.toneNote + semitones;
    if (wanted < 24 || wanted > 103) return;
    session.options.toneNote = wanted;
    session.changeTone(frequency());
    update();
  }

  void update() {
    const TunerOptions& options = session.options;
    if (session.isTonePlaying() != isLit) {
      isLit = !isLit;
      awake = isLit ? system().power.keepAwake(AwakeLock::Screen) : PowerService::KeepAwake();
    }
    const int shift = options.showsWritten ? session.instrument().transposition : 0;
    ui::setText(name, noteName(options.toneNote + shift));
    ui::setText(detail, (shift ? "sounds " + noteName(options.toneNote) + ", " : "") + withDecimals(frequency(), 2) + " Hz");
    ui::setButtonText(toggle, "", session.isTonePlaying() ? icons::stop : icons::play);
    ui::setDetail(length, describe(options.toneSeconds));
    ui::setDetail(reference, withDecimals(options.referenceA, 1) + " Hz");
  }

  TunerSession& session;
  lv_obj_t *list = nullptr, *name = nullptr, *detail = nullptr, *toggle = nullptr;
  ui::ListRow length, reference;
  PowerService::KeepAwake awake;  // While a tone sounds.
  bool isLit = false;
};

// ---- Options ----

class TunerSettingsPage : public Page {
 public:
  explicit TunerSettingsPage(TunerSession& shared) : session(shared) {}
  std::string title() const override { return "Tuner settings"; }

  void build() override {
    lv_obj_t* list = ui::scrollColumn(content());
    TunerOptions& options = session.options;
    instrument = ui::listRow(list, icons::music, "Instrument", "", [this] {
      std::vector<std::string> names;
      for (const Instrument& known : instruments()) names.emplace_back(known.name);
      ui::dialogs::pick("Instrument", names, session.options.instrument, [this](int index) {
        session.options.instrument = index;
        update();
      });
    });
    reference = ui::listRow(list, icons::tune, "Pitch of A4", "", [this] {
      ui::dialogs::enterNumber("Pitch of A4", {session.options.referenceA, lowestReference, highestReference, 1, "Hz"}, [this](double value) {
        session.options.referenceA = value;
        update();
      });
    });
    ui::SliderOptions tolerance;
    tolerance.lowest = 1;
    tolerance.highest = 25;
    tolerance.value = options.toleranceCents;
    tolerance.suffix = " cents";
    ui::sliderRow(list, icons::target, "In tune within", tolerance, [this](int value) { session.options.toleranceCents = value; });
    ui::toggleRow(list, icons::swap, "Written notes", options.showsWritten, [this](bool isOn) { session.options.showsWritten = isOn; });
    ui::paragraph(list, "Clarinets and other transposing instruments call a note differently from how it sounds. With this switch on, the large letter is the note you finger; the sounding one stands below.", fonts::caption);
    ui::toggleRow(list, icons::equation, "Pure fifths", options.usesPureFifths, [this](bool isOn) { session.options.usesPureFifths = isOn; });
    ui::paragraph(list, "The open strings of violin, viola and cello are tuned to each other in exact fifths. A piano's fifths are two cents narrower; switch this off to match one.", fonts::caption);
    update();
  }
  void onHide() override { session.save(); }

 private:
  void update() {
    ui::setDetail(instrument, session.instrument().name);
    ui::setDetail(reference, withDecimals(session.options.referenceA, 1) + " Hz");
  }
  TunerSession& session;
  ui::ListRow instrument, reference;
};

// ---- Tuner ----

class TunerPage : public Page {
 public:
  explicit TunerPage(TunerSession& shared) : session(shared) {}
  std::string title() const override { return "Tuner"; }

  void build() override {
    addAction(icons::volume, [this] { app().show<TonePage>(session); });
    addAction(icons::metronome, [this] { system().apps.openOnTop("metronome"); });
    addAction(icons::settings, [this] { app().show<TunerSettingsPage>(session); });
    lv_obj_t* frame = ui::box(content());
    lv_obj_set_size(frame, LV_PCT(100), LV_PCT(100));
    lv_obj_t* left = ui::column(frame, 2);
    lv_obj_set_flex_align(left, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    dial = std::make_unique<Dial>(left);
    lv_obj_t* noteRow = ui::inlineRow(left, 2);
    lv_obj_set_flex_align(noteRow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    letter = ui::label(noteRow, "", fonts::clock);
    lv_obj_t* marks = ui::column(noteRow, 0);
    lv_obj_set_width(marks, 44);
    lv_obj_set_style_pad_bottom(marks, 14, 0);
    accidental = ui::label(marks, "", fonts::title);
    octave = ui::label(marks, "", fonts::title, colors::muted);
    lv_obj_set_style_margin_top(octave, 14, 0);
    verdict = ui::label(left, "", fonts::body);

    lv_obj_t* right = ui::column(frame, 8);
    lv_obj_set_style_pad_hor(right, layout::margin, 0);
    lv_obj_set_flex_align(right, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    numbers = ui::label(right, "", fonts::caption, colors::muted);
    lv_obj_set_style_text_align(numbers, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(numbers, LV_PCT(100));
    level = lv_bar_create(right);
    lv_obj_set_size(level, LV_PCT(60), 8);
    lv_bar_set_range(level, -70, -5);
    lv_obj_set_style_bg_color(level, color(colors::raised), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(level, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_add_style(level, Theme::instance().accentFill(), LV_PART_INDICATOR);
    strings = ui::row(right, 6);
    lv_obj_set_flex_flow(strings, LV_FLEX_FLOW_ROW_WRAP);
    instrument = ui::button(right, "", ui::ButtonLook::Quiet, [this] { app().show<TunerSettingsPage>(session); });
    lv_obj_set_style_text_align(instrument, LV_TEXT_ALIGN_CENTER, 0);
    ui::fit(frame, [this, left, right, noteRow] {
      const bool isWide = layout::isLandscape();
      const int radius = isWide ? 150 : 190, share = isWide ? radius * 9 / 5 : layout::width;
      dial->setRadius(radius);
      lv_obj_set_style_margin_top(noteRow, Dial::needleEnd - 8 - radius * 4 / 5, 0);
      lv_obj_set_width(left, share);
      lv_obj_set_pos(left, 0, isWide ? 0 : 4);
      lv_obj_set_width(right, isWide ? layout::width - share : layout::width);
      lv_obj_set_pos(right, isWide ? share : 0, isWide ? 16 : 230);
      nameInstrument();
    });
    every(33, [this] { dial->glide(); });
    every(200, [this] {
      session.tick();
      if (session.isTonePlaying()) ui::setText(verdict, "Paused while the tone sounds");
    });
  }

  void onShow() override {
    fillStrings();
    nameInstrument();
    show({});
    awake = system().power.keepAwake(AwakeLock::Screen);
    if (!session.listen([this](const PitchTracker::Reading& reading) { show(reading); })) ui::setText(verdict, "The microphones are in use");
  }
  void onHide() override {
    session.stopListening();
    awake.release();
  }

 private:
  void nameInstrument() {
    lv_obj_set_height(instrument, layout::isLandscape() ? 76 : layout::touchSize);
    const double reference = session.options.referenceA;
    ui::setButtonText(instrument, std::string(session.instrument().name) + (layout::isLandscape() ? "\n" : ", ") + "A4 = " + withDecimals(reference, reference == std::floor(reference) ? 0 : 1) + " Hz");
  }

  void fillStrings() {
    lv_obj_clean(strings);
    chips.clear();
    chosenString = -1;
    const Instrument& played = session.instrument();
    lv_obj_set_flag(strings, LV_OBJ_FLAG_HIDDEN, played.strings.empty());
    for (size_t index = 0; index < played.strings.size(); ++index) {
      lv_obj_t* chip = ui::button(strings, noteName(played.strings[index]), ui::ButtonLook::Secondary, [this, index] {
        // Holds on to one string, for when it is so far off that another one would be nearer.
        chosenString = chosenString == static_cast<int>(index) ? -1 : static_cast<int>(index);
        lightString(-1);
      });
      lv_obj_set_height(chip, 50);
      lv_obj_set_style_pad_hor(chip, 2, 0);
      lv_obj_set_style_min_width(chip, 46, 0);
      ui::grow(chip);
      chips.push_back(chip);
    }
  }

  void lightString(int nearest) {
    if (nearest == litString && chosenString == heldString) return;
    litString = nearest;
    heldString = chosenString;
    for (size_t index = 0; index < chips.size(); ++index) ui::setLook(chips[index], static_cast<int>(index) == (chosenString >= 0 ? chosenString : nearest) ? ui::ButtonLook::Primary : ui::ButtonLook::Secondary);
  }

  void show(const PitchTracker::Reading& reading) {
    const TunerOptions& options = session.options;
    lv_bar_set_value(level, static_cast<int32_t>(std::clamp(reading.level, -70.0f, -5.0f)), LV_ANIM_OFF);
    if (reading.frequency <= 0) {
      ui::setText(letter, "");
      ui::setText(accidental, "");
      ui::setText(octave, "");
      ui::setText(verdict, "Play a single note");
      ui::setColor(verdict, colors::muted);
      ui::setText(numbers, " \n ");
      dial->set(0, false, options.toleranceCents);
      return lightString(-1);
    }
    const Instrument& played = session.instrument();
    int note = nearestNote(reading.frequency, options.referenceA);
    double target = frequencyOf(note, options.referenceA);
    int string = chosenString;
    for (size_t index = 0; index < played.strings.size() && chosenString < 0; ++index) {
      if (std::fabs(centsBetween(reading.frequency, stringFrequency(played, index, options.referenceA, options.usesPureFifths))) < 60) string = static_cast<int>(index);
    }
    if (string >= 0) {
      note = played.strings[static_cast<size_t>(string)];
      target = stringFrequency(played, static_cast<size_t>(string), options.referenceA, options.usesPureFifths);
    }
    lightString(string);
    const double cents = centsBetween(reading.frequency, target);
    const int written = note + (options.showsWritten ? played.transposition : 0);
    const std::string name = noteName(written, false);
    ui::setText(letter, name.substr(0, 1));
    ui::setText(accidental, name.substr(1).empty() ? " " : name.substr(1));
    ui::setText(octave, noteName(written).substr(name.size()));
    const bool isInTune = std::fabs(cents) <= options.toleranceCents;
    std::string text = isInTune ? "In tune" : cents < 0 ? "Too low" : "Too high";
    if (std::fabs(cents) < 1000) text += "  " + centsText(cents) + " cents";
    ui::setText(verdict, text);
    const uint32_t shade = !reading.isSounding ? colors::faint : isInTune ? colors::success : colors::text;
    ui::setColor(verdict, shade);
    ui::setColor(letter, shade);
    ui::setColor(accidental, shade);
    std::string second = "Target " + withDecimals(target, 2) + " Hz";
    if (written != note) second = "Sounds " + noteName(note) + ", target " + withDecimals(target, 2) + " Hz";
    ui::setText(numbers, withDecimals(reading.frequency, 2) + " Hz, " + std::to_string(static_cast<int>(reading.confidence * 100)) + "% sure\n" + second);
    dial->set(cents, reading.isSounding, options.toleranceCents);
  }

  TunerSession& session;
  std::unique_ptr<Dial> dial;
  lv_obj_t *letter = nullptr, *accidental = nullptr, *octave = nullptr, *verdict = nullptr, *numbers = nullptr, *level = nullptr, *strings = nullptr, *instrument = nullptr;
  std::vector<lv_obj_t*> chips;
  int chosenString = -1, litString = -2, heldString = -2;
  PowerService::KeepAwake awake;
};

class TunerApp : public App {
 public:
  void onOpen(const LaunchArguments&) override {
    session.load();
    show<TunerPage>(session);
  }
  void onSuspend() override { session.stopTone(); }

 private:
  TunerSession session{system()};
};

const AppRegistration registration({"tuner", "Tuner", icons::tuner, 51, [] { return std::make_unique<TunerApp>(); }});

}  // namespace

}  // namespace cyborg
