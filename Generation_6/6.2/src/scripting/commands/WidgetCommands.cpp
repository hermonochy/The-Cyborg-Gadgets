#include <algorithm>

#include "../../ui/Dialogs.h"
#include "../../ui/Widgets.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

const char* iconNamed(const std::string& name) {
  static constexpr struct {
    const char* name;
    const char* icon;
  } known[] = {{"play", icons::play}, {"pause", icons::pause}, {"stop", icons::stop}, {"check", icons::check}, {"close", icons::close}, {"plus", icons::plus}, {"minus", icons::minus}, {"left", icons::arrowLeft}, {"right", icons::arrowRight},
               {"up", icons::arrowUp}, {"down", icons::arrowDown}, {"refresh", icons::refresh}, {"settings", icons::settings}, {"info", icons::info}, {"warning", icons::warning}, {"heart", icons::heart}, {"star", icons::star},
               {"dice", icons::dice}, {"clock", icons::clock}, {"music", icons::music}, {"sun", icons::sun}, {"moon", icons::moon}, {"home", icons::home}, {"trash", icons::trash}, {"search", icons::search}, {"save", icons::save},
               {"flame", icons::flame}, {"bolt", icons::bolt}, {"bell", icons::bell}, {"microphone", icons::microphone}, {"volume", icons::volume}, {"wifi", icons::wifi}, {"compass", icons::compass}, {"rocket", icons::rocket}};
  for (const auto& entry : known) {
    if (name == entry.name) return entry.icon;
  }
  return nullptr;
}

lv_obj_t* parentOf(CommandCall& call, size_t index, ScriptStage& stage) {
  if (!call.has(index)) return stage.panel();
  const auto known = call.session.widgets.find(call.objectOf(index, "Widget"));
  return known != call.session.widgets.end() ? known->second : stage.panel();
}

// Gives a new widget to the script, at a place of its own when the script named one.
void adopt(CommandCall& call, lv_obj_t* object, size_t placeIndex) {
  ScriptSession& session = call.session;
  const uint32_t number = session.nextObject;
  session.widgets[number] = object;
  if (call.has(placeIndex)) {
    const ScriptValue place = call.value(placeIndex);
    const size_t count = scriptTypeOf(place) == ScriptList ? scriptCount(place) : 0;
    if (count != 2 && count != 4) throw ScriptError{ScriptTypeError, "place must be (x, y) or (x, y, width, height)"};
    lv_obj_add_flag(object, LV_OBJ_FLAG_IGNORE_LAYOUT);
    lv_obj_set_pos(object, static_cast<int32_t>(scriptNumber(scriptItem(place, 0))), static_cast<int32_t>(scriptNumber(scriptItem(place, 1))));
    if (count == 4) lv_obj_set_size(object, static_cast<int32_t>(scriptNumber(scriptItem(place, 2))), static_cast<int32_t>(scriptNumber(scriptItem(place, 3))));
  }
}

void give(CommandCall& call) { call.giveObject("Widget", call.session.nextObject++); }

// Events reach the script only while it is the one that runs.
std::function<void()> poster(ScriptSession& session, int callback) {
  return [&session, callback] {
    if (ScriptSession::active() == &session) session.post(callback, {});
  };
}

lv_obj_t* labelWithin(lv_obj_t* object) { return lv_obj_check_type(object, &lv_label_class) || lv_obj_get_child_count(object) == 0 ? object : lv_obj_get_child(object, 0); }

void onWidget(CommandCall& call, const std::function<void(lv_obj_t*)>& work) {
  call.session.onInterface([&] {
    const auto known = call.session.widgets.find(call.object);
    if (known == call.session.widgets.end()) throw ScriptError{ScriptValueError, "the widget has been removed"};
    work(known->second);
  });
}

const lv_font_t* fontNamed(const std::string& name) { return name == "small" ? fonts::caption : name == "large" ? fonts::title : name == "huge" ? &cyborg_text_40 : name == "mono" ? fonts::mono : name == "digits" ? fonts::numberLarge : fonts::body; }

// ---- Questions ----

template <typename T>
void ask(CommandCall& call, T fallback, const std::function<void(std::function<void(T)> answer)>& open) {
  struct Answer {
    T value;
    bool isGiven = false;
  };
  ScriptSession& session = call.session;
  const auto answer = session.waitFor<Answer>([&](std::shared_ptr<Answer> result, std::function<void()> done) {
    result->value = fallback;
    session.whileVisible([&](ScriptStage&) {
      session.hasQuestion = true;
      const auto answered = [&session, done] {
        if (ScriptSession::active() == &session) session.hasQuestion = false;
        done();
      };
      open([result, answered](T value) {
        result->value = value;
        result->isGiven = true;
        answered();
      });
      ui::dialogs::onDismissal(answered);
    });
  });
  if (answer->isGiven) call.give(answer->value);
}

