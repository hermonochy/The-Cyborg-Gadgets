#include <filesystem>
#include <fstream>
#include <sstream>

#include "../../src/apps/scripts/ScriptPages.h"
#include "../../src/scripting/Command.h"
#include "../../src/services/BuiltInFiles.h"
#include "../../src/ui/Clipboard.h"
#include "../unit/Check.h"
#include "Robot.h"

using namespace cyborg;

namespace {

std::filesystem::path folder() { return "/sdcard/Scripts"; }

void write(const std::string& name, const std::string& source) {
  std::filesystem::create_directories((folder() / name).parent_path());
  std::ofstream(folder() / name, std::ios::binary) << source;
}

ScriptService& scripts() { return *robot::system().scripts; }

std::string output() { return scripts().session() ? scripts().session()->console.text() : "no session"; }

void open(const std::string& name) {
  robot::home();
  LaunchArguments arguments;
  arguments.path = (folder() / name).string();
  arguments.text = "run";
  robot::system().apps.open("scripts", arguments);
  robot::waitFor([] { return scripts().isRunning(); });
}

bool ends(int longestMs = 20000) {
  const bool isOver = robot::waitFor([] { return !scripts().isRunning(); }, longestMs);
  robot::run(600);
  return isOver;
}

// Runs a script to its end and returns what it printed.
std::string run(const std::string& source, int longestMs = 20000) {
  write("test.py", source);
  open("test.py");
  CHECK(ends(longestMs));
  return output();
}

bool holds(const std::string& text, const std::string& part) {
  if (text.find(part) != std::string::npos) return true;
  printf("  output was: %s\n", text.c_str());
  return false;
}

}  // namespace

TEST(scriptsRunPython) {
  robot::start();
  EQUAL(run("print('hello', 6 * 7)\nfor i in range(3):\n  print(i, end=' ')\n"), "hello 42\n0 1 2 \n");
  robot::screenshot("script-output");
  CHECK(robot::sees("Finished after"));
  EQUAL(run("import math, json, random, re, time, struct, array\nprint(round(math.sin(1), 4), json.dumps({'a': [1, 2.5, None]}), 2**70)"), "0.8415 {\"a\": [1, 2.5, null]} 1180591620717411303424\n");
  const std::string failure = run("def f(x):\n  return 1 / x\nprint(f(2))\nf(0)\n");
  CHECK(holds(failure, "0.5") && holds(failure, "ZeroDivisionError") && holds(failure, "line 2"));
  robot::screenshot("script-error");
  CHECK(robot::sees("Ended with an error in line 2") && robot::sees("Edit"));
  EQUAL(scripts().session()->errorLine(), 2);
  CHECK(holds(run("print('open'\n"), "SyntaxError"));
  // Classes, generators, exceptions, comprehensions.
  EQUAL(run("class A:\n  def __init__(self): self.x = 3\n  def __repr__(self): return 'A%d' % self.x\ndef g():\n  yield from (n * n for n in range(4))\ntry:\n  raise ValueError('no')\nexcept ValueError as e:\n  print(A(), list(g()), e, {k: v for k, v in zip('ab', (1, 2))})\n"), "A3 [0, 1, 4, 9] no {'a': 1, 'b': 2}\n");
}

TEST(scriptsCannotHoldUpTheWatch) {
  robot::start();
  // A loop that catches everything is still stopped, and the interface goes on meanwhile.
  write("loop.py", "print('go')\nwhile True:\n  try:\n    while True: pass\n  except BaseException: pass\n");
  open("loop.py");
  const uint32_t before = uptimeMs();
  robot::run(1500);
  CHECK(scripts().isRunning() && uptimeMs() - before < 4000);
  CHECK(holds(output(), "go"));
  robot::tapText(icons::stop);
  CHECK(ends(4000));
  CHECK(robot::sees("Stopped after"));
  CHECK(scripts().session()->state() == ScriptSession::State::Stopped);
  // Leaving the page stops it, too.
  open("loop.py");
  robot::home();
  CHECK(ends(4000));
  // The quick panel has its own button.
  open("loop.py");
  robot::system().shell.toggleQuickPanel();
  robot::run(400);
  robot::screenshot("script-quick-panel");
  robot::tapText("Stop the script");
  CHECK(ends(4000));
  // Without anyone looking, the time limit does it.
  scripts().limits.longestSeconds = 1;
  CHECK(holds(run("while True: pass\n", 8000), "without a pause"));
  EQUAL(run("import time\nfor i in range(16): time.sleep(0.1)\nprint('rested')\n"), "rested\n");
  scripts().limits.longestSeconds = 60;
}

