/* How long the title waits for the frame thread.
 *
 * DirectSound switches a buffer's voices off and spins until its service
 * routine has seen the idle trap of each; it posts the GP a command and spins
 * until the last one is taken. The frame thread slept through both: up to a
 * 667 us slice per voice, up to a 5.3 ms period per command. Here the main
 * thread plays the title and its service routine against the real frame
 * thread. `--old` runs with both switches at 0 and expects the old waits, so
 * the limits are known to tell the two apart. */
#include "apu_state.h"
#include "apu.h"
#include "apu_xaudio2.h"
#include "apu_regs.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The runtime links against the title's dispatch; nothing here calls it. */
void *recomp_lookup(unsigned long address) { (void)address; abort(); }
void *recomp_lookup_manual(unsigned long address) { (void)address; abort(); }

/* ---- fake device: every xa2_* symbol, so apu_xaudio2.o is not linked ----
 * Its queue never falls, so after 200 ms the host clock paces the thread. */
int  xa2_init(void)            { return 1; }
void xa2_shutdown(void)        {}
int  xa2_is_active(void)       { return 1; }
int  xa2_output_channels(void) { return APU_STEREO_CHANNELS; }
void xa2_pause_output(int paused) { (void)paused; }
int  xa2_get_buffer_size(void) { return 512; }
int  xa2_get_buffer_count(void) { return 4; }
unsigned xa2_underruns(void)   { return 0; }
void xa2_poll_recovery(void)   {}
int  xa2_queued_samples(void)  { return 1 << 20; }
uint64_t xa2_samples_played(void) { return 0; }
void xa2_expect_drain(void)    {}
int  xa2_submit_samples(const int16_t *s, int n) { (void)s; (void)n; return 1; }

#define RAM_SIZE   (4u << 20)
#define VOICE_BASE 0x00100000u
#define SGE_TABLE  0x00010000u
#define GP_PAGE    0x00020000u
#define DOORBELL   (GP_PAGE + 0x810u)
#define VP(off)    (0x20000u + (off))
#define GP(off)    (0x30000u + (off))

static uint8_t *s_ram;
static int s_failures;

