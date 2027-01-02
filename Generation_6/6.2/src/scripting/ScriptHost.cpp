// What the interpreter calls. Everything here runs on the script's task.
#include <esp_random.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "ScriptSession.h"

using cyborg::CommandTable;
using cyborg::ScriptSession;

namespace {
// C code cannot pass exceptions on.
template <typename Work, typename Result>
Result protect(Result fallback, Work work) {
  const ScriptSession::Guarded guard;
  ScriptSession* session = ScriptSession::active();
  if (!session) return fallback;
  try {
    return work(*session);
  } catch (...) {
    return fallback;
  }
}
}  // namespace

extern "C" {

int hostFindGroup(const char* name) { return CommandTable::findGroup(name); }
int hostFindCommand(int group, const char* name) { return CommandTable::findCommand(group, name); }
const char* hostGroupName(int group) { return CommandTable::groups()[static_cast<size_t>(group)].name; }
const char* hostCommandName(int command) { return CommandTable::commandOf(command).name; }
int hostGroupCount(void) { return static_cast<int>(CommandTable::groups().size()); }
bool hostIsModule(int group) { return CommandTable::groups()[static_cast<size_t>(group)].isModule; }

void hostInvoke(int command, uint32_t object, size_t positional, size_t named, const ScriptValue* arguments, ScriptOutcome* outcome) {
  const ScriptSession::Guarded guard;
  if (ScriptSession* session = ScriptSession::active()) CommandTable::invoke(*session, command, object, positional, named, arguments, *outcome);
}

void hostRelease(int group, uint32_t object) {
  protect(0, [&](ScriptSession& session) {
    if (const auto release = CommandTable::groups()[static_cast<size_t>(group)].release) release(session, object);
    return 0;
  });
}

void hostHelp(int group, int command) {
  protect(0, [&](ScriptSession& session) {
    std::string text;
    if (group >= 0 || command >= 0) {
      text = CommandTable::describe(group, command);
    } else {
      text = "Modules of the watch:\n";
      for (const cyborg::CommandGroup& known : CommandTable::groups()) {
        if (known.isModule) text += std::string("  ") + known.name + ": " + known.help + "\n";
      }
      text += "Use them with: from watch import display\nhelp(display) lists the commands of a module,\nhelp(display.circle) explains one.\n";
    }
    session.print(text.data(), text.size(), false);
    return 0;
  });
}

void hostTick(void) {
  protect(0, [](ScriptSession& session) { return session.tick(), 0; });
}
int hostNextEvent(ScriptEvent* event, uint32_t startedMs, uint32_t durationMs) {
  return protect(0, [&](ScriptSession& session) { return session.nextEvent(*event, startedMs, durationMs); });
}
void hostPrint(const char* text, size_t length, bool isError) {
  protect(0, [&](ScriptSession& session) { return session.print(text, length, isError), 0; });
}

int hostPathKind(const char* path) {
  return protect(0, [&](ScriptSession& session) { return session.kindOfPath(path); });
}
int hostOpen(const char* path, const char* mode, char* message, size_t messageBytes) {
  return protect(-1, [&](ScriptSession& session) {
    std::string problem;
    const int file = session.openFile(path, mode, problem);
    if (file < 0) std::snprintf(message, messageBytes, "%s", problem.c_str());
    return file;
  });
}
int hostRead(int file, void* buffer, size_t length) {
  return protect(-1, [&](ScriptSession& session) { return session.readFile(file, buffer, length); });
}
int hostWrite(int file, const void* data, size_t length) {
  return protect(-1, [&](ScriptSession& session) { return session.writeFile(file, data, length); });
}
long hostSeek(int file, long offset, int origin) {
  return protect(-1L, [&](ScriptSession& session) { return session.seekFile(file, offset, origin); });
}
bool hostClose(int file) {
  return protect(false, [&](ScriptSession& session) { return session.closeFile(file); });
}

uint32_t hostUptimeMs(void) { return cyborg::uptimeMs(); }
uint64_t hostUptimeUs(void) { return static_cast<uint64_t>(cyborg::uptimeUs()); }
uint64_t hostTimeNs(void) {
  const ScriptSession* session = ScriptSession::active();
  return session ? static_cast<uint64_t>(session->system.time.nowUtcMs()) * 1000000 : 0;
}
uint32_t scriptLocalSeconds(void) {
  const ScriptSession* session = ScriptSession::active();
  return session ? static_cast<uint32_t>(cyborg::toUnixSeconds(session->system.time.now())) : 0;
}
uint32_t scriptRandomSeed(void) { return esp_random(); }

}  // extern "C"
