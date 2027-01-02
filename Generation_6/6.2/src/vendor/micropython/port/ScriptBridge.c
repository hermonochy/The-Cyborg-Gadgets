#include "../port/ScriptBridge.h"

#include <stdlib.h>
#include <string.h>

#include "../py/builtin.h"
#include "../py/compile.h"
#include "../py/cstack.h"
#include "../py/gc.h"
#include "../py/lexer.h"
#include "../py/mperrno.h"
#include "../py/mphal.h"
#include "../py/objint.h"
#include "../py/objlist.h"
#include "../py/objmodule.h"
#include "../py/objstr.h"
#include "../py/objtuple.h"
#include "../py/reader.h"
#include "../py/repl.h"
#include "../py/runtime.h"
#include "../py/stream.h"

#if defined(__XTENSA__)
#include <esp_cpu.h>
#include <xtensa/hal.h>
#else
#include "../shared/runtime/gchelper.h"
#endif

MP_REGISTER_ROOT_POINTER(mp_obj_t script_callbacks);

volatile int scriptTickCountdown = 0;
static int errorLine;
static char errorFile[96];

void scriptTick(void) { hostTick(); }

// ---- Memory ----

#if defined(__XTENSA__)
static void collectBelow(volatile unsigned int level) {
  if (level < XCHAL_NUM_AREGS / 8) {
    collectBelow(level + 1);  // Nested calls push all register windows out to the stack.
  } else {
    volatile uint32_t top = (uint32_t)esp_cpu_get_sp();
    gc_collect_root((void**)top, ((mp_uint_t)MP_STATE_THREAD(stack_top) - top) / sizeof(uint32_t));
  }
}
void gc_collect(void) {
  gc_collect_start();
  collectBelow(0);
  gc_collect_end();
}
#else
void gc_collect(void) {
  gc_collect_start();
  gc_helper_collect_regs_and_stack();
  gc_collect_end();
}
#endif

void nlr_jump_fail(void* value) {
  (void)value;
  abort();
}

size_t scriptHeapUsed(void) {
  gc_info_t info;
  gc_info(&info);
  return info.used;
}
size_t scriptHeapFree(void) {
  gc_info_t info;
  gc_info(&info);
  return info.free;
}
void scriptCollect(void) { gc_collect(); }

// ---- Time and output ----

mp_uint_t mp_hal_ticks_ms(void) { return hostUptimeMs(); }
mp_uint_t mp_hal_ticks_us(void) { return (mp_uint_t)hostUptimeUs(); }
uint64_t mp_hal_time_ns(void) { return hostTimeNs(); }
void mp_hal_set_interrupt_char(int character) { (void)character; }
void mp_hal_stdout_tx_strn_cooked(const char* text, size_t length) { hostPrint(text, length, false); }

static void printError(void* unused, const char* text, size_t length) {
  (void)unused;
  hostPrint(text, length, true);
}
static const mp_print_t errorOutput = {NULL, printError};

// Callbacks run here and nowhere else: while the script waits.
static void waitForEvents(uint32_t duration) {
  const uint32_t started = hostUptimeMs();
  for (;;) {
    ScriptEvent event;
    const int next = hostNextEvent(&event, started, duration);
    if (next == 0) return;
    if (next < 0) {
      mp_handle_pending(true);
      continue;
    }
    mp_obj_list_t* callbacks = MP_OBJ_TO_PTR(MP_STATE_VM(script_callbacks));
    if (event.callback < 0 || (size_t)event.callback >= callbacks->len || callbacks->items[event.callback] == mp_const_none) continue;
    mp_obj_t arguments[scriptEventArguments];
    for (int index = 0; index < event.count; ++index) {
      switch (event.arguments[index].type) {
        case ScriptInt:
          arguments[index] = mp_obj_new_int_from_ll((long long)event.arguments[index].number);
          break;
        case ScriptFloat:
          arguments[index] = mp_obj_new_float((mp_float_t)event.arguments[index].number);
          break;
        case ScriptBool:
          arguments[index] = mp_obj_new_bool(event.arguments[index].number != 0);
          break;
        case ScriptText:
          arguments[index] = mp_obj_new_str(event.arguments[index].text, event.arguments[index].length);
          break;
        case ScriptBytes:
          arguments[index] = mp_obj_new_bytes((const byte*)event.arguments[index].text, event.arguments[index].length);
          break;
        default:
          arguments[index] = mp_const_none;
          break;
      }
    }
    mp_call_function_n_kw(callbacks->items[event.callback], event.count, 0, arguments);
  }
}

