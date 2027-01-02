#include "ScriptSession.h"

#include <algorithm>
#include <cstring>
#include <exception>

#include "../core/Log.h"
#include "../ui/Dialogs.h"

namespace cyborg {

namespace {

// Pointers are twice as wide on a PC, and frames grow with them.
constexpr uint32_t stackBytes = sizeof(void*) == 8 ? 512 * 1024 : 48 * 1024;
constexpr uint32_t stackForCommands = 7 * 1024;  // Of that, kept free for the C++ side of a command.
constexpr TaskConfig scriptTask{"script", stackBytes, 1, Core::System, true};
constexpr uint32_t restEveryMs = 60, hoggingMs = 1500, stopPatienceMs = 2500;
constexpr size_t mostEvents = 60, mostOpenFiles = 8, fileBlock = 4096;
constexpr const char* homeName = "Scripts";
constexpr const char* moduleFolder = "Modules";
constexpr const char* forbiddenFolder = "/flash/system";

std::string normalised(const std::string& path) {
  std::vector<std::string> parts;
  for (size_t at = 0; at < path.size();) {
    const size_t end = std::min(path.find('/', at), path.size());
    const std::string part = path.substr(at, end - at);
    at = end + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") {
      if (!parts.empty()) parts.pop_back();
      continue;
    }
    parts.push_back(part);
  }
  std::string result;
  for (const std::string& part : parts) result += "/" + part;
  return result.empty() ? "/" : result;
}

}  // namespace

ScriptSession* ScriptSession::running = nullptr;

const char* describe(ScriptPermission permission) {
  switch (permission) {
    case ScriptPermission::Internet:
      return "exchange data with the internet";
    case ScriptPermission::Files:
      return "use files outside the Scripts folder";
    case ScriptPermission::Microphone:
      return "listen through the microphones";
    case ScriptPermission::Bluetooth:
      return "look for and talk to Bluetooth devices";
    case ScriptPermission::Power:
      return "send the watch to sleep";
    case ScriptPermission::Background:
      return "keep running when you leave it, which uses battery";
  }
  return "";
}

// ---- Life of a script ----

ScriptSession::ScriptSession(System& owner, ScriptProgram toRun, const ScriptLimits& scriptLimits, std::function<void()> whenChanged)
    : program(std::move(toRun)), system(owner), limits(scriptLimits), changed(std::move(whenChanged)) {}

ScriptSession::~ScriptSession() { takeDown(); }

bool ScriptSession::start() {
  heap = allocateLarge<uint8_t>(memoryLimit());
  if (!heap) return false;
  running = this;
  startedAtMs = tickedAtMs = pausedAtMs = uptimeMs();
  if (task.start(scriptTask, enterTask, this)) return true;
  running = nullptr;
  heap.reset();
  return false;
}

// Nothing on this stack needs a destructor, because the task may be taken away at any point outside the C++ side.
void ScriptSession::enterTask(void* self) { static_cast<ScriptSession*>(self)->run(); }

void ScriptSession::run() {
  volatile char top = 0;
  if (!scriptBegin(heap.get(), memoryLimit(), const_cast<char*>(&top), stackBytes - stackForCommands)) {
    console.printLine("Not enough memory to start", ScriptConsole::Kind::Error);
    current = State::Failed;
  } else if (program.isShell) {
    while (!stopping) {
      current = State::Ready;
      announce();
      const std::string* next = nullptr;
      {
        LockGuard guard(mutex);
        if (!statements.empty()) next = &statements.front();
      }
      if (!next) {
        wake.take(100);
        continue;
      }
      current = State::Running;
      tickedAtMs = pausedAtMs = uptimeMs();
      announce();
      execute(*next, "<shell>", true);
      LockGuard guard(mutex);
      statements.pop_front();
    }
    current = State::Stopped;
  } else {
    execute(program.source, program.name, false);
    // A script that has set up buttons or timers goes on until it is closed, even without calling app.run().
    const bool hasMore = current == State::Done && !stopping && !hasLooped && (!timers.empty() || usesStage);
    if (hasMore) {
      static const std::string loop = "from watch import app\napp.run()\n";
      current = State::Running;
      execute(loop, "<events>", false);
    }
  }
  usedBytes = scriptHeapUsed();
  scriptEnd();
  endedAtMs = uptimeMs();
  hasFinished = true;
  system.loop.wake();
}

