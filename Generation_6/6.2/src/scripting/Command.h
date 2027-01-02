#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../vendor/micropython/port/ScriptBridge.h"

namespace cyborg {

class ScriptSession;

// Thrown by commands. The script receives it as a Python exception.
struct ScriptError {
  ScriptFailure kind;
  std::string message;
};

// One call of a command. Arguments are found by their place in the command's signature, whether the script gave them
// by position or by name. The functions that read them throw a ScriptError with a readable message when they are not
// what the command needs.
class CommandCall {
 public:
  static constexpr size_t mostArguments = 12;

  CommandCall(ScriptSession& owner, uint32_t target, ScriptOutcome& result) : session(owner), object(target), outcome(result) {}

  ScriptSession& session;
  const uint32_t object;  // The object whose method was called.

  bool has(size_t index) const { return index < mostArguments && values[index] && scriptTypeOf(values[index]) != ScriptNone; }
  ScriptValue value(size_t index) const { return values[index]; }
  long long integer(size_t index) const;
  long long integer(size_t index, long long fallback) const { return has(index) ? integer(index) : fallback; }
  long long integer(size_t index, long long lowest, long long highest) const;  // ValueError outside.
  double number(size_t index) const;
  double number(size_t index, double fallback) const { return has(index) ? number(index) : fallback; }
  bool flag(size_t index, bool fallback = false) const { return has(index) ? scriptIsTrue(values[index]) : fallback; }
  std::string text(size_t index) const;
  std::string text(size_t index, const std::string& fallback) const { return has(index) ? text(index) : fallback; }
  std::string anyText(size_t index) const;                    // Numbers are turned into text.
  uint32_t color(size_t index) const;                         // 0xRRGGBB or a name.
  uint32_t color(size_t index, uint32_t fallback) const { return has(index) ? color(index) : fallback; }
  int function(size_t index) const;                           // Kept alive; -1 when it was not given.
  std::vector<double> numbers(size_t index) const;            // A list, a tuple or an array of 16-bit samples.
  std::vector<std::string> texts(size_t index) const;
  uint32_t objectOf(size_t index, const char* group) const;   // TypeError for anything else.

  void give(ScriptValue result) { outcome.result = checked(result); }
  void give(bool result) { give(scriptNewBool(result)); }
  void give(int result) { give(scriptNewInteger(result)); }
  void give(uint32_t result) { give(scriptNewInteger(result)); }
  void give(long long result) { give(scriptNewInteger(result)); }
  void give(double result) { give(scriptNewNumber(result)); }
  void give(const std::string& result) { give(scriptNewText(result.data(), result.size())); }
  void give(const char* result) { give(std::string(result)); }
  void giveObject(const char* group, uint32_t number);
  // The call returns to the script once the session's wait is over.
  void wait(uint32_t milliseconds);

  static ScriptValue checked(ScriptValue value);  // MemoryError instead of null.

 private:
  friend class CommandTable;
  [[noreturn]] void refuse(size_t index, const char* wanted) const;

  ScriptOutcome& outcome;
  ScriptValue values[mostArguments] = {};
  const char* signature = "";
};

struct Command {
  const char* name;
  const char* signature;  // "x, y, color=white": parameters with a default may be left out.
  const char* help;
  void (*run)(CommandCall& call);
};

// Commands that belong together: a module such as watch.display, or a kind of object such as Image.
struct CommandGroup {
  const char* name;
  const char* help;
  bool isModule;
  std::vector<Command> commands;
  void (*release)(ScriptSession& session, uint32_t object) = nullptr;  // The script no longer uses an object.
};

// A namespace-scope constant of this type in the file with the commands is all the registration there is.
class CommandRegistration {
 public:
  explicit CommandRegistration(CommandGroup group);
};

class CommandTable {
 public:
  static const std::vector<CommandGroup>& groups();  // Modules first, by name.
  static int findGroup(const std::string& name);
  static int findCommand(int group, const std::string& name);
  static const Command& commandOf(int command) { return groups()[static_cast<size_t>(command / groupStep)].commands[static_cast<size_t>(command % groupStep)]; }
  static void invoke(ScriptSession& session, int command, uint32_t object, size_t positional, size_t named, const ScriptValue* arguments, ScriptOutcome& outcome);
  static std::string reference();                    // Everything as Markdown, for the documentation.
  static std::string describe(int group, int command = -1);

 private:
  static constexpr int groupStep = 1000;
};

const char* colorNames();  // Those that commands understand, for the documentation.

}  // namespace cyborg
