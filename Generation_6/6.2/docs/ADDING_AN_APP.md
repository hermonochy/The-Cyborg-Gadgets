# Adding an application

For something small, a Python script in `Scripts/Apps` may be enough: [SCRIPTING.md](SCRIPTING.md). This page is about applications in C++, which are part of the firmware.

Put one `.cpp` file in `src/apps/`. Nothing else has to change: the constant at its end registers it with the launcher.

This is [`WaterApp.cpp`](WaterApp.cpp), a complete application. Copy it to `src/apps/WaterApp.cpp` and build. The PC tests compile and run this same file.

```cpp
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
```

## What happens when

| Call | Moment |
|---|---|
| `create` in the registration | Each opening makes a new object |
| `restoreState(state)` | Before `onOpen`, if `saveState` stored something last time |
| `onOpen(arguments)` | Show the first page. `arguments.path` holds a file to open |
| `onSuspend()` | Screen off, another application on top, or about to close |
| `onResume()` | Visible again |
| `onEvent(event)` | Anything on the event bus, while on top |
| `saveState(state)` | On closing, and before deep sleep |
| `onClose()` | Last call before the object is deleted |

A `Page` adds `build()`, `onShow()`, `onHide()`, `onEvent()` and `onBack()`. Return `true` from `onBack()` to handle it yourself. Return `true` from `isFullscreen()` to do without header and status bar.

`saveState` is for where the user was. Anything that must survive a crash or a power cut belongs in `system().store`, as above.

## Recipes

**Several pages:** `app().show<DetailPage>(argument)` opens one, `back()` leaves it.

**Repeating work:** `every(1000, [this] { update(); });` runs only while the page is visible and the screen is on.

**Turning the watch:** flexible layouts adapt by themselves. For the rest, arrange widgets in a function that runs now and after each turn. `layout::width`, `layout::height` and `layout::isLandscape()` are current when it runs.

```cpp
ui::fit(chart, [this] { lv_obj_set_size(chart, layout::width - 40, layout::isLandscape() ? 180 : 260); });
```

A page that must not turn calls `lockOrientation(OrientationLock::Portrait)` (or `Landscape`, `SteadyLandscape`, `Current`) in `build()`. The lock ends with the page.

**Slow work**, without freezing the interface:

```cpp
const auto result = std::make_shared<double>(0);
inBackground(system().workJobs, [result] { *result = compute(); },
             [this, result] { ui::setText(reading, formatNumber(*result)); });
```

**Opening files:** list the types in the registration, and the file explorer uses your application for them.

```cpp
const AppRegistration registration({"plotter", "Plotter", icons::graph, 210, [] { return std::make_unique<PlotterApp>(); },
                                    {{"gcode", FileKind::Text}}});
```

An application that can also edit a type lists it in the registration's `editedTypes`; the file menu then offers *Edit*. `SaveAsPage` in `src/apps/files/` lets the user choose a folder and a name, `PickFilePage` a file that is there.

**Traces:** an application that remembers what was looked at should be able to forget it. The registration's last entry, `eraseTraces`, runs when the user chooses *Settings > Privacy > Erase traces*, while the application is closed:

```cpp
{}, {}, [](System& system) { system.store.erase("plotter-recent"); }
```

**The internet**, with certificates checked, limits on size and time, and cancelling when the page closes:

```cpp
HttpRequest wanted;
wanted.url = "https://example.com/data.json";
request = system().web.get(wanted, [this](const WebResponse& response) { show(response); });  // Keep request in a member.
```

`request.body` and `request.headers` make it a POST or add headers; `web.stream()` hands over the data while it arrives; `downloads.start()` saves a file in the background. A link opens in the browser with `system().apps.openOnTop("browser", {.text = address})`.

**Asking the user:** `ui::dialogs::` has `confirm`, `choose`, `pick`, `enterText`, `enterNumber`, `enterTime`, `enterDuration`, `enterDate`, `message` and `Progress`.

**Hardware and services**, all through `system()`:

| | |
|---|---|
| Sound | `audio.playTone(880, 200)`, `audio.playEffect(...)`, `media.play(path)` |
| Microphones | `audio.startCapture(sink)`, or `WavRecorder` for a file |
| Motion | keep `motion.stream()` in a member, read `motion.latest()`; `orientationFrom()` gives the tilt; gestures arrive as `EventType::MotionGesture` |
| Other gadgets | `bluetooth.scan()`, `connect()`, `send()`; messages arrive as `EventType::BluetoothMessage` |
| Buttons | every press also arrives as `EventType::ButtonGesture` |
| Staying awake | keep `power.keepAwake(AwakeLock::Screen)` in a member; it ends when destroyed |
| Vibration | `vibrator.pulse(80)` |

## Rules worth keeping

1. Widgets are touched on the interface task only.
2. The interface task never waits: no `delay()`, no file access beyond a quick check, no network calls.
3. Large buffers go to PSRAM with `allocateLarge<T>()` or `LargeVector<T>`.
4. Colours, sizes and fonts come from `colors::`, `layout::` and `fonts::`. Touch targets are at least `layout::touchSize`.
5. The project is built without RTTI, so `dynamic_cast` does not work.

New icons: add the [Tabler](https://tabler.io/icons) name to the list in `tools/generate_fonts.py` and run it. New watch faces: derive from `WatchFace` and add a line to `watchFaces` in `src/ui/WatchFace.cpp`.
