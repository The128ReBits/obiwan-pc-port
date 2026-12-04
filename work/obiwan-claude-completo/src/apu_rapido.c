/* (0.4.3) APU registers without an exception per access.
 *
 * The APU window (0xFE800000-0xFE87FFFF) is left unmapped and every guest
 * access faults into the VEH (main.c mmio_veh -> xbox_VehMmioFault ->
 * apu_hook_handle_mmio), which decodes the x86 instruction and calls the
 * register model. A profile of L05_7 with RECOMP_EXC_DIAG=1 counted ~45 000
 * of those exceptions a second on the game thread, almost all from one
 * DirectSound voice update (sub_003AED12: wait on PIO_FREE 0x20010, then
 * SET_CURRENT_VOICE 0x202F8, VOICE_LOCK 0x202FC and the target volumes
 * 0x20360-0x20368 / pitch 0x2037C, one voice after another).
 *
 * The generated code names those registers by constant address, so CMake
 * (CMakeLists.txt, "APU fast path") rewrites MEM32(<constant>) in the files
 * that have them into these two calls, which go straight to the same model
 * calls the trap ends in (mcpx_apu_mmio_read/write, 4 bytes). Addresses
 * outside the APU window, or no APU yet, take the plain guest access, which
 * is exactly what the code did before. RECOMP_FIX_APU_FAST=0 sends every
 * access back through the trap. */
#include <stdint.h>
#include "recomp_types.h"

extern void *g_apu_state;   /* MCPXAPUState *, apu_mmio_hook.c */
uint64_t mcpx_apu_mmio_read(void *d, uint64_t addr, unsigned int size);
void mcpx_apu_mmio_write(void *d, uint64_t addr, uint64_t val, unsigned int size);
extern int xbox_RecompFix(const char *name);

#define APU_BASE 0xFE800000u
#define APU_SIZE 0x00080000u

static int apu_fast = -1;

static int apu_fast_on(void)
{
    if (apu_fast < 0) apu_fast = xbox_RecompFix("APU_FAST");
    return apu_fast;
}

uint32_t obiwan_apu_rd32(uint32_t va)
{
    if (va - APU_BASE < APU_SIZE && g_apu_state && apu_fast_on())
        return (uint32_t)mcpx_apu_mmio_read(g_apu_state, va - APU_BASE, 4);
    return MEM32(va);
}

void obiwan_apu_wr32(uint32_t va, uint32_t v)
{
    if (va - APU_BASE < APU_SIZE && g_apu_state && apu_fast_on()) {
        mcpx_apu_mmio_write(g_apu_state, va - APU_BASE, v, 4);
        return;
    }
    MEM32(va) = v;
}
