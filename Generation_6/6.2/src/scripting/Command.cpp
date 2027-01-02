#include "Command.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../ui/Theme.h"

namespace cyborg {

namespace {

std::vector<CommandGroup>& allGroups() {
  static std::vector<CommandGroup> groups;
  return groups;
}

struct ColorName {
  const char* name;
  uint32_t color;
};
constexpr ColorName namedColors[] = {{"black", 0x000000}, {"white", 0xFFFFFF}, {"red", 0xFF3B30}, {"green", 0x34C759}, {"blue", 0x2F7BFF}, {"yellow", 0xFFD60A}, {"orange", 0xFF9500}, {"purple", 0xAF52DE},
                                     {"pink", 0xFF5C9A}, {"cyan", 0x22D3EE}, {"brown", 0xA2703C}, {"gray", 0x8C9BA5}, {"grey", 0x8C9BA5}, {"dark", 0x1C262C}};

struct Parameter {
  std::string_view name;
  bool isOptional;
};

std::vector<Parameter> parametersOf(const char* signature) {
  std::vector<Parameter> parameters;
  std::string_view rest(signature);
  while (!rest.empty()) {
    size_t end = 0;
    int depth = 0;
    while (end < rest.size() && (rest[end] != ',' || depth > 0)) {
      depth += rest[end] == '(' || rest[end] == '[' ? 1 : rest[end] == ')' || rest[end] == ']' ? -1 : 0;
      ++end;
    }
    std::string_view part = rest.substr(0, end);
    while (!part.empty() && part.front() == ' ') part.remove_prefix(1);
    const size_t equals = part.find('=');
    if (!part.empty()) parameters.push_back({part.substr(0, equals), equals != std::string_view::npos});
    rest.remove_prefix(std::min(rest.size(), end + 1));
  }
  return parameters;
}

const char* nameOf(ScriptType type) {
  static constexpr const char* names[] = {"None", "bool", "int", "float", "str", "bytes", "list", "dict", "function", "object", "something else"};
  return names[type];
}

}  // namespace

const char* colorNames() { return "black, white, red, green, blue, yellow, orange, purple, pink, cyan, brown, gray, dark, accent"; }

// ---- Arguments ----

void CommandCall::refuse(size_t index, const char* wanted) const {
  const auto parameters = parametersOf(signature);
  const std::string name = index < parameters.size() ? std::string(parameters[index].name) : "argument " + std::to_string(index + 1);
  throw ScriptError{ScriptTypeError, name + " must be " + wanted + ", not " + (values[index] ? nameOf(scriptTypeOf(values[index])) : "missing")};
}

long long CommandCall::integer(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  if (type == ScriptInt || type == ScriptBool) return scriptInteger(values[index]);
  if (type == ScriptFloat && std::isfinite(scriptNumber(values[index]))) return std::llround(scriptNumber(values[index]));
  refuse(index, "a number");
}

long long CommandCall::integer(size_t index, long long lowest, long long highest) const {
  const long long result = integer(index);
  if (result >= lowest && result <= highest) return result;
  throw ScriptError{ScriptValueError, std::string(parametersOf(signature)[index].name) + " must be between " + std::to_string(lowest) + " and " + std::to_string(highest)};
}

double CommandCall::number(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  if (type != ScriptInt && type != ScriptBool && type != ScriptFloat) refuse(index, "a number");
  const double result = scriptNumber(values[index]);
  if (!std::isfinite(result)) throw ScriptError{ScriptValueError, std::string(parametersOf(signature)[index].name) + " is not a finite number"};
  return result;
}

std::string CommandCall::text(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  if (type != ScriptText && type != ScriptBytes) refuse(index, "text");
  size_t length = 0;
  const char* start = scriptText(values[index], &length);
  return start ? std::string(start, length) : "";
}

std::string CommandCall::anyText(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  if (type == ScriptBool) return scriptIsTrue(values[index]) ? "True" : "False";
  if (type == ScriptInt) return std::to_string(scriptInteger(values[index]));
  if (type == ScriptFloat) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.6g", scriptNumber(values[index]));
    return buffer;
  }
  return text(index);
}

