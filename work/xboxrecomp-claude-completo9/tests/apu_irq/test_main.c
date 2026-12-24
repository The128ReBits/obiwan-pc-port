/* The APU raises its interrupt the way the title's driver expects.
 *
 * The driver arms FETFORCE1 so that an idle voice traps the front end, and
 * resumes it from its ISR. This checks the device half of that: the trap
 * records the method and latches FETINTSTS, which asserts GINTSTS when IEN
 * allows; the ISR's ack clears it even though the front end is still trapped
 * (it acks before it resumes, and a re-latched bit would replay the stale
 * method on the next delivery); nothing after the resume brings it back; a
 * masked trap keeps the line low and an unarmed one does not trap.
 *
 * A trap only sets set_irq; the frame thread turns that into the line. An
 * ISTS write runs the same update, so a write of 0 (acks nothing) stands in
 * for the frame thread here. */
#include "apu_state.h"
#include "apu.h"
#include "apu_regs.h"

#include <stdio.h>
#include <stdlib.h>

/* The runtime links against the title's dispatch; nothing here calls it. */
void *recomp_lookup(unsigned long address) { (void)address; abort(); }
void *recomp_lookup_manual(unsigned long address) { (void)address; abort(); }

static int failures;
#define CHECK(name, cond) \
    do { if (!(cond)) { printf("FAIL: %s\n", name); failures++; } } while (0)

#define VP(off) (0x20000u + (off))

static uint32_t reg(MCPXAPUState *d, uint32_t r) { return d->regs[r]; }
static int line(MCPXAPUState *d) { return !!(reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_GINTSTS); }
static void settle(MCPXAPUState *d) { mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0, 4); }

/* 6. The title acknowledges ISTS from its own thread, without the APU's lock,
 *    while the frame thread turns a trap into the line. Each round one side
 *    traps an idle voice and runs the frame thread's update, the other acks
 *    the notification bits (not the trap) at the same moment. Whoever comes
 *    last, a latched trap has to leave the line up: with it down nobody asks
 *    again and the front end stays trapped for good.
 *    RECOMP_FIX_APU_IRQ_LINE=0 shows how often the old update lost it. */
int mcpx_apu_irq_line(void);
#ifdef _WIN32
#define ROUNDS 400000
static MCPXAPUState *r_d;
static volatile LONG r_go, r_done;

static DWORD WINAPI acker(LPVOID arg)
{
    LONG i;
    (void)arg;
    for (i = 1; i <= ROUNDS; i++) {
        while (r_go != i) YieldProcessor();
        mcpx_apu_mmio_write(r_d, NV_PAPU_ISTS, NV_PAPU_ISTS_FENINTSTS, 4);
        InterlockedExchange(&r_done, i);
    }
    return 0;
}

static long race(MCPXAPUState *d)
{
    long lost = 0;
    LONG i;
    volatile int spin;
    HANDLE t;

    r_d = d;
    r_go = r_done = 0;
    mcpx_apu_mmio_write(d, NV_PAPU_FETFORCE1,
                        NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE, 4);
    t = CreateThread(NULL, 0, acker, NULL, 0, NULL);
    if (!t) return -1;
    for (i = 1; i <= ROUNDS; i++) {
        mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0xFFFFFFFFu, 4);
        mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                            NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
        InterlockedExchange(&r_go, i);
        for (spin = 0; spin < i % 64; spin++) { }
        mcpx_apu_mmio_write(d, VP(SE2FE_IDLE_VOICE), 66, 4);
        settle(d);
        while (r_done != i) YieldProcessor();
        if (!mcpx_apu_irq_line() || !line(d))
            lost++;
    }
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    return lost;
}
#endif