void ScriptSession::execute(const std::string& source, const std::string& name, bool isInteractive) {
  interrupted = false;
  leaves = false;
  const ScriptEnding ending = scriptExecute(source.data(), source.size(), name.c_str(), isInteractive);
  usedBytes = scriptHeapUsed();
  if (ending == ScriptFailed) {
    failedLine = scriptErrorLine();
    failedFile = scriptErrorFile();
  }
  if (ending == ScriptExited) hasLooped = true;
  if (!isInteractive) current = ending == ScriptFailed ? State::Failed : ending == ScriptStopped ? State::Stopped : State::Done;
}

void ScriptSession::enter(const std::string& statement) {
  {
    LockGuard guard(mutex);
    statements.push_back(statement);
  }
  wake.give();
}

void ScriptSession::interrupt() {
  if (current != State::Running) return;
  interrupted = true;
  scriptInterrupt();
  wake.give();
}

void ScriptSession::stop() {
  if (stopping.exchange(true)) return;
  stopAskedAtMs = uptimeMs();
  if (!hasFinished) scriptStop();
  wake.give();
}

uint32_t ScriptSession::runningMs() const { return (hasFinished ? endedAtMs.load() : uptimeMs()) - startedAtMs; }

bool ScriptSession::supervise() {
  if (!task.isStarted()) return false;
  if (hasFinished && task.hasEnded()) {
    finish();
    return false;
  }
  const uint32_t now = uptimeMs();
  if (guarded > 0 || current != State::Running) return true;
  // The interpreter is inside one long operation, such as raising a number to a huge power, and does not look up.
  // The idle task has to run now and then, or the watchdog of its core restarts the watch.
  if (now - tickedAtMs > hoggingMs) {
    if (stopping && now - stopAskedAtMs > stopPatienceMs && task.kill(&guarded)) {
      logWarning("script", "%s had to be ended by force", program.name.c_str());
      current = State::Stopped;
      endedAtMs = now;
      hasFinished = true;
      finish();
      return false;
    }
    const bool isOverdue = limits.longestSeconds > 0 && now - pausedAtMs > static_cast<uint32_t>(limits.longestSeconds) * 1000;
    if (isOverdue && !stopping) {
      console.printLine("Stopped: it computed for " + std::to_string(limits.longestSeconds) + " seconds without a pause.", ScriptConsole::Kind::Error);
      stop();
    }
    task.rest(12);
  }
  return true;
}

void ScriptSession::finish() {
  task.kill();
  heap.reset();
  if (running == this) running = nullptr;
  if (hasQuestion) ui::dialogs::closeAll();
  for (auto action = cleanUps.rbegin(); action != cleanUps.rend(); ++action) (*action)();
  cleanUps.clear();
  sensors.reset();
  gadgets.reset();
  awake.reset();
  busy.reset();
  if (!openFiles.empty()) {
    const auto left = std::make_shared<std::map<int, OpenedFile>>(std::move(openFiles));
    openFiles.clear();
    system.fileJobs.submit([left] {
      for (auto& [number, opened] : *left) {
        if (opened.isDirty) opened.file.write(opened.buffer.data(), opened.buffer.size());
        opened.file.close();
      }
    });
  }
  if (changed) changed();
}

// For the case that the session is dropped while the script still runs, which only happens when the watch shuts down.
void ScriptSession::takeDown() {
  changed = nullptr;
  if (!task.isStarted()) return;
  stop();
  for (int waited = 0; waited < 3000 && !(hasFinished && task.hasEnded()); waited += 10) {
    system.loop.drain();
    sleepMs(10);
  }
  finish();
}

