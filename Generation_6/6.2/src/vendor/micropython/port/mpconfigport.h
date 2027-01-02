// CyborgOS's choice of MicroPython features. After a change here, or to a file that uses MP_QSTR_ names, run
// tools/update_micropython.py so that the tables in genhdr/ match. New watch commands need neither.
#pragma once

#include <alloca.h>
#include <stdint.h>

#define MICROPY_CONFIG_ROM_LEVEL (MICROPY_CONFIG_ROM_LEVEL_EXTRA_FEATURES)

typedef long mp_off_t;
#define mp_hal_pin_obj_t
#define MICROPY_MPHALPORT_H "../port/mphalport.h"

#define MICROPY_OBJ_REPR (MICROPY_OBJ_REPR_A)
#if defined(__XTENSA__)
#define MICROPY_GCREGS_SETJMP (1)
#define MP_SSIZE_MAX (0x7fffffff)
#endif
#define MICROPY_NLR_SETJMP (1)  // The windowed registers of the ESP32-S3 rule out the faster variants.
#define MICROPY_LONGINT_IMPL (MICROPY_LONGINT_IMPL_MPZ)
#define MICROPY_FLOAT_IMPL (MICROPY_FLOAT_IMPL_FLOAT)
#define MICROPY_ERROR_REPORTING (MICROPY_ERROR_REPORTING_DETAILED)
#define MICROPY_WARNINGS (1)
#define MICROPY_USE_INTERNAL_PRINTF (0)
#define MICROPY_USE_INTERNAL_ERRNO (1)
#define MICROPY_ENABLE_SOURCE_LINE (1)
#define MICROPY_OPT_COMPUTED_GOTO (1)

#define MICROPY_ENABLE_GC (1)
#define MICROPY_ENABLE_FINALISER (1)
#define MICROPY_STACK_CHECK (1)
#define MICROPY_STACK_CHECK_MARGIN (2048)
#define MICROPY_ENABLE_VM_ABORT (1)  // A way to stop a script that no "except" can catch.
#define MICROPY_KBD_EXCEPTION (1)
#define MICROPY_ENABLE_SCHEDULER (1)
#define MICROPY_ENABLE_EXTERNAL_IMPORT (1)
#define MICROPY_READER_POSIX (0)

// No machine code, no saved bytecode and no raw memory: each would let a script reach past the interpreter.
#define MICROPY_EMIT_X64 (0)
#define MICROPY_EMIT_THUMB (0)
#define MICROPY_EMIT_XTENSAWIN (0)
#define MICROPY_PERSISTENT_CODE_LOAD (0)
#define MICROPY_PERSISTENT_CODE_SAVE (0)
#define MICROPY_PY_UCTYPES (0)
#define MICROPY_PY_MACHINE (0)

#define MICROPY_PY_BUILTINS_HELP (0)  // CyborgOS brings its own, which knows the watch commands.
#define MICROPY_PY_BUILTINS_INPUT (0)
#define MICROPY_PY_BUILTINS_EXECFILE (1)
#define MICROPY_HELPER_REPL (1)
#define MICROPY_PY_SYS_PLATFORM "cyborgos"
#define MICROPY_PY_SYS_STDFILES (0)
#define MICROPY_PY_SYS_STDIO_BUFFER (0)
#define MICROPY_PY_SYS_PS1_PS2 (0)
#define MICROPY_PY_SYS_EXIT (1)
#define MICROPY_PY_SYS_ATTR_DELEGATION (1)
#define MICROPY_PY_SYS_TRACEBACKLIMIT (1)
#define MICROPY_PY_SYS_MODULES (1)
#define MICROPY_PY_SYS_PATH (1)
#define MICROPY_PY_ASYNCIO (0)
#define MICROPY_PY_SELECT (0)
#define MICROPY_PY_OS (0)
#define MICROPY_PY_PLATFORM (0)
#define MICROPY_PY_FRAMEBUF (0)
#define MICROPY_PY_DEFLATE (0)
#define MICROPY_PY_SSL (0)
#define MICROPY_PY_BINASCII_CRC32 (0)
#define MICROPY_PY_HASHLIB (1)
#define MICROPY_PY_HASHLIB_MD5 (0)
#define MICROPY_PY_HASHLIB_SHA1 (0)
#define MICROPY_PY_HASHLIB_SHA256 (1)
#define MICROPY_VFS (0)

#define MICROPY_PY_TIME (1)
#define MICROPY_PY_TIME_GMTIME_LOCALTIME_MKTIME (1)
#define MICROPY_PY_TIME_TIME_TIME_NS (1)
#define MICROPY_PY_TIME_CUSTOM_SLEEP (1)
#define MICROPY_PY_TIME_INCLUDEFILE "../port/modtime_port.inc.h"
#define MICROPY_EPOCH_IS_1970 (1)
extern uint32_t scriptRandomSeed(void);
#define MICROPY_PY_RANDOM_SEED_INIT_FUNC (scriptRandomSeed())

#define MICROPY_PORT_BUILTINS \
  { MP_ROM_QSTR(MP_QSTR_help), MP_ROM_PTR(&script_help_obj) }, \
  { MP_ROM_QSTR(MP_QSTR_input), MP_ROM_PTR(&script_input_obj) },
extern const struct _mp_obj_fun_builtin_var_t script_help_obj, script_input_obj;

#define MICROPY_BANNER_NAME_AND_VERSION "MicroPython " MICROPY_VERSION_STRING
#define MICROPY_HW_BOARD_NAME "CyborgOS watch"
#define MICROPY_HW_MCU_NAME "ESP32-S3"

// Runs at every loop and call of a script, so it only counts down most of the time.
extern volatile int scriptTickCountdown;
extern void scriptTick(void);
#define MICROPY_VM_HOOK_COUNT (64)
#define MICROPY_VM_HOOK_POLL if (--scriptTickCountdown < 0) { scriptTickCountdown = MICROPY_VM_HOOK_COUNT; scriptTick(); }
#define MICROPY_VM_HOOK_LOOP MICROPY_VM_HOOK_POLL
#define MICROPY_VM_HOOK_RETURN MICROPY_VM_HOOK_POLL

#define MP_STATE_PORT MP_STATE_VM
