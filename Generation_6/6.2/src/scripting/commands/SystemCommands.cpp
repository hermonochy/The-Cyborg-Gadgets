#include <algorithm>

#include "../../config/Version.h"
#include "../../hardware/SystemInfo.h"
#include "../../ui/Dialogs.h"
#include "../ScriptSession.h"

namespace cyborg {

namespace {

// Settings a script has changed go back to what they were when it ends.
struct Borrowed {
  PowerService::KeepAwake awake;
};

ScriptValue number(long long value) { return CommandCall::checked(scriptNewInteger(value)); }

// ---- Time ----

const CommandRegistration clock({"clock", "Date, time and timers. Functions given to timers run while the script waits, in time.sleep(), display.show() or app.run().", true, {
    {"now", "", "Local date and time as (year, month, day, hour, minute, second, weekday); 0 is Sunday.", [](CommandCall& call) {
       CivilTime now;
       call.session.onInterface([&] { now = call.session.system.time.now(); });
       const ScriptValue parts[] = {number(now.year), number(now.month), number(now.day), number(now.hour), number(now.minute), number(now.second), number(now.weekday)};
       call.give(scriptNewTuple(7, parts));
     }},
    {"timestamp", "", "Seconds since 1970 in UTC.", [](CommandCall& call) { call.give(static_cast<long long>(call.session.system.time.nowUtc())); }},
    {"is_set", "", "Whether the clock has been set since the watch was built or ran out of power.", [](CommandCall& call) { call.give(call.session.system.time.isTrusted()); }},
    {"text", "", "The time as the watch shows it, such as 21:05 or 9:05 PM.", [](CommandCall& call) {
       std::string text;
       call.session.onInterface([&] { text = call.session.system.time.formatTime(call.session.system.time.now()); });
       call.give(text);
     }},
    {"date_text", "", "The date in words, such as Sunday 27 December.", [](CommandCall& call) {
       std::string text;
       call.session.onInterface([&] { text = TimeService::formatLongDate(call.session.system.time.now()); });
       call.give(text);
     }},
    {"ticks", "", "Milliseconds since the watch started, for measuring.", [](CommandCall& call) { call.give(static_cast<long long>(uptimeUs() / 1000)); }},
    {"every", "milliseconds, function", "Calls function() again and again. Returns a number for cancel().", [](CommandCall& call) { call.give(call.session.addTimer(static_cast<uint32_t>(call.integer(0, 1, 86400000)), call.function(1), true)); }},
    {"after", "milliseconds, function", "Calls function() once. Returns a number for cancel().", [](CommandCall& call) { call.give(call.session.addTimer(static_cast<uint32_t>(call.integer(0, 0, 86400000)), call.function(1), false)); }},
    {"cancel", "timer", "Ends a timer.", [](CommandCall& call) { call.session.removeTimer(static_cast<int>(call.integer(0))); }},
}});

// ---- System ----

const CommandRegistration systemCommands({"system", "The state of the watch.", true, {
    {"battery", "", "Charge of the battery in percent, or None without a battery.", [](CommandCall& call) {
       BatteryReading reading;
       call.session.onInterface([&] { reading = call.session.system.power.battery(); });
       if (reading.present) call.give(static_cast<int>(reading.percent));
     }},
    {"is_charging", "", "Whether the battery is being charged.", [](CommandCall& call) {
       BatteryReading reading;
       call.session.onInterface([&] { reading = call.session.system.power.battery(); });
       call.give(reading.charging);
     }},
    {"memory", "", "A dictionary in bytes: script_used, script_total, internal_free, external_free.", [](CommandCall& call) {
       const MemoryUsage internal = systeminfo::internalMemory(), external = systeminfo::largeMemory();
       const ScriptValue result = CommandCall::checked(scriptNewDictionary());
       scriptPut(result, "script_used", number(static_cast<long long>(scriptHeapUsed())));
       scriptPut(result, "script_total", number(static_cast<long long>(call.session.memoryLimit())));
       scriptPut(result, "internal_free", number(static_cast<long long>(internal.free)));
       scriptPut(result, "external_free", number(static_cast<long long>(external.free)));
       call.give(result);
     }},
    {"flash", "", "Flash memory as (used by the firmware, total) in bytes.", [](CommandCall& call) {
       const ScriptValue parts[] = {number(systeminfo::firmwareBytes()), number(static_cast<long long>(systeminfo::flashBytes()))};
       call.give(scriptNewTuple(2, parts));
     }},
    {"cpu_mhz", "", "Speed of the processor.", [](CommandCall& call) { call.give(systeminfo::cpuMegahertz()); }},
    {"uptime", "", "Seconds since the watch started.", [](CommandCall& call) { call.give(static_cast<double>(uptimeUs()) / 1e6); }},
    {"version", "", "Version of CyborgOS.", [](CommandCall& call) { call.give(firmwareVersion); }},
    {"brightness", "percent=None", "Reads or sets the brightness, from 5 to 100. A change ends with the script.", [](CommandCall& call) {
       const bool isNew = call.has(0);
       int level = isNew ? static_cast<int>(call.integer(0, 5, 100)) : 0;
       ScriptSession& session = call.session;
       session.onInterface([&] {
         SettingsService& settings = session.system.settings;
         const uint8_t before = settings.get().brightness;
         if (isNew) {
           session.cleanUps.push_back([&settings, before] { settings.change([before](SystemSettings& all) { all.brightness = before; }); });
           if (session.cleanUps.size() > 40) session.cleanUps.pop_back();  // The first one already goes back to the beginning.
           settings.change([level](SystemSettings& all) { all.brightness = static_cast<uint8_t>(level); });
         }
         level = settings.get().brightness;
       });
       call.give(level);
     }},
    {"vibrate", "milliseconds=60", "Vibrates.", [](CommandCall& call) {
       const auto length = static_cast<uint16_t>(call.has(0) ? call.integer(0, 1, 2000) : 60);
       call.session.onInterface([&] { call.session.system.vibrator.pulse(length); });
     }},
    {"notify", "title, text=\"\"", "Leaves a notification.", [](CommandCall& call) {
       const std::string title = call.anyText(0).substr(0, 100), text = call.has(1) ? call.anyText(1).substr(0, 400) : "";
       call.session.onInterface([&] { call.session.system.notifications.post(icons::script, title, text, "scripts"); });
     }},
    {"keep_awake", "on=True", "Keeps the screen on while the script is on it.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       const bool isOn = call.flag(0, true);
       session.onInterface([&] {
         const auto borrowed = std::make_shared<Borrowed>();
         if (isOn) borrowed->awake = session.system.power.keepAwake(AwakeLock::Screen);
         session.awake = borrowed;
       });
     }},
    {"sleep", "", "Switches the screen off and lets the watch sleep. Asks for permission.", [](CommandCall& call) {
       call.session.require(ScriptPermission::Power);
       call.session.onInterface([&] { call.session.system.loop.post([&owner = call.session.system] { owner.power.enterLightSleep(); }); });
     }},
}});

// ---- Application ----

std::string dataPath(ScriptSession& session) { return paths::join(paths::join(session.homeFolder(), "Data"), session.privateName() + ".json"); }

void loadData(ScriptSession& session, JsonDocument& document) {
  const std::string path = dataPath(session);
  session.onFiles([&] {
    LargeVector<char> content;
    if (session.system.files.read(path, content, 256 * 1024) == FileError::None) deserializeJson(document, content.data(), content.size());
  });
}

const CommandRegistration app({"app", "The script as an application of the watch.", true, {
    {"run", "", "Waits for buttons, timers and touches until app.exit() is called or the page is closed. A script that has made buttons or timers does this by itself at its end.", [](CommandCall& call) { call.wait(scriptForever); }},
    {"exit", "", "Ends app.run(). The script goes on after it.", [](CommandCall& call) { call.session.exitWait(); }},
    {"close", "", "Ends the script and closes its page.", [](CommandCall& call) {
       call.session.whileVisible([](ScriptStage& stage) { stage.leave(); });
       call.session.stop();
     }},
    {"launcher", "", "Ends the script and goes to the watch face.", [](CommandCall& call) {
       call.session.onInterface([&] { call.session.system.loop.post([&owner = call.session.system] { owner.apps.home(); }); });
       call.session.stop();
     }},
    {"open", "name, path=None", "Opens another application by its short name, such as \"maths\", \"notepad\" or \"browser\". The script stops unless it runs in the background.", [](CommandCall& call) {
       const std::string id = call.text(0), path = call.has(1) ? call.session.pathOf(call.text(1), false) : "";
       bool isKnown = false;
       call.session.onInterface([&] {
         isKnown = AppRegistration::find(id) != nullptr;
         if (!isKnown) return;
         call.session.system.loop.post([&owner = call.session.system, id, path] {
           LaunchArguments arguments;
           arguments.path = path;
           owner.apps.openOnTop(id, arguments);
         });
       });
       if (!isKnown) throw ScriptError{ScriptValueError, "there is no application called " + id};
     }},
    {"arguments", "", "The texts the script was started with, as a list.", [](CommandCall& call) {
       const ScriptValue list = CommandCall::checked(scriptNewList());
       for (const std::string& text : call.session.program.arguments) scriptAppend(list, CommandCall::checked(scriptNewText(text.data(), text.size())));
       call.give(list);
     }},
    {"name", "", "The name of the script.", [](CommandCall& call) { call.give(call.session.program.name); }},
    {"save", "key, value", "Keeps a text, a number, True or False for the next run. Use json.dumps() for anything larger.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       const std::string key = call.text(0);
       const ScriptType type = scriptTypeOf(call.value(1));
       JsonDocument document(LargeJsonAllocator::instance());
       loadData(session, document);
       if (type == ScriptText) {
         document[key] = call.text(1);
       } else if (type == ScriptBool) {
         document[key] = call.flag(1);
       } else if (type == ScriptInt) {
         document[key] = call.integer(1);
       } else if (type == ScriptFloat) {
         document[key] = call.number(1);
       } else if (type == ScriptNone) {
         document.remove(key);
       } else {
         throw ScriptError{ScriptTypeError, "value must be text, a number, True, False or None"};
       }
       std::string text;
       serializeJson(document, text);
       if (text.size() > 200 * 1024) throw ScriptError{ScriptOsError, "a script can keep up to 200 KB this way"};
       FileError error = FileError::None;
       const std::string path = dataPath(session);
       session.onFiles([&] {
         FileService& files = session.system.files;
         const std::string folder = paths::parent(path), home = paths::parent(folder);
         if (!files.exists(home)) files.createFolder(paths::parent(home), paths::name(home));
         if (!files.exists(folder)) files.createFolder(home, paths::name(folder));
         error = files.replaceContent(path, text.data(), text.size());
       });
       if (error != FileError::None) throw ScriptError{ScriptOsError, describe(error)};
     }},
    {"load", "key, default=None", "What app.save() has kept, or default.", [](CommandCall& call) {
       JsonDocument document(LargeJsonAllocator::instance());
       loadData(call.session, document);
       const JsonVariantConst value = document[call.text(0)];
       if (value.is<const char*>()) return call.give(std::string(value.as<const char*>()));
       if (value.is<bool>()) return call.give(value.as<bool>());
       if (value.is<long long>()) return call.give(value.as<long long>());
       if (value.is<double>()) return call.give(value.as<double>());
       if (call.value(1)) call.give(call.value(1));
     }},
    {"background", "on=True", "Lets the script go on when its page is closed; it can then use timers, sounds and notifications, but not the screen. The watch does not sleep meanwhile. Asks for permission.", [](CommandCall& call) {
       const bool isOn = call.flag(0, true);
       if (isOn) call.session.require(ScriptPermission::Background);
       call.session.onInterface([&] {
         call.session.mayRunInBackground = isOn;
         const auto borrowed = std::make_shared<Borrowed>();
         if (isOn) borrowed->awake = call.session.system.power.keepAwake(AwakeLock::System);
         call.session.busy = borrowed;
       });
     }},
    {"ask", "prompt=\"\"", "The same as Python's input(): asks for a line of text.", [](CommandCall& call) {
       ScriptSession& session = call.session;
       const std::string prompt = call.has(0) ? call.anyText(0) : "Input";
       struct Answer {
         std::string text;
         bool isGiven = false;
       };
       const auto answer = session.waitFor<Answer>([&](std::shared_ptr<Answer> result, std::function<void()> done) {
         session.onInterface([&] {
           if (!session.canAsk()) throw ScriptError{ScriptOsError, "nobody is there to answer"};
           session.hasQuestion = true;
           const auto answered = [&session, done] {
             if (ScriptSession::active() == &session) session.hasQuestion = false;
             done();
           };
           ui::dialogs::enterText(prompt, {}, [result, answered](const std::string& text) {
             result->text = text;
             result->isGiven = true;
             answered();
           });
           ui::dialogs::onDismissal(answered);
         });
       });
       if (!answer->isGiven) throw ScriptError{ScriptEndOfFile, "nothing was entered"};
       session.console.printLine(prompt + answer->text, ScriptConsole::Kind::Input);
       call.give(answer->text);
     }},
}});

}  // namespace

}  // namespace cyborg
