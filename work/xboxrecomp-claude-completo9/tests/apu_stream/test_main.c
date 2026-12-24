/* Stream voices stopped and started again, the way DirectSound does it.
 *
 * GitHub #8 (2026-12): the music cut in and out when a fight was retried,
 * and on a second retry there was none at all. DirectSound (Obi-Wan USA,
 * DSOUND 0x003B12DB) stops a stream voice by clearing PERSIST and writing
 * VOICE_OFF, then retires both of its SSLs with E_ABORT: to the title, a
 * stopped voice holds no segments. The VP kept both SSL counts. When the
 * voice was started again and the title's second packet was late, the VP
 * moved on from SSL A into the old SSL B -- the previous play's segments,
 * or the new audio DirectSound had since put in those buffers -- and the
 * real SSL B, once loaded, was joined at the old one's segment, its start
 * skipped.
 *
 * apu_vp.c is compiled into this file so fe_method and the fetch can be
 * driven directly against a small fake guest RAM.
 *
 *   apu_stream_test         the fix on (default): a restarted voice plays
 *                           exactly what a fresh voice would
 *   apu_stream_test --old   with RECOMP_FIX_STREAM_OFF=0: the old behaviour
 *                           is back, and the checks above see it
 *
 * Run with: ctest --test-dir <build> */
#include "../../src/apu/apu_vp.c"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Symbols the VP takes from the rest of the APU. */
MCPXAPUState *g_state;
struct McpxApuDebug g_dbg, g_dbg_cache;
int g_dbg_voice_monitor = -1;
uint64_t g_dbg_muted_voices[4];
uint8_t *g_apu_ram_ptr;

#define RAM_SIZE    0x100000u
#define VOICE_BASE  0x10000u   /* NV_PAPU_VPVADDR */
#define SSL_BASE    0x20000u   /* NV_PAPU_VPSSLADDR: 8-byte segment descriptors */
#define NOTIFY_BASE 0x28000u   /* NV_PAPU_FENADDR */
#define DATA_BASE   0x40000u   /* page p's samples at DATA_BASE + p * 0x100 */
#define SEG_LEN     64         /* samples per segment */

#define V_MUSIC 66             /* the music voice in the play logs */
#define V_FRESH 67             /* never used before */

#define FMT_STREAM (NV_PAVS_VOICE_CFG_FMT_DATA_TYPE | \
                    ((uint32_t)NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S16 << 28) | \
                    ((uint32_t)NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_B16 << 30))
#define FMT_PERSIST_STREAM (FMT_STREAM | NV_PAVS_VOICE_CFG_FMT_PERSIST)

static uint8_t *s_ram;
static int s_failures;

uint8_t *mcpx_apu_phys(uint64_t addr)
{
    if (addr >= RAM_SIZE) {
        fprintf(stderr, "FAIL: guest access at 0x%llX is outside the fake RAM\n",
                (unsigned long long)addr);
        exit(1);
    }
    return s_ram + addr;
}

const char *mcpx_apu_phys_class(uint64_t addr) { (void)addr; return "fake"; }
int apu_env_on(const char *name)
{
    const char *v = getenv(name);
    return v && *v && *v != '0';
}
ApuIrqStats apu_irq_stats;
void mcpx_apu_idle_wake(MCPXAPUState *d) { (void)d; }

/* As kernel_bridge.c: on unless RECOMP_FIX_<name> starts with '0'. */
int xbox_RecompFix(const char *name)
{
    char var[64];
    const char *v;
    snprintf(var, sizeof var, "RECOMP_FIX_%s", name);
    v = getenv(var);
    return !(v && *v == '0');
}

#define CHECK(cond, ...) do { if (!(cond)) { \
    fprintf(stderr, "FAIL line %d: ", __LINE__); \
    fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); s_failures++; } } while (0)

/* ---- fake RAM: page p, sample i holds p * 100 + i + 1 ---- */

static void make_page(unsigned page)
{
    uint32_t desc[2] = {
        DATA_BASE + page * 0x100u,
        SEG_LEN | ((uint32_t)NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_B16 << 16),
    };
    memcpy(s_ram + SSL_BASE + page * 8u, desc, sizeof(desc));
    for (int i = 0; i < SEG_LEN; i++) {
        int16_t s = (int16_t)(page * 100 + i + 1);
        memcpy(s_ram + desc[0] + 2u * i, &s, 2);
    }
}