int main(void)
{
    MCPXAPUState *d = (MCPXAPUState *)calloc(1, sizeof(*d));
    if (!d) return 2;
    qemu_mutex_init(&d->lock);
    qemu_cond_init(&d->cond);
    qemu_cond_init(&d->idle_cond);
    printf("apu_irq: running\n");

    /* The title's own sequence: IEN 0xD9, FETFORCE1 = SE2FE_IDLE_VOICE. */
    mcpx_apu_mmio_write(d, NV_PAPU_IEN, 0xD9, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_FETFORCE1,
                        NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE, 4);
    settle(d);
    CHECK("quiet before any trap", !line(d));

    /* 1. An idle voice traps the front end and raises the line. */
    mcpx_apu_mmio_write(d, VP(SE2FE_IDLE_VOICE), 66, 4);
    CHECK("FECTL trapped",
          (reg(d, NV_PAPU_FECTL) & NV_PAPU_FECTL_FEMETHMODE)
              == NV_PAPU_FECTL_FEMETHMODE_TRAPPED);
    CHECK("trap reason requested",
          (reg(d, NV_PAPU_FECTL) & NV_PAPU_FECTL_FETRAPREASON)
              == NV_PAPU_FECTL_FETRAPREASON_REQUESTED);
    CHECK("FEDECMETH/PARAM name the voice",
          reg(d, NV_PAPU_FEDECMETH) == SE2FE_IDLE_VOICE
              && reg(d, NV_PAPU_FEDECPARAM) == 66);
    CHECK("trap asks for the line", d->set_irq);
    settle(d);
    CHECK("FETINTSTS latched", reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_FETINTSTS);
    CHECK("line asserted", line(d));

    /* 2. The ISR acks before it resumes the front end. The trap was one
     *    event: the ack clears it although FECTL is still trapped. */
    mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0xFFFFFFFFu, 4);
    CHECK("ack while trapped drops the line", !line(d));
    CHECK("ack while trapped clears FETINTSTS",
          !(reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_FETINTSTS));

    /* 3. Resumed (FECTL free running, trap reason left at REQUESTED, as the
     *    driver leaves it): a later status update must not bring the old
     *    trap back, or the ISR handles FEDECPARAM's voice a second time. */
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                        NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING
                            | NV_PAPU_FECTL_FETRAPREASON_REQUESTED, 4);
    settle(d);
    CHECK("resume: no stale FETINTSTS",
          !(reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_FETINTSTS));
    CHECK("resume: line low", !line(d));
    CHECK("ISTS clear", reg(d, NV_PAPU_ISTS) == 0);

    /* 3b. The driver halting the front end itself is not a trap. */
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL, NV_PAPU_FECTL_FEMETHMODE_HALTED
                            | NV_PAPU_FECTL_FETRAPREASON_REQUESTED, 4);
    settle(d);
    CHECK("halted: no FETINTSTS",
          !(reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_FETINTSTS));
    CHECK("halted: line low", !line(d));
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                        NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);

    /* 4. Masked: the trap still latches its status but the line stays low. */
    mcpx_apu_mmio_write(d, NV_PAPU_IEN, 0x00, 4);
    mcpx_apu_mmio_write(d, VP(SE2FE_IDLE_VOICE), 67, 4);
    settle(d);
    CHECK("masked: status latched", reg(d, NV_PAPU_ISTS) & NV_PAPU_ISTS_FETINTSTS);
    CHECK("masked: line low", !line(d));

    /* 5. Not armed: an idle voice is just a method, no trap. */
    mcpx_apu_mmio_write(d, NV_PAPU_FECTL,
                        NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_ISTS, 0xFFFFFFFFu, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_IEN, 0xD9, 4);
    mcpx_apu_mmio_write(d, NV_PAPU_FETFORCE1, 0, 4);
    mcpx_apu_mmio_write(d, VP(SE2FE_IDLE_VOICE), 68, 4);
    settle(d);
    CHECK("unarmed: no trap",
          (reg(d, NV_PAPU_FECTL) & NV_PAPU_FECTL_FEMETHMODE)
              == NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING);
    CHECK("unarmed: line low", !line(d));

#ifdef _WIN32
    {
        long lost = race(d);
        printf("apu_irq: line lost in %ld of %d rounds\n", lost, ROUNDS);
        CHECK("an ack beside a trap leaves the line up", lost == 0);
    }
#endif

    if (failures) { printf("apu_irq: %d failure(s)\n", failures); return 1; }
    printf("apu_irq: all passed\n");
    return 0;
}
