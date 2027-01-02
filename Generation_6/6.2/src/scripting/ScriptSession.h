#pragma once

#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "../core/System.h"
#include "../graphics/Painter.h"
#include "../media/ImageDecoder.h"
#include "Command.h"
#include "ScriptConsole.h"

namespace cyborg {

enum class ScriptPermission : uint8_t { Internet, Files, Microphone, Bluetooth, Power, Background };
const char* describe(ScriptPermission permission);  // "use the microphone"

struct ScriptProgram {
  std::string name;                    // Shown to the user.
  std::string path;                    // Empty for the shell.
  std::string source;
  std::vector<std::string> arguments;
  bool isShell = false;
};

struct ScriptLimits {
  size_t memoryKb = 512;
  int longestSeconds = 60;             // Of computing without a pause; zero for no limit.
};

// Where a script shows things. Implemented by the page that runs it; every method belongs to the interface task.
class ScriptStage {
 public:
  virtual ~ScriptStage() = default;
  virtual lv_obj_t* panel() = 0;                              // For widgets. Appears with its first use.
  virtual void showPicture(const lv_image_dsc_t* image) = 0;  // The script's canvas; null when it goes away.
  virtual void refreshPicture() = 0;
  virtual void setTitle(const std::string& text) = 0;
  virtual void setFullscreen(bool isFull) = 0;
  virtual void setOrientation(OrientationLock lock) = 0;
  virtual int width() const = 0;                              // Of the space the canvas can fill.
  virtual int height() const = 0;
  virtual void leave() = 0;                                   // Closes the page.
};

// One value on its way from the interface to a function of the script.
struct ScriptArgument {
  ScriptType type = ScriptNone;
  double number = 0;
  std::string text;
  ScriptArgument() = default;
  ScriptArgument(int value) : type(ScriptInt), number(value) {}
  ScriptArgument(double value) : type(ScriptFloat), number(value) {}
  ScriptArgument(bool value) : type(ScriptBool), number(value) {}
  ScriptArgument(std::string value) : type(ScriptText), text(std::move(value)) {}
  ScriptArgument(const char* value) : type(ScriptText), text(value) {}
};

// A running script: the interpreter on a task of its own, what the script has opened, and the way back and forth
// between that task and the rest of the system. Commands run on the script's task and hand over everything that
// belongs to the interface or touches files.
class ScriptSession {
 public:
  enum class State : uint8_t { Running, Ready, Done, Failed, Stopped };  // Ready: the shell waits for the next line.

  ScriptSession(System& owner, ScriptProgram toRun, const ScriptLimits& scriptLimits, std::function<void()> whenChanged);
  ~ScriptSession();
  ScriptSession(const ScriptSession&) = delete;
  ScriptSession& operator=(const ScriptSession&) = delete;

  // ---- For the interface ----

  bool start();
  void enter(const std::string& statement);  // Shell only.
  void interrupt();                          // As Ctrl+C does; the script may catch it.
  void stop();                               // For good. Returns at once.
  bool supervise();                          // Called on every pass of the main loop. False once everything has been taken down.
  State state() const { return current; }
  bool isStopping() const { return stopping; }
  int errorLine() const { return failedLine; }
  std::string errorFile() const { return failedFile; }
  uint32_t runningMs() const;
  size_t memoryUsed() const { return usedBytes; }
  size_t memoryLimit() const { return limits.memoryKb * 1024; }
  const ScriptProgram program;
  ScriptConsole console;
  void attach(ScriptStage* shownStage);      // Null when its page goes away.
  void stageResized();
  void touched(int x, int y, bool isDown);   // On the stage, in screen pixels.
  bool mayRunInBackground = false;
  bool usesStage = false;                    // Has drawn something or made a widget.
  bool hasQuestion = false;                  // A dialog of the script is open.
  std::function<bool(ScriptPermission)> isAllowed;                                                   // Decided earlier.
  std::function<void(ScriptPermission, const std::string& detail, std::function<void(bool)>)> askUser;  // Null when nobody can be asked.
  std::vector<std::function<void()>> cleanUps;  // Undo what commands have started; run when the script ends.

  // ---- For commands, on the script's task ----

  System& system;
  void onInterface(const std::function<void()>& work);  // Waits until it has been done.
  void onJobs(JobRunner& jobs, const std::function<void()>& work);      // The same on a background task.
  void onFiles(const std::function<void()>& work) { onJobs(system.fileJobs, work); }  // The one that owns the files.
  void whileVisible(const std::function<void(ScriptStage&)>& work);  // As onInterface(). An error when there is no page.
  void onStage(const std::function<void(ScriptStage&)>& work);       // The same, for what stays on the page.
  // Waits for an answer that may take long. Ends early when the script is stopped.
  template <typename T>
  std::shared_ptr<T> waitFor(const std::function<void(std::shared_ptr<T>, std::function<void()> done)>& begin) {
    auto result = std::make_shared<T>();
    waitForSignal([&](std::function<void()> done) { begin(result, std::move(done)); });
    return result;
  }
  void require(ScriptPermission permission, const std::string& detail = "");
  bool canAsk() const { return static_cast<bool>(askUser); }  // Interface task only.
  // The full path of a file a script may use. Relative ones start at the folder of the script.
  std::string pathOf(const std::string& path, bool changesFiles);
  std::string folder() const;                           // Of the script.
  static std::string scriptsFolder(const FileService& files);  // For new scripts: on the card when there is one.
  static std::vector<std::string> scriptsFolders(const FileService& files);  // On the card and on internal storage.
  std::string homeFolder() const;                       // The one on the storage that the script lies on.
  std::string sharedPath(const std::string& path);      // Of a module that all scripts may import, or empty.
  std::string privateName() const;                      // Tells its saved data from that of other scripts.