void mp_hal_delay_ms(mp_uint_t milliseconds) {
  waitForEvents((uint32_t)milliseconds);
}
void mp_hal_delay_us(mp_uint_t microseconds) {
  if (microseconds >= 2000) {
    mp_hal_delay_ms(microseconds / 1000);
    return;
  }
  const uint64_t end = hostUptimeUs() + microseconds;
  while (hostUptimeUs() < end) {
  }
}

// ---- Values ----

ScriptType scriptTypeOf(ScriptValue value) {
  mp_obj_t object = (mp_obj_t)value;
  if (object == mp_const_none) return ScriptNone;
  if (mp_obj_is_bool(object)) return ScriptBool;
  if (mp_obj_is_int(object)) return ScriptInt;
  if (mp_obj_is_float(object)) return ScriptFloat;
  if (mp_obj_is_str(object)) return ScriptText;
  if (mp_obj_is_type(object, &mp_type_list) || mp_obj_is_type(object, &mp_type_tuple)) return ScriptList;
  if (mp_obj_is_type(object, &mp_type_dict)) return ScriptDict;
  int group;
  uint32_t id;
  if (scriptObjectOf(value, &group, &id)) return ScriptObject;
  mp_buffer_info_t buffer;
  if (mp_get_buffer(object, &buffer, MP_BUFFER_READ)) return ScriptBytes;
  if (mp_obj_is_callable(object)) return ScriptFunction;
  return ScriptOther;
}

bool scriptIsTrue(ScriptValue value) {
  mp_obj_t object = (mp_obj_t)value;
  if (object == mp_const_true) return true;
  if (mp_obj_is_int(object)) return scriptInteger(value) != 0;
  if (mp_obj_is_float(object)) return mp_obj_float_get(object) != 0;
  size_t length = 0;
  if (scriptText(value, &length)) return length > 0;
  return object != mp_const_none && object != mp_const_false;
}

long long scriptInteger(ScriptValue value) {
  mp_obj_t object = (mp_obj_t)value;
  if (mp_obj_is_bool(object)) return object == mp_const_true;
  if (mp_obj_is_small_int(object)) return MP_OBJ_SMALL_INT_VALUE(object);
  if (mp_obj_is_int(object)) {
    long long result = 0;
    byte bytes[8];
    mp_obj_int_to_bytes(object, sizeof(bytes), bytes, false, true, false);
    memcpy(&result, bytes, sizeof(result));
    return result;
  }
  return mp_obj_is_float(object) ? (long long)mp_obj_float_get(object) : 0;
}

double scriptNumber(ScriptValue value) {
  mp_obj_t object = (mp_obj_t)value;
  return mp_obj_is_float(object) ? (double)mp_obj_float_get(object) : (double)scriptInteger(value);
}

const char* scriptText(ScriptValue value, size_t* length) {
  mp_buffer_info_t buffer;
  if (!mp_get_buffer((mp_obj_t)value, &buffer, MP_BUFFER_READ)) return NULL;
  *length = buffer.len;
  return buffer.buf ? buffer.buf : "";
}

void* scriptWritable(ScriptValue value, size_t* length) {
  mp_buffer_info_t buffer;
  if (!mp_get_buffer((mp_obj_t)value, &buffer, MP_BUFFER_RW)) return NULL;
  *length = buffer.len;
  return buffer.buf;
}

size_t scriptCount(ScriptValue value) {
  mp_obj_t object = (mp_obj_t)value;
  if (mp_obj_is_type(object, &mp_type_dict)) return mp_obj_dict_get_map(object)->alloc;
  if (scriptTypeOf(value) != ScriptList) return 0;
  size_t count;
  mp_obj_t* items;
  mp_obj_get_array(object, &count, &items);
  return count;
}

ScriptValue scriptItem(ScriptValue value, size_t index) {
  size_t count;
  mp_obj_t* items;
  mp_obj_get_array((mp_obj_t)value, &count, &items);
  return index < count ? items[index] : NULL;
}

bool scriptEntry(ScriptValue value, size_t index, ScriptValue* key, ScriptValue* item) {
  mp_map_t* map = mp_obj_dict_get_map((mp_obj_t)value);
  if (index >= map->alloc || !mp_map_slot_is_filled(map, index)) return false;
  *key = map->table[index].key;
  *item = map->table[index].value;
  return true;
}

