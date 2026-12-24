/* Included after recomp_types.h by the files genera.py writes. The guest's
 * 4 GB are one 256 KB section mapped over and over, so any address works and
 * the memory macros stay the real ones; calls go to a stub that records the
 * guest state it is given. */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <float.h>
void t_call(uint32_t va);
void t_tick_out(void);
extern uint32_t t_ticks, t_path;
#define T_LIMIT 3000u
#define T_TICK(n) do { t_path = t_path * 16777619u ^ (uint32_t)(n); \
    if (++t_ticks > T_LIMIT) t_tick_out(); } while (0)
/* A string move with a random count would walk the whole space. */
static __inline void *t_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n & 0xFFF); }
static __inline void *t_memset(void *d, int c, size_t n) { return memset(d, c, n & 0xFFF); }
#define memcpy t_memcpy
#define memset t_memset
static __inline double t_canon(double x) { return x == x ? x : NAN; }
extern unsigned long long t_blocks, t_slow_blocks;
static __inline int t_block(int narrow) { ++t_blocks; t_slow_blocks += narrow; return narrow; }
#undef RECOMP_ABI_CALL
#undef RECOMP_ICALL
#undef RECOMP_ICALL_SAFE
#undef RECOMP_ICALL_SAFE_CC
#undef RECOMP_ICALL_SAFE_AT
#undef RECOMP_ICALL_SAFE_AT_CC
#undef RECOMP_ITAIL
#define RECOMP_ABI_CALL(va, fn) t_call(va)
#define RECOMP_ICALL(va) t_call(va)
#define RECOMP_ICALL_SAFE(va, sp) t_call(va)
#define RECOMP_ICALL_SAFE_CC(va, sp) t_call(va)
#define RECOMP_ICALL_SAFE_AT(va, sp, site) t_call(va)
#define RECOMP_ICALL_SAFE_AT_CC(va, sp, site) t_call(va)
#define RECOMP_ITAIL(va) t_call(va)
#define obiwan_apu_rd32(a) ((uint32_t)(a) * 2654435761u)