void ScriptSession::announce() {
  if (isAnnounced.exchange(true)) return;
  system.loop.post([this] {
    if (running != this) return;
    isAnnounced = false;
    if (changed) changed();
  });
}

void ScriptSession::attach(ScriptStage* shownStage) {
  stage = shownStage;
  if (!stage) {
    widgets.clear();
    awake.reset();
    return;
  }
  stageResized();
  if (shown) stage->showPicture(&picture);
}

void ScriptSession::stageResized() {
  if (!stage) return;
  stageSize = stage->width() << 16 | stage->height();
  if (resizeCallback >= 0) post(resizeCallback, {stage->width() / pixelSize, stage->height() / pixelSize}, true);
}

void ScriptSession::touched(int x, int y, bool isDown) {
  const int column = x / pixelSize, row = y / pixelSize;
  const bool wasDown = touch.isDown.exchange(isDown);
  const bool hasMoved = touch.x != column || touch.y != row;
  touch.x = column;
  touch.y = row;
  if (isDown && !wasDown) {
    touch.startX = x;
    touch.startY = y;
    touch.startMs = uptimeMs();
    return post(touch.press, {column, row});
  }
  if (isDown) {
    if (hasMoved) post(touch.move, {column, row}, true);
    return;
  }
  if (!wasDown) return;
  post(touch.release, {column, row});
  const int dx = x - touch.startX, dy = y - touch.startY;
  const uint32_t held = uptimeMs() - touch.startMs;
  if (std::abs(dx) < 20 && std::abs(dy) < 20 && held < 600) post(touch.tap, {column, row});
  if (std::max(std::abs(dx), std::abs(dy)) > 60 && held < 900) post(touch.swipe, {std::abs(dx) > std::abs(dy) ? (dx > 0 ? "right" : "left") : dy > 0 ? "down" : "up"});
}

// ---- Between the tasks ----

ScriptSession::Guarded::Guarded() {
  if (running) ++running->guarded;
}
ScriptSession::Guarded::~Guarded() {
  if (!running) return;
  running->tickedAtMs = uptimeMs();
  --running->guarded;
}

void ScriptSession::onInterface(const std::function<void()>& work) {
  // Shared, because the other task may still be busy with the signal when this one has already gone on.
  const auto done = std::make_shared<Signal>();
  std::exception_ptr failure;
  system.loop.post([&work, &failure, done] {
    try {
      work();
    } catch (...) {
      failure = std::current_exception();
    }
    done->give();
  });
  done->take();
  pausedAtMs = uptimeMs();
  if (failure) std::rethrow_exception(failure);
}

void ScriptSession::onJobs(JobRunner& jobs, const std::function<void()>& work) {
  const auto done = std::make_shared<Signal>();
  std::exception_ptr failure;
  jobs.submit([&work, &failure, done] {
    try {
      work();
    } catch (...) {
      failure = std::current_exception();
    }
    done->give();
  });
  done->take();
  pausedAtMs = uptimeMs();
  if (failure) std::rethrow_exception(failure);
}

void ScriptSession::whileVisible(const std::function<void(ScriptStage&)>& work) {
  onInterface([&] {
    if (!stage) throw ScriptError{ScriptOsError, program.isShell ? "the shell has no screen for this" : "the script is not on the screen"};
    work(*stage);
  });
}

void ScriptSession::onStage(const std::function<void(ScriptStage&)>& work) {
  whileVisible([&](ScriptStage& target) {
    usesStage = true;
    work(target);
  });
}

void ScriptSession::waitForSignal(const std::function<void(std::function<void()>)>& begin) {
  const auto done = std::make_shared<Signal>();
  begin([done] { done->give(); });
  while (!done->take(50)) {
    pausedAtMs = uptimeMs();
    if (stopping || interrupted) throw ScriptError{ScriptRuntimeError, "interrupted"};
  }
  pausedAtMs = uptimeMs();
}