TEST(scriptsStayWithinTheirMemory) {
  robot::start();
  const size_t before = scripts().limits.memoryKb;
  scripts().limits.memoryKb = 256;
  CHECK(holds(run("a = []\nwhile True: a.append('x' * 1000)\n"), "MemoryError"));
  CHECK(holds(run("def f(n): return f(n + 1)\nf(0)\n"), "RuntimeError"));
  CHECK(holds(run("b = bytearray(100 * 1024 * 1024)\n"), "MemoryError"));
  CHECK(holds(run("x = 0\nfor i in range(100000): x += len([i] * 50)\nprint(x)\n", 60000), "5000000"));
  scripts().limits.memoryKb = before;
  // A script of the past leaves nothing behind for the next one.
  run("leftover = 5\n");
  CHECK(holds(run("print(leftover)\n"), "NameError"));
}

TEST(scriptsKeepToTheirFiles) {
  robot::start();
  std::filesystem::remove_all(folder());
  std::filesystem::create_directories("/sdcard/Notes");
  std::ofstream("/sdcard/Notes/diary.txt") << "secret";
  EQUAL(run(R"(from watch import files
files.write('a.txt', 'one\n')
files.append('a.txt', 'two\n')
with open('a.txt') as f: print(f.read().split())
with open('b.bin', 'wb') as f:
  for i in range(3000): f.write(bytes([i & 255]))
with open('b.bin', 'rb') as f:
  f.seek(256 * 4 + 5); print(f.read(2), f.tell())
print(files.exists('a.txt'), files.exists('zzz'), files.info('b.bin')['size'])
files.make_folder('sub'); files.move('a.txt', 'sub/c.txt'); files.copy('sub/c.txt', 'd.txt')
print(files.list(), files.read('d.txt', True))
files.delete('d.txt'); files.rename('sub/c.txt', 'e.txt'); print(files.list('sub'))
try: open('nothing.txt')
except OSError as e: print(e)
)"), "['one', 'two']\nb'\\x05\\x06' 1031\nTrue False 3000\n['b.bin', 'd.txt', 'sub/', 'test.py'] b'one\\ntwo\\n'\n['e.txt']\nthere is no file nothing.txt\n");
  // The system's own files are out of reach, however they are written.
  const std::string refused = run(R"(from watch import files
for path in ('/flash/system/wifi.json', '../../flash/system/browser.json', '/flash/SYSTEM/x', '/etc/passwd', '/flash/system'):
  try: print('READ', files.read(path))
  except OSError as e: print(e)
)");
  CHECK(refused.find("READ") == std::string::npos);
  CHECK(holds(refused, "no storage at /flash/system/wifi.json") && holds(refused, "no storage at /flash/SYSTEM/x") && holds(refused, "no storage at /etc/passwd"));
  // Other folders need permission.
  write("test.py", "from watch import files\ntry: print(files.read('../Notes/diary.txt'))\nexcept OSError as e: print(e)\n");
  open("test.py");
  CHECK(robot::waitFor([] { return robot::sees("Allow this?"); }));
  robot::screenshot("script-permission");
  CHECK(robot::sees("outside the Scripts folder"));
  robot::tapText("Do not allow");
  CHECK(ends());
  CHECK(holds(output(), "not allowed to use files"));
  open("test.py");
  robot::waitFor([] { return robot::sees("Allow this?"); });
  robot::tapText("Always for this script");
  CHECK(ends());
  CHECK(holds(output(), "secret"));
  EQUAL(run("from watch import files\nprint(files.read('../Notes/diary.txt'))\n"), "secret\n");
  scripts().revokeAll();
  // A folder that is not empty is only deleted after a question.
  write("full/x.txt", "x");
  write("test.py", "from watch import files\ntry: files.delete('full')\nexcept OSError as e: print(e)\nprint(files.exists('full'))\n");
  open("test.py");
  CHECK(robot::waitFor([] { return robot::sees("Delete full?"); }));
  robot::tapText("Keep it");
  CHECK(ends());
  CHECK(holds(output(), "True"));
}

TEST(scriptsUseModules) {
  robot::start();
  write("helper.py", "def double(x): return 2 * x\n");
  write("Modules/shared.py", "name = 'shared'\n");
  EQUAL(run("import helper, shared\nprint(helper.double(4), shared.name)\n"), "8 shared\n");
  CHECK(holds(run("import nothing\n"), "ImportError"));
  write("broken.py", "x = 1\ny = x +\n");
  CHECK(holds(run("import broken\n"), "SyntaxError"));
}

TEST(scriptsDrawAndFeelTouches) {
  robot::start();
  write("draw.py", R"(from watch import app, display, touch
print(display.width(), display.height())
display.clear("dark")
display.fill_rect(20, 20, 100, 60, "red", 12)
display.circle(200, 100, 50, "yellow", 4)
display.fill_circle(300, 100, 40, 0x00FF00)
display.fill_polygon([(40, 200), (120, 200), (80, 240), (120, 280), (40, 280)], "blue")
display.polygon([(200, 200), (300, 200), (250, 280)], "white", 3)
display.line(0, 300, 409, 340, "pink", 5)
display.text("Grüße ♥", 205, 320, "white", "large", "center")
display.pixel(1, 1, "white")
print(hex(display.get_pixel(300, 100)), display.text_width("abc") > 20)
touch.on_tap(lambda x, y: print("tap", x, y))
touch.on_swipe(lambda way: (print(way), app.exit()))
display.show()
app.run()
print("end")
)");
  open("draw.py");
  robot::run(500);
  robot::screenshot("script-drawing");
  robot::tap(205, 300);
  robot::run(200);
  robot::drag(100, 300, 320, 310, 150);
  CHECK(ends());
  CHECK(holds(output(), "410 404\n0xff00 True\ntap 205 202\nright\nend"));
  // The whole screen, larger pixels, and a turned watch.
  write("full.py", "from watch import app, display\ndisplay.fullscreen()\ndisplay.scale(2)\nprint(display.width(), display.height())\ndisplay.clear('blue')\ndisplay.on_resize(lambda w, h: (print('now', w, h), app.exit()))\ndisplay.show()\napp.run()\n");
  open("full.py");
  robot::run(400);
  robot::screenshot("script-fullscreen");
  robot::turn(ScreenOrientation::LeftEdgeUp);
  CHECK(ends());
  robot::turn(ScreenOrientation::Portrait);
  CHECK(holds(output(), "205 251\nnow 251 205"));
}

TEST(scriptsBuildPages) {
  robot::start();
  write("page.py", R"(from watch import app, ui, clock
ui.title("My tool")
label = ui.label("Zero", "large")
n = 0
def press():
  global n
  n += 1
  label.text("Count %d" % n)
ui.button("Press", press, "plus")
ui.toggle("Switch", True, lambda on: print("switch", on))
slider = ui.slider("Speed", 0, 10, 4, lambda v: print("speed", v))
bar = ui.bar(30)
row = ui.row()
ui.button("A", lambda: print("a"), parent=row)
ui.button("B", lambda: print(ui.confirm("Sure?"), ui.choose("Pick", ["x", "y"]), ui.ask("Name")), parent=row)
ui.item("Leave", "Ends the script", app.exit)
print(slider.value(), bar.value())
)");
  open("page.py");
  robot::run(500);
  robot::screenshot("script-widgets");
  CHECK(robot::sees("My tool") && robot::sees("Zero"));
  robot::tapText("Press");
  robot::tapText("Press");
  robot::run(200);
  CHECK(robot::sees("Count 2"));
  robot::tapText("Switch");
  robot::tapText("A");
  robot::tapText("B");
  CHECK(robot::waitFor([] { return robot::sees("Sure?"); }));
  robot::tapText("Yes");
  CHECK(robot::waitFor([] { return robot::sees("Pick"); }));
  robot::tapText("y");
  robot::run(400);
  robot::typeText("Bo");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  robot::tapText("Leave");
  CHECK(ends());
  CHECK(holds(output(), "4.0 30.0\nswitch False\na\nTrue 1 Bo\n"));
}

TEST(scriptsKeepTime) {
  robot::start();
  const std::string text = run(R"(import time
from watch import app, clock
seen = []
t = clock.every(30, lambda: seen.append('t'))
clock.after(100, lambda: seen.append('once'))
time.sleep(0.25)
clock.cancel(t)
count = len(seen)
time.sleep(0.1)
print(count == len(seen), 'once' in seen, count >= 2)
a = time.ticks_ms(); time.sleep_ms(50); print(45 < time.ticks_diff(time.ticks_ms(), a) < 200)
def nested():
  time.sleep(0.02)
  app.exit()
clock.after(10, nested)
app.run()
print(len(clock.now()), clock.timestamp() > 1700000000)
)");
  EQUAL(text, "True True True\nTrue\n7 True\n");
}

TEST(scriptsRememberThings) {
  robot::start();
  EQUAL(run("from watch import app\nprint(app.load('n'), app.load('n', 5))\napp.save('n', 7); app.save('s', 'text'); app.save('f', 1.5); app.save('b', True)\n"), "None 5\n");
  EQUAL(run("from watch import app\nprint(app.load('n'), app.load('s'), app.load('f'), app.load('b'))\napp.save('n', None)\nprint(app.load('n', 'gone'))\n"), "7 text 1.5 True\ngone\n");
  CHECK(std::filesystem::exists(folder() / "Data" / "test.json"));
}

TEST(scriptsUseTheRestOfTheWatch) {
  robot::start();
  host::state().acceleration = {0, 0, -1};
  const std::string text = run(R"py(from watch import audio, dsp, files, maths, motion, net, system
import array
print(system.version(), system.cpu_mhz() > 0, sorted(system.memory()))
x, y, z = motion.acceleration()
print(round(x), round(y), round(z), round(motion.pitch()), round(motion.roll()))
old = system.brightness()
print(system.brightness(33), old != 33)
audio.tone(440, 50)
print(audio.volume(41), net.is_connected())
print(maths.evaluate("2sin(30) + 3"), maths.solve("x^2 = 4"), maths.linear([[2, 0], [0, 4]], [2, 2]))
lines = None
wave = array.array('h', (int(8000 * maths.evaluate("sin(x)", 360 * 500 * i / 22050)) for i in range(2048)))
lines = dsp.spectrum(wave)
print(round(dsp.pitch(wave)), round(dsp.level(wave)), max(range(1024), key=lambda i: lines[i]))
print(dsp.smooth([0, 3, 0], 3), [round(v, 2) for v in dsp.statistics([1, 2, 3])])
print(audio.nothing) if hasattr(audio, 'nothing') else print('no such command')
system.notify("From a script", "Hello")
)py", 60000);
  CHECK(holds(text, "3.2.1 True ['external_free', 'internal_free', 'script_total', 'script_used']"));
  CHECK(holds(text, "0 0 -1 0 0\n33 True\n41 False\n4.0 [-2.0, 2.0] [1.0, 0.5]\n500 -15 46\n"));
  CHECK(holds(text, "[1.5, 1.0, 1.5] [2.0, 0.82, 1.0, 3.0]\nno such command"));
  CHECK(robot::system().settings.get().brightness != 33);  // Given back.
  CHECK(!robot::system().notifications.all().empty() && robot::system().notifications.all().front().title == "From a script");
  robot::system().notifications.clear();
  // Mistakes are explained.
  const std::string mistakes = run("from watch import display, audio\nfor f in (lambda: display.line(1, 2), lambda: display.clear('sky'), lambda: audio.tone('a'), lambda: display.text('x', 1, 2, wrong=3), lambda: display.scale(9)):\n  try: f()\n  except Exception as e: print(type(e).__name__, e)\nimport sys\nsys.exit()\n");
  CHECK(holds(mistakes, "TypeError line() needs x1") && holds(mistakes, "ValueError there is no colour called sky") && holds(mistakes, "TypeError frequency must be a number, not str") && holds(mistakes, "knows no wrong") && holds(mistakes, "ValueError pixels must be between 1 and 4"));
}

TEST(scriptsListenOnlyWithPermission) {
  robot::start();
  host::state().soundAround = 440;
  write("ear.py", "from watch import audio, dsp\ns = audio.listen(0.2)\nprint(len(s) // 2, round(dsp.pitch(s)))\n");
  open("ear.py");
  CHECK(robot::waitFor([] { return robot::sees("listen through the microphones"); }));
  CHECK(!robot::system().audio.isCapturing());
  robot::tapText("Allow now");
  CHECK(ends());
  CHECK(holds(output(), " 440\n"));
  CHECK(!robot::system().audio.isCapturing());
  write("net.py", "from watch import net\ntry: net.get('https://example.com/x')\nexcept OSError as e: print(e)\n");
  open("net.py");
  CHECK(robot::waitFor([] { return robot::sees("exchange data with the internet"); }));
  robot::back();  // No answer means no.
  CHECK(ends());
  CHECK(holds(output(), "not allowed to exchange data"));
}

TEST(scriptsInTheBackground) {
  robot::start();
  write("back.py", "import time\nfrom watch import app, clock, display, system\napp.background()\ncount = 0\ndef tick():\n  global count\n  count += 1\n  print(count)\n  if count == 60: app.exit()\nclock.every(20, tick)\napp.run()\ntry: display.show()\nexcept OSError as e: print(e)\n");
  open("back.py");
  robot::waitFor([] { return robot::sees("keep running when you leave it"); });
  robot::tapText("Allow now");
  robot::run(200);
  robot::home();
  const auto keepsAwake = [] { return std::string(robot::system().power.sleepObstacle() ? robot::system().power.sleepObstacle() : "") == "An application is busy"; };
  CHECK(robot::waitFor(keepsAwake) && scripts().isRunning());
  CHECK(ends());
  CHECK(!keepsAwake());
  CHECK(holds(output(), "60\nthe script is not on the screen"));
}

TEST(shellAnswersLineByLine) {
  robot::start();
  robot::open("scripts");
  robot::screenshot("scripts");
  robot::tapText("Shell");
  robot::waitFor([] { return scripts().session() && scripts().session()->state() == ScriptSession::State::Ready; });
  const auto enter = [](const std::string& text) {
    scripts().session()->enter(text + "\n");
    robot::waitFor([] { return scripts().session()->state() == ScriptSession::State::Ready; });
    robot::run(150);
  };
  robot::typeText("2+3");
  robot::pressKeypad(icons::enter);
  robot::run(300);
  CHECK(holds(output(), ">>> 2+3\n5\n"));
  enter("x = 20");
  enter("def f(a):\n  return a * x\n");
  enter("f(3)");
  enter("1/0");
  enter("print(x)");
  robot::screenshot("shell");
  CHECK(holds(output(), "60\n") && holds(output(), "ZeroDivisionError") && holds(output(), "20\n"));
  enter("help()");
  CHECK(holds(output(), "display:"));
  enter("from watch import display");
  enter("help(display.circle)");
  CHECK(holds(output(), "circle(x, y, radius, color=white, thickness=1)"));
  scripts().session()->enter("while True: pass\n");
  robot::run(300);
  CHECK(scripts().session()->state() == ScriptSession::State::Running);
  robot::tapText(icons::more);
  robot::screenshot("shell-menu");
  robot::tapText("Interrupt");
  CHECK(robot::waitFor([] { return scripts().session()->state() == ScriptSession::State::Ready; }));
  CHECK(holds(output(), "KeyboardInterrupt"));
  enter("x");  // Variables have survived.
  CHECK(holds(output(), "20\n"));
  robot::tapText(icons::more);
  robot::tapText("Reset Python");
  robot::waitFor([] { return scripts().isRunning() && scripts().session()->state() == ScriptSession::State::Ready; });
  enter("x");
  CHECK(holds(output(), "NameError"));
  robot::home();
  CHECK(ends());
}

TEST(scriptsFromNotepadAndFileExplorer) {
  robot::start();
  std::filesystem::remove_all(folder());
  write("Loop.py", "# name: Loop\nfor i in range(2):\n    print('round', i)\nboom()\n");
  robot::open("files", "/sdcard/Scripts");
  robot::holdText("Loop.py");
  robot::screenshot("files-script-menu");
  CHECK(robot::sees("Run") && robot::sees("Edit"));
  robot::tapText("Run");
  CHECK(ends());
  CHECK(holds(output(), "round 1") && robot::sees("in line 4"));
  robot::tapText("Edit");
  robot::run(500);
  robot::screenshot("notepad-script");
  CHECK(robot::sees("Loop.py"));
  robot::home();
  // Tapping the file shows it and does not run it.
  scripts().session()->console.clear();
  robot::open("files", "/sdcard/Scripts");
  robot::tapText("Loop.py");
  robot::run(400);
  robot::screenshot("script-page");
  CHECK(!scripts().isRunning() && robot::sees("Look at it before you run it"));
  robot::home();
  // One in the folder Apps appears in the launcher, and asks before its first start.
  write("Apps/Tiny.py", "# name: Tiny\n# icon: dice\n\"\"\"Says hello.\"\"\"\nprint('hello from tiny')\n");
  scripts().findApps();
  robot::waitFor([] { return !scripts().apps().empty(); });
  robot::system().shell.openLauncher();
  robot::run(300);
  robot::tapText("Tiny");
  CHECK(robot::waitFor([] { return robot::sees("Run Tiny?"); }));
  robot::tapText("Run", 1);
  CHECK(robot::waitFor([] { return scripts().session()->program.name == "Tiny.py" && !scripts().isRunning(); }));
  CHECK(holds(output(), "hello from tiny"));
  robot::system().shell.openLauncher();
  robot::run(300);
  robot::tapText("Tiny");
  robot::run(500);
  CHECK(!robot::sees("Run Tiny?"));
  robot::home();
}

TEST(scriptsLeaveNothingBehind) {
  robot::start();
  const auto runAll = [] {
    run("from watch import app, clock, display, motion, ui\ndisplay.clear('blue')\ndisplay.show()\nui.button('x', print)\nclock.every(10, lambda: None)\nmotion.on_motion(lambda x, y, z: None)\nf = open('left open.txt', 'w'); f.write('x')\nclock.after(80, app.exit)\napp.run()\n");
    run("x = [bytearray(1000) for i in range(300)]\n1/0\n");
    robot::home();
    robot::run(300);
  };
  for (int round = 0; round < 3; ++round) runAll();
  const size_t before = robot::interfaceMemory(), heapBefore = robot::otherMemory();
  for (int round = 0; round < 10; ++round) runAll();
  const size_t after = robot::interfaceMemory(), heapAfter = robot::otherMemory();
  printf("  after ten more rounds: interface memory %zu bytes, was %zu; other memory %zu KB, was %zu\n", after, before, heapAfter / 1024, heapBefore / 1024);
  CHECK(after <= before + 512);
  CHECK(heapAfter <= heapBefore + 16 * 1024);
}

// docs/SCRIPTING_API.md is made from the commands themselves: WRITE_REFERENCE=1 ui commandReference
TEST(commandReference) {
  const std::filesystem::path file = std::filesystem::path(__FILE__).parent_path() / "../../docs/SCRIPTING_API.md";
  const std::string wanted = "# Commands for scripts\n\nGenerated from the firmware. [SCRIPTING.md](SCRIPTING.md) explains how scripts work.\n\n"
                             "`from watch import display, touch` makes modules available. A parameter with `=` may be left out. All of them can be given by name: `display.text(\"Hi\", 10, 10, color=\"red\")`. Names that begin with a dot belong to what other commands return.\n" + CommandTable::reference();
  if (std::getenv("WRITE_REFERENCE")) std::ofstream(file, std::ios::binary) << wanted;
  std::stringstream written;
  written << std::ifstream(file, std::ios::binary).rdbuf();
  CHECK(written.str() == wanted);
}

TEST(exampleScriptsWork) {
  robot::start();
  std::filesystem::remove_all(folder());
  // They come with the watch, so they work without a card.
  host::state().cardInserted = false;
  robot::system().media.stop();  // It may still hold a file on the card.
  robot::system().files.unmountCard();
  for (const char* name : {"Hello.py", "Draw.py", "Bubble level.py", "Tally.py", "Catch.py", "Animation.py", "Timers.py"}) {
    open(std::string("/flash/files/Scripts/Examples/") + name);
    robot::run(900);
    robot::tap(200, 300);
    robot::drag(150, 350, 260, 360, 200);
    robot::run(300);
    if (robot::sees("Allow this?")) robot::tapText("Do not allow");
    robot::run(200);
    robot::screenshot(std::string("example-") + paths::stem(name));
    const std::string text = output();
    CHECK(text.find("Error") == std::string::npos);
    if (text.find("Error") != std::string::npos) printf("  %s: %s\n", name, text.c_str());
    scripts().stop();
    CHECK(ends());
  }
  host::state().cardInserted = true;
  CHECK(robot::waitFor([] {
    robot::system().files.pollCard();
    return robot::system().files.isCardAvailable();
  }));
  robot::home();
}

TEST(examplesAreOnInternalStorage) {
  robot::start();
  const std::filesystem::path example = "/flash/files/Scripts/Examples/Hello.py";
  robot::open("scripts");
  CHECK(robot::waitFor([] { return robot::sees("Examples, ready to run and to change"); }));
  robot::run(300);
  robot::screenshot("scripts");
  robot::home();
  std::ofstream(example, std::ios::app) << "\nprint('changed')\n";
  robot::open("scripts", example.string());
  CHECK(robot::waitFor([] { return robot::sees("Restore the example"); }));
  robot::screenshot("script-changed-example");
  robot::tapText("Add to the applications");
  CHECK(robot::waitFor([&] { return std::filesystem::exists(folder() / "Apps" / "Hello.py"); }));
  robot::run(300);
  // A firmware with a new version of the file leaves the changed one alone, and a deleted one stays away.
  JsonDocument record;
  CHECK(robot::system().store.load("builtin", record));
  record["version"] = 1;
  record["files"]["Scripts/Examples/Hello.py"] = 2;
  record["files"]["Scripts/Examples/Draw.py"] = 3;
  std::filesystem::remove("/flash/files/Scripts/Examples/Draw.py");
  robot::system().store.saveNow("builtin", record);
  installBuiltInFiles(robot::system().files, robot::system().store);
  std::stringstream now;
  now << std::ifstream(example).rdbuf();
  CHECK(now.str().find("changed") != std::string::npos);
  CHECK(!std::filesystem::exists("/flash/files/Scripts/Examples/Draw.py"));
  EQUAL(restoreBuiltInFiles(robot::system().files), 1);
  CHECK(std::filesystem::exists("/flash/files/Scripts/Examples/Draw.py"));
  robot::tapText("Restore the example");
  robot::tapText("Restore", 1);
  CHECK(robot::waitFor([] { return isUnchanged(robot::system().files, *findBuiltInFile("Scripts/Examples/Hello.py")); }));
  std::filesystem::remove_all(folder());
  scripts().findApps();
  robot::run(300);
  robot::home();
}
