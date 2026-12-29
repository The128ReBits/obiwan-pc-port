#include "recomp_types.h"
#include "guest_ram.h"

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
void obiwan_vblock_orig(void);
void sub_0036B1D0(void);
void obiwan_swap_orig(void);
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fb_host_window.h"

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

static int obiwan_try_kickoff(uint32_t device, uint32_t target, uint32_t user)
{
    uint32_t mmio = MEM32(MEM32(0x379C30u) + 0x2308u);
    if (!xbox_ObiWanSubmitPushbuffer(mmio + 0x100410u, user + 0x40u, target & 0x03FFFFFFu))
        return 0;
    MEM32(device + 0x18u) = target;
    return 1;
}
#endif

/* D3D Swap ya ha enviado el trabajo y soltado su cerrojo al volver.
 * La espera solo afecta al hilo invitado que produce los fotogramas. */
void sub_0036AFA0(void)
{
    obiwan_swap_orig();
#ifdef _WIN32
    xbox_HostMenuWaitAtFrameEnd();
#endif
}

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
        if (obiwan_try_kickoff(device, target, user)) {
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
        if (device >= 0x00010000u && device <= GUEST_RAM_END - 0x3F4u) {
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
    if (res >= 0x00010000u && res <= GUEST_RAM_END - 0x18u)
        xbox_GpuCpuLocked(MEM32(res), MEM32(res + 4u), why);
#else
    (void)why;
#endif
}

/* (Claude, Jin'ha 5 h) RECOMP_VBLOCK_TIMING=1: how much of the menu's frame
 * the title spends waiting in its own vertex buffer locks. Off by default.
 * D3DVertexBuffer_Lock 0x36B1D0 (stdcall: VB, Offset, Size, ppbData, Flags)
 * calls BlockOnResource 0x3708B0 unless Flags has 0xA0, and BlockOnResource
 * waits for the device's latest fence when the resource is still referenced
 * (IsBusy 0x36CDA0 only reads the reference bits 0x780000). Once a second,
 * per thread: VB locks with and without that block, their time, and the
 * time inside BlockOnResource from a VB lock and from any other caller. */
#ifdef _WIN32
typedef struct {
    int enabled, in_vb;
    unsigned vb_block, vb_free, br_vb, br_other;
    LONGLONG vb_time, br_vb_time, br_other_time, br_peak;
    LARGE_INTEGER first, frequency;
} VbTiming;
static RECOMP_TLS VbTiming s_vbt = { -1 };

static int vbt_on(void)
{
    if (s_vbt.enabled < 0) {
        const char *e = getenv("RECOMP_VBLOCK_TIMING");
        s_vbt.enabled = e && e[0] == '1';
        if (s_vbt.enabled) {
            QueryPerformanceFrequency(&s_vbt.frequency);
            fprintf(stderr, "  [VBLOCK] timing on (RECOMP_VBLOCK_TIMING)\n");
        }
    }
    return s_vbt.enabled;
}

static void vbt_report(LARGE_INTEGER now)
{
    double ms;
    if (!s_vbt.first.QuadPart) { s_vbt.first = now; return; }
    if (now.QuadPart - s_vbt.first.QuadPart < s_vbt.frequency.QuadPart) return;
    ms = 1000.0 / (double)s_vbt.frequency.QuadPart;
    fprintf(stderr, "  [VBLOCK] tid %lu per %.0f ms: vb_lock block %u free %u in %.2f ms | blockres from vb %u %.2f ms, other %u %.2f ms, peak %.3f ms\n",
            (unsigned long)GetCurrentThreadId(), (now.QuadPart - s_vbt.first.QuadPart) * ms,
            s_vbt.vb_block, s_vbt.vb_free, s_vbt.vb_time * ms, s_vbt.br_vb, s_vbt.br_vb_time * ms,
            s_vbt.br_other, s_vbt.br_other_time * ms, s_vbt.br_peak * ms);
    s_vbt.vb_block = s_vbt.vb_free = s_vbt.br_vb = s_vbt.br_other = 0;
    s_vbt.vb_time = s_vbt.br_vb_time = s_vbt.br_other_time = s_vbt.br_peak = 0;
    s_vbt.first = now;
}

enum { BR_DIAG = 1, BR_LASTUSE = 2, BR_SNAPSHOT = 4 };
enum { BR_UNKNOWN, BR_EXECUTED, BR_PENDING }; /* xbox_BlockResLastUse */
enum { BR_VB, BR_IB, BR_TEXTURE, BR_SURFACE, BR_OTHER, BR_TYPES };
int xbox_BlockResLastUse(uint32_t at, uint32_t bytes);
int xbox_BlockResPushIdle(uint32_t user, uint32_t submitted);
uint32_t xbox_ContiguousBlockSize(uint32_t va);
/* Keep these result codes in step with the TT engine's BlockResSnapshot API. */
enum {
    BRS_MODE, BRS_OK, BRS_DEVICE, BRS_RANGE, BRS_PENDING, BRS_THREAD,
    BRS_CURSOR, BRS_SEGMENT, BRS_NO_DRAW, BRS_POOL, BRS_KICK, BRS_COUNT
};
int xbox_BlockResSnapshot(uint32_t at, uint32_t bytes, uint32_t user,
                          uint32_t first, uint32_t limit, uint32_t submitted, uint32_t target,
                          uint32_t device, int (*kick)(uint32_t, uint32_t), uint32_t *peak);

/* A patched game also links against an older MSVC engine, conservatively. */
#ifdef _MSC_VER
int obiwan_BlockResUnavailable(uint32_t a, uint32_t b)
{
    (void)a; (void)b;
    return 0;
}
#pragma comment(linker, "/alternatename:xbox_BlockResLastUse=obiwan_BlockResUnavailable")
#pragma comment(linker, "/alternatename:xbox_BlockResPushIdle=obiwan_BlockResUnavailable")
#pragma comment(linker, "/alternatename:xbox_ContiguousBlockSize=obiwan_BlockResUnavailable")
int obiwan_BlockResSnapshot_none(uint32_t at, uint32_t bytes, uint32_t user,
                                 uint32_t first, uint32_t limit, uint32_t submitted, uint32_t target,
                                 uint32_t device, int (*kick)(uint32_t, uint32_t), uint32_t *peak)
{
    (void)at; (void)bytes; (void)user; (void)first; (void)limit; (void)submitted; (void)target;
    (void)device; (void)kick; (void)peak;
    return BRS_MODE;
}
#pragma comment(linker, "/alternatename:xbox_BlockResSnapshot=obiwan_BlockResSnapshot_none")
#endif

typedef struct {
    uint32_t resource, offset, size, block_esp;
} BlockResLock;
static RECOMP_TLS const BlockResLock *s_blockres_lock;

static int blockres_options(void)
{
    static RECOMP_TLS int config = -1;
    if (config < 0) {
        const char *diag = getenv("RECOMP_BLOCKRES_DIAG");
        const char *lastuse = getenv("RECOMP_BLOCKRES_LASTUSE");
        const char *snapshot = getenv("RECOMP_BLOCKRES_SNAPSHOT");
        config = ((diag && diag[0] == '1' && !diag[1]) ? BR_DIAG : 0) |
                 ((lastuse && lastuse[0] == '1' && !lastuse[1]) ? BR_LASTUSE : 0) |
                 /* (Claude, Jin'ha 5 h) snapshot on by default; RECOMP_BLOCKRES_SNAPSHOT=0 turns it off */
                 ((snapshot && snapshot[0] == '0' && !snapshot[1]) ? 0 : BR_SNAPSHOT);
    }
    return config;
}

static int blockres_header_valid(uint32_t res)
{
    return res >= 0x00010000u && res <= GUEST_RAM_END - 0x18u;
}

static unsigned blockres_type(uint32_t common)
{
    switch (common & 0x70000u) {
    case 0x00000u: return BR_VB;
    case 0x10000u: return BR_IB;
    case 0x40000u: return BR_TEXTURE;
    case 0x50000u: return BR_SURFACE;
    default: return BR_OTHER;
    }
}

static int blockres_busy(uint32_t res, uint32_t common, unsigned type)
{
    if (common & 0x780000u) return 1;
    if (type == BR_SURFACE) {
        uint32_t parent = MEM32(res + 0x14u);
        return blockres_header_valid(parent) && (MEM32(parent) & 0x780000u);
    }
    return 0;
}

/* (Claude) Why a busy VB came back unknown, for the [BLOCKRES] line. */
enum { BRU_NOLOCK, BRU_RES, BRU_ESP, BRU_RET, BRU_SIZE0, BRU_RANGE, BRU_STAMP, BRU_IDLE, BRU_N };
static RECOMP_TLS unsigned s_blockres_why[BRU_N];

static int blockres_vb_state(uint32_t res, uint32_t *at, uint32_t *bytes)
{
    const BlockResLock *lock = s_blockres_lock;
    int why = !lock ? BRU_NOLOCK : lock->resource != res ? BRU_RES :
              lock->block_esp != g_esp ? BRU_ESP : MEM32(g_esp) != 0x0036B208u ? BRU_RET :
              -1;
    if (why >= 0) { ++s_blockres_why[why]; return BR_UNKNOWN; }
    /* GetData (0x36CCF0) sets the contiguous alias bit. SizeToLock refers to
     * the requested interval. VB creation allocates a 12-byte header with
     * Common/Data/Lock and never saves the allocation size there. */
    uint32_t data = MEM32(res + 4u) | 0x80000000u, size = lock->size;
    if (data <= 0x80000000u || data >= 0x84000000u ||
        lock->offset >= 0x84000000u - data) { ++s_blockres_why[BRU_RANGE]; return BR_UNKNOWN; }
    /* (Claude) Obi-Wan locks whole buffers (SizeToLock 0, every busy wait of
     * window 2). The header has no size, so take the rest of the contiguous
     * block that holds the data. Huge blocks (a shared pool) stay unknown. */
    if (!size) {
        size = xbox_ContiguousBlockSize(data + lock->offset);
        if (!size || size > 0x40000u) { ++s_blockres_why[BRU_SIZE0]; return BR_UNKNOWN; }
    }
    if (size > 0x84000000u - data - lock->offset) { ++s_blockres_why[BRU_RANGE]; return BR_UNKNOWN; }
    *at = data + lock->offset;
    *bytes = size;
    int state = xbox_BlockResLastUse(*at, size);
    if (state == BR_UNKNOWN) ++s_blockres_why[BRU_STAMP];
    return state;
}

static RECOMP_TLS unsigned s_snapshot_result[BRS_COUNT];
static RECOMP_TLS uint64_t s_snapshot_bytes;
static RECOMP_TLS uint32_t s_snapshot_peak;

static int blockres_kick(uint32_t device, uint32_t target)
{
    return obiwan_try_kickoff(device, target, MEM32(device + 0x2304u));
}

static int blockres_try_snapshot(uint32_t at, uint32_t bytes, int state, uint32_t *peak)
{
    if (state == BR_PENDING) return BRS_PENDING;
    if (!bytes || bytes > 0x40000u ||
        (s_blockres_lock->size && bytes > xbox_ContiguousBlockSize(at))) return BRS_RANGE;
    uint32_t device = MEM32(0x00379C30u);
    if (device < 0x00010000u || device > GUEST_RAM_END - 0x230Cu ||
        MEM32(0x00379C60u) || (MEM8(device + 0xCu) & 4u)) return BRS_DEVICE;
    /* MakeSpace (0x3706A0) uses +0x10 as the JUMP target and +0x14 as
     * the end of the ring. KickOff uses +0x18 as the last submitted cursor. */
    uint32_t first = MEM32(device + 0x10u), limit = MEM32(device + 0x14u);
    if (limit <= first || limit - first > xbox_ContiguousBlockSize(first)) return BRS_RANGE;
    return xbox_BlockResSnapshot(at, bytes, MEM32(device + 0x2304u), first, limit,
                                 MEM32(device + 0x18u), MEM32(device), device,
                                 blockres_kick, peak);
}

/* (Claude) Why the push was not idle: device/flags, unsubmitted bytes in
 * the game's buffer, engine PUT/GET or draws, a non-invalidate suffix. */
enum { BRP_DEV, BRP_EXTRA, BRP_ENGINE, BRP_SUFFIX, BRP_WRAP, BRP_N };
static RECOMP_TLS unsigned s_push_why[BRP_N];
static RECOMP_TLS uint64_t s_push_extra_sum;

static int blockres_push_idle(void)
{
    uint32_t device = MEM32(0x00379C30u);
    if (device < 0x00010000u || device > GUEST_RAM_END - 0x2308u ||
        MEM32(0x00379C60u) || (MEM8(device + 0xCu) & 4u)) { ++s_push_why[BRP_DEV]; return 0; }
    uint32_t cursor = MEM32(device);
    uint32_t submitted = MEM32(device + 0x18u);
    uint32_t extra = cursor - submitted;
    if (cursor < submitted) ++s_push_why[BRP_WRAP];
    else if (extra > 128u) { ++s_push_why[BRP_EXTRA]; s_push_extra_sum += extra; }
    /* The original VB lock can append NV097_INVALIDATE_VERTEX_CACHE before
     * entering this wrapper. Accept a short suffix only if every word belongs
     * to complete invalidations, starting at an idle decoder's packet boundary. */
    if (submitted < 0x80000000u || cursor > 0x84000000u ||
        extra > 128u || (extra & 7u) ||
        !xbox_BlockResPushIdle(MEM32(device + 0x2304u), submitted)) {
        if (cursor - submitted <= 128u) ++s_push_why[BRP_ENGINE];
        return 0;
    }
    for (uint32_t at = submitted; at != cursor; at += 8u)
        if (MEM32(at) != 0x00041710u || MEM32(at + 4u) != 0) { ++s_push_why[BRP_SUFFIX]; return 0; }
    return 1;
}

typedef struct {
    unsigned calls, busy, executed, pending, unknown, avoidable, skipped;
    LONGLONG ticks;
} BlockResCount;
static RECOMP_TLS BlockResCount s_blockres_count[BR_TYPES];
static RECOMP_TLS LARGE_INTEGER s_blockres_first, s_blockres_frequency;

static void blockres_record(unsigned type, int busy, int state, int avoidable, int skipped,
                            LARGE_INTEGER before, LARGE_INTEGER after, LONGLONG ticks)
{
    BlockResCount *count = &s_blockres_count[type];
    ++count->calls;
    count->busy += busy;
    count->executed += busy && state == BR_EXECUTED;
    count->pending += busy && state == BR_PENDING;
    count->unknown += busy && state == BR_UNKNOWN;
    count->avoidable += avoidable;
    count->skipped += skipped;
    count->ticks += ticks;

    if (!s_blockres_frequency.QuadPart) QueryPerformanceFrequency(&s_blockres_frequency);
    if (!s_blockres_first.QuadPart) s_blockres_first = before;
    LONGLONG window = after.QuadPart - s_blockres_first.QuadPart;
    if (window < s_blockres_frequency.QuadPart) return;

    const double ms = 1000.0 / (double)s_blockres_frequency.QuadPart;
    char groups[BR_TYPES][96];
    BlockResCount total = { 0 };
    for (unsigned i = 0; i < BR_TYPES; ++i) {
        const BlockResCount *row = &s_blockres_count[i];
        snprintf(groups[i], sizeof(groups[i]), "%u/%u/%u/%.2f/%u", row->calls, row->busy,
                 row->calls - row->busy, row->ticks * ms, row->avoidable);
        total.calls += row->calls;
        total.busy += row->busy;
        total.executed += row->executed;
        total.pending += row->pending;
        total.unknown += row->unknown;
        total.avoidable += row->avoidable;
        total.skipped += row->skipped;
        total.ticks += row->ticks;
        s_blockres_count[i] = (BlockResCount){0};
    }
    fprintf(stderr, "  [BLOCKRES] tid %lu ventana_ms %.0f llamadas %u ocupadas %u libres %u original_ms %.2f"
                    " ultima_ejecutada %u pendiente %u desconocida %u evitables %u omitidas %u"
                    " | llamadas/ocupadas/libres/original_ms/evitables VB %s IB %s TEX %s SURF %s OTRO %s\n",
            (unsigned long)GetCurrentThreadId(), window * ms, total.calls, total.busy,
            total.calls - total.busy, total.ticks * ms, total.executed, total.pending,
            total.unknown, total.avoidable, total.skipped,
            groups[BR_VB], groups[BR_IB], groups[BR_TEXTURE], groups[BR_SURFACE], groups[BR_OTHER]);
    fprintf(stderr, "  [BLOCKRES] desconocida_por sin_lock %u recurso %u esp %u ret %u size0 %u rango %u sello %u | ocupadas_con_push_inactivo %u | push_no_inactivo dev %u sin_enviar %u (media %llu B) motor %u sufijo %u vueltas %u\n",
            s_blockres_why[BRU_NOLOCK], s_blockres_why[BRU_RES], s_blockres_why[BRU_ESP],
            s_blockres_why[BRU_RET], s_blockres_why[BRU_SIZE0], s_blockres_why[BRU_RANGE],
            s_blockres_why[BRU_STAMP], s_blockres_why[BRU_IDLE],
            s_push_why[BRP_DEV], s_push_why[BRP_EXTRA],
            (unsigned long long)(s_push_why[BRP_EXTRA] ? s_push_extra_sum / s_push_why[BRP_EXTRA] : 0),
            s_push_why[BRP_ENGINE], s_push_why[BRP_SUFFIX], s_push_why[BRP_WRAP]);
    if (blockres_options() & BR_SNAPSHOT) {
        fprintf(stderr, "  [BLOCKRES] snapshot aceptadas %u rechazadas modo %u dispositivo %u rango %u"
                        " pendiente %u ejecutor %u cursor %u segmento %u sin_draw %u pool %u envio %u"
                        " | copia_B_s %.0f pico_pool_B %u\n",
                s_snapshot_result[BRS_OK], s_snapshot_result[BRS_MODE], s_snapshot_result[BRS_DEVICE],
                s_snapshot_result[BRS_RANGE], s_snapshot_result[BRS_PENDING], s_snapshot_result[BRS_THREAD],
                s_snapshot_result[BRS_CURSOR], s_snapshot_result[BRS_SEGMENT], s_snapshot_result[BRS_NO_DRAW],
                s_snapshot_result[BRS_POOL], s_snapshot_result[BRS_KICK],
                1000.0 * s_snapshot_bytes / (window * ms), s_snapshot_peak);
        memset(s_snapshot_result, 0, sizeof(s_snapshot_result));
        s_snapshot_bytes = 0;
    }
    memset(s_blockres_why, 0, sizeof(s_blockres_why));
    memset(s_push_why, 0, sizeof(s_push_why));
    s_push_extra_sum = 0;
    s_blockres_first = after;
}
#endif

void sub_0036B1D0(void)
{
#ifdef _WIN32
    BlockResLock lock;
    const BlockResLock *previous = NULL;
    int with_range = blockres_options() && (MEM32(g_esp + 20u) & 0xA0u) == 0;
    if (with_range) {
        /* stdcall entry: VB, OffsetToLock, SizeToLock, ppbData, Flags.
         * The generated lock saves two registers before pushing res and the
         * return address for BlockOnResource. Keep ppbData in the original. */
        lock = (BlockResLock){ MEM32(g_esp + 4u), MEM32(g_esp + 8u),
                               MEM32(g_esp + 12u), g_esp - 16u };
        previous = s_blockres_lock;
        s_blockres_lock = &lock;
    }
    if (vbt_on()) {
        LARGE_INTEGER before, after;
        int block = (MEM32(g_esp + 20u) & 0xA0u) == 0;
        QueryPerformanceCounter(&before);
        s_vbt.in_vb++;
        obiwan_vblock_orig();
        s_vbt.in_vb--;
        QueryPerformanceCounter(&after);
        if (block) s_vbt.vb_block++; else s_vbt.vb_free++;
        s_vbt.vb_time += after.QuadPart - before.QuadPart;
        vbt_report(after);
    } else {
        obiwan_vblock_orig();
    }
    if (with_range) s_blockres_lock = previous;
#else
    obiwan_vblock_orig();
#endif
}

void sub_003708B0(void)
{
    obiwan_note_lock(0x3708B0u);
#ifdef _WIN32
    int options = blockres_options();
    int timing = vbt_on();
    int diag = options & BR_DIAG;
    int busy = 0, state = BR_UNKNOWN, avoidable = 0, skip = 0;
    unsigned type = BR_OTHER;
    uint32_t res = 0, at = 0, bytes = 0;
    if (options) {
        res = MEM32(g_esp + 4u);
        if (blockres_header_valid(res)) {
            uint32_t common = MEM32(res);
            type = blockres_type(common);
            busy = blockres_busy(res, common, type);
            if (busy && type == BR_VB) {
                state = blockres_vb_state(res, &at, &bytes);
                int idle = (diag || ((options & BR_LASTUSE) && state == BR_EXECUTED)) &&
                           blockres_push_idle();
                if (diag && idle) ++s_blockres_why[BRU_IDLE];
                avoidable = state == BR_EXECUTED && idle;
                skip = avoidable && (options & BR_LASTUSE);
            }
        }
    }
    LARGE_INTEGER before, original_before, after;
    if (timing || diag) QueryPerformanceCounter(&before);
    if (timing || diag) original_before = before;
    if (!skip && busy && type == BR_VB && (options & BR_SNAPSHOT)) {
        uint32_t peak = 0;
        int result = blockres_try_snapshot(at, bytes, state, &peak);
        skip = result == BRS_OK;
        if (diag) {
            ++s_snapshot_result[result];
            if (skip) {
                s_snapshot_bytes += bytes;
                s_snapshot_peak = peak;
            } else {
                QueryPerformanceCounter(&original_before);
            }
        }
    }
    if (skip) {
        /* Preserve the original busy-VB path's Lock write and stdcall ret 4.
         * The generated outer lock still writes ppbData and performs ret 20. */
        MEM32(res + 8u) = 0;
        g_esp += 8u;
    } else {
        obiwan_blockres_orig();
    }
    if (timing || diag) {
        QueryPerformanceCounter(&after);
        LONGLONG d = after.QuadPart - before.QuadPart;
        if (timing) {
            if (s_vbt.in_vb) { s_vbt.br_vb++; s_vbt.br_vb_time += d; }
            else { s_vbt.br_other++; s_vbt.br_other_time += d; }
            if (d > s_vbt.br_peak) s_vbt.br_peak = d;
        }
        if (diag) blockres_record(type, busy, state, avoidable, skip, before, after,
                                  skip ? 0 : after.QuadPart - original_before.QuadPart);
    }
#else
    obiwan_blockres_orig();
#endif
}

void sub_003711E0(void)
{
    obiwan_note_lock(0x3711E0u);
    obiwan_lock2d_orig();
}