#define SCRIPT_TRY(expression)  \
  nlr_buf_t guard;              \
  if (nlr_push(&guard) == 0) {  \
    mp_obj_t made = expression; \
    nlr_pop();                  \
    return made;                \
  }                             \
  return NULL

ScriptValue scriptNewBool(bool value) { return mp_obj_new_bool(value); }
ScriptValue scriptNewInteger(long long value) { SCRIPT_TRY(mp_obj_new_int_from_ll(value)); }
ScriptValue scriptNewNumber(double value) { SCRIPT_TRY(mp_obj_new_float((mp_float_t)value)); }
ScriptValue scriptNewText(const char* text, size_t length) { SCRIPT_TRY(mp_obj_new_str(text, length)); }
ScriptValue scriptNewBytes(const void* data, size_t length) { SCRIPT_TRY(mp_obj_new_bytes(data, length)); }
ScriptValue scriptNewList(void) { SCRIPT_TRY(mp_obj_new_list(0, NULL)); }
ScriptValue scriptNewTuple(size_t count, const ScriptValue* items) { SCRIPT_TRY(mp_obj_new_tuple(count, (const mp_obj_t*)items)); }
ScriptValue scriptNewDictionary(void) { SCRIPT_TRY(mp_obj_new_dict(0)); }

bool scriptAppend(ScriptValue list, ScriptValue item) {
  nlr_buf_t guard;
  if (!list || !item || nlr_push(&guard) != 0) return false;
  mp_obj_list_append((mp_obj_t)list, (mp_obj_t)item);
  nlr_pop();
  return true;
}

bool scriptPut(ScriptValue dictionary, const char* key, ScriptValue item) {
  nlr_buf_t guard;
  if (!dictionary || !item || nlr_push(&guard) != 0) return false;
  mp_obj_dict_store((mp_obj_t)dictionary, mp_obj_new_str(key, strlen(key)), (mp_obj_t)item);
  nlr_pop();
  return true;
}

int scriptKeep(ScriptValue function) {
  mp_obj_list_t* callbacks = MP_OBJ_TO_PTR(MP_STATE_VM(script_callbacks));
  for (size_t index = 0; index < callbacks->len; ++index) {
    if (callbacks->items[index] != mp_const_none) continue;
    callbacks->items[index] = (mp_obj_t)function;
    return (int)index;
  }
  return scriptAppend(MP_STATE_VM(script_callbacks), function) ? (int)callbacks->len - 1 : -1;
}

void scriptForget(int callback) {
  mp_obj_list_t* callbacks = MP_OBJ_TO_PTR(MP_STATE_VM(script_callbacks));
  if (callback >= 0 && (size_t)callback < callbacks->len) callbacks->items[callback] = mp_const_none;
}

// ---- Commands, the modules that hold them and the objects they return ----

typedef struct {
  mp_obj_base_t base;
  int group;
  uint32_t id;  // Unused for modules.
} HostObject;

typedef struct {
  mp_obj_base_t base;
  int command;
  mp_obj_t owner;  // Keeps the object of a method alive.
} HostCommand;

static void raiseFailure(const ScriptOutcome* outcome) {
  const mp_obj_type_t* kinds[] = {&mp_type_RuntimeError, &mp_type_TypeError, &mp_type_ValueError, &mp_type_OSError, &mp_type_RuntimeError, &mp_type_MemoryError, &mp_type_EOFError};
  mp_obj_t message = mp_obj_new_str(outcome->message, strlen(outcome->message));
  nlr_raise(mp_obj_new_exception_arg1(kinds[outcome->failure], message));
}

static mp_obj_t callCommand(mp_obj_t self_in, size_t positional, size_t named, const mp_obj_t* arguments) {
  HostCommand* self = MP_OBJ_TO_PTR(self_in);
  ScriptOutcome outcome;
  outcome.result = NULL;
  outcome.failure = ScriptFine;
  outcome.waits = false;
  outcome.message[0] = '\0';
  const uint32_t id = self->owner == MP_OBJ_NULL ? 0 : ((HostObject*)MP_OBJ_TO_PTR(self->owner))->id;
  hostInvoke(self->command, id, positional, named, (const ScriptValue*)arguments, &outcome);
  mp_handle_pending(true);
  if (outcome.failure != ScriptFine) raiseFailure(&outcome);
  if (outcome.waits) waitForEvents(outcome.waitMs);
  return outcome.result ? (mp_obj_t)outcome.result : mp_const_none;
}