void ScriptSession::require(ScriptPermission permission, const std::string& detail) {
  bool isKnown = false;
  onInterface([&] { isKnown = isAllowed && isAllowed(permission); });
  if (isKnown) return;
  const auto answer = waitFor<bool>([&](std::shared_ptr<bool> allowed, std::function<void()> done) {
    system.loop.post([this, permission, detail, allowed, done] {
      if (!askUser || running != this) return done();
      askUser(permission, detail, [allowed, done](bool isAllowed) {
        *allowed = isAllowed;
        done();
      });
    });
  });
  if (!*answer) throw ScriptError{ScriptOsError, std::string("not allowed to ") + describe(permission)};
}

void ScriptSession::post(int callback, std::vector<ScriptArgument> arguments, bool isLatest) {
  if (callback < 0) return;
  {
    LockGuard guard(mutex);
    if (isLatest) {
      const auto waiting = std::find_if(events.begin(), events.end(), [callback](const QueuedEvent& event) { return event.callback == callback; });
      if (waiting != events.end()) {
        waiting->arguments = std::move(arguments);
        return;
      }
    }
    if (events.size() >= mostEvents) events.pop_front();
    events.push_back({callback, std::move(arguments)});
  }
  wake.give();
}

// ---- Waiting ----

int ScriptSession::addTimer(uint32_t milliseconds, int callback, bool repeats) {
  if (timers.size() >= 32) throw ScriptError{ScriptRuntimeError, "too many timers"};
  milliseconds = std::max<uint32_t>(repeats ? 5 : 0, milliseconds);
  timers.push_back({++lastTimer, callback, uptimeMs() + milliseconds, milliseconds, repeats});
  return lastTimer;
}

void ScriptSession::removeTimer(int timer) {
  for (const Timer& known : timers) {
    if (known.id == timer) unwanted.push_back(known.callback);
  }
  std::erase_if(timers, [timer](const Timer& known) { return known.id == timer; });
}

void ScriptSession::releaseLater(int callback) {
  if (callback >= 0) unwanted.push_back(callback);
}

int ScriptSession::nextEvent(ScriptEvent& event, uint32_t startedMs, uint32_t durationMs) {
  for (const int callback : unwanted) {
    {
      LockGuard guard(mutex);
      std::erase_if(events, [callback](const QueuedEvent& waiting) { return waiting.callback == callback; });
    }
    scriptForget(callback);
  }
  unwanted.clear();
  const uint32_t now = uptimeMs();
  pausedAtMs = now;
  if (stopping || interrupted) {
    interrupted = false;
    return -1;
  }
  bool hasEvent = false;
  uint32_t patience = 25;
  const auto due = std::min_element(timers.begin(), timers.end(), [now](const Timer& a, const Timer& b) { return static_cast<int32_t>(a.dueMs - now) < static_cast<int32_t>(b.dueMs - now); });
  if (due != timers.end()) {
    const auto left = static_cast<int32_t>(due->dueMs - now);
    if (left <= 0) {
      delivered = {due->callback, {}};
      hasEvent = true;
      if (due->repeats) {
        due->dueMs += due->periodMs;
        if (static_cast<int32_t>(due->dueMs - now) < 0) due->dueMs = now + due->periodMs;  // Never catch up in a burst.
      } else {
        unwanted.push_back(due->callback);
        timers.erase(due);
      }
    } else {
      patience = std::min<uint32_t>(patience, static_cast<uint32_t>(left));
    }
  }
  if (!hasEvent) {
    LockGuard guard(mutex);
    if (!events.empty()) {
      delivered = std::move(events.front());
      events.pop_front();
      hasEvent = true;
    }
  }
  if (hasEvent) {
    event.callback = delivered.callback;
    event.count = std::min<int>(scriptEventArguments, static_cast<int>(delivered.arguments.size()));
    for (int index = 0; index < event.count; ++index) {
      const ScriptArgument& argument = delivered.arguments[static_cast<size_t>(index)];
      event.arguments[index] = {argument.type, argument.number, argument.text.data(), argument.text.size()};
    }
    return 1;
  }
  const bool isEndless = durationMs == scriptForever;
  hasLooped |= isEndless;
  if (isEndless && leaves.exchange(false)) return 0;
  const uint32_t waited = now - startedMs;
  if (!isEndless && waited >= durationMs) return 0;
  if (!isEndless) patience = std::min(patience, durationMs - waited);
  wake.take(patience);
  return -1;
}

