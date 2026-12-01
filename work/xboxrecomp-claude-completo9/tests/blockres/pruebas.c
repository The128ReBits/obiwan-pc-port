/* Execute the game wrappers, original generated XDK routines and engine
 * tracker. Mock only host services and the GPU work beyond the tracker. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); exit(1); } \
} while (0)

#define XBOX_CONTIG_BASE 0x80000000u
#define XBOX_CONTIG_SIZE 0x04000000u
#define NV_VERTEX_ATTRS 16u
static const uint32_t device = 0x30000u, user_base = 0x40000u;
static const uint32_t resource = 0x50000u, parent = 0x51000u;
static const uint32_t stack = 0x60000u, out = 0x70000u;
static const uint32_t data = 0x80002000u, packet = 0x80008000u;
static const uint32_t submitted = 0x80010000u;
static const uint32_t busy_ref = 0x00080000u;
static unsigned fences, lock2d_notes, active_segment_bytes;
static int dma_mode;
static uint32_t last_fence;
static LONGLONG ticks = 100;
uint8_t *guest;
uint32_t g_esp, g_eax, g_ecx, g_edx, ebx, edi, esi;

static BOOL test_counter(LARGE_INTEGER *counter)
{
    counter->QuadPart = ++ticks;
    return TRUE;
}

static BOOL test_frequency(LARGE_INTEGER *frequency)
{
    frequency->QuadPart = 1000;
    return TRUE;
}

#define QueryPerformanceCounter test_counter
#define QueryPerformanceFrequency test_frequency
#include "submit_gpu.c"
#undef QueryPerformanceCounter
#undef QueryPerformanceFrequency

void sub_0036CDA0(void);
void sub_0036CCF0(void);
void sub_00370940(void);
static void sub_00370FB0(void) { g_esp += 36u; }
static void sub_003706A0(void) { CHECK(0); }
#pragma warning(push)
#pragma warning(disable: 4102) /* The generated XDK labels every basic block. */
#include ".build/xdk_real.inc"
#pragma warning(pop)

ptrdiff_t xbox_GetMemoryOffset(void) { return (ptrdiff_t)guest; }
size_t xbox_GetMemorySize(void) { return 0x00400000u; }
volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset)
{
    CHECK(offset == 0x800040u || offset == 0x800044u);
    return &MEM32(user_base + offset - 0x800000u);
}
int nv2a_pb_dma_walk(void) { return dma_mode; }
uint32_t nv2a_pb_seg_pend_bytes(uint32_t va)
{
    CHECK(va == submitted);
    return active_segment_bytes;
}

#include ".build/motor_real.inc"

int xbox_RecompFix(const char *name) { (void)name; return 0; }
/* (Claude) One 16 KiB contiguous block holds the test VB data. */
uint32_t xbox_ContiguousBlockSize(uint32_t va)
{
    return va >= data && va < data + 0x4000u ? data + 0x4000u - va : 0;
}
void obiwan_fence_orig(void)
{
    ++fences;
    last_fence = MEM32(g_esp + 4);
    g_esp += 12u;
}
void xbox_GpuCpuLocked(uint32_t common, uint32_t address, uint32_t why)
{
    (void)common;
    (void)address;
    if (why == 0x3711E0u) ++lock2d_notes;
}
int xbox_ObiWanSubmitPushbuffer(uint32_t flush, uint32_t put_reg, uint32_t put)
{
    (void)flush; (void)put_reg; (void)put;
    CHECK(0);
    return 0;
}
int xbox_ObiWanFlushCpuWrites(uint32_t flush, uint32_t *requested)
{
    (void)flush; (void)requested;
    CHECK(0);
    return 0;
}
void obiwan_flush_orig(void) { CHECK(0); }
void obiwan_kickoff_orig(void) { CHECK(0); }