static void printCommand(const mp_print_t* print, mp_obj_t self_in, mp_print_kind_t kind) {
  (void)kind;
  HostCommand* self = MP_OBJ_TO_PTR(self_in);
  mp_printf(print, "<command %s>", hostCommandName(self->command));
}

static MP_DEFINE_CONST_OBJ_TYPE(script_type_command, MP_QSTR_command, MP_TYPE_FLAG_BINDS_SELF, call, callCommand, print, printCommand);

static mp_obj_t newCommand(int command, mp_obj_t owner) {
  HostCommand* made = mp_obj_malloc(HostCommand, &script_type_command);
  made->command = command;
  made->owner = owner;
  return MP_OBJ_FROM_PTR(made);
}

static void loadFromModule(mp_obj_t self_in, qstr name, mp_obj_t* destination) {
  if (destination[0] != MP_OBJ_NULL) return;
  HostObject* self = MP_OBJ_TO_PTR(self_in);
  const int command = hostFindCommand(self->group, qstr_str(name));
  if (command >= 0) destination[0] = newCommand(command, MP_OBJ_NULL);
}

static void printModule(const mp_print_t* print, mp_obj_t self_in, mp_print_kind_t kind) {
  (void)kind;
  HostObject* self = MP_OBJ_TO_PTR(self_in);
  mp_printf(print, "<watch module %s, see help(%s)>", hostGroupName(self->group), hostGroupName(self->group));
}

static MP_DEFINE_CONST_OBJ_TYPE(script_type_group, MP_QSTR_group, MP_TYPE_FLAG_NONE, attr, loadFromModule, print, printModule);

static mp_obj_t deleteObject(mp_obj_t self_in) {
  HostObject* self = MP_OBJ_TO_PTR(self_in);
  hostRelease(self->group, self->id);
  return mp_const_none;
}
static MP_DEFINE_CONST_FUN_OBJ_1(deleteObjectFunction, deleteObject);

static void loadFromObject(mp_obj_t self_in, qstr name, mp_obj_t* destination) {
  if (destination[0] != MP_OBJ_NULL) return;
  if (name == MP_QSTR___del__) {
    destination[0] = MP_OBJ_FROM_PTR(&deleteObjectFunction);
    destination[1] = self_in;
    return;
  }
  HostObject* self = MP_OBJ_TO_PTR(self_in);
  const int command = hostFindCommand(self->group, qstr_str(name));
  if (command >= 0) destination[0] = newCommand(command, self_in);
}

static void printObject(const mp_print_t* print, mp_obj_t self_in, mp_print_kind_t kind) {
  (void)kind;
  HostObject* self = MP_OBJ_TO_PTR(self_in);
  mp_printf(print, "<%s %u>", hostGroupName(self->group), (unsigned)self->id);
}

static mp_obj_t compareObjects(mp_binary_op_t operation, mp_obj_t left_in, mp_obj_t right_in) {
  if (operation != MP_BINARY_OP_EQUAL || mp_obj_get_type(right_in) != mp_obj_get_type(left_in)) return MP_OBJ_NULL;
  HostObject *left = MP_OBJ_TO_PTR(left_in), *right = MP_OBJ_TO_PTR(right_in);
  return mp_obj_new_bool(left->group == right->group && left->id == right->id);
}

static MP_DEFINE_CONST_OBJ_TYPE(script_type_object, MP_QSTR_object, MP_TYPE_FLAG_NONE, attr, loadFromObject, print, printObject, binary_op, compareObjects);

bool scriptObjectOf(ScriptValue value, int* group, uint32_t* object) {
  if (!mp_obj_is_type((mp_obj_t)value, &script_type_object)) return false;
  HostObject* self = MP_OBJ_TO_PTR((mp_obj_t)value);
  *group = self->group;
  *object = self->id;
  return true;
}

static mp_obj_t newObject(int group, uint32_t id) {
  HostObject* made = mp_obj_malloc_with_finaliser(HostObject, &script_type_object);
  made->group = group;
  made->id = id;
  return MP_OBJ_FROM_PTR(made);
}
ScriptValue scriptNewObject(int group, uint32_t object) { SCRIPT_TRY(newObject(group, object)); }