const CommandRegistration widgets({"ui", "Buttons, texts and questions in the style of the watch. Widgets come one below the other unless a place such as (x, y) or (x, y, width, height) is given.", true, {
    {"title", "text", "Writes a title above the page.", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       call.session.onStage([&](ScriptStage& stage) { stage.setTitle(text); });
     }},
    {"clear", "", "Removes all widgets.", [](CommandCall& call) {
       call.session.onStage([&](ScriptStage& stage) {
         call.session.widgets.clear();
         lv_obj_clean(stage.panel());
       });
     }},
    {"label", "text, size=\"medium\", color=white, place=None, parent=None", "Shows a text. Sizes: small, medium, large, huge, mono, digits.", [](CommandCall& call) {
       const std::string text = call.anyText(0), size = call.text(1, "medium");
       const uint32_t shade = call.color(2, colors::text);
       call.session.onStage([&](ScriptStage& stage) {
         lv_obj_t* parent = parentOf(call, 4, stage);
         adopt(call, call.has(3) || call.has(4) ? ui::label(parent, text, fontNamed(size), shade) : ui::paragraph(parent, text, fontNamed(size), shade), 3);
       });
       give(call);
     }},
    {"button", "text, on_click=None, icon=None, place=None, parent=None", "A button that calls on_click() when it is tapped. Icons have names such as play, pause, plus, minus, check, star, dice.", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       const char* icon = call.has(2) ? iconNamed(call.text(2)) : nullptr;
       const int callback = call.function(1);
       call.session.onStage([&](ScriptStage& stage) {
         lv_obj_t* button = ui::button(parentOf(call, 4, stage), text, ui::ButtonLook::Secondary, poster(call.session, callback), icon);
         call.has(4) ? ui::grow(button) : lv_obj_set_width(button, call.has(3) ? LV_SIZE_CONTENT : LV_PCT(100));
         adopt(call, button, 3);
       });
       give(call);
     }},
    {"row", "", "A line for widgets side by side; give it to them as parent.", [](CommandCall& call) {
       call.session.onStage([&](ScriptStage& stage) { adopt(call, ui::row(stage.panel()), 99); });
       give(call);
     }},
    {"toggle", "text, value=False, on_change=None", "A switch that calls on_change(value).", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       const bool isOn = call.flag(1);
       const int callback = call.function(2);
       ScriptSession& session = call.session;
       session.onStage([&](ScriptStage& stage) {
         adopt(call, ui::toggleRow(stage.panel(), nullptr, text, isOn, [&session, callback](bool value) {
                 if (ScriptSession::active() == &session) session.post(callback, {value});
               }), 99);
       });
       give(call);
     }},
    {"slider", "text, lowest=0, highest=100, value=0, on_change=None", "A slider that calls on_change(value).", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       ui::SliderOptions options;
       options.lowest = static_cast<int>(call.integer(1, 0));
       options.highest = std::max(options.lowest + 1, static_cast<int>(call.integer(2, 100)));
       options.value = std::clamp(static_cast<int>(call.integer(3, options.lowest)), options.lowest, options.highest);
       const int callback = call.function(4);
       ScriptSession& session = call.session;
       session.onStage([&](ScriptStage& stage) {
         adopt(call, ui::sliderRow(stage.panel(), nullptr, text, options, [&session, callback](int value) {
                 if (ScriptSession::active() == &session) session.post(callback, {value}, true);
               }), 99);
       });
       give(call);
     }},
    {"bar", "value=0, highest=100, place=None", "A bar that shows how far something has come. Change it with value().", [](CommandCall& call) {
       const auto value = static_cast<int32_t>(call.integer(0, 0)), highest = static_cast<int32_t>(std::max(1LL, call.integer(1, 100)));
       call.session.onStage([&](ScriptStage& stage) {
         lv_obj_t* bar = lv_bar_create(stage.panel());
         lv_obj_set_size(bar, LV_PCT(100), 14);
         lv_bar_set_range(bar, 0, highest);
         lv_bar_set_value(bar, value, LV_ANIM_OFF);
         lv_obj_set_style_bg_color(bar, color(colors::raised), LV_PART_MAIN);
         lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
         lv_obj_add_style(bar, Theme::instance().accentFill(), LV_PART_INDICATOR);
         adopt(call, bar, 2);
       });
       give(call);
     }},
    {"item", "title, detail=\"\", on_click=None, icon=None", "A row of a list or menu.", [](CommandCall& call) {
       const std::string title = call.anyText(0), detail = call.has(1) ? call.anyText(1) : "";
       const char* icon = call.has(3) ? iconNamed(call.text(3)) : nullptr;
       const int callback = call.function(2);
       call.session.onStage([&](ScriptStage& stage) { adopt(call, ui::listRow(stage.panel(), icon, title, detail, callback >= 0 ? poster(call.session, callback) : nullptr).root, 99); });
       give(call);
     }},
    {"joystick", "x, y, size=140, on_change=None", "A round pad for the thumb. Calls on_change(x, y) with values from -1 to 1; both are 0 when it is let go.", [](CommandCall& call) {
       const auto x = static_cast<int32_t>(call.integer(0)), y = static_cast<int32_t>(call.integer(1)), size = static_cast<int32_t>(std::clamp<long long>(call.integer(2, 140), 80, 300));
       const int callback = call.function(3);
       ScriptSession& session = call.session;
       session.onStage([&](ScriptStage& stage) {
         lv_obj_t* pad = ui::box(stage.panel());
         lv_obj_add_flag(pad, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_CLICKABLE));
         lv_obj_remove_flag(pad, LV_OBJ_FLAG_SCROLL_CHAIN);
         lv_obj_set_pos(pad, x, y);
         lv_obj_set_size(pad, size, size);
         lv_obj_set_style_radius(pad, LV_RADIUS_CIRCLE, 0);
         lv_obj_set_style_bg_color(pad, color(colors::raised), 0);
         lv_obj_set_style_bg_opa(pad, LV_OPA_70, 0);
         lv_obj_t* knob = ui::box(pad);
         lv_obj_set_size(knob, size / 3, size / 3);
         lv_obj_center(knob);
         lv_obj_set_style_radius(knob, LV_RADIUS_CIRCLE, 0);
         lv_obj_add_style(knob, Theme::instance().accentFill(), 0);
         const auto follow = [&session, pad, knob, size, callback](bool isHeld) {
           lv_point_t point = {0, 0};
           lv_area_t area;
           lv_obj_get_coords(pad, &area);
           lv_indev_get_point(lv_indev_active(), &point);
           const float reach = static_cast<float>(size) / 3;
           float dx = isHeld ? static_cast<float>(point.x - (area.x1 + area.x2) / 2) / reach : 0, dy = isHeld ? static_cast<float>(point.y - (area.y1 + area.y2) / 2) / reach : 0;
           const float length = std::sqrt(dx * dx + dy * dy);
           if (length > 1) dx /= length, dy /= length;
           lv_obj_align(knob, LV_ALIGN_CENTER, static_cast<int32_t>(dx * reach), static_cast<int32_t>(dy * reach));
           if (ScriptSession::active() == &session) session.post(callback, {static_cast<double>(dx), static_cast<double>(dy)}, true);
         };
         for (const lv_event_code_t code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING}) ui::on(pad, code, [follow](lv_event_t*) { follow(true); });
         for (const lv_event_code_t code : {LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) ui::on(pad, code, [follow](lv_event_t*) { follow(false); });
         adopt(call, pad, 99);
       });
       give(call);
     }},
    {"toast", "text", "Shows a short message that goes away by itself.", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       call.session.onInterface([&] { call.session.system.shell.toast(text); });
     }},
    {"message", "title, text=\"\"", "Shows a message and waits until it has been read.", [](CommandCall& call) {
       const std::string title = call.anyText(0), text = call.has(1) ? call.anyText(1) : "";
       ask<bool>(call, true, [&](std::function<void(bool)> answer) {
         ui::dialogs::ChooseOptions options;
         options.text = text;
         ui::dialogs::choose(title, {{icons::check, "OK", [answer] { answer(true); }}}, options);
       });
     }},
    {"confirm", "title, text=\"\"", "Asks a question. True for yes.", [](CommandCall& call) {
       const std::string title = call.anyText(0), text = call.has(1) ? call.anyText(1) : "";
       ask<bool>(call, false, [&](std::function<void(bool)> answer) {
         ui::dialogs::ChooseOptions options;
         options.text = text;
         ui::dialogs::choose(title, {{icons::check, "Yes", [answer] { answer(true); }}, {icons::close, "No", [answer] { answer(false); }}}, options);
       });
     }},
    {"choose", "title, options", "Lets the user pick from a list of texts. Returns the position, or None.", [](CommandCall& call) {
       const std::string title = call.anyText(0);
       const std::vector<std::string> options = call.texts(1);
       if (options.empty()) throw ScriptError{ScriptValueError, "options must not be empty"};
       ask<int>(call, -1, [&](std::function<void(int)> answer) { ui::dialogs::pick(title, options, -1, answer); });
     }},
    {"ask", "title, initial=\"\", hint=\"\"", "Opens the keyboard. Returns the text, or None.", [](CommandCall& call) {
       ui::dialogs::TextOptions options;
       options.initial = call.has(1) ? call.anyText(1) : "";
       options.placeholder = call.text(2, "");
       options.longest = 1000;
       const std::string title = call.anyText(0);
       ask<std::string>(call, "", [&](std::function<void(std::string)> answer) { ui::dialogs::enterText(title, options, answer); });
     }},
    {"ask_number", "title, initial=0, lowest=-1000000, highest=1000000, decimals=0", "Opens the number pad. Returns the number, or None.", [](CommandCall& call) {
       ui::dialogs::NumberOptions options;
       options.initial = call.number(1, 0);
       options.lowest = call.number(2, -1000000);
       options.highest = call.number(3, 1000000);
       options.decimals = static_cast<int>(std::clamp<long long>(call.integer(4, 0), 0, 6));
       const std::string title = call.anyText(0);
       ask<double>(call, 0, [&](std::function<void(double)> answer) { ui::dialogs::enterNumber(title, options, answer); });
     }},
}});