static void setup(MCPXAPUState *d)
{
    memset(s_ram, 0, RAM_SIZE);
    memset(d, 0, sizeof(*d));
    qemu_cond_init(&d->cond);
    d->regs[NV_PAPU_VPVADDR] = VOICE_BASE;
    d->regs[NV_PAPU_VPSSLADDR] = SSL_BASE;
    d->regs[NV_PAPU_FENADDR] = NOTIFY_BASE;
    for (unsigned p = 0; p < 32; p++)
        make_page(p);
}

static int active(MCPXAPUState *d, uint16_t v)
{
    return voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                          NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE) != 0;
}

/* ---- what the title writes ---- */

static void pio(MCPXAPUState *d, uint32_t method, uint32_t arg)
{
    fe_method(d, method, arg);
}

static void load_ssl(MCPXAPUState *d, uint16_t v, uint32_t method,
                     unsigned base, unsigned count)
{
    pio(d, NV1BA0_PIO_SET_CURRENT_VOICE, v);
    pio(d, method, (base << 8) | count);
}

/* DSOUND's Load then Play: SSL A, then VOICE_ON. */
static void start_voice(MCPXAPUState *d, uint16_t v, unsigned a_base,
                        unsigned a_count)
{
    pio(d, NV1BA0_PIO_SET_CURRENT_VOICE, v);
    pio(d, NV1BA0_PIO_SET_VOICE_CFG_FMT, FMT_PERSIST_STREAM);
    pio(d, NV1BA0_PIO_SET_VOICE_SSL_A, (a_base << 8) | a_count);
    pio(d, NV1BA0_PIO_SET_ANTECEDENT_VOICE,
        NV1BA0_PIO_SET_ANTECEDENT_VOICE_LIST_2D_TOP << 16);
    pio(d, NV1BA0_PIO_VOICE_ON, v);
}

/* ---- what the processor plays ---- */

#define MAX_LOG 2048
typedef struct { int vals[MAX_LOG]; int n; } Log;

static void add_page(Log *l, unsigned page, int from, int to)
{
    for (int i = from; i < to && l->n < MAX_LOG; i++)
        l->vals[l->n++] = (int)page * 100 + i + 1;
}

/* `frames` frames of 32 source samples, fetched as the frame thread does. */
static void play(MCPXAPUState *d, uint16_t v, int frames, Log *l)
{
    float buf[NUM_SAMPLES_PER_FRAME][2];
    for (int f = 0; f < frames; f++) {
        int got = voice_fetch_contiguous(d, v, buf, NUM_SAMPLES_PER_FRAME);
        for (int i = 0; i < got && l->n < MAX_LOG; i++)
            l->vals[l->n++] = (int)lrintf(buf[i][0] * 32768.0f);
    }
}

static const char *describe(int val, char *buf, size_t n)
{
    if (val < 0) snprintf(buf, n, "nothing");
    else if (val == 0) snprintf(buf, n, "silence");
    else snprintf(buf, n, "page %d sample %d", (val - 1) / 100, (val - 1) % 100);
    return buf;
}

/* -1 when equal, else the first sample where they differ. */
static int first_difference(const Log *a, const Log *b)
{
    int n = a->n > b->n ? a->n : b->n;
    for (int i = 0; i < n; i++) {
        int x = i < a->n ? a->vals[i] : -1, y = i < b->n ? b->vals[i] : -1;
        if (x != y) return i;
    }
    return -1;
}

static int check_log(const char *what, const Log *got, const Log *want)
{
    char g[48], w[48];
    int i = first_difference(got, want);
    if (i < 0) return 1;
    CHECK(0, "%s: sample %d is %s, expected %s (%d samples played, %d expected)",
          what, i, describe(i < got->n ? got->vals[i] : -1, g, sizeof g),
          describe(i < want->n ? want->vals[i] : -1, w, sizeof w),
          got->n, want->n);
    return 0;
}

/* ---- the fight and its retry ---- */

enum { STOP_BY_TITLE, STOP_FRAME_FIRST };

/* DSOUND's flush (0x003B12DB): FMT without PERSIST, then VOICE_OFF. With
 * STOP_FRAME_FIRST the processor reaches the voice between the two writes
 * and ends it itself (a stream voice without PERSIST outside its release). */
