#include "recomp_types.h"

void obiwan_flush_orig(void);
void sub_00370430(void);
void obiwan_kickoff_orig(void);
void sub_00370460(void);
void obiwan_fence_orig(void);
void sub_003705B0(void);
void obiwan_blockres_orig(void);
void sub_003708B0(void);
void obiwan_lock2d_orig(void);
void sub_003711E0(void);
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

int xbox_ObiWanSubmitPushbuffer(uint32_t flush, uint32_t put_register, uint32_t put);
int xbox_ObiWanFlushCpuWrites(uint32_t flush, uint32_t *requested);
int xbox_RecompFix(const char *name);
void xbox_GpuCpuLocked(uint32_t common, uint32_t data, uint32_t why);
/* An engine without the lock ring (an older xboxrecomp checkout) still links:
 * MSVC takes this empty stub when the engine does not define the name. */
void obiwan_GpuCpuLocked_none(uint32_t common, uint32_t data, uint32_t why)
{
    (void)common; (void)data; (void)why;
}
#ifdef _MSC_VER
#pragma comment(linker, "/alternatename:xbox_GpuCpuLocked=obiwan_GpuCpuLocked_none")
#endif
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

#ifdef _WIN32
/* The already-completed branch of D3D::BlockOnTime. Keep the two unsigned
 * distances from the original routine, including their wrap semantics.
 * The pending branch still uses the guest's submit and wait procedure. */
static void obiwan_check_fence(void)
{
    static RECOMP_TLS int enabled = -1;
    if (enabled < 0) enabled = xbox_RecompFix("COMPLETED_FENCE");
    if (enabled) {
        uint32_t asked = MEM32(g_esp + 4);
        if (!asked) {
            g_esp += 12;
            return;
        }
        uint32_t device = MEM32(0x00379C30u);
        if (device >= 0x00010000u && device <= 0x04000000u - 0x3F4u) {
            uint32_t marker = MEM32(device + 0x3F0);
            uint32_t phys = marker & 0x7FFFFFFFu;
            if (phys >= 0x1000u && phys <= 0x03FFFFFCu && !(phys & 3u)) {
                uint32_t done = MEM32(marker);
                uint32_t current = MEM32(device + 0x1C);
                if (current - asked >= current - done) {
                    g_eax = current;
                    g_ecx = current - asked;
                    g_edx = current - done;
                    g_esp += 12;
                    return;
                }
            }
        }
    }
    obiwan_fence_orig();
}
#endif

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
        obiwan_check_fence();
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
    obiwan_check_fence();
#else
    obiwan_fence_orig();
#endif
}

/* (Claude, Jin'ha 5 h) The CPU's hands on a surface, as Obi Comp's runtime
 * reads them (goodthanksdev/XboxXBE-Recomp, d3d8.cpp MarkDirty): D3D's
 * BlockOnResource 0x3708B0 (stdcall, the resource) runs before every lock that
 * may write, and Lock2DSurface 0x3711E0 (stdcall, the resource first) also
 * with D3DLOCK_NOOVERWRITE, which skips the block. Each names the surface or
 * texture data the CPU may now write; the GPU backend only reloads a render
 * target from guest memory after that with RECOMP_SYNC_NEED_LOCK=1. Vertex
 * and index buffers are not recorded here. */
static void obiwan_note_lock(uint32_t why)
{
#ifdef _WIN32
    uint32_t res = MEM32(g_esp + 4u);
    if (res >= 0x00010000u && res <= 0x04000000u - 0x18u)
        xbox_GpuCpuLocked(MEM32(res), MEM32(res + 4u), why);
#else
    (void)why;
#endif
}

void sub_003708B0(void)
{
    obiwan_note_lock(0x3708B0u);
    obiwan_blockres_orig();
}

void sub_003711E0(void)
{
    obiwan_note_lock(0x3711E0u);
    obiwan_lock2d_orig();
}