static void setup(void)
{
    guest = VirtualAlloc(NULL, XBOX_CONTIG_BASE + XBOX_CONTIG_SIZE, MEM_RESERVE, PAGE_READWRITE);
    CHECK(guest);
    CHECK(VirtualAlloc(guest, xbox_GetMemorySize(), MEM_COMMIT, PAGE_READWRITE));
    CHECK(VirtualAlloc(guest + XBOX_CONTIG_BASE, 0x00020000u, MEM_COMMIT, PAGE_READWRITE));
    MEM32(0x00379C30u) = device;
    MEM32(device) = submitted;
    MEM32(device + 4u) = submitted + 0x100u;
    MEM32(device + 0x18u) = submitted;
    MEM32(device + 0x1Cu) = 0xBEEFu;
    MEM32(device + 0x2304u) = user_base;
    MEM32(user_base + 0x40u) = submitted - XBOX_CONTIG_BASE;
    MEM32(user_base + 0x44u) = submitted - XBOX_CONTIG_BASE;
    MEM32(resource + 4u) = data - XBOX_CONTIG_BASE;
    s_gpu.attr[0] = (VertexAttr){ data + 0xFF0u, 2u, 4u, 16u };
    s_gpu.idx[0] = 0;
    s_gpu.idx[1] = 1;
    s_gpu.idx_count = 2;
}

static void vb_lock(uint32_t common, uint32_t offset, uint32_t size, uint32_t flags,
                    unsigned expected_waits, int resets_lock)
{
    const uint32_t before_cursor = MEM32(device);
    const unsigned before_fences = fences;
    const uint32_t lock_marker = 0x1234u;
    MEM32(resource) = common;
    MEM32(resource + 8u) = lock_marker;
    MEM32(out) = 0;
    g_esp = stack;
    MEM32(stack) = 0x11111111u;
    MEM32(stack + 4u) = resource;
    MEM32(stack + 8u) = offset;
    MEM32(stack + 12u) = size;
    MEM32(stack + 16u) = out;
    MEM32(stack + 20u) = flags;
    sub_0036B1D0();
    CHECK(g_esp == stack + 24u);
    CHECK(MEM32(out) == data + offset);
    CHECK(fences - before_fences == expected_waits);
    CHECK(MEM32(resource + 8u) == (resets_lock ? 0u : lock_marker));
    CHECK(MEM32(device) == before_cursor + ((flags & 0x10u) ? 0u : 8u));
    if (!(flags & 0x10u)) {
        CHECK(MEM32(before_cursor) == 0x41710u);
        CHECK(MEM32(before_cursor + 4u) == 0u);
    }
}

