// The border between the Python interpreter, written in C, and CyborgOS, written in C++. Python errors travel by
// longjmp, which must never cross a C++ function with destructors; that is why neither side calls the other directly.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef const void* ScriptValue;  // A Python object, valid during the call that hands it over. Null is "not given".

typedef enum { ScriptNone, ScriptBool, ScriptInt, ScriptFloat, ScriptText, ScriptBytes, ScriptList, ScriptDict, ScriptFunction, ScriptObject, ScriptOther } ScriptType;
typedef enum { ScriptFine, ScriptTypeError, ScriptValueError, ScriptOsError, ScriptRuntimeError, ScriptMemoryError, ScriptEndOfFile } ScriptFailure;

typedef struct {
  ScriptValue result;    // Null returns None.
  ScriptFailure failure;
  char message[160];
  bool waits;            // The command is done only when hostNextEvent() says so.
  uint32_t waitMs;       // scriptForever for app.run().
} ScriptOutcome;

enum { scriptEventArguments = 6 };
typedef struct {
  int callback;
  int count;
  struct {
    ScriptType type;     // Int, Float, Text, Bytes, Bool or None.
    double number;
    const char* text;
    size_t length;
  } arguments[scriptEventArguments];
} ScriptEvent;

enum { scriptForever = 0x7FFFFFFF };

typedef enum { ScriptDone, ScriptFailed, ScriptStopped, ScriptExited } ScriptEnding;

// ---- Implemented by the interpreter's side, called on the script's own task ----

bool scriptBegin(void* heap, size_t heapBytes, void* stackTop, size_t stackBytes);
// An interactive statement also prints the value of an expression.
ScriptEnding scriptExecute(const char* source, size_t length, const char* name, bool isInteractive);
void scriptEnd(void);
bool scriptNeedsMore(const char* source);  // An unfinished block or bracket.
size_t scriptHeapUsed(void);
size_t scriptHeapFree(void);
void scriptCollect(void);
int scriptErrorLine(void);                 // Where the last failure happened; zero when unknown.
const char* scriptErrorFile(void);

// Both may be called from any task. Interrupting raises KeyboardInterrupt; stopping cannot be caught by the script.
void scriptInterrupt(void);
void scriptStop(void);

ScriptType scriptTypeOf(ScriptValue value);
bool scriptIsTrue(ScriptValue value);
long long scriptInteger(ScriptValue value);
double scriptNumber(ScriptValue value);
const char* scriptText(ScriptValue value, size_t* length);          // Text and anything with a buffer.
void* scriptWritable(ScriptValue value, size_t* length);            // Null unless it is a bytearray or similar.
size_t scriptCount(ScriptValue value);                              // Lists, tuples and dictionaries.
ScriptValue scriptItem(ScriptValue value, size_t index);
bool scriptEntry(ScriptValue value, size_t index, ScriptValue* key, ScriptValue* item);
bool scriptObjectOf(ScriptValue value, int* group, uint32_t* object);
int scriptKeep(ScriptValue function);                               // Keeps it alive until scriptForget(); -1 without memory.
void scriptForget(int callback);

// These return null when memory runs out.
ScriptValue scriptNewBool(bool value);
ScriptValue scriptNewInteger(long long value);
ScriptValue scriptNewNumber(double value);
ScriptValue scriptNewText(const char* text, size_t length);
ScriptValue scriptNewBytes(const void* data, size_t length);
ScriptValue scriptNewList(void);
bool scriptAppend(ScriptValue list, ScriptValue item);
ScriptValue scriptNewTuple(size_t count, const ScriptValue* items);
ScriptValue scriptNewDictionary(void);
bool scriptPut(ScriptValue dictionary, const char* key, ScriptValue item);
ScriptValue scriptNewObject(int group, uint32_t object);

// ---- Implemented by CyborgOS, called by the interpreter ----

int hostFindGroup(const char* name);
int hostFindCommand(int group, const char* name);
const char* hostGroupName(int group);
const char* hostCommandName(int command);
int hostGroupCount(void);
bool hostIsModule(int group);  // The others are kinds of objects.
void hostInvoke(int command, uint32_t object, size_t positional, size_t named, const ScriptValue* arguments, ScriptOutcome* outcome);
void hostRelease(int group, uint32_t object);
void hostHelp(int group, int command);

void hostTick(void);
// 1: run this callback. 0: the wait that began at startedMs is over. -1: look whether something is pending, and ask again.
int hostNextEvent(ScriptEvent* event, uint32_t startedMs, uint32_t durationMs);
void hostPrint(const char* text, size_t length, bool isError);

int hostPathKind(const char* path);     // 0: nothing there, 1: folder, 2: file.
int hostOpen(const char* path, const char* mode, char* message, size_t messageBytes);
int hostRead(int file, void* buffer, size_t length);  // Negative on failure.
int hostWrite(int file, const void* data, size_t length);
long hostSeek(int file, long offset, int origin);
bool hostClose(int file);

uint32_t hostUptimeMs(void);
uint64_t hostUptimeUs(void);
uint64_t hostTimeNs(void);
uint32_t scriptLocalSeconds(void);
uint32_t scriptRandomSeed(void);

#ifdef __cplusplus
}
#endif
