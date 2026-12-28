#ifndef _ASSEMBLY_H
#define _ASSEMBLY_H
/* Plain C versions of the few machine-specific helpers in the Helix decoder, for building it on a PC. */
#include <stdint.h>
typedef int64_t Word64;
static inline int MULSHIFT32(int x, int y) { return (int)(((int64_t)x * y) >> 32); }
static inline int FASTABS(int x) { return x < 0 ? -x : x; }
static inline int CLZ(int x) { return x ? __builtin_clz((unsigned)x) : 32; }
static inline Word64 MADD64(Word64 sum, int x, int y) { return sum + (int64_t)x * y; }
static inline Word64 SHL64(Word64 x, int n) { return (Word64)((uint64_t)x << n); }
static inline Word64 SAR64(Word64 x, int n) { return x >> n; }
#endif