void ScriptSession::tick() {
  const uint32_t now = uptimeMs();
  tickedAtMs = now;
  if (limits.longestSeconds > 0 && now - pausedAtMs > static_cast<uint32_t>(limits.longestSeconds) * 1000 && !stopping) {
    console.printLine("Stopped: it computed for " + std::to_string(limits.longestSeconds) + " seconds without a pause.", ScriptConsole::Kind::Error);
    announce();
    stop();
  }
  static uint32_t restedAtMs = 0;
  if (now - restedAtMs < restEveryMs) return;
  sleepMs(2);  // Whatever else core 0 has to do comes first.
  restedAtMs = uptimeMs();
}

void ScriptSession::print(const char* text, size_t length, bool isError) {
  console.print(text, length, isError ? ScriptConsole::Kind::Error : ScriptConsole::Kind::Output);
  announce();
}

// ---- Drawing ----

int ScriptSession::stageWidth() {
  if (stageSize == 0) onStage([](ScriptStage&) {});
  return (stageSize >> 16) / pixelSize;
}

int ScriptSession::stageHeight() {
  if (stageSize == 0) onStage([](ScriptStage&) {});
  return (stageSize & 0xFFFF) / pixelSize;
}

void ScriptSession::setCanvasScale(int scale) { pixelSize = scale; }

Painter ScriptSession::canvas() {
  const int width = stageWidth(), height = stageHeight();
  if (!drawn || width != canvasWidth || height != canvasHeight) {
    onStage([&](ScriptStage& target) {
      target.showPicture(nullptr);
      const size_t pixels = static_cast<size_t>(width) * height;
      drawn = allocateLarge<uint16_t>(pixels);
      shown = allocateLarge<uint16_t>(pixels);
      canvasWidth = canvasHeight = 0;
      if (!drawn || !shown) {
        drawn.reset();
        shown.reset();
        throw ScriptError{ScriptMemoryError, "not enough memory for the picture"};
      }
      canvasWidth = width;
      canvasHeight = height;
      std::fill_n(drawn.get(), pixels, 0);
      std::fill_n(shown.get(), pixels, 0);
      picture = {};
      picture.header.magic = LV_IMAGE_HEADER_MAGIC;
      picture.header.cf = LV_COLOR_FORMAT_RGB565;
      picture.header.w = static_cast<uint32_t>(width);
      picture.header.h = static_cast<uint32_t>(height);
      picture.header.stride = static_cast<uint32_t>(width) * 2;
      picture.data = reinterpret_cast<const uint8_t*>(shown.get());
      picture.data_size = static_cast<uint32_t>(pixels * 2);
      target.showPicture(&picture);
    });
  }
  return Painter(drawn.get(), canvasWidth, canvasHeight);
}

void ScriptSession::present() {
  canvas();
  std::memcpy(shown.get(), drawn.get(), static_cast<size_t>(canvasWidth) * canvasHeight * 2);
  onStage([](ScriptStage& target) { target.refreshPicture(); });
}

// ---- Files ----

std::string ScriptSession::scriptsFolder(const FileService& files) { return paths::join(files.defaultFolder(), homeName); }

std::vector<std::string> ScriptSession::scriptsFolders(const FileService& files) {
  std::vector<std::string> folders;
  for (const StorageVolume& volume : files.volumes()) folders.push_back(paths::join(volume.root, homeName));
  return folders;
}

std::string ScriptSession::homeFolder() const {
  const StorageVolume* volume = program.path.empty() ? nullptr : system.files.volumeOf(program.path);
  return volume ? paths::join(volume->root, homeName) : scriptsFolder(system.files);
}

