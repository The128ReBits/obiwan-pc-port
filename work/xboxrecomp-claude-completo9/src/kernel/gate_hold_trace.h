/* RECOMP_FIX_GATE_HOLD_TRACE: who holds the dispatch gate for long. */
#ifndef GATE_HOLD_TRACE_H
#define GATE_HOLD_TRACE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* kernel_hal.c: the holding thread (0 when free) and a count bumped on each
 * outermost entry, so two reads with the same pair saw one hold. */
unsigned long xbox_DispatchGateOwner(void);
long xbox_DispatchGateSeq(void);

/* Starts the watchdog when RECOMP_FIX_GATE_HOLD_TRACE=1 (once). */
void xbox_GateHoldTraceStart(void);

/* One sample of a thread: its instruction pointer, then return addresses
 * found on its stack, named through the .pdb. Returns 0 if it could not
 * be read. */
int xbox_GateHoldSample(unsigned long tid, char *out, size_t n);

#ifdef __cplusplus
}
#endif

#endif