uint32_t CommandCall::color(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  if (type == ScriptInt) return static_cast<uint32_t>(scriptInteger(values[index])) & 0xFFFFFF;
  if (type != ScriptText) refuse(index, "a colour such as 0xFF8000 or \"red\"");
  const std::string name = text(index);
  if (name == "accent") return lv_color_to_u32(Theme::instance().accent()) & 0xFFFFFF;
  for (const ColorName& known : namedColors) {
    if (name == known.name) return known.color;
  }
  throw ScriptError{ScriptValueError, "there is no colour called " + name + "; use " + colorNames()};
}

int CommandCall::function(size_t index) const {
  if (!has(index)) return -1;
  if (scriptTypeOf(values[index]) != ScriptFunction) refuse(index, "a function");
  const int kept = scriptKeep(values[index]);
  if (kept < 0) throw ScriptError{ScriptMemoryError, "too many functions are waiting for events"};
  return kept;
}

std::vector<double> CommandCall::numbers(size_t index) const {
  const ScriptType type = values[index] ? scriptTypeOf(values[index]) : ScriptNone;
  std::vector<double> result;
  if (type == ScriptBytes || type == ScriptOther) {  // Also array('h').
    size_t length = 0;
    const char* bytes = scriptText(values[index], &length);
    if (!bytes) refuse(index, "a list of numbers");
    result.reserve(length / 2);
    for (size_t at = 0; at + 1 < length; at += 2) {
      int16_t sample;
      std::memcpy(&sample, bytes + at, 2);
      result.push_back(sample / 32768.0);
    }
    return result;
  }
  if (type != ScriptList) refuse(index, "a list of numbers");
  const size_t count = scriptCount(values[index]);
  result.reserve(count);
  for (size_t position = 0; position < count; ++position) {
    const ScriptValue item = scriptItem(values[index], position);
    const ScriptType kind = item ? scriptTypeOf(item) : ScriptNone;
    if (kind != ScriptInt && kind != ScriptFloat && kind != ScriptBool) refuse(index, "a list of numbers");
    result.push_back(scriptNumber(item));
  }
  return result;
}

std::vector<std::string> CommandCall::texts(size_t index) const {
  if (!values[index] || scriptTypeOf(values[index]) != ScriptList) refuse(index, "a list of texts");
  std::vector<std::string> result;
  for (size_t position = 0; position < scriptCount(values[index]); ++position) {
    const ScriptValue item = scriptItem(values[index], position);
    size_t length = 0;
    if (!item || scriptTypeOf(item) != ScriptText) refuse(index, "a list of texts");
    const char* start = scriptText(item, &length);
    result.emplace_back(start, length);
  }
  return result;
}

uint32_t CommandCall::objectOf(size_t index, const char* group) const {
  int kind = -1;
  uint32_t number = 0;
  if (!values[index] || !scriptObjectOf(values[index], &kind, &number) || CommandTable::groups()[static_cast<size_t>(kind)].name != std::string(group)) refuse(index, group);
  return number;
}

ScriptValue CommandCall::checked(ScriptValue value) {
  if (!value) throw ScriptError{ScriptMemoryError, "not enough memory"};
  return value;
}

void CommandCall::giveObject(const char* group, uint32_t number) { give(scriptNewObject(CommandTable::findGroup(group), number)); }

void CommandCall::wait(uint32_t milliseconds) {
  outcome.waitMs = milliseconds;
  outcome.waits = true;
}

// ---- Table ----

CommandRegistration::CommandRegistration(CommandGroup group) { allGroups().push_back(std::move(group)); }

const std::vector<CommandGroup>& CommandTable::groups() {
  // Files register themselves in no particular order. The table is first used long after they all have.
  static const bool isSorted = [] {
    std::sort(allGroups().begin(), allGroups().end(), [](const CommandGroup& a, const CommandGroup& b) { return a.isModule != b.isModule ? a.isModule : std::strcmp(a.name, b.name) < 0; });
    return true;
  }();
  static_cast<void>(isSorted);
  return allGroups();
}

