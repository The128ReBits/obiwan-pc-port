/* Execute the game wrappers, original generated XDK routines and engine
 * tracker, snapshots and vertex fetch. Mock the submission registers and
 * the driver-facing draw, with live GET published at each packet. */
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
static const uint32_t ring_end = 0x80018000u, large_vb = 0x80040000u;
static const uint32_t busy_ref = 0x00080000u;
static unsigned fences, lock2d_notes, active_segment_bytes, kicks;
static int dma_mode, native_kick, snapshot_mode;
static HANDLE start_worker, worker_entered, draw_entered, draw_continue;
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
    CHECK(va == MEM32(device + 0x18u));
    return active_segment_bytes;
}

static int gpu_diag_timers(void) { return 0; }
static void rt_copy_wc(void *dst, const void *src, size_t n) { memcpy(dst, src, n); }
int xbox_RecompFix(const char *name);
#include ".build/motor_real.inc"

int xbox_RecompFix(const char *name)
{
    return snapshot_mode && (!strcmp(name, "PB_GET_LIVE") || !strcmp(name, "PB_WRAP") ||
                             !strcmp(name, "VERTEX_FETCH_PLAN"));
}
/* (Claude) One 16 KiB contiguous block holds the test VB data. */
uint32_t xbox_ContiguousBlockSize(uint32_t va)
{
    if (va >= data && va < data + 0x4000u) return data + 0x4000u - va;
    if (va >= submitted && va < ring_end) return ring_end - va;
    if (va >= large_vb && va < large_vb + BR_SNAPSHOT_LIMIT) return large_vb + BR_SNAPSHOT_LIMIT - va;
    return 0;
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
    CHECK(snapshot_mode && flush == 0xFD100410u && put_reg == user_base + 0x40u);
    if (!native_kick) return 0;
    ++kicks;
    MemoryBarrier();
    MEM32(put_reg) = put;
    if (start_worker) {
        CHECK(SetEvent(start_worker));
        CHECK(WaitForSingleObject(worker_entered, 5000) == WAIT_OBJECT_0);
    }
    return 1;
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
    CHECK(VirtualAlloc(guest + XBOX_CONTIG_BASE, 0x00080000u, MEM_COMMIT, PAGE_READWRITE));
    MEM32(0x00379C30u) = device;
    MEM32(device) = submitted;
    MEM32(device + 4u) = submitted + 0x100u;
    MEM32(device + 0x10u) = submitted;
    MEM32(device + 0x14u) = ring_end;
    MEM32(device + 0x18u) = submitted;
    MEM32(device + 0x1Cu) = 0xBEEFu;
    MEM32(device + 0x2304u) = user_base;
    MEM32(device + 0x2308u) = 0xFD000000u;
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
    CHECK(MEM32(out) == (MEM32(resource + 4u) | XBOX_CONTIG_BASE) + offset);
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

static uint32_t queue_draw(void)
{
    uint32_t cursor = MEM32(device);
    MEM32(cursor) = 0x40000u | NV097_SET_BEGIN_END;
    MEM32(cursor + 4u) = 5u;
    MEM32(cursor + 8u) = 0x41810u; /* DRAW_ARRAYS, three vertices */
    MEM32(cursor + 12u) = 0x02000000u;
    MEM32(cursor + 16u) = 0x40000u | NV097_SET_BEGIN_END;
    MEM32(cursor + 20u) = 0;
    MEM32(device) = cursor + 24u;
    return cursor + 16u;
}

static void reset_ring(uint32_t cursor)
{
    CHECK(!s_snapshot_count && !s_snapshot_open);
    MEM32(device) = MEM32(device + 0x18u) = cursor;
    MEM32(user_base + 0x40u) = MEM32(user_base + 0x44u) = cursor - XBOX_CONTIG_BASE;
}

static void expect_snapshot_flags(uint32_t offset, uint32_t bytes, uint32_t flags, unsigned result)
{
    unsigned before_kicks = kicks, before_results = s_snapshot_result[result];
    vb_lock(busy_ref, offset, bytes, flags, result != BRS_OK, 1);
    CHECK(kicks - before_kicks == (result == BRS_OK));
    CHECK(s_snapshot_result[result] == before_results + 1u);
    if (result == BRS_OK) {
        CHECK(MEM32(device) == MEM32(device + 0x18u));
        CHECK(MEM32(user_base + 0x40u) == MEM32(device) - XBOX_CONTIG_BASE);
    }
}

static void expect_snapshot(uint32_t offset, uint32_t bytes, unsigned result)
{
    expect_snapshot_flags(offset, bytes, 0x10u, result);
}

static const uint8_t *expected_vertices;
static uint32_t draw_at;

static void draw_primitive(void)
{
    enum { stride = 4, vertices = 3, bytes = stride * vertices };
    s_gpu.attr[0] = (VertexAttr){draw_at, 4u, 4u, stride};
    s_gpu.idx_count = vertices;
    for (unsigned i = 0; i < vertices; ++i) s_gpu.idx[i] = i;
    if (!expected_vertices) return; /* Warm up the executor's BEGIN/END handshake. */
    if (draw_entered) {
        CHECK(SetEvent(draw_entered));
        CHECK(WaitForSingleObject(draw_continue, 5000) == WAIT_OBJECT_0);
    }
    uint8_t upload[bytes];
    blockres_snapshot_copy_wc(upload, guest + draw_at, bytes);
    CHECK(!memcmp(upload, expected_vertices, sizeof upload));
    for (unsigned planned = 0; planned < 2; ++planned) {
        if (planned) vertex_fetch_prepare();
        for (unsigned i = 0; i < vertices; ++i) {
            float values[4];
            CHECK(fetch_attr(&s_gpu.attr[0], i, values));
            for (unsigned j = 0; j < stride; ++j)
                CHECK(values[j] == (float)expected_vertices[i * stride + j] / 255.0f);
        }
    }
    s_fetch_active = 0;
}

static void read_draw(uint32_t end, const uint8_t *values)
{
    expected_vertices = values;
    MEM32(user_base + 0x44u) = end - 16u - XBOX_CONTIG_BASE;
    execute_begin_end(5);
    MEM32(user_base + 0x44u) = end - XBOX_CONTIG_BASE;
    execute_begin_end(0);
    expected_vertices = NULL;
}

typedef struct {
    uint32_t end;
    const uint8_t *values;
    HANDLE can_read;
} SnapshotWorker;

static DWORD WINAPI snapshot_worker(void *arg)
{
    const SnapshotWorker *worker = arg;
    CHECK(WaitForSingleObject(start_worker, 5000) == WAIT_OBJECT_0);
    MEM32(user_base + 0x44u) = worker->end - 16u - XBOX_CONTIG_BASE;
    CHECK(SetEvent(worker_entered));
    execute_begin_end(5);
    CHECK(WaitForSingleObject(worker->can_read, 5000) == WAIT_OBJECT_0);
    expected_vertices = worker->values;
    MEM32(user_base + 0x44u) = worker->end - XBOX_CONTIG_BASE;
    execute_begin_end(0);
    return 0;
}

static void test_snapshots(void)
{
    static const uint8_t old[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    static const uint8_t middle[12] = {1, 2, 13, 14, 15, 16, 17, 18, 9, 10, 11, 12};
    static const uint8_t new[12] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32};
    draw_at = data;
    memcpy(guest + data, old, sizeof old);
    native_kick = 1;
    expect_snapshot(0, 0, BRS_MODE); /* TT has not executed a draw yet. */
    execute_begin_end(5);
    execute_begin_end(0);

    uint32_t first = queue_draw(), second = queue_draw();
    /* Size=0 resolves the whole VB and Flags=0 adds an invalidation after END. */
    expect_snapshot_flags(0, 0, 0, BRS_OK);
    memcpy(guest + data, new, sizeof new);
    read_draw(first, old);
    CHECK(s_snapshot_count == 1u);
    read_draw(second, old);
    CHECK(!s_snapshot_count);
    read_draw(queue_draw(), new);
    puts("PASS snapshot de VB entero, ABI y KickOff, lecturas antiguas y nuevas en CPU y copia D3D11");

    reset_ring(submitted);
    memcpy(guest + data, old, sizeof old);
    first = queue_draw();
    expect_snapshot(2u, 6u, BRS_OK);
    memcpy(guest + data, middle, sizeof middle);
    second = queue_draw();
    expect_snapshot(0, sizeof middle, BRS_OK);
    memcpy(guest + data, new, sizeof new);
    read_draw(first, old);
    CHECK(s_snapshot_count == 1u);
    read_draw(second, middle);
    CHECK(!s_snapshot_count);
    read_draw(queue_draw(), new);
    puts("PASS dos versiones encadenadas, rango parcial y prioridad por byte con PUT coalescido");

    reset_ring(ring_end - 0x100u);
    memcpy(guest + data, old, sizeof old);
    first = queue_draw();
    expect_snapshot(0, sizeof old, BRS_OK);
    memcpy(guest + data, middle, sizeof middle);
    uint32_t jump = MEM32(device);
    MEM32(jump) = (submitted - XBOX_CONTIG_BASE) | 1u;
    MEM32(device) = submitted;
    second = queue_draw();
    expect_snapshot(0, sizeof middle, BRS_OK);
    memcpy(guest + data, new, sizeof new);
    read_draw(first, old);
    read_draw(second, middle);
    CHECK(!s_snapshot_count);
    read_draw(queue_draw(), new);
    puts("PASS wrap por JUMP con dos PUT y dos versiones, incluida la draw de la vuelta nueva");

    reset_ring(submitted);
    first = queue_draw();
    active_segment_bytes = 4u;
    expect_snapshot(0, 0, BRS_SEGMENT);
    active_segment_bytes = 0;
    dma_mode = 1;
    expect_snapshot(0, 0, BRS_MODE);
    dma_mode = 0;
    MEM32(user_base + 0x40u) += 4u;
    expect_snapshot(0, 0, BRS_CURSOR);
    MEM32(user_base + 0x40u) -= 4u;
    MEM8(device + 0xCu) = 4;
    expect_snapshot(0, 0, BRS_DEVICE);
    MEM8(device + 0xCu) = 0;
    blockres_begin_draw();
    blockres_mark(BLOCKRES_VERTEX, data, sizeof old);
    expect_snapshot(0, sizeof old, BRS_PENDING);
    blockres_finish_draw();
    expect_snapshot(0x3FFCu, 8u, BRS_RANGE);
    MEM32(device) = first + 4u; /* END header published without its parameter. */
    expect_snapshot(0, 0, BRS_SEGMENT);
    MEM32(device) -= 4u; /* Whole packets with BEGIN still open. */
    expect_snapshot(0, 0, BRS_SEGMENT);
    MEM32(device) += 8u;
    native_kick = 0;
    expect_snapshot(0, 0, BRS_KICK);
    CHECK(!s_snapshot_count && !s_snapshot_write);
    native_kick = 1;
    reset_ring(submitted);
    MEM32(submitted) = 0x41710u;
    MEM32(submitted + 4u) = 0;
    MEM32(device) += 8u;
    expect_snapshot(0, 0, BRS_NO_DRAW);
    puts("PASS rechazo seguro en DMA, PUT incoherente, VB pendiente, rango, paquete/draw parcial y fallo de KickOff");

    reset_ring(submitted);
    MEM32(resource + 4u) = large_vb - XBOX_CONTIG_BASE;
    draw_at = large_vb;
    unsigned slots = BR_SNAPSHOT_POOL / BR_SNAPSHOT_LIMIT;
    uint32_t draws[BR_SNAPSHOT_POOL / BR_SNAPSHOT_LIMIT];
    for (unsigned i = 0; i < slots; ++i) {
        memset(guest + draw_at, (int)i, sizeof old);
        draws[i] = queue_draw();
        expect_snapshot(0, BR_SNAPSHOT_LIMIT, BRS_OK);
    }
    CHECK(s_snapshot_peak == BR_SNAPSHOT_POOL);
    uint32_t last = queue_draw();
    expect_snapshot(0, BR_SNAPSHOT_LIMIT, BRS_POOL);
    CHECK(s_snapshot_count == slots);
    uint8_t uniform[12] = {0};
    read_draw(draws[0], uniform);
    CHECK(s_snapshot_count == slots - 1);
    memcpy(guest + draw_at, new, sizeof new);
    expect_snapshot(0, BR_SNAPSHOT_LIMIT, BRS_OK);
    memset(guest + draw_at, 255, sizeof old);
    for (unsigned i = 1; i < slots; ++i) {
        memset(uniform, (int)i, sizeof uniform);
        read_draw(draws[i], uniform);
    }
    read_draw(last, new);
    CHECK(!s_snapshot_count && !s_snapshot_read && !s_snapshot_write);
    puts("PASS pool real de 8 MiB lleno, espera original, reciclado circular y liberacion completa");

    reset_ring(submitted);
    MEM32(resource + 4u) = data - XBOX_CONTIG_BASE;
    draw_at = data;
    memcpy(guest + data, old, sizeof old);
    SnapshotWorker worker = {queue_draw(), old, CreateEvent(NULL, TRUE, FALSE, NULL)};
    start_worker = CreateEvent(NULL, TRUE, FALSE, NULL);
    worker_entered = CreateEvent(NULL, TRUE, FALSE, NULL);
    draw_entered = CreateEvent(NULL, TRUE, FALSE, NULL);
    draw_continue = CreateEvent(NULL, TRUE, FALSE, NULL);
    CHECK(worker.can_read && start_worker && worker_entered && draw_entered && draw_continue);
    HANDLE thread = CreateThread(NULL, 0, snapshot_worker, &worker, 0, NULL);
    CHECK(thread);
    expect_snapshot(0, 0, BRS_OK);
    memcpy(guest + data, new, sizeof new);
    CHECK(SetEvent(worker.can_read));
    CHECK(WaitForSingleObject(draw_entered, 5000) == WAIT_OBJECT_0);
    (void)queue_draw();
    expect_snapshot(0x1000u, sizeof old, BRS_THREAD);
    CHECK(SetEvent(draw_continue));
    CHECK(WaitForSingleObject(thread, 5000) == WAIT_OBJECT_0);
    CHECK(!s_snapshot_count);
    CloseHandle(thread);
    CloseHandle(worker.can_read);
    CloseHandle(start_worker);
    CloseHandle(worker_entered);
    CloseHandle(draw_entered);
    CloseHandle(draw_continue);
    start_worker = worker_entered = draw_entered = draw_continue = NULL;
    puts("PASS publicacion y lectura desde dos hilos, y espera original si END tiene el lock");

    CHECK(s_snapshot_result[BRS_OK] == slots + 7);
    CHECK(s_snapshot_bytes >= BR_SNAPSHOT_POOL);
    ticks += 1000;
    MEM32(resource) = 0x40000u | busy_ref;
    lock2d(0, 1);
    CHECK(!s_snapshot_result[BRS_OK] && !s_snapshot_bytes);
    puts("PASS contadores por motivo, ancho de banda y pico del pool");
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    int enabled = strcmp(argv[1], "off") != 0;
    int diag = !strcmp(argv[1], "diag") || !strcmp(argv[1], "both");
    int candidate = !strcmp(argv[1], "lastuse") || !strcmp(argv[1], "both");
    snapshot_mode = !strcmp(argv[1], "snapshot");
    setup();
    if (snapshot_mode) {
        test_snapshots();
        puts("PASS modo snapshot");
        return 0;
    }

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
    if (!enabled) {
        reset_ring(submitted);
        uint32_t end = queue_draw();
        vb_lock(busy_ref, 0xFF0u, 0, 0x10u, 1, 1);
        read_draw(end, NULL);
        CHECK(!kicks && !s_snapshot_count && !s_snapshot_ready);
        puts("PASS snapshot apagado: draw encolada conserva la espera y PUT");
    }
    printf("PASS modo %s\n", argv[1]);
    return 0;
}