static mp_obj_t showHelp(size_t count, const mp_obj_t* arguments) {
  int group = -1, command = -1;
  if (count > 0) {
    if (mp_obj_is_type(arguments[0], &script_type_command)) {
      command = ((HostCommand*)MP_OBJ_TO_PTR(arguments[0]))->command;
    } else if (mp_obj_is_type(arguments[0], &script_type_group) || mp_obj_is_type(arguments[0], &script_type_object)) {
      group = ((HostObject*)MP_OBJ_TO_PTR(arguments[0]))->group;
    } else if (mp_obj_is_str(arguments[0])) {
      group = hostFindGroup(mp_obj_str_get_str(arguments[0]));
    } else {
      mp_call_function_1(MP_OBJ_FROM_PTR(&mp_builtin_print_obj), mp_call_function_1(MP_OBJ_FROM_PTR(&mp_builtin_dir_obj), arguments[0]));
      return mp_const_none;
    }
  }
  hostHelp(group, command);
  return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(script_help_obj, 0, 1, showHelp);

static mp_obj_t readLine(size_t count, const mp_obj_t* arguments) {
  const int command = hostFindCommand(hostFindGroup("app"), "ask");
  mp_obj_t prompt = count > 0 ? arguments[0] : MP_OBJ_NEW_QSTR(MP_QSTR_);
  mp_obj_t answer = callCommand(newCommand(command, MP_OBJ_NULL), 1, 0, &prompt);
  if (answer == mp_const_none) mp_raise_type(&mp_type_EOFError);
  return answer;
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(script_input_obj, 0, 1, readLine);

static void addWatchModules(void) {
  mp_obj_t watch = mp_obj_new_module(qstr_from_str("watch"));
  mp_obj_dict_t* names = mp_obj_module_get_globals(watch);
  mp_obj_t modules = MP_OBJ_FROM_PTR(&MP_STATE_VM(mp_loaded_modules_dict));
  for (int group = 0; group < hostGroupCount(); ++group) {
    if (!hostIsModule(group)) continue;
    mp_obj_t module = newObject(group, 0);
    ((HostObject*)MP_OBJ_TO_PTR(module))->base.type = &script_type_group;
    mp_obj_dict_store(MP_OBJ_FROM_PTR(names), MP_OBJ_NEW_QSTR(qstr_from_str(hostGroupName(group))), module);
    char path[40] = "watch.";
    strncat(path, hostGroupName(group), sizeof(path) - 8);
    mp_obj_dict_store(modules, MP_OBJ_NEW_QSTR(qstr_from_str(path)), module);
  }
}

// ---- Files ----

typedef struct {
  mp_obj_base_t base;
  int file;
} HostFile;

static mp_uint_t readStream(mp_obj_t self_in, void* buffer, mp_uint_t length, int* error) {
  const int received = hostRead(((HostFile*)MP_OBJ_TO_PTR(self_in))->file, buffer, length);
  if (received >= 0) return (mp_uint_t)received;
  *error = MP_EIO;
  return MP_STREAM_ERROR;
}

static mp_uint_t writeStream(mp_obj_t self_in, const void* data, mp_uint_t length, int* error) {
  const int written = hostWrite(((HostFile*)MP_OBJ_TO_PTR(self_in))->file, data, length);
  if (written >= 0) return (mp_uint_t)written;
  *error = MP_EIO;
  return MP_STREAM_ERROR;
}

static mp_uint_t controlStream(mp_obj_t self_in, mp_uint_t request, uintptr_t argument, int* error) {
  HostFile* self = MP_OBJ_TO_PTR(self_in);
  if (request == MP_STREAM_SEEK) {
    struct mp_stream_seek_t* seek = (struct mp_stream_seek_t*)argument;
    const long position = hostSeek(self->file, (long)seek->offset, seek->whence);
    if (position >= 0) {
      seek->offset = position;
      return 0;
    }
    *error = MP_EINVAL;
    return MP_STREAM_ERROR;
  }
  if (request == MP_STREAM_FLUSH) return 0;
  if (request == MP_STREAM_CLOSE) {
    const bool succeeded = self->file < 0 || hostClose(self->file);
    self->file = -1;
    if (succeeded) return 0;
    *error = MP_EIO;
    return MP_STREAM_ERROR;
  }
  *error = MP_EINVAL;
  return MP_STREAM_ERROR;
}

static const mp_rom_map_elem_t fileNames[] = {
    {MP_ROM_QSTR(MP_QSTR_read), MP_ROM_PTR(&mp_stream_read_obj)},
    {MP_ROM_QSTR(MP_QSTR_readinto), MP_ROM_PTR(&mp_stream_readinto_obj)},
    {MP_ROM_QSTR(MP_QSTR_readline), MP_ROM_PTR(&mp_stream_unbuffered_readline_obj)},
    {MP_ROM_QSTR(MP_QSTR_readlines), MP_ROM_PTR(&mp_stream_unbuffered_readlines_obj)},
    {MP_ROM_QSTR(MP_QSTR_write), MP_ROM_PTR(&mp_stream_write_obj)},
    {MP_ROM_QSTR(MP_QSTR_flush), MP_ROM_PTR(&mp_stream_flush_obj)},
    {MP_ROM_QSTR(MP_QSTR_seek), MP_ROM_PTR(&mp_stream_seek_obj)},
    {MP_ROM_QSTR(MP_QSTR_tell), MP_ROM_PTR(&mp_stream_tell_obj)},
    {MP_ROM_QSTR(MP_QSTR_close), MP_ROM_PTR(&mp_stream_close_obj)},
    {MP_ROM_QSTR(MP_QSTR___del__), MP_ROM_PTR(&mp_stream_close_obj)},
    {MP_ROM_QSTR(MP_QSTR___enter__), MP_ROM_PTR(&mp_identity_obj)},
    {MP_ROM_QSTR(MP_QSTR___exit__), MP_ROM_PTR(&mp_stream___exit___obj)},
};
static MP_DEFINE_CONST_DICT(fileMembers, fileNames);

static const mp_stream_p_t textProtocol = {.read = readStream, .write = writeStream, .ioctl = controlStream, .is_text = true};
static const mp_stream_p_t binaryProtocol = {.read = readStream, .write = writeStream, .ioctl = controlStream};

static MP_DEFINE_CONST_OBJ_TYPE(script_type_text_file, MP_QSTR_TextIOWrapper, MP_TYPE_FLAG_ITER_IS_STREAM, protocol, &textProtocol, locals_dict, &fileMembers);
static MP_DEFINE_CONST_OBJ_TYPE(script_type_binary_file, MP_QSTR_FileIO, MP_TYPE_FLAG_ITER_IS_STREAM, protocol, &binaryProtocol, locals_dict, &fileMembers);

static mp_obj_t openFile(size_t count, const mp_obj_t* arguments, mp_map_t* named) {
  mp_obj_t modeObject = count > 1 ? arguments[1] : MP_OBJ_NEW_QSTR(MP_QSTR_r);
  mp_map_elem_t* given = mp_map_lookup(named, MP_OBJ_NEW_QSTR(MP_QSTR_mode), MP_MAP_LOOKUP);
  if (given) modeObject = given->value;
  const char *path = mp_obj_str_get_str(arguments[0]), *mode = mp_obj_str_get_str(modeObject);
  HostFile* made = mp_obj_malloc_with_finaliser(HostFile, strchr(mode, 'b') ? &script_type_binary_file : &script_type_text_file);
  made->file = -1;
  char message[120] = "";
  made->file = hostOpen(path, mode, message, sizeof(message));
  mp_handle_pending(true);
  if (made->file < 0) nlr_raise(mp_obj_new_exception_arg1(&mp_type_OSError, mp_obj_new_str(message, strlen(message))));
  return MP_OBJ_FROM_PTR(made);
}
MP_DEFINE_CONST_FUN_OBJ_KW(mp_builtin_open_obj, 1, openFile);

typedef struct {
  int file;
  uint16_t length, position;
  byte buffer[256];
} SourceReader;

static mp_uint_t nextSourceByte(void* data) {
  SourceReader* reader = data;
  if (reader->position >= reader->length) {
    const int received = hostRead(reader->file, reader->buffer, sizeof(reader->buffer));
    if (received <= 0) return MP_READER_EOF;
    reader->length = (uint16_t)received;
    reader->position = 0;
  }
  return reader->buffer[reader->position++];
}
static void closeSource(void* data) { hostClose(((SourceReader*)data)->file); }

void mp_reader_new_file(mp_reader_t* reader, qstr filename) {
  SourceReader* source = m_new_obj(SourceReader);
  char message[120] = "";
  source->file = hostOpen(qstr_str(filename), "rb", message, sizeof(message));
  if (source->file < 0) nlr_raise(mp_obj_new_exception_arg1(&mp_type_OSError, mp_obj_new_str(message, strlen(message))));
  source->length = source->position = 0;
  reader->data = source;
  reader->readbyte = nextSourceByte;
  reader->close = closeSource;
}

mp_lexer_t* mp_lexer_new_from_file(qstr filename) {
  mp_reader_t reader;
  mp_reader_new_file(&reader, filename);
  return mp_lexer_new(filename, reader);
}

mp_import_stat_t mp_import_stat(const char* path) {
  const int kind = hostPathKind(path);
  return kind == 1 ? MP_IMPORT_STAT_DIR : kind == 2 ? MP_IMPORT_STAT_FILE : MP_IMPORT_STAT_NO_EXIST;
}

// ---- Running ----

bool scriptBegin(void* heap, size_t heapBytes, void* stackTop, size_t stackBytes) {
  scriptTickCountdown = 0;
  // A script that was ended by force leaves pointers to its stack behind, which mp_init() does not clear.
  memset(&mp_state_ctx, 0, sizeof(mp_state_ctx));
  mp_cstack_init_with_top(stackTop, stackBytes);
  gc_init(heap, (uint8_t*)heap + heapBytes);
  mp_init();
  nlr_buf_t guard;
  if (nlr_push(&guard) != 0) return false;
  MP_STATE_VM(script_callbacks) = mp_obj_new_list(0, NULL);
  MP_STATE_VM(sys_mutable)[MP_SYS_MUTABLE_TRACEBACKLIMIT] = MP_OBJ_NEW_SMALL_INT(8);  // Enough to understand, short enough to read.
  addWatchModules();
  nlr_pop();
  return true;
}

void scriptEnd(void) {
  gc_sweep_all();  // Runs the finalisers, which close files and free objects of the host.
  mp_deinit();
}

static void rememberErrorPlace(mp_obj_t exception) {
  size_t count = 0;
  size_t* values = NULL;
  if (mp_obj_is_exception_instance(exception)) mp_obj_exception_get_traceback(exception, &count, &values);
  if (count < 3) return;
  errorLine = (int)values[1];  // The innermost place comes first.
  strncpy(errorFile, qstr_str((qstr)values[0]), sizeof(errorFile) - 1);
}

ScriptEnding scriptExecute(const char* source, size_t length, const char* name, bool isInteractive) {
  errorLine = 0;
  memset(errorFile, 0, sizeof(errorFile));
  volatile ScriptEnding ending = ScriptDone;
  nlr_buf_t guard;
  nlr_set_abort(&guard);
  if (nlr_push(&guard) == 0) {
    mp_lexer_t* lexer = mp_lexer_new_from_str_len(qstr_from_str(name), source, length, 0);
    const qstr sourceName = lexer->source_name;
    mp_store_global(MP_QSTR___file__, MP_OBJ_NEW_QSTR(sourceName));
    mp_parse_tree_t tree = mp_parse(lexer, isInteractive ? MP_PARSE_SINGLE_INPUT : MP_PARSE_FILE_INPUT);
    mp_obj_t program = mp_compile(&tree, sourceName, isInteractive);
    mp_call_function_0(program);
    mp_handle_pending(true);
    nlr_pop();
  } else if (guard.ret_val == NULL) {
    ending = ScriptStopped;
  } else {
    mp_obj_t exception = MP_OBJ_FROM_PTR(guard.ret_val);
    if (mp_obj_is_subclass_fast(MP_OBJ_FROM_PTR(((mp_obj_base_t*)guard.ret_val)->type), MP_OBJ_FROM_PTR(&mp_type_SystemExit))) {
      ending = ScriptExited;
    } else {
      ending = ScriptFailed;
      rememberErrorPlace(exception);
      nlr_buf_t printing;  // Printing runs code of the script when it defines its own exceptions.
      if (nlr_push(&printing) == 0) {
        mp_obj_print_exception(&errorOutput, exception);
        nlr_pop();
      } else if (printing.ret_val == NULL) {
        ending = ScriptStopped;
      }
    }
  }
  nlr_set_abort(NULL);
  return ending;
}

bool scriptNeedsMore(const char* source) { return mp_repl_continue_with_input(source); }
int scriptErrorLine(void) { return errorLine; }
const char* scriptErrorFile(void) { return errorFile; }

void scriptInterrupt(void) { mp_sched_keyboard_interrupt(); }
void scriptStop(void) { mp_sched_vm_abort(); }