std::string ScriptSession::sharedPath(const std::string& path) {
  std::vector<std::string> folders = scriptsFolders(system.files);
  folders.insert(folders.begin(), homeFolder());
  for (const std::string& home : folders) {
    const std::string full = normalised(home + "/" + moduleFolder + "/" + path);
    if (system.files.exists(full)) return full;
  }
  return "";
}

std::string ScriptSession::folder() const { return program.path.empty() ? scriptsFolder(system.files) : paths::parent(program.path); }

std::string ScriptSession::privateName() const { return program.path.empty() ? "shell" : paths::stem(program.path); }

std::string ScriptSession::pathOf(const std::string& path, bool changesFiles) {
  if (path.find('\0') != std::string::npos) throw ScriptError{ScriptValueError, "a path cannot contain a zero byte"};
  const std::string full = normalised(!path.empty() && path[0] == '/' ? path : folder() + "/" + path);
  const StorageVolume* volume = nullptr;
  for (const StorageVolume& known : system.files.volumes()) {
    if (paths::isInside(full, known.root)) volume = system.files.volumeOf(full);
  }
  if (!volume) throw ScriptError{ScriptOsError, "there is no storage at " + full};
  // Settings, passwords of networks and what other applications have saved.
  std::string lower = full;
  std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (paths::isInside(lower, forbiddenFolder)) throw ScriptError{ScriptOsError, "this folder belongs to the system"};
  const bool isAtHome = paths::isInside(full, paths::join(volume->root, homeName)) || (!changesFiles && !program.path.empty() && paths::isInside(full, folder()));
  if (!isAtHome) require(ScriptPermission::Files, full);
  return full;
}

int ScriptSession::kindOfPath(const std::string& path) {
  try {
    const auto kindOf = [&](const std::string& full) {
      FileInfo info;
      FileError error = FileError::Failed;
      onFiles([&] { error = system.files.info(full, info); });
      return error != FileError::None ? 0 : info.isFolder ? 1 : 2;
    };
    const int kind = kindOf(pathOf(path, false));
    if (kind != 0 || (!path.empty() && path[0] == '/')) return kind;
    std::string shared;
    onFiles([&] { shared = sharedPath(path); });
    return shared.empty() ? 0 : kindOf(pathOf(shared, false));
  } catch (const ScriptError&) {
    return 0;
  }
}

int ScriptSession::openFile(const std::string& path, const std::string& mode, std::string& message) {
  OpenedFile opened;
  opened.reads = mode.find('r') != std::string::npos || mode.find('+') != std::string::npos || mode.find_first_of("wa") == std::string::npos;
  opened.appends = mode.find('a') != std::string::npos;
  opened.writes = opened.appends || mode.find_first_of("w+") != std::string::npos;
  const bool isNew = mode.find('w') != std::string::npos;
  try {
    if (openFiles.size() >= mostOpenFiles) throw ScriptError{ScriptOsError, "too many open files"};
    opened.path = pathOf(path, opened.writes);
    onFiles([&] {
      FileService& files = system.files;
      if (!opened.writes) {
        if (!files.exists(opened.path) && path[0] != '/') {
          const std::string shared = sharedPath(path);
          if (!shared.empty()) opened.path = shared;
        }
        opened.file = files.open(opened.path);
      } else {
        const bool exists = files.exists(opened.path);
        if (files.isLeased(opened.path)) throw ScriptError{ScriptOsError, "another application uses " + path};
        if (!exists && !isNew && !opened.appends) throw ScriptError{ScriptOsError, "there is no file " + path};
        LargeVector<char> content;
        // Opening for writing empties a file, so what should stay is written again.
        if (exists && !isNew && files.read(opened.path, content, 4 * 1024 * 1024) != FileError::None) throw ScriptError{ScriptOsError, path + " is too large to be changed"};
        opened.file = files.open(opened.path, true);
        if (opened.file && !content.empty() && !opened.file.write(content.data(), content.size())) throw ScriptError{ScriptOsError, "the storage is full"};
        if (opened.file && !opened.appends && !isNew) opened.file.seek(0);
        opened.start = opened.appends ? static_cast<uint32_t>(content.size()) : 0;
      }
      if (!opened.file) throw ScriptError{ScriptOsError, files.exists(opened.path) ? "cannot open " + path : "there is no file " + path};
    });
  } catch (const ScriptError& error) {
    message = error.message;
    return -1;
  }
  openFiles[++lastFile] = std::move(opened);
  return lastFile;
}

