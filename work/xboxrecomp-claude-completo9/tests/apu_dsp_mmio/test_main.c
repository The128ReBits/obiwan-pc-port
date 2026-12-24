/* A title thread's reads and writes of the GP's memories (the 0x30000 MMIO
 * window) while the frame thread runs the GP (issues #17 and #18).
 *
 * From 0.5.3 every access in that window took d->lock, which the frame
 * thread holds across a whole frame, the GP program included. The title
 * thread then waited out most of a frame, often a whole 8-frame period, for
 * each dword, and Obi-Wan fell to 4 fps wherever DirectSound updated the
 * effect parameters. Only GPRST/EPRST lock now.
 *
 * The GP boots a program that runs a busy loop, then requests idle on
 * every frame, so the DSP never falls back to the passthrough mix. The
 * title thread writes and reads X memory words through the MMIO
 * entry point and times each access, first with RECOMP_FIX_APU_DSP_MMIO=0
 * (every access locked, as 0.5.3-0.5.5) for reference, then as shipped.
 * The fake RAM is the same as apu_lifecycle's: mcpx_apu_phys resolves a low
 * physical address to the buffer + address. */
#include "apu_state.h"
#include "apu.h"
#include "apu_xaudio2.h"
#include "apu_regs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  include <windows.h>
#  define sleep_ms(ms) Sleep(ms)
#  define set_env(k, v) _putenv_s(k, v)
#else
#  include <time.h>
#  include <unistd.h>
#  define sleep_ms(ms) usleep((ms) * 1000)
#  define set_env(k, v) setenv(k, v, 1)
#endif

void *recomp_lookup(unsigned long address) { (void)address; abort(); }
void *recomp_lookup_manual(unsigned long address) { (void)address; abort(); }

/* ---- fake device: every xa2_* symbol, so apu_xaudio2.o is not linked ---- */
static int dev_open;
int  xa2_init(void)            { dev_open = 1; return 1; }
void xa2_shutdown(void)        { dev_open = 0; }
int  xa2_is_active(void)       { return dev_open; }
int  xa2_output_channels(void) { return APU_STEREO_CHANNELS; }
#ifdef _WIN32
void xa2_pause_output(int paused) { (void)paused; }
#endif
int  xa2_get_buffer_size(void) { return 512; }
int  xa2_get_buffer_count(void) { return 4; }
unsigned xa2_underruns(void)   { return 0; }
void xa2_poll_recovery(void)   {}
int  xa2_queued_samples(void)  { return 0; }
uint64_t xa2_samples_played(void) { return 0; }
void xa2_expect_drain(void)    {}
int  xa2_submit_samples(const int16_t *s, int n) { (void)s; (void)n; return 1; }

#define FAKE_RAM    (256u << 10)
#define SGE_TABLE   0x00010000u
#define GP_PAGE0    0x00020000u
#define GP_PAGE1    0x00021000u
#define APU_GP      0x30000u
#define ACCESSES    64

static const uint32_t gp_program[] = {
    0x060880, 0x000005, /* do #8 through P:$005 */
    0x06FF8F, 0x000004, /* do #4095 through P:$004 */
    0x000000,           /* nop (inner loop) */
    0x000000,           /* nop (outer loop) */
    0x0A8420,           /* bset #0,X:$FFFFC4 (halt for this frame) */
    0x0C0000,           /* jmp $000 (next frame) */
};

static int failures;