static void stop_voice(MCPXAPUState *d, uint16_t v, int mode)
{
    pio(d, NV1BA0_PIO_SET_CURRENT_VOICE, v);
    pio(d, NV1BA0_PIO_SET_VOICE_CFG_FMT, FMT_STREAM);
    if (mode == STOP_FRAME_FIRST) {
        Log none = { {0}, 0 };
        play(d, v, 1, &none);
        CHECK(!active(d, v) && none.n == 0,
              "the processor kept playing a stream voice without PERSIST");
    }
    pio(d, NV1BA0_PIO_VOICE_OFF, v);
    CHECK(!active(d, v), "voice %u still active after VOICE_OFF", (unsigned)v);
}

/* The first fight: SSL A = pages 0,1 and SSL B = pages 4,5; A is loaded
 * again (pages 8,9) on its DONE, and the retry stops the voice 32 samples
 * into B -- both SSLs loaded, as in the logs ("SSL B 1 seg (loaded)"). */
static void first_play(MCPXAPUState *d, uint16_t v, int stop_mode)
{
    static Log got, want;
    got.n = want.n = 0;
    start_voice(d, v, 0, 2);
    load_ssl(d, v, NV1BA0_PIO_SET_VOICE_SSL_B, 4, 2);
    play(d, v, 4, &got);
    load_ssl(d, v, NV1BA0_PIO_SET_VOICE_SSL_A, 8, 2);
    play(d, v, 1, &got);
    add_page(&want, 0, 0, SEG_LEN);
    add_page(&want, 1, 0, SEG_LEN);
    add_page(&want, 4, 0, 32);
    check_log("first play", &got, &want);
    stop_voice(d, v, stop_mode);
}

/* The retry: SSL A = pages 12,13 at VOICE_ON and the next packet late, so
 * A runs out (frames 5-7 have nothing to play); then SSL B = pages 16,17. */
static void retry(MCPXAPUState *d, uint16_t v, Log *got)
{
    start_voice(d, v, 12, 2);
    play(d, v, 7, got);
    load_ssl(d, v, NV1BA0_PIO_SET_VOICE_SSL_B, 16, 2);
    play(d, v, 4, got);
}

static void expected_retry(Log *want)
{
    want->n = 0;
    add_page(want, 12, 0, SEG_LEN);
    add_page(want, 13, 0, SEG_LEN);
    add_page(want, 16, 0, SEG_LEN);
    add_page(want, 17, 0, SEG_LEN);
}

/* The harness itself: a voice never used before plays the retry as
 * expected, so a difference below comes from what the first play left. */
static void fresh_voice_plays_the_retry(void)
{
    static MCPXAPUState d;
    static Log got, want;
    setup(&d);
    got.n = 0;
    retry(&d, V_FRESH, &got);
    expected_retry(&want);
    check_log("fresh voice (harness)", &got, &want);
}

static void restart_plays_only_what_it_was_given(int stop_mode)
{
    static MCPXAPUState d;
    static Log got, want;
    const char *name = stop_mode == STOP_BY_TITLE ? "retry, stopped by VOICE_OFF"
                     : "retry, ended by the processor first";
    setup(&d);
    first_play(&d, V_MUSIC, stop_mode);
    CHECK(d.vp.ssl[V_MUSIC].count[0] == 0 && d.vp.ssl[V_MUSIC].count[1] == 0,
          "%s: the stopped voice still holds SSL A %u seg, SSL B %u seg"
          " (DirectSound has retired both)", name,
          d.vp.ssl[V_MUSIC].count[0], d.vp.ssl[V_MUSIC].count[1]);
    got.n = 0;
    retry(&d, V_MUSIC, &got);
    expected_retry(&want);
    check_log(name, &got, &want);
}

/* --old: with RECOMP_FIX_STREAM_OFF=0 the old SSL B is played again. */
static void switch_off_brings_the_old_behaviour_back(void)
{
    static MCPXAPUState d;
    static Log got, want;
    setup(&d);
    first_play(&d, V_MUSIC, STOP_BY_TITLE);
    got.n = 0;
    retry(&d, V_MUSIC, &got);
    expected_retry(&want);
    int i = first_difference(&got, &want);
    char g[48];
    CHECK(i >= 0, "switch off: the retry played as with the fix on");
    if (i >= 0)
        fprintf(stderr, "  old behaviour: sample %d of the retry is %s\n", i,
                describe(i < got.n ? got.vals[i] : -1, g, sizeof g));
}

