#pragma once

#include <stddef.h>
#include <stdint.h>

#include "../py/mpconfig.h"

mp_uint_t mp_hal_ticks_ms(void);
mp_uint_t mp_hal_ticks_us(void);
static inline mp_uint_t mp_hal_ticks_cpu(void) { return mp_hal_ticks_us(); }
uint64_t mp_hal_time_ns(void);
void mp_hal_delay_ms(mp_uint_t milliseconds);
void mp_hal_delay_us(mp_uint_t microseconds);
void mp_hal_set_interrupt_char(int character);