static void check(int ok, const char *what)
{
    printf("  %-66s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

static uint32_t *dword(uint8_t *ram, uint32_t phys)
{
    return (uint32_t *)(ram + phys);
}

static double now_us(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER t;
    if (!f.QuadPart)
        QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart * 1e6 / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e6 + ts.tv_nsec / 1e3;
#endif
}

struct timing { double max_us, total_us; int wrong, gp_cycles; };

/* An APU with the GP running the busy program and the frame thread going;
 * ACCESSES X-memory writes and read-backs from this thread, each timed. */
static struct timing measure(uint8_t *ram, const char *mmio_fix)
{
    struct timing t = { 0 };
    MCPXAPUState *d;
    int i;

    set_env("RECOMP_FIX_APU_DSP", "1");
    set_env("RECOMP_FIX_APU_DSP_MMIO", mmio_fix);
    set_env("RECOMP_APU_DSP_ACK", "off");
    memset(ram, 0, FAKE_RAM);
    *dword(ram, SGE_TABLE) = GP_PAGE0;
    *dword(ram, SGE_TABLE + 8) = GP_PAGE1;
    memcpy(ram + GP_PAGE0, gp_program, sizeof gp_program);

    d = mcpx_apu_init_standalone(ram);
    if (!d) { failures++; return t; }
    d->regs[NV_PAPU_GPSADDR] = SGE_TABLE;
    d->regs[NV_PAPU_GPSMAXSGE] = 1;
    d->regs[NV_PAPU_TVL2D] = 0xFFFF;
    d->regs[NV_PAPU_TVL3D] = 0xFFFF;
    d->regs[NV_PAPU_TVLMP] = 0xFFFF;
    /* Release the GP (bootstrap from scratch), then start the sequencer. */
    mcpx_apu_mmio_write(d, APU_GP + NV_PAPU_GPRST,
                        NV_PAPU_GPRST_GPRST | NV_PAPU_GPRST_GPDSPRST, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL, NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_SECTL, 1u << 3, 4);
    sleep_ms(50);                          /* let the frame thread get going */

    for (i = 0; i < ACCESSES; i++) {
        uint32_t want = 0x100000u + (uint32_t)i;
        uint32_t addr = APU_GP + NV_PAPU_GPXMEM + 0x800u * 4 + (uint32_t)i * 4;
        double t0 = now_us(), dt;
        mcpx_apu_mmio_write(d, addr, want, 4);
        if ((uint32_t)mcpx_apu_mmio_read(d, addr, 4) != want)
            t.wrong++;
        dt = now_us() - t0;
        t.total_us += dt;
        if (dt > t.max_us)
            t.max_us = dt;
        sleep_ms(1);                       /* a title spreads its accesses out */
    }
    mcpx_apu_shutdown(d);
    t.gp_cycles = g_dbg.gp.cycles;          /* the frame thread has joined */
    return t;
}

int main(void)
{
    uint8_t *ram = (uint8_t *)calloc(1, FAKE_RAM);
    struct timing locked, free_;
    char what[128];

    if (!ram) { fprintf(stderr, "out of memory\n"); return 2; }
    setvbuf(stdout, NULL, _IONBF, 0);

    locked = measure(ram, "0");
    printf("  reference, every access locked (0.5.3-0.5.5): max %.0f us,"
           " %.0f us for %d\n", locked.max_us, locked.total_us, ACCESSES);
    free_ = measure(ram, "1");
    printf("  as shipped: max %.0f us, %.0f us for %d\n",
           free_.max_us, free_.total_us, ACCESSES);

    snprintf(what, sizeof what, "GP still ran at shutdown (%d/%d cycles per frame)",
             locked.gp_cycles, free_.gp_cycles);
    check(locked.gp_cycles >= 65000 && free_.gp_cycles >= 65000, what);
    check(locked.wrong == 0 && free_.wrong == 0, "every X word reads back what was written");
    snprintf(what, sizeof what, "busy GP: slowest write+read %.0f us (limit 500)", free_.max_us);
    check(free_.max_us < 500.0, what);
    snprintf(what, sizeof what, "%d write+reads take %.1f ms in all (limit 5)",
             ACCESSES, free_.total_us / 1000.0);
    check(free_.total_us < 5000.0, what);

    printf("%s: %d failure(s)\n", failures ? "FAIL" : "PASS", failures);
    free(ram);
    return failures ? 1 : 0;
}