/* VOICE_OFF arrives on the title's thread. It must not change the voice's
 * SSLs while the frame thread is in the middle of fetching it. */
static MCPXAPUState s_lock_d;
static volatile LONG s_off_done;

static DWORD WINAPI voice_off_thread(LPVOID arg)
{
    (void)arg;
    fe_method(&s_lock_d, NV1BA0_PIO_VOICE_OFF, V_MUSIC);
    InterlockedExchange(&s_off_done, 1);
    return 0;
}

static void voice_off_waits_for_the_mix(int expect_wait)
{
    MCPXAPUState *d = &s_lock_d;
    HANDLE t;
    DWORD r;

    setup(d);
    start_voice(d, V_MUSIC, 12, 2);
    voice_spin_lock(d, V_MUSIC);              /* the frame thread mixes it */
    InterlockedExchange(&s_off_done, 0);
    t = CreateThread(NULL, 0, voice_off_thread, NULL, 0, NULL);
    r = WaitForSingleObject(t, 200);
    if (expect_wait)
        CHECK(r == WAIT_TIMEOUT,
              "VOICE_OFF went ahead while the processor was fetching the voice");
    else
        CHECK(r == WAIT_OBJECT_0, "switch off: VOICE_OFF waited for the mix");
    voice_spin_unlock(d, V_MUSIC);
    CHECK(WaitForSingleObject(t, 1000) == WAIT_OBJECT_0 && s_off_done,
          "VOICE_OFF did not finish once the voice was mixed");
    CloseHandle(t);
    CHECK(!active(d, V_MUSIC), "voice still active after VOICE_OFF");
}

/* RECOMP_APU_SSL_ADVANCE=1 (upstream PR #342): SSL A runs out, SSL B is
 * empty, and the title loads A again instead of B. The processor plays the
 * new A rather than waiting on the empty B forever. */
static void empty_list_passes_to_the_loaded_one(void)
{
    static MCPXAPUState d;
    static Log got, want;
    setup(&d);
    got.n = want.n = 0;
    start_voice(&d, V_MUSIC, 12, 2);
    play(&d, V_MUSIC, 7, &got);                 /* A done, B empty: waits */
    load_ssl(&d, V_MUSIC, NV1BA0_PIO_SET_VOICE_SSL_A, 20, 2);
    play(&d, V_MUSIC, 4, &got);
    add_page(&want, 12, 0, SEG_LEN);
    add_page(&want, 13, 0, SEG_LEN);
    add_page(&want, 20, 0, SEG_LEN);
    add_page(&want, 21, 0, SEG_LEN);
    check_log("SSL advance: empty B, A loaded again", &got, &want);
}

int main(int argc, char **argv)
{
    int old = argc > 1 && !strcmp(argv[1], "--old");

    s_ram = (uint8_t *)calloc(1, RAM_SIZE);
    if (!s_ram) return 2;
    /* Read once (cached) by the VP; the checks above it must hold with it on. */
    if (!old)
        _putenv("RECOMP_APU_SSL_ADVANCE=1");

    fresh_voice_plays_the_retry();
    if (old) {
        switch_off_brings_the_old_behaviour_back();
        voice_off_waits_for_the_mix(0);
    } else {
        restart_plays_only_what_it_was_given(STOP_BY_TITLE);
        restart_plays_only_what_it_was_given(STOP_FRAME_FIRST);
        voice_off_waits_for_the_mix(1);
        empty_list_passes_to_the_loaded_one();
    }

    free(s_ram);
    if (s_failures) {
        fprintf(stderr, "%d check(s) failed\n", s_failures);
        return 1;
    }
    puts(old ? "PASS: with RECOMP_FIX_STREAM_OFF=0 the old SSL B plays again "
               "on a retry, and these checks see it."
             : "PASS: a stream voice stopped and started again plays only the "
               "SSLs it was given, from their first segment, like a fresh "
               "voice; VOICE_OFF waits while the voice is being fetched.");
    return 0;
}
