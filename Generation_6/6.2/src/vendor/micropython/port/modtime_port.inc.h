// Included by extmod/modtime.c.
#include "../port/ScriptBridge.h"
#include "../py/runtime.h"
#include "../shared/timeutils/timeutils.h"

static void mp_time_localtime_get(timeutils_struct_time_t *tm) { timeutils_seconds_since_epoch_to_struct_time(scriptLocalSeconds(), tm); }

static mp_obj_t mp_time_time_get(void) { return mp_obj_new_int_from_ull(mp_hal_time_ns() / 1000000000ULL); }

static void mp_time_sleep(mp_obj_t seconds) { mp_hal_delay_ms((mp_uint_t)(1000 * mp_obj_get_float(seconds))); }
