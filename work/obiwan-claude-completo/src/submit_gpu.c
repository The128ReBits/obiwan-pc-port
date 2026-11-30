#include "recomp_types.h"

void obiwan_flush_orig(void);
void sub_00370430(void);
void obiwan_kickoff_orig(void);
void sub_00370460(void);
void obiwan_fence_orig(void);
void sub_003705B0(void);
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

int xbox_ObiWanSubmitPushbuffer(uint32_t flush, uint32_t put_register, uint32_t put);
int xbox_ObiWanFlushCpuWrites(uint32_t flush, uint32_t *requested);
#endif

/* The standalone PFB flush orders writes to already published commands.
 * Finish that ordering without polling a synthetic hardware bit. The
 * subsequent XDK fence test still waits for those commands to execute. */
void sub_00370430(void)
{
#ifdef _WIN32
    uint32_t base = MEM32(MEM32(0x379C30u) + 0x2308u);
    uint32_t requested;
    if (xbox_ObiWanFlushCpuWrites(base + 0x100410u, &requested)) {
        g_eax = base;
        g_ecx = requested;
        g_esp += 4;
        return;
    }
#endif
    obiwan_flush_orig();
}

/* D3D KickOff uses a PFB write-back request before publishing DMA_PUT.
 * The host publishes CPU writes with a memory barrier and wakes the NV2A
 * worker directly. The guest ring is still owned by the original D3D code. */
void sub_00370460(void)
{
#ifdef _WIN32
    uint32_t device = g_ecx;
    if (!MEM32(0x379C60u)) {
        uint32_t target = (MEM8(device + 0xCu) & 4u) ?
                           MEM32(device + 0x400u) : MEM32(device);
        uint32_t user = MEM32(device + 0x2304u);
        uint32_t mmio = MEM32(MEM32(0x379C30u) + 0x2308u);
        if (xbox_ObiWanSubmitPushbuffer(mmio + 0x100410u, user + 0x40u, target & 0x03FFFFFFu)) {
            MEM32(device + 0x18u) = target;
            g_edx = device;
            g_eax = user;
            g_esp += 4;
            return;
        }
    }
#endif
    obiwan_kickoff_orig();
}

void sub_003705B0(void)
{
#ifdef _WIN32
    typedef struct {
        uint32_t address, calls;
        LONGLONG total, maximum;
    } FenceSite;
    static RECOMP_TLS int enabled = -1;
    static RECOMP_TLS FenceSite sites[16];
    static RECOMP_TLS LARGE_INTEGER first, frequency;
    if (enabled < 0) {
        const char *setting = getenv("RECOMP_GPU_FENCE_TIMING");
        enabled = setting && setting[0] == '1';
        if (enabled) QueryPerformanceFrequency(&frequency);
    }
    if (enabled) {
        LARGE_INTEGER before, after;
        uint32_t call = MEM32(g_esp);
        unsigned i;
        QueryPerformanceCounter(&before);
        obiwan_fence_orig();
        QueryPerformanceCounter(&after);
        for (i = 0; i < 15 && sites[i].calls && sites[i].address != call; ++i) {}
        sites[i].address = call;
        ++sites[i].calls;
        sites[i].total += after.QuadPart - before.QuadPart;
        if (after.QuadPart - before.QuadPart > sites[i].maximum)
            sites[i].maximum = after.QuadPart - before.QuadPart;
        if (!first.QuadPart) first = before;
        if (after.QuadPart - first.QuadPart >= frequency.QuadPart) {
            double ms = 1000.0 / frequency.QuadPart;
            for (i = 0; i < 16 && sites[i].calls; ++i) {
                fprintf(stderr, "  [GPU-FENCE] tid %lu ret %08X calls %u total %.2f ms peak %.3f ms\n",
                        (unsigned long)GetCurrentThreadId(), sites[i].address, sites[i].calls,
                        sites[i].total * ms, sites[i].maximum * ms);
                sites[i] = (FenceSite){0};
            }
            first = after;
        }
        return;
    }
#endif
    obiwan_fence_orig();
}