bool ScriptSession::flushFile(OpenedFile& opened) {
  if (!opened.isDirty) return true;
  bool isWritten = false;
  onFiles([&] { isWritten = opened.file.write(opened.buffer.data(), opened.buffer.size()); });
  opened.start += static_cast<uint32_t>(opened.buffer.size());
  opened.buffer.clear();
  opened.position = 0;
  opened.isDirty = false;
  return isWritten;
}

int ScriptSession::readFile(int file, void* buffer, size_t length) {
  const auto known = openFiles.find(file);
  if (known == openFiles.end() || !known->second.reads) return -1;
  OpenedFile& opened = known->second;
  if (!flushFile(opened)) return -1;
  auto* target = static_cast<char*>(buffer);
  size_t done = 0;
  while (done < length) {
    if (opened.position == opened.buffer.size()) {
      opened.start += static_cast<uint32_t>(opened.buffer.size());
      opened.buffer.resize(fileBlock);
      size_t received = 0;
      onFiles([&] { received = opened.file.read(opened.buffer.data(), fileBlock); });
      opened.buffer.resize(received);
      opened.position = 0;
      if (received == 0) break;
    }
    const size_t count = std::min(length - done, opened.buffer.size() - opened.position);
    std::memcpy(target + done, opened.buffer.data() + opened.position, count);
    opened.position += count;
    done += count;
  }
  return static_cast<int>(done);
}

int ScriptSession::writeFile(int file, const void* data, size_t length) {
  const auto known = openFiles.find(file);
  if (known == openFiles.end() || !known->second.writes) return -1;
  OpenedFile& opened = known->second;
  if (!opened.isDirty && !opened.buffer.empty()) {  // What was read ahead is not where writing goes on.
    const uint32_t place = opened.start + static_cast<uint32_t>(opened.position);
    onFiles([&] { opened.file.seek(place); });
    opened.start = place;
    opened.buffer.clear();
    opened.position = 0;
  }
  const auto* bytes = static_cast<const char*>(data);
  opened.buffer.insert(opened.buffer.end(), bytes, bytes + length);
  opened.isDirty = true;
  if (opened.buffer.size() >= fileBlock && !flushFile(opened)) return -1;
  return static_cast<int>(length);
}

long ScriptSession::seekFile(int file, long offset, int origin) {
  const auto known = openFiles.find(file);
  if (known == openFiles.end() || !flushFile(known->second)) return -1;
  OpenedFile& opened = known->second;
  const long here = static_cast<long>(opened.start + opened.position);
  if (origin == 1 && offset == 0) return here;
  long target = offset;
  bool isDone = false;
  onFiles([&] {
    if (origin == 1) target += here;
    if (origin == 2) target += static_cast<long>(std::max<uint32_t>(opened.file.size(), opened.start));
    isDone = target >= 0 && opened.file.seek(static_cast<uint32_t>(target));
  });
  opened.buffer.clear();
  opened.position = 0;
  opened.start = static_cast<uint32_t>(std::max(0L, target));
  return isDone ? target : -1;
}

bool ScriptSession::closeFile(int file) {
  const auto known = openFiles.find(file);
  if (known == openFiles.end()) return true;
  const bool isWritten = flushFile(known->second);
  const bool hasWritten = known->second.writes;
  onFiles([&] { known->second.file.close(); });
  openFiles.erase(known);
  if (hasWritten) system.events.post({EventType::FilesChanged});
  return isWritten;
}

}  // namespace cyborg