static void lock2d(uint32_t flags, unsigned expected_waits)
{
    unsigned before_fences = fences, before_notes = lock2d_notes;
    g_esp = stack;
    MEM32(stack + 4u) = resource;
    MEM32(stack + 8u) = MEM32(stack + 12u) = MEM32(stack + 20u) = 0;
    MEM32(stack + 16u) = out;
    MEM32(stack + 24u) = flags;
    sub_003711E0();
    CHECK(g_esp == stack + 28u);
    CHECK(fences - before_fences == expected_waits);
    CHECK(lock2d_notes - before_notes == 1u);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    int enabled = strcmp(argv[1], "off") != 0;
    int diag = !strcmp(argv[1], "diag") || !strcmp(argv[1], "both");
    int candidate = !strcmp(argv[1], "lastuse") || !strcmp(argv[1], "both");
    setup();

    CHECK(xbox_BlockResLastUse(data, 1) == BLOCKRES_UNKNOWN);
    blockres_begin_draw();
    blockres_note_index_words((const uint32_t *)(guest + packet + 0xFFCu), 2);
    if (s_blockres_draw) blockres_note_vertex_ranges();
    const uint32_t at = data + 0xFF0u;
    const uint32_t size = 32u;
    CHECK(xbox_BlockResLastUse(at, size) == (enabled ? BLOCKRES_PENDING : BLOCKRES_UNKNOWN));
    CHECK(!xbox_BlockResPushIdle(user_base, submitted));
    vb_lock(busy_ref, 0xFF0u, size, 0, 1, 1);
    CHECK(last_fence == 0xBEEFu);
    blockres_finish_draw();
    CHECK(xbox_BlockResLastUse(at, size) == (enabled ? BLOCKRES_EXECUTED : BLOCKRES_UNKNOWN));
    CHECK(blockres_read_state(BLOCKRES_INDEX_PAYLOAD, packet + 0xFFCu, 8u) ==
          (enabled ? BLOCKRES_EXECUTED : BLOCKRES_UNKNOWN));
    CHECK(xbox_BlockResLastUse(packet + 0xFFCu, 8u) == BLOCKRES_UNKNOWN);
    /* A page no draw ever read cannot be in flight; one read page is enough. */
    CHECK(xbox_BlockResLastUse(at, size + 4096u) == (enabled ? BLOCKRES_EXECUTED : BLOCKRES_UNKNOWN));
    CHECK(xbox_BlockResLastUse(data + 0x3000u, 16u) == BLOCKRES_UNKNOWN);
    CHECK(xbox_BlockResLastUse(at & 0x03FFFFFFu, size) == BLOCKRES_UNKNOWN);
    CHECK(xbox_BlockResLastUse(0x83FFFFFFu, 2u) == BLOCKRES_UNKNOWN);
    vb_lock(busy_ref, 0xFF0u, size, 0, !candidate, 1);
    CHECK(!s_blockres_lock);
    puts("PASS VB enlazado, draw pendiente/ejecutada, cruce 4 KiB y ABI del lock");

    /* Whole-buffer lock (SizeToLock 0, what Obi-Wan does): rest of the block. */
    vb_lock(busy_ref, 0xFF0u, 0, 0, !candidate, 1);
    vb_lock(busy_ref, 0x2FF0u, 0, 0, 1, 1);
    vb_lock(busy_ref, 0x1FF0u, size, 0, !candidate, 1);   /* page 0x80003000 was read */
    vb_lock(busy_ref, 0xFFFFFFFFu, size, 0, 1, 1);
    vb_lock(0, 0xFF0u, size, 0, 1, 1);
    CHECK(last_fence == 0x1234u);
    vb_lock(0x10000u | busy_ref, 0xFF0u, size, 0, 1, 1);
    vb_lock(0x40000u | busy_ref, 0xFF0u, size, 0, 1, 1);
    MEM32(resource + 0x14u) = parent;
    MEM32(parent) = 0x40000u | busy_ref;
    vb_lock(0x50000u, 0xFF0u, size, 0, 1, 0);
    puts("PASS IB/indices copiados, textura, superficie con padre, VB libre y rangos sin evidencia");

    MEM32(user_base + 0x44u) -= 4u;
    vb_lock(busy_ref, 0xFF0u, size, 0, 1, 1);
    MEM32(user_base + 0x44u) += 4u;
    active_segment_bytes = 4;
    vb_lock(busy_ref, 0xFF0u, size, 0, 1, 1);
    active_segment_bytes = 0;
    dma_mode = 1;
    vb_lock(busy_ref, 0xFF0u, size, 0, 1, 1);
    dma_mode = 0;
    MEM32(submitted) = 0x417FCu;
    MEM32(submitted + 4u) = 5u;
    vb_lock(busy_ref, 0xFF0u, size, 0, 1, 1);
    MEM32(submitted) = 0x41710u;
    MEM32(submitted + 4u) = 0;
    vb_lock(busy_ref, 0xFF0u, size, 0x10u, !candidate, 1);
    puts("PASS PUT/GET pendiente, paquete parcial, modo DMA y draw sin publicar bloquean el candidato");

    unsigned before_blockres = s_vbt.br_vb;
    vb_lock(busy_ref, 0xFF0u, size, 0x20u, 0, 0);
    vb_lock(busy_ref, 0xFF0u, size, 0x80u, 0, 0);
    CHECK(s_vbt.br_vb == before_blockres);
    MEM32(resource) = 0x40000u | busy_ref;
    unsigned before_other = s_vbt.br_other;
    lock2d(0x20u, 0);
    CHECK(s_vbt.br_other == before_other);
    lock2d(0, 1);
    CHECK(s_vbt.br_other == before_other + 1u);
    puts("PASS NOOVERWRITE en VB y Lock2DSurface conserva el salto del XDK y la nota de CPU");

    if (diag) {
        CHECK(s_blockres_count[BR_VB].avoidable == 4u);
        CHECK(s_blockres_count[BR_VB].skipped == (candidate ? 4u : 0u));
        CHECK(s_blockres_count[BR_VB].pending == 1u);
        CHECK(s_blockres_count[BR_IB].busy == 1u);
        CHECK(s_blockres_count[BR_TEXTURE].busy == 2u);
        CHECK(s_blockres_count[BR_SURFACE].busy == 1u);
        ticks += 1000;
        lock2d(0, 1);
        CHECK(!s_blockres_count[BR_TEXTURE].calls);
        vb_lock(busy_ref, 0xFF0u, size, 0x30u, 0, 0);
    } else {
        CHECK(!s_blockres_count[BR_VB].calls);
    }
    printf("PASS modo %s\n", argv[1]);
    return 0;
}