int CommandTable::findGroup(const std::string& name) {
  const auto& all = groups();
  for (size_t index = 0; index < all.size(); ++index) {
    if (name == all[index].name) return static_cast<int>(index);
  }
  return -1;
}

int CommandTable::findCommand(int group, const std::string& name) {
  const auto& commands = groups()[static_cast<size_t>(group)].commands;
  for (size_t index = 0; index < commands.size(); ++index) {
    if (name == commands[index].name) return group * groupStep + static_cast<int>(index);
  }
  return -1;
}

void CommandTable::invoke(ScriptSession& session, int command, uint32_t object, size_t positional, size_t named, const ScriptValue* arguments, ScriptOutcome& outcome) {
  const Command& chosen = commandOf(command);
  const auto fail = [&outcome](ScriptFailure kind, const std::string& message) {
    outcome.failure = kind;
    std::snprintf(outcome.message, sizeof(outcome.message), "%s", message.c_str());
  };
  try {
    CommandCall call(session, object, outcome);
    call.signature = chosen.signature;
    const auto parameters = parametersOf(chosen.signature);
    if (positional > parameters.size()) return fail(ScriptTypeError, std::string(chosen.name) + "() takes " + (parameters.empty() ? "nothing" : "at most " + std::to_string(parameters.size())) + ": " + chosen.name + "(" + chosen.signature + ")");
    for (size_t index = 0; index < positional; ++index) call.values[index] = arguments[index];
    for (size_t index = 0; index < named; ++index) {
      size_t length = 0;
      const char* start = scriptText(arguments[positional + index * 2], &length);
      const std::string_view name(start, length);
      const auto known = std::find_if(parameters.begin(), parameters.end(), [name](const Parameter& parameter) { return parameter.name == name; });
      if (known == parameters.end()) return fail(ScriptTypeError, std::string(chosen.name) + "() knows no " + std::string(name) + ": " + chosen.name + "(" + chosen.signature + ")");
      call.values[known - parameters.begin()] = arguments[positional + index * 2 + 1];
    }
    for (size_t index = 0; index < parameters.size(); ++index) {
      if (!parameters[index].isOptional && !call.values[index]) return fail(ScriptTypeError, std::string(chosen.name) + "() needs " + std::string(parameters[index].name) + ": " + chosen.name + "(" + chosen.signature + ")");
    }
    chosen.run(call);
  } catch (const ScriptError& error) {
    fail(error.kind, error.message);
  } catch (const std::bad_alloc&) {
    fail(ScriptMemoryError, "not enough memory");
  } catch (const std::exception& error) {
    fail(ScriptRuntimeError, error.what());
  }
}

std::string CommandTable::describe(int group, int command) {
  const CommandGroup& chosen = groups()[static_cast<size_t>(command >= 0 ? command / groupStep : group)];
  const std::string prefix = chosen.isModule ? std::string(chosen.name) + "." : ".";
  if (command >= 0) {
    const Command& one = commandOf(command);
    return prefix + one.name + "(" + one.signature + ")\n  " + one.help + "\n";
  }
  std::string text = (chosen.isModule ? "watch." : "") + std::string(chosen.name) + ": " + chosen.help + "\n";
  for (const Command& one : chosen.commands) text += prefix + one.name + "(" + one.signature + ")\n";
  return text;
}

std::string CommandTable::reference() {
  std::string text;
  for (const CommandGroup& group : groups()) {
    text += std::string("\n## ") + (group.isModule ? "watch." : "") + group.name + "\n\n" + group.help + "\n\n| Command | What it does |\n|---|---|\n";
    for (const Command& command : group.commands) {
      std::string help = command.help;
      for (size_t at = 0; (at = help.find('|', at)) != std::string::npos; at += 2) help.insert(at, "\\");
      text += std::string("| `") + (group.isModule ? "" : ".") + command.name + "(" + command.signature + ")` | " + help + " |\n";
    }
  }
  return text;
}

}  // namespace cyborg