  int nextEvent(ScriptEvent& event, uint32_t startedMs, uint32_t durationMs);
  void exitWait() { leaves = true; }                    // Ends app.run().
  int addTimer(uint32_t milliseconds, int callback, bool repeats);
  void removeTimer(int timer);
  void releaseLater(int callback);                      // Forgets a function the next time it is safe.
  // From any task. With isLatest, an event that is still waiting for the same function is replaced.
  void post(int callback, std::vector<ScriptArgument> arguments, bool isLatest = false);

  Painter canvas();                                     // Makes it when there is none yet.
  void present();
  void setCanvasScale(int scale);
  int canvasScale() const { return pixelSize; }
  int stageWidth();
  int stageHeight();
  int resizeCallback = -1;

  // The finger on the canvas. Positions count in the canvas's own pixels.
  struct Touch {
    std::atomic<bool> isDown{false};
    std::atomic<int> x{0}, y{0};
    std::atomic<int> press{-1}, release{-1}, move{-1}, tap{-1}, swipe{-1};  // Functions of the script.
    int startX = 0, startY = 0;
    uint32_t startMs = 0;
  } touch;

  std::map<uint32_t, std::shared_ptr<DecodedImage>> images;
  uint32_t nextObject = 1;
  std::map<uint32_t, lv_obj_t*> widgets;                // Interface task only.
  std::shared_ptr<void> sensors, gadgets, awake, busy;        // What the command files keep for themselves.

  // ---- For the interpreter ----

  void tick();
  void print(const char* text, size_t length, bool isError);
  int openFile(const std::string& path, const std::string& mode, std::string& message);
  int readFile(int file, void* buffer, size_t length);
  int writeFile(int file, const void* data, size_t length);
  long seekFile(int file, long offset, int origin);
  bool closeFile(int file);
  int kindOfPath(const std::string& path);

  static ScriptSession* active() { return running; }
  // Marks a stretch in which the script's task is in C++ code and must not be ended.
  struct Guarded {
    Guarded();
    ~Guarded();
  };

 private:
  struct OpenedFile {
    OpenFile file;
    bool reads = false, writes = false, appends = false;
    LargeVector<char> buffer;
    size_t position = 0;               // In the buffer.
    bool isDirty = false;
    uint32_t start = 0;                // Of the buffer in the file.
    std::string path;
  };
  struct Timer {
    int id;
    int callback;
    uint32_t dueMs, periodMs;
    bool repeats;
  };
  struct QueuedEvent {
    int callback;
    std::vector<ScriptArgument> arguments;
  };

  static void enterTask(void* self);
  void run();
  void execute(const std::string& source, const std::string& name, bool isInteractive);
  void waitForSignal(const std::function<void(std::function<void()>)>& begin);
  void announce();
  void finish();
  void takeDown();
  bool flushFile(OpenedFile& opened);

  static ScriptSession* running;

  ScriptLimits limits;
  std::function<void()> changed;
  std::atomic<State> current{State::Running};
  bool hasLooped = false;  // After app.run() or sys.exit(), the end of the script is its end.
  std::atomic<bool> stopping{false}, interrupted{false}, leaves{false}, hasFinished{false}, isAnnounced{false};
  std::atomic<int> guarded{0};
  std::atomic<uint32_t> tickedAtMs{0}, pausedAtMs{0};
  uint32_t startedAtMs = 0;
  std::atomic<uint32_t> endedAtMs{0};
  uint32_t stopAskedAtMs = 0;
  std::atomic<size_t> usedBytes{0};
  int failedLine = 0;
  std::string failedFile;

  ControlledTask task;
  HeapArray<uint8_t> heap;

  Mutex mutex;
  Signal wake;
  std::deque<QueuedEvent> events;
  std::deque<std::string> statements;
  std::vector<int> unwanted;           // Functions to forget.
  std::vector<Timer> timers;
  int lastTimer = 0;
  QueuedEvent delivered;               // Keeps the texts of the event the interpreter is looking at.

  ScriptStage* stage = nullptr;        // Interface task only.
  std::atomic<int> stageSize{0};       // Width and height in one number, for the script's task.
  int pixelSize = 1;
  int canvasWidth = 0, canvasHeight = 0;
  HeapArray<uint16_t> drawn, shown;
  lv_image_dsc_t picture{};

  std::map<int, OpenedFile> openFiles;
  int lastFile = 0;
};

}  // namespace cyborg