static void check(int ok, const char *what)
{
    printf("  %-62s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) s_failures++;
}

static double now_us(void)
{
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    return (double)c.QuadPart * 1e6 / (double)f.QuadPart;
}

static int by_value(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

/* List `n` voices, first to last. */
static void list_voices(MCPXAPUState *d, const int *v, int n)
{
    for (int i = 0; i < n; i++)
        *(uint32_t *)(s_ram + VOICE_BASE + v[i] * NV_PAVS_SIZE +
                      NV_PAVS_VOICE_TAR_PITCH_LINK) =
            i + 1 < n ? (uint32_t)v[i + 1] : 0xFFFFu;
    mcpx_apu_mmio_write(d, NV_PAPU_TVL2D, n ? (uint32_t)v[0] : 0xFFFFu, 4);
}

/* Stop a buffer of three voices; serve each trap as DirectSound's routine
 * does. Returns the time to the last one, or -1 if they never all came. */
static double stop_three(MCPXAPUState *d)
{
    int v[3] = { 66, 67, 68 }, n = 3;
    double t0;

    list_voices(d, v, n);
    t0 = now_us();
    for (int i = 0; i < 3; i++)
        mcpx_apu_mmio_write(d, VP(NV1BA0_PIO_VOICE_OFF), (uint32_t)v[i], 4);
    while (n) {
        if (now_us() - t0 > 1e6)
            return -1;
        if ((mcpx_apu_mmio_read(d, NV_PAPU_FECTL, 4) & NV_PAPU_FECTL_FEMETHMODE)
                != NV_PAPU_FECTL_FEMETHMODE_TRAPPED)
            continue;
        int gone = (int)mcpx_apu_mmio_read(d, NV_PAPU_FEDECPARAM, 4), m = 0;
        for (int i = 0; i < n; i++)
            if (v[i] != gone) v[m++] = v[i];
        n = m;
        list_voices(d, v, n);
        mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0xFFFFFFFFu, 4);
        mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                            NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
    }
    return now_us() - t0;
}

static unsigned frames_in(DWORD ms)
{
    unsigned a = apu_irq_stats.se_frames;
    double t0 = now_us();
    Sleep(ms);
    return (unsigned)((apu_irq_stats.se_frames - a) * 1e6 / (now_us() - t0));
}

int main(int argc, char **argv)
{
    enum { TRIES = 200 };
    static double t[TRIES];
    int old = argc > 1 && !strcmp(argv[1], "--old"), lost = 0;
    unsigned rate_idle, rate_busy;
    MCPXAPUState *d;

    setvbuf(stdout, NULL, _IONBF, 0);
    _putenv_s("RECOMP_DISPATCH_GATE", "1");
    s_ram = (uint8_t *)calloc(1, RAM_SIZE);
    d = s_ram ? mcpx_apu_init_standalone(s_ram) : NULL;
    if (!d) return 2;
    printf("apu_wake: %s\n", old ? "both switches off" : "both switches on");

    mcpx_apu_mmio_write(d, NV_PAPU_VPVADDR, VOICE_BASE, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_TVL3D, 0xFFFF, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_TVLMP, 0xFFFF, 4);
    list_voices(d, NULL, 0);
    mcpx_apu_mmio_write(d, NV_PAPU_FETFORCE1,
                        NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_SECTL, 1u << 3, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                        NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
    Sleep(400);
    check(d->pace_stalled, "the host clock paces the thread");

    for (int i = 0; i < TRIES; i++) {
        t[i] = stop_three(d);
        lost += t[i] < 0;
        Sleep(i % 4);
    }
    qsort(t, TRIES, sizeof t[0], by_value);
    printf("  stop of three voices: median %.0f us, 90%% %.0f us\n",
           t[TRIES / 2], t[TRIES * 9 / 10]);
    check(!lost, "every voice trapped");
    if (old)
        check(t[TRIES / 2] > 900, "old: a slice per voice");
    else
        check(t[TRIES / 2] < 500, "the voices retire back to back");

    /* An idle voice left listed traps again and again: the early wakes must
     * run out and leave the pace to the timer. Nobody serves it here, then
     * the front end is resumed by hand many times over. */
    {
        int v = 70;
        list_voices(d, &v, 1);
        mcpx_apu_mmio_write(d, VP(NV1BA0_PIO_VOICE_OFF), 70, 4);
        unsigned traps = apu_irq_stats.traps;
        double t0 = now_us();
        while (now_us() - t0 < 200000)
            if ((mcpx_apu_mmio_read(d, NV_PAPU_FECTL, 4) &
                 NV_PAPU_FECTL_FEMETHMODE) == NV_PAPU_FECTL_FEMETHMODE_TRAPPED)
                mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                                    NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
        traps = apu_irq_stats.traps - traps;
        printf("  a voice never retired: %u traps in 200 ms\n", traps);
        check(traps > 50 && traps < 300 * 18 + 600, "its traps are bounded");
        list_voices(d, NULL, 0);
        mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0xFFFFFFFFu, 4);
        mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                            NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
    }

    /* A GP that only idles never takes the command: the doorbell
     * stands, the most early frames there can be. The rate must not move. */
    *(uint32_t *)(s_ram + SGE_TABLE) = GP_PAGE;
    *(uint32_t *)(s_ram + SGE_TABLE + 8) = GP_PAGE + 0x1000;
    /* MOVEP #1,X:$FFFFC4 (idle until the next frame); JMP $0 */
    ((uint32_t *)(s_ram + GP_PAGE))[0] = 0x08F484;
    ((uint32_t *)(s_ram + GP_PAGE))[1] = 0x000001;
    ((uint32_t *)(s_ram + GP_PAGE))[2] = 0x0C0000;
    Sleep(50);
    rate_idle = frames_in(1000);
    mcpx_apu_mmio_write(d, NV_PAPU_GPSADDR, SGE_TABLE, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_GPSMAXSGE, 1, 4);
    mcpx_apu_mmio_write(d, GP(NV_PAPU_GPRST), 3, 4);
    {
        unsigned long a = apu_irq_stats.se_frames;
        double t0 = now_us();
        int ahead = 0, polls = 0;
        while (now_us() - t0 < 1000000) {
            *(volatile uint32_t *)(s_ram + DOORBELL) = 2;
            if (d->period_early) ahead++;
            polls++;
            Sleep(0);
        }
        rate_busy = (unsigned)((apu_irq_stats.se_frames - a) * 1e6
                               / (now_us() - t0));
        printf("  frames a second: %u quiet, %u with a command waiting;"
               " ahead in %d of %d polls\n", rate_idle, rate_busy, ahead, polls);
        if (old)
            check(!ahead, "old: no frame ahead of its period");
        else
            check(ahead > polls / 4, "frames run ahead for the command");
    }
    check(rate_idle > 1400 && rate_idle < 1600, "1500 frames a second");
    check(rate_busy > 1400 && rate_busy < 1600, "and with a command waiting");

    mcpx_apu_shutdown(d);
    printf("apu_wake: %s\n", s_failures ? "FAILED" : "all passed");
    return s_failures != 0;
}