const CommandRegistration widget({"Widget", "Something made by ui: a label, button, toggle, slider, bar, row, item or joystick.", false, {
    {"text", "content", "Changes its text.", [](CommandCall& call) {
       const std::string text = call.anyText(0);
       onWidget(call, [&](lv_obj_t* object) {
         lv_obj_t* label = labelWithin(object);
         if (lv_obj_check_type(label, &lv_label_class)) ui::setText(label, text);
       });
     }},
    {"value", "new=None", "Reads or sets the value of a slider, bar or toggle.", [](CommandCall& call) {
       double value = 0;
       const bool isNew = call.has(0);
       if (isNew) value = call.number(0);
       onWidget(call, [&](lv_obj_t* object) {
         const std::function<lv_obj_t*(lv_obj_t*)> find = [&](lv_obj_t* node) -> lv_obj_t* {
           if (lv_obj_check_type(node, &lv_slider_class) || lv_obj_check_type(node, &lv_bar_class) || lv_obj_check_type(node, &lv_switch_class)) return node;
           for (uint32_t index = 0; index < lv_obj_get_child_count(node); ++index) {
             if (lv_obj_t* found = find(lv_obj_get_child(node, static_cast<int32_t>(index)))) return found;
           }
           return nullptr;
         };
         lv_obj_t* control = find(object);
         if (!control) throw ScriptError{ScriptTypeError, "this widget has no value"};
         if (lv_obj_check_type(control, &lv_switch_class)) {
           if (isNew) lv_obj_set_state(control, LV_STATE_CHECKED, value != 0);
           value = lv_obj_has_state(control, LV_STATE_CHECKED);
         } else {
           if (isNew) lv_bar_set_value(control, static_cast<int32_t>(value), LV_ANIM_OFF);
           value = lv_bar_get_value(control);
         }
       });
       call.give(value);
     }},
    {"color", "color", "Changes the colour of its text.", [](CommandCall& call) {
       const uint32_t shade = call.color(0);
       onWidget(call, [&](lv_obj_t* object) { ui::setColor(labelWithin(object), shade); });
     }},
    {"background", "color", "Changes the colour behind it.", [](CommandCall& call) {
       const uint32_t shade = call.color(0);
       onWidget(call, [&](lv_obj_t* object) {
         lv_obj_set_style_bg_color(object, color(shade), 0);
         lv_obj_set_style_bg_opa(object, LV_OPA_COVER, 0);
       });
     }},
    {"move", "x, y", "Moves it to a place of its own.", [](CommandCall& call) {
       const auto x = static_cast<int32_t>(call.integer(0)), y = static_cast<int32_t>(call.integer(1));
       onWidget(call, [&](lv_obj_t* object) {
         lv_obj_add_flag(object, LV_OBJ_FLAG_IGNORE_LAYOUT);
         lv_obj_set_pos(object, x, y);
       });
     }},
    {"size", "width, height", "Changes its size.", [](CommandCall& call) {
       const auto width = static_cast<int32_t>(call.integer(0)), height = static_cast<int32_t>(call.integer(1));
       onWidget(call, [&](lv_obj_t* object) { lv_obj_set_size(object, width, height); });
     }},
    {"visible", "on=True", "Shows or hides it.", [](CommandCall& call) {
       const bool isShown = call.flag(0, true);
       onWidget(call, [&](lv_obj_t* object) { lv_obj_set_flag(object, LV_OBJ_FLAG_HIDDEN, !isShown); });
     }},
    {"enabled", "on=True", "Lets it be used, or greys it out.", [](CommandCall& call) {
       const bool isOn = call.flag(0, true);
       onWidget(call, [&](lv_obj_t* object) { ui::setEnabled(object, isOn); });
     }},
    {"remove", "", "Takes it off the page.", [](CommandCall& call) {
       call.session.onInterface([&] {
         const auto known = call.session.widgets.find(call.object);
         if (known == call.session.widgets.end()) return;
         lv_obj_t* object = known->second;
         call.session.widgets.erase(known);
         lv_obj_delete(object);
       });
     }},
}});

}  // namespace

}  // namespace cyborg
