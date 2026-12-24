/*
 * MCPX APU DSP (GP/EP): DSP56300 emulation, with the old passthrough
 * as the fallback (see the block before mcpx_apu_dsp_init).
 *
 * The DSP Global Processor (GP) and Encode Processor (EP) handle effects
 * processing (reverb, chorus, etc.) and final output encoding. The full
 * DSP is ~3000 lines of DSP56300 emulation code.
 *
 * For initial audio, we bypass the DSP entirely:
 * - VP mixbins are passed directly to the EP output
 * - GP effects processing is skipped
 * - Speaker mixbins go to their matching PCM channels
 *
 * This gives us basic voice playback without effects. The DSP can be
 * connected later for reverb, EQ, and other processing.
 *
 * Copyright (c) 2012 espes
 * Copyright (c) 2019-2025 Matt Borgerson
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 */

#include "apu_state.h"
#include "fpconv.h"
#include "dsp/dsp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ── DSP command doorbell acknowledgement ────────────────────────────────
 *
 * DirectSound does not stop at creating the device. It hands the audio DSP a
 * command block in guest RAM, writes a command word, and spins until the DSP
 * writes zero back. On real hardware the GP runs a DSP56300 program that does
 * that. Here the DSP is a passthrough stub, so the word never changes and the
 * title hangs inside DirectSound initialisation -- which on Wreckless gates the
 * entire engine, not just audio.
 *
 * RECOMP_APU_DSP_ACK=<addr>[,<addr>...] clears those guest dwords once per APU
 * frame, which is what "the command completed" looks like to the title.
 *
 * RECOMP_APU_DSP_ACK=auto, the default when the variable is unset, finds the
 * doorbell from what the title programs; "0" or "off" turns the ack off.
 * The XDK DSOUND GP program takes its commands through the first page of
 * the GP's scratch space: a 2 KB command FIFO, then a header whose dword at
 * +0x810 is the doorbell the host writes and the DSP program clears (the
 * DSOUND submit of every XDK title seen spins on <block>+0x810). The
 * scratch pages are what NV_PAPU_GPSADDR's scatter-gather table maps -- 8
 * bytes an entry, the physical page in the first dword, as xemu's apu.c
 * scratch_rw walks it -- so the doorbell is SGE[0] + 0x810 wherever the
 * contiguous allocator put the block. A fixed address moves with allocation
 * order (reserving physical page 0 moved one title's by a page); this does
 * not. Wreckless fits too: its doorbell 0x014F8810 is the first page of the
 * scratch its GPSADDR table (0x01504000) maps, not the table itself, which
 * is where the earlier note here looked.
 *
 * ponytail: this is a handshake acknowledgement, not a DSP. It says every
 * command succeeded instantly and computes nothing, so anything whose *result*
 * the title reads back will still be wrong. The real fix is DSP56300 emulation
 * in the GP/EP; this exists so audio init stops blocking everything behind it.
 */
/* GP/EP emulation state, defined with the emulation further down. */
#define DOORBELL_STUCK_MS 250
static int dsp_live(void);
static int proc_running(uint32_t rst);

#define APU_DSP_ACK_MAX 8
#define GP_DOORBELL_OFFSET 0x810u
static uint32_t s_dsp_ack[APU_DSP_ACK_MAX];
static int s_dsp_ack_count = -1;
static int s_dsp_ack_auto;                /* =auto: derive from GPSADDR */
static uint32_t s_dsp_ack_auto_page;      /* the page last reported */
static volatile int s_gp_in_reset;        /* last GPRST write held the GP */

static void dsp_ack_init(void)
{
    const char *spec = getenv("RECOMP_APU_DSP_ACK");
    char buf[256], *p, *end;

    s_dsp_ack_count = 0;
    if (!spec || !*spec)
        spec = "auto";                    /* default: derive it */
    if (!strcmp(spec, "0") || !strcmp(spec, "off"))
        return;
    if (!strcmp(spec, "auto")) {
        s_dsp_ack_auto = 1;
        fprintf(stderr, "[APU] DSP doorbell ack: auto (GP scratch page 0"
                        " + 0x%X, from GPSADDR)\n", GP_DOORBELL_OFFSET);
        return;
    }
    strncpy(buf, spec, sizeof buf - 1);
    buf[sizeof buf - 1] = 0;
    for (p = buf; *p && s_dsp_ack_count < APU_DSP_ACK_MAX; ) {
        unsigned long v = strtoul(p, &end, 0);
        if (end == p)
            break;
        if (v)
            s_dsp_ack[s_dsp_ack_count++] = (uint32_t)v;
        p = (*end == ',') ? end + 1 : end;
    }
    if (s_dsp_ack_count)
        fprintf(stderr, "[APU] DSP doorbell ack: %d address(es), first 0x%08X\n",
                s_dsp_ack_count, s_dsp_ack[0]);
}

/* RECOMP_APU_MIXDOWN_ALL=0 limits output to the front two mixbins. */
static int mcpx_apu_mixdown_all(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_APU_MIXDOWN_ALL");
        on = (e && *e) ? (atoi(e) != 0) : 1;
    }
    return on;
}

/* GPRST (GP region + 0xFFFC): the GP runs only with both reset bits set, as
 * in xemu's gp_write. Nothing else models the GP, so this is kept for the
 * =auto ack alone. Before the first write the GP counts as running: a title
 * that never touches GPRST keeps its ack. */
void mcpx_apu_dsp_gprst_write(uint32_t val)
{
    const uint32_t run = NV_PAPU_GPRST_GPRST | NV_PAPU_GPRST_GPDSPRST;
    int held = (val & run) != run;

    if (held != s_gp_in_reset && s_dsp_ack_auto)
        fprintf(stderr, "[APU] GPRST 0x%X: GP %s; DSP doorbell ack %s\n",
                val, held ? "held in reset" : "running",
                held ? "paused" : "resumed");
    s_gp_in_reset = held;
}

/* The doorbell for =auto: SGE[0] of the GP scratch table + 0x810, re-read on
 * every poll, so the slot always lies in the page the table names now. NULL
 * while GPSADDR is unset, the table's first entry names no page, or the GP
 * is held in reset: a title that tears DirectSound down frees the scratch,
 * and a dword cleared there after that would land in whatever reuses the
 * page. */
static uint32_t *dsp_ack_auto_slot(MCPXAPUState *d)
{
    uint32_t sge = qatomic_read(&d->regs[NV_PAPU_GPSADDR]), page;

    if (!sge || (sge & 3) || s_gp_in_reset)
        return NULL;                       /* unset, or unaligned */
    page = *(const uint32_t *)mcpx_apu_phys(sge);
    if (!page || (page & 0xFFF))
        return NULL;                       /* table not filled in yet */
    if (page != s_dsp_ack_auto_page) {
        s_dsp_ack_auto_page = page;
        fprintf(stderr, "[APU] DSP doorbell: GP scratch SGE table 0x%08X maps"
                        " page 0x%08X (%s); doorbell at physical 0x%08X\n",
                sge, page, mcpx_apu_phys_class(page),
                page + GP_DOORBELL_OFFSET);
    }
    return (uint32_t *)(mcpx_apu_phys(page) + GP_DOORBELL_OFFSET);
}

/* The doorbell command being timed for the stuck check: which slot, which
 * command word, and since when. A new word or a new slot is a new command
 * and starts its own quarter second. */
static int64_t s_pending_since_ms;
static uint32_t s_pending_cmd;
static const uint32_t *s_pending_slot;
/* Bumped each time the GP's own DMA writes the doorbell dword (its
 * acknowledgement). The same command word posted again between two polls
 * looks unchanged; the bump tells the poll that it is a new submission. */
static uint32_t s_doorbell_gp_writes, s_pending_gp_writes;

#ifdef _MSC_VER
#define apu_cmpxchg32(ptr, old, new_) \
    ((uint32_t)_InterlockedCompareExchange((long volatile *)(ptr), (long)(new_), (long)(old)))
#else
#define apu_cmpxchg32(ptr, old, new_) __sync_val_compare_and_swap((ptr), (old), (new_))
#endif

int mcpx_apu_dsp_command_waiting(MCPXAPUState *d)
{
    uint32_t *slot;

    if (s_dsp_ack_count < 0)
        dsp_ack_init();
    if (!d->ram_ptr || !s_dsp_ack_auto || !dsp_live() || !d->gp.dsp ||
        !proc_running(d->gp.regs[NV_PAPU_GPRST]))
        return 0;                       /* no GP running to take it */
    slot = dsp_ack_auto_slot(d);
    return slot && *(volatile uint32_t *)slot;
}

void mcpx_apu_dsp_ack_poll(MCPXAPUState *d)
{
    int i;

    if (s_dsp_ack_count < 0)
        dsp_ack_init();
    if (!d->ram_ptr)
        return;
    if (s_dsp_ack_auto) {
        uint32_t *slot = dsp_ack_auto_slot(d);
        if (slot && *slot && dsp_live()) {
            /* The emulated GP clears the doorbell itself. Step in only for
             * one it has left standing for a quarter of a second, which
             * no live GP program does: DirectSound would wait on it. */
            int64_t now = qemu_clock_get_ms(QEMU_CLOCK_REALTIME);
            if (!s_pending_since_ms || *slot != s_pending_cmd ||
                slot != s_pending_slot ||
                s_doorbell_gp_writes != s_pending_gp_writes) {
                s_pending_since_ms = now;
                s_pending_cmd = *slot;
                s_pending_slot = slot;
                s_pending_gp_writes = s_doorbell_gp_writes;
            } else if (now - s_pending_since_ms >= DOORBELL_STUCK_MS) {
                static int shown;
                if (shown++ < 5)
                    fprintf(stderr, "[APU] DSP doorbell: command 0x%08X not"
                                    " taken by the GP in %d ms; acknowledged"
                                    " for it\n", s_pending_cmd, DOORBELL_STUCK_MS);
                /* Only the word that was timed: a command the title posts
                 * in the meantime stays for the GP. */
                apu_cmpxchg32(slot, s_pending_cmd, 0);
                s_pending_since_ms = 0;
            }
        } else if (slot && *slot) {
            static int shown;
            if (shown++ < 3)
                fprintf(stderr, "[APU] DSP doorbell (auto): command 0x%08X"
                                " acknowledged\n", *slot);
            *slot = 0;
            s_pending_since_ms = 0;
        } else {
            s_pending_since_ms = 0;
        }
    }
    for (i = 0; i < s_dsp_ack_count; i++) {
        uint32_t *slot = (uint32_t *)(d->ram_ptr + s_dsp_ack[i]);
        if (*slot) {
            static int shown[APU_DSP_ACK_MAX];
            if (shown[i]++ < 3)
                fprintf(stderr, "[APU] DSP doorbell 0x%08X: command 0x%08X"
                                " acknowledged\n", s_dsp_ack[i], *slot);
            *slot = 0;
        }
    }
}

/* ── GP/EP DSP56300 emulation ─────────────────────────────────────────────
 *
 * The cores are xemu's (src/apu/dsp, from Hatari, GPL-2.0-or-later); the
 * glue below follows xemu's dsp/gp_ep.c. The title's DirectSound uploads a
 * bootstrap into the GP scratch pages and releases GPRST; the DSP's boot ROM
 * copies the first 0x800 words of scratch into PRAM and runs it, and that
 * program loads dsstdfx.bin (reverb, I3DL2, chorus...) the same way. Each
 * 32-sample frame the VP's 32 mixbins go into the GP mix buffer at
 * X:0x1400 and the GP runs until it idles. dsstdfx reads the mixbins and sums
 * its effect returns (reverb, I3DL2, crosstalk) into output bins at X:0xC00;
 * the speaker output is the dry speaker bins 0..5 plus those returns, at six
 * channels so 5.1 output still works. (xemu aliases 0xC00 onto the mix
 * buffer and reads 0x1400 back: there the scale-up filter stage doubled the
 * dry front pair, 6 dB hot and clipping.)
 * The EP runs once per 8 frames as on hardware; its output FIFO is sunk.
 *
 * RECOMP_FIX_APU_DSP=0 goes back to the passthrough below (no effects).
 * A GP that never idles within the cycle cap for a run of frames is taken
 * to be wedged, and the frame falls back to the passthrough for good. */

extern int xbox_RecompFix(const char *name);   /* kernel_bridge.c */
extern unsigned xa2_underruns(void);            /* apu_xaudio2.c / apu_sdl2.c */

#define GP_FRAME_CYCLE_CAP   400000   /* ~4x what a 160 MHz GP has per frame */
#define EP_FRAME_CYCLE_CAP   1600000  /* the EP runs one 256-sample period */
#define GP_WEDGED_FRAMES     256

/* The speaker bins of dsstdfx's effect output (reverb, I3DL2, crosstalk),
 * plus the temporaries after them (bins 6..9) that it also sums into. */
#define GP_FX_OUT_BASE       0xC00
#define GP_FX_OUT_WORDS      (10 * NUM_SAMPLES_PER_FRAME)

static int s_dsp_emulate = -1;       /* RECOMP_FIX_APU_DSP, read at init */
static int s_dsp_failed;             /* the GP wedged: passthrough for good */
static int s_gp_over_cap;            /* consecutive frames the GP hit the cap */
static int s_gp_resume;              /* the last frame hit the cap mid-program */
static int s_gp_booted;              /* the GP has been released from reset */
/* RECOMP_APU_EP=1 runs the EP too. Off by default: the host plays the GP's
 * output and the EP's FIFO0 is sunk anyway, and Obi-Wan's EP image (the
 * AC3 encoder) never idles here - it reads tables past the EP scratch SGE
 * table (offset 0x30000, 20 pages mapped) and spins to the cycle cap every
 * period, which doubled the frame time past the 667 us budget. */
static int s_ep_run;
static int s_dsp_levels;              /* RECOMP_APU_DSP_LEVELS=1 */
static int s_dsp_mmio_free = -1;      /* RECOMP_FIX_APU_DSP_MMIO (see
                                        * mcpx_apu_dsp_mmio_write) */

static int dsp_live(void)
{
    return s_dsp_emulate > 0 && !s_dsp_failed;
}

static void dsp_fail(const char *why)
{
    if (s_dsp_failed)
        return;
    s_dsp_failed = 1;
    fprintf(stderr, "[APU] DSP emulation off: %s; back to the passthrough"
                    " mix (no effects)\n", why);
}

/* A guest dword that may straddle a physical page (an unaligned SGE table):
 * read byte by byte across the boundary instead of past the page. */
static uint32_t apu_phys_ldl(uint32_t phys)
{
    uint32_t v = 0;
    int i;

    if ((phys & (TARGET_PAGE_SIZE - 1)) <= TARGET_PAGE_SIZE - 4) {
        memcpy(&v, mcpx_apu_phys(phys), 4);
        return v;
    }
    for (i = 0; i < 4; i++)
        v |= (uint32_t)*mcpx_apu_phys(phys + i) << (8 * i);
    return v;
}

/* Guest scatter-gather: an SGE table of 8-byte entries, the physical page
 * in the first dword (xemu's scatter_gather_rw). Pages are translated one
 * at a time through mcpx_apu_phys, so a list that mixes heap and window
 * pages reads each from where it really lives. */
static void scatter_gather_rw(const char *who, uint32_t sge_base,
                              uint32_t max_sge, uint8_t *ptr, uint32_t addr,
                              size_t len, bool dir)
{
    uint32_t page_entry = addr / TARGET_PAGE_SIZE;
    uint32_t offset_in_page = addr % TARGET_PAGE_SIZE;
    size_t bytes_to_copy = TARGET_PAGE_SIZE - offset_in_page;

    while (len > 0) {
        uint32_t prd;
        uint8_t *host;

        if (!sge_base || page_entry > max_sge) {
            static int shown;
            if (shown++ < 4)
                fprintf(stderr, "[APU] DSP %s DMA %s past its SGE table"
                                " (entry %u, max %u, table 0x%08X, addr 0x%X"
                                " len %u): dropped\n", who,
                        dir ? "write" : "read", page_entry, max_sge,
                        sge_base, addr, (unsigned)len);
            if (!dir)
                memset(ptr, 0, len);
            return;
        }
        prd = apu_phys_ldl(sge_base + page_entry * 8);
        if (bytes_to_copy > len)
            bytes_to_copy = len;
        /* port: mcpx_apu_phys resolves one 4 KB page; a guest entry that is
         * not page-aligned made one memcpy run on into whatever the host has
         * after that page (past the RAM mapping at its end). Copy in pieces
         * that never cross a physical page. */
        {
            uint32_t phys = prd + offset_in_page;
            size_t left = bytes_to_copy;
            uint8_t *p = ptr;
            while (left > 0) {
                size_t piece = TARGET_PAGE_SIZE - (phys & (TARGET_PAGE_SIZE - 1));
                if (piece > left)
                    piece = left;
                host = mcpx_apu_phys(phys);
                if (dir)
                    memcpy(host, p, piece);
                else
                    memcpy(p, host, piece);
                p += piece;
                phys += (uint32_t)piece;
                left -= piece;
            }
        }

        ptr += bytes_to_copy;
        len -= bytes_to_copy;
        page_entry++;
        bytes_to_copy = TARGET_PAGE_SIZE;
        offset_in_page = 0;
    }
}

static void gp_scratch_rw(void *opaque, uint8_t *ptr, uint32_t addr,
                          size_t len, bool dir)
{
    MCPXAPUState *d = opaque;
    scatter_gather_rw("GP scratch", d->regs[NV_PAPU_GPSADDR], d->regs[NV_PAPU_GPSMAXSGE],
                      ptr, addr, len, dir);
    if (dir && addr < GP_DOORBELL_OFFSET + 4 && addr + len > GP_DOORBELL_OFFSET)
        s_doorbell_gp_writes++;            /* the GP wrote its doorbell */
}

static void ep_scratch_rw(void *opaque, uint8_t *ptr, uint32_t addr,
                          size_t len, bool dir)
{
    MCPXAPUState *d = opaque;
    scatter_gather_rw("EP scratch", d->regs[NV_PAPU_EPSADDR], d->regs[NV_PAPU_EPSMAXSGE],
                      ptr, addr, len, dir);
}

static uint32_t circular_rw(const char *who, uint32_t sge_base, uint32_t max_sge,
                            uint8_t *ptr, uint32_t base, uint32_t end,
                            uint32_t cur, size_t len, bool dir)
{
    while (len > 0) {
        size_t bytes_to_copy = end - cur;
        if (bytes_to_copy > len)
            bytes_to_copy = len;
        scatter_gather_rw(who, sge_base, max_sge, ptr, cur, bytes_to_copy, dir);
        ptr += bytes_to_copy;
        len -= bytes_to_copy;
        cur += (uint32_t)bytes_to_copy;
        if (cur >= end)
            cur = base;
    }
    return cur;
}

/* One FIFO transfer. A FIFO the title has not set up (end <= base) is
 * skipped rather than spun on: xemu asserts there. */
static void fifo_rw(MCPXAPUState *d, uint32_t sge, uint32_t maxsge,
                    uint32_t base_reg, uint32_t end_reg, uint32_t cur_reg,
                    uint8_t *ptr, size_t len, bool dir, int wrap_cur)
{
    uint32_t base = GET_MASK(d->regs[base_reg], NV_PAPU_GPOFBASE0_VALUE);
    uint32_t end = GET_MASK(d->regs[end_reg], NV_PAPU_GPOFEND0_VALUE);
    uint32_t cur = GET_MASK(d->regs[cur_reg], NV_PAPU_GPOFCUR0_VALUE);

    if (end <= base) {
        if (!dir)
            memset(ptr, 0, len);
        return;
    }
    if (cur >= end)
        cur = wrap_cur ? base + (cur - base) % (end - base) : base;
    if (cur < base)
        cur = base;
    cur = circular_rw("FIFO", sge, maxsge, ptr, base, end, cur, len, dir);
    SET_MASK(d->regs[cur_reg], NV_PAPU_GPOFCUR0_VALUE, cur);
}

static void gp_fifo_rw(void *opaque, uint8_t *ptr, unsigned int index,
                       size_t len, bool dir)
{
    MCPXAPUState *d = opaque;
    if (dir) {
        if (index >= GP_OUTPUT_FIFO_COUNT)
            return;
        fifo_rw(d, d->regs[NV_PAPU_GPFADDR], d->regs[NV_PAPU_GPFMAXSGE],
                NV_PAPU_GPOFBASE0 + 0x10 * index, NV_PAPU_GPOFEND0 + 0x10 * index,
                NV_PAPU_GPOFCUR0 + 0x10 * index, ptr, len, dir, 0);
    } else {
        if (index >= GP_INPUT_FIFO_COUNT) {
            memset(ptr, 0, len);
            return;
        }
        fifo_rw(d, d->regs[NV_PAPU_GPFADDR], d->regs[NV_PAPU_GPFMAXSGE],
                NV_PAPU_GPIFBASE0 + 0x10 * index, NV_PAPU_GPIFEND0 + 0x10 * index,
                NV_PAPU_GPIFCUR0 + 0x10 * index, ptr, len, dir, 0);
    }
}

static void ep_fifo_rw(void *opaque, uint8_t *ptr, unsigned int index,
                       size_t len, bool dir)
{
    static const uint8_t silence[256 * 2 * 2];
    MCPXAPUState *d = opaque;
    if (dir) {
        if (index >= EP_OUTPUT_FIFO_COUNT)
            return;
        /* FIFO 0 is the AC97 PCM stream. The host plays the GP's output,
         * so the EP's is sunk and silence goes to the guest, as in xemu. */
        if (index == 0 && len <= sizeof silence)
            ptr = (uint8_t *)silence;
        fifo_rw(d, d->regs[NV_PAPU_EPFADDR], d->regs[NV_PAPU_EPFMAXSGE],
                NV_PAPU_EPOFBASE0 + 0x10 * index, NV_PAPU_EPOFEND0 + 0x10 * index,
                NV_PAPU_EPOFCUR0 + 0x10 * index, ptr, len, dir, 1);
    } else {
        if (index >= EP_INPUT_FIFO_COUNT) {
            memset(ptr, 0, len);
            return;
        }
        fifo_rw(d, d->regs[NV_PAPU_EPFADDR], d->regs[NV_PAPU_EPFMAXSGE],
                NV_PAPU_EPIFBASE0 + 0x10 * index, NV_PAPU_EPIFEND0 + 0x10 * index,
                NV_PAPU_EPIFCUR0 + 0x10 * index, ptr, len, dir, 1);
    }
}

static int proc_running(uint32_t rst)
{
    return (rst & NV_PAPU_GPRST_GPRST) && (rst & NV_PAPU_GPRST_GPDSPRST);
}

/* With the emulation off (RECOMP_FIX_APU_DSP=0, or after a failure) the
 * release is not bootstrapped: that copies the title's scratch into PRAM
 * through its SGE table, work and guest reads for a core that never runs. */
static void proc_rst_write(DSPState *dsp, uint32_t oldval, uint32_t val)
{
    if (!proc_running(val))
        dsp_reset(dsp);
    else if (!proc_running(oldval) && dsp_live())
        dsp_bootstrap(dsp);
}

void mcpx_apu_dsp_init(MCPXAPUState *d)
{
    /* The doorbell ack's state is file-static, so it outlives an instance:
     * a GP the last instance held in reset would leave this one's ack
     * paused, and the RECOMP_APU_DSP_ACK setting would never be read again.
     * Start from what a fresh process has. */
    s_dsp_ack_count = -1;                  /* re-read on the first poll */
    s_dsp_ack_auto = 0;
    s_dsp_ack_auto_page = 0;
    s_pending_since_ms = 0;
    s_pending_cmd = 0;
    s_doorbell_gp_writes = s_pending_gp_writes = 0;
    s_pending_slot = NULL;
    s_gp_in_reset = 0;
    s_dsp_failed = 0;
    s_gp_over_cap = 0;
    s_gp_resume = 0;
    s_gp_booted = 0;
    s_dsp_emulate = xbox_RecompFix("APU_DSP") ? 1 : 0;
    s_dsp_mmio_free = xbox_RecompFix("APU_DSP_MMIO") ? 1 : 0;
    {
        const char *ep = getenv("RECOMP_APU_EP");
        s_ep_run = ep && ep[0] == '1';
        s_dsp_levels = getenv("RECOMP_APU_DSP_LEVELS") != NULL;
    }

    d->gp.dsp = dsp_init(d, gp_scratch_rw, gp_fifo_rw, true);
    d->ep.dsp = dsp_init(d, ep_scratch_rw, ep_fifo_rw, false);
    if (d->gp.dsp) {
        dsp_set_halt_requested(d->gp.dsp, false);
        dsp_set_cycle_count(d->gp.dsp, 0);
    }
    if (d->ep.dsp) {
        dsp_set_halt_requested(d->ep.dsp, false);
        dsp_set_cycle_count(d->ep.dsp, 0);
    }
    d->gp.realtime = s_dsp_emulate > 0;
    d->ep.realtime = s_dsp_emulate > 0;

    fprintf(stderr, "[APU] DSP GP/EP: %s\n", s_dsp_emulate > 0
            ? (s_ep_run ? "DSP56300 emulation, GP and EP (RECOMP_FIX_APU_DSP=0"
                          " for the passthrough)"
                        : "DSP56300 emulation, GP (effects on; EP held,"
                          " RECOMP_APU_EP=1 runs it; RECOMP_FIX_APU_DSP=0 for"
                          " the passthrough)")
            : "passthrough (RECOMP_FIX_APU_DSP=0)");
}

/* Called after the frame thread is joined. Safe to call twice. */
void mcpx_apu_dsp_finalize(MCPXAPUState *d)
{
    if (d->gp.dsp)
        dsp_destroy(d->gp.dsp);
    if (d->ep.dsp)
        dsp_destroy(d->ep.dsp);
    d->gp.dsp = NULL;
    d->ep.dsp = NULL;
}

/* For the lifecycle test's leak bound: DSPState is opaque outside this file. */
size_t mcpx_apu_dsp_state_size(void)
{
    return sizeof(DSPState);
}

void mcpx_apu_dsp_invalidate(MCPXAPUState *d)
{
    if (d->gp.dsp)
        dsp_invalidate_opcache(d->gp.dsp);
    if (d->ep.dsp)
        dsp_invalidate_opcache(d->ep.dsp);
}

void mcpx_apu_update_dsp_preference(MCPXAPUState *d)
{
    (void)d;
}

/* GP (0x30000) and EP (0x50000) MMIO windows: the DSP memories, GPRST and
 * EPRST, and plain registers for the rest (xemu's gp_read/gp_write). */
uint32_t mcpx_apu_dsp_mmio_read(MCPXAPUState *d, int ep, uint32_t addr)
{
    uint32_t r;
    DSPState *dsp = ep ? d->ep.dsp : d->gp.dsp;

    addr &= 0xFFFC;
    if (!dsp)
        return 0;
    /* No d->lock: see the note after this function. */
    if (s_dsp_mmio_free == 0)
        qemu_mutex_lock(&d->lock);
    if (!ep && addr < NV_PAPU_GPXMEM + 0x1000 * 4)
        r = dsp_read_memory(dsp, 'X', (addr - NV_PAPU_GPXMEM) / 4);
    else if (!ep && addr >= NV_PAPU_GPMIXBUF && addr < NV_PAPU_GPMIXBUF + 0x400 * 4)
        r = dsp_read_memory(dsp, 'X', GP_DSP_MIXBUF_BASE + (addr - NV_PAPU_GPMIXBUF) / 4);
    else if (!ep && addr >= NV_PAPU_GPYMEM && addr < NV_PAPU_GPYMEM + 0x800 * 4)
        r = dsp_read_memory(dsp, 'Y', (addr - NV_PAPU_GPYMEM) / 4);
    else if (!ep && addr >= NV_PAPU_GPPMEM && addr < NV_PAPU_GPPMEM + 0x1000 * 4)
        r = dsp_read_memory(dsp, 'P', (addr - NV_PAPU_GPPMEM) / 4);
    else if (ep && addr < NV_PAPU_EPXMEM + 0xC00 * 4)
        r = dsp_read_memory(dsp, 'X', (addr - NV_PAPU_EPXMEM) / 4);
    else if (ep && addr >= NV_PAPU_EPYMEM && addr < NV_PAPU_EPYMEM + 0x100 * 4)
        r = dsp_read_memory(dsp, 'Y', (addr - NV_PAPU_EPYMEM) / 4);
    else if (ep && addr >= NV_PAPU_EPPMEM && addr < NV_PAPU_EPPMEM + 0x1000 * 4)
        r = dsp_read_memory(dsp, 'P', (addr - NV_PAPU_EPPMEM) / 4);
    else
        r = ep ? d->ep.regs[addr] : d->gp.regs[addr];
    if (s_dsp_mmio_free == 0)
        qemu_mutex_unlock(&d->lock);
    return r;
}

/* (0.5.6, #17 #18) Only GPRST and EPRST take d->lock here.
 *
 * The frame thread holds d->lock for a whole frame, the GP program included
 * (~450 us of the 667 us a frame lasts since 0.5.3), and lets go of it once
 * a frame for a SwitchToThread and in the pacing wait. A critical section
 * is not fair, so a title thread blocked here mostly got in only at the
 * pacing wait, once every 8-frame period: up to ~5 ms for every dword
 * DirectSound reads or writes in the GP's memories, which it does when it
 * updates the effect parameters (most likely the room reverb, as the
 * listener moves). Obi-Wan fell to 4 fps at fixed spots in Jin'ha and the
 * Mines of Obredaan while the player moved, and recovered standing still.
 * Before 0.5.3 this window was ignored and never locked. With the effects
 * off (Sound effects (reverb) = No, RECOMP_FIX_APU_DSP=0) the lock is
 * still taken, but the frame is short without the GP, and so is the wait.
 *
 * On the console the host writes the DSP memories while the DSP runs, with
 * no lock either: each word is one aligned 32-bit store that the program
 * sees before or after the instruction that reads it, as here. A P word
 * also clears its cached decode (a single pointer store), so the program
 * decodes it again. The addresses are bounded below to the X, Y, P and mix
 * buffer arrays, never the peripherals. GPRST/EPRST reset or bootstrap the
 * core, which must not happen in the middle of its frame: those keep the
 * lock, and the title writes them only at start-up and teardown.
 * RECOMP_FIX_APU_DSP_MMIO=0 locks every access again, as 0.5.3-0.5.5 did
 * (for an A/B test). */
static int dsp_mmio_locks(int ep, uint32_t addr)
{
    return !s_dsp_mmio_free ||
           (ep ? addr == NV_PAPU_EPRST : addr == NV_PAPU_GPRST);
}

void mcpx_apu_dsp_mmio_write(MCPXAPUState *d, int ep, uint32_t addr,
                             uint32_t val)
{
    DSPState *dsp = ep ? d->ep.dsp : d->gp.dsp;

    addr &= 0xFFFC;
    if (!ep && addr == NV_PAPU_GPRST)
        mcpx_apu_dsp_gprst_write(val);     /* the ack's view of the GP */
    if (!dsp)
        return;
    if (dsp_mmio_locks(ep, addr))
        qemu_mutex_lock(&d->lock);
    if (!ep && addr < NV_PAPU_GPXMEM + 0x1000 * 4)
        dsp_write_memory(dsp, 'X', (addr - NV_PAPU_GPXMEM) / 4, val & 0xFFFFFF);
    else if (!ep && addr >= NV_PAPU_GPMIXBUF && addr < NV_PAPU_GPMIXBUF + 0x400 * 4)
        dsp_write_memory(dsp, 'X', GP_DSP_MIXBUF_BASE + (addr - NV_PAPU_GPMIXBUF) / 4,
                         val & 0xFFFFFF);
    else if (!ep && addr >= NV_PAPU_GPYMEM && addr < NV_PAPU_GPYMEM + 0x800 * 4)
        dsp_write_memory(dsp, 'Y', (addr - NV_PAPU_GPYMEM) / 4, val & 0xFFFFFF);
    else if (!ep && addr >= NV_PAPU_GPPMEM && addr < NV_PAPU_GPPMEM + 0x1000 * 4)
        dsp_write_memory(dsp, 'P', (addr - NV_PAPU_GPPMEM) / 4, val & 0xFFFFFF);
    else if (ep && addr < NV_PAPU_EPXMEM + 0xC00 * 4)
        dsp_write_memory(dsp, 'X', (addr - NV_PAPU_EPXMEM) / 4, val & 0xFFFFFF);
    else if (ep && addr >= NV_PAPU_EPYMEM && addr < NV_PAPU_EPYMEM + 0x100 * 4)
        dsp_write_memory(dsp, 'Y', (addr - NV_PAPU_EPYMEM) / 4, val & 0xFFFFFF);
    else if (ep && addr >= NV_PAPU_EPPMEM && addr < NV_PAPU_EPPMEM + 0x1000 * 4)
        dsp_write_memory(dsp, 'P', (addr - NV_PAPU_EPPMEM) / 4, val & 0xFFFFFF);
    else if (!ep && addr == NV_PAPU_GPRST) {
        proc_rst_write(dsp, d->gp.regs[NV_PAPU_GPRST], val);
        if (proc_running(val) != proc_running(d->gp.regs[NV_PAPU_GPRST]))
            s_gp_resume = 0;               /* reset or rebooted: no frame to finish */
        d->gp.regs[NV_PAPU_GPRST] = val;
        if (proc_running(val) && !s_gp_booted) {
            s_gp_booted = 1;
            fprintf(stderr, "[APU] GP bootstrapped from scratch (GPSADDR"
                            " 0x%08X)\n", d->regs[NV_PAPU_GPSADDR]);
        }
    } else if (ep && addr == NV_PAPU_EPRST) {
        proc_rst_write(dsp, d->ep.regs[NV_PAPU_EPRST], val);
        d->ep.regs[NV_PAPU_EPRST] = val;
        d->ep_frame_div = 0;
    } else if (ep)
        d->ep.regs[addr] = val;
    else
        d->gp.regs[addr] = val;
    if (dsp_mmio_locks(ep, addr))
        qemu_mutex_unlock(&d->lock);
}

static int16_t pcm16(float sample)
{
    if (sample >= 1.0f) return 32767;
    if (sample <= -1.0f) return -32768;
    return (int16_t)(sample * 32767.0f);
}

/* The VP mix straight to the device, no GP: the speaker bins, the XTLK
 * pairs folded into front/back, and the effect sends quietly. */
static void dsp_passthrough(MCPXAPUState *d,
                            float mixbins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME],
                            int off)
{
    int all = mcpx_apu_mixdown_all();

    for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
        int16_t *dst = d->monitor.frame_buf[off + i];
        float effects = 0.0f;
        if (all) {
            for (int b = 10; b < NUM_MIXBINS; ++b)
                effects += mixbins[b][i];
            effects *= 0.25f;
        }
        dst[0] = pcm16(mixbins[0][i] + (all ? mixbins[6][i] + effects : 0));
        dst[1] = pcm16(mixbins[1][i] + (all ? mixbins[7][i] + effects : 0));
        dst[2] = all ? pcm16(mixbins[2][i]) : 0;
        dst[3] = all ? pcm16(mixbins[3][i]) : 0;
        dst[4] = all ? pcm16(mixbins[4][i] + mixbins[8][i]) : 0;
        dst[5] = all ? pcm16(mixbins[5][i] + mixbins[9][i]) : 0;
    }
}

/* Run a core until its program idles (writes the halt request), bounded.
 * Returns the cycles it took, or cap when it did not idle. */
static uint32_t dsp_run_frame(DSPState *dsp, uint32_t cap)
{
    dsp_start_frame(dsp);
    dsp_set_halt_requested(dsp, false);
    dsp_set_cycle_count(dsp, 0);
    do {
        dsp_run(dsp, 1000);
    } while (!dsp_get_halt_requested(dsp) && dsp_get_cycle_count(dsp) < cap);
    return dsp_get_halt_requested(dsp) ? dsp_get_cycle_count(dsp) : cap;
}

void mcpx_apu_dsp_frame(MCPXAPUState *d,
                         float mixbins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME])
{
    static int64_t stat_t0;
    static uint64_t stat_gp_cycles, stat_ep_cycles, stat_us, stat_frame_us;
    static unsigned stat_frames, stat_reports, stat_slow;
    static unsigned stat_under0, stat_dry;      /* (0.5.5) device dry spells */
    static int s_dry_check = -1;
    static double lvl_in[NUM_MIXBINS], lvl_out[6];
    int off = (d->ep_frame_div % 8) * NUM_SAMPLES_PER_FRAME;
    int gp_ran = 0;

    g_dbg.gp.cycles = 0;
    g_dbg.ep.cycles = 0;

    if (dsp_live() && d->gp.dsp && proc_running(d->gp.regs[NV_PAPU_GPRST])) {
        int64_t t0 = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
        uint32_t cyc;
        /* A frame cut off at the cap left the GP mid-program. Its PC
         * survives, so it is let run to its idle first, on the old input:
         * fresh mixbins and cleared output bins under it would make a
         * half-old, half-new result that the next idle then published. That
         * frame plays dry too; the one after starts clean. */
        const int resuming = s_gp_resume;

        for (int bin = 0; bin < NUM_MIXBINS && !resuming; bin++) {
            uint32_t base = GP_DSP_MIXBUF_BASE + bin * NUM_SAMPLES_PER_FRAME;
            for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
                dsp_write_memory(d->gp.dsp, 'X', base + i,
                                 float_to_24b(mixbins[bin][i]));
                if (s_dsp_levels)
                    lvl_in[bin] += (double)mixbins[bin][i] * mixbins[bin][i];
            }
        }

        /* dsstdfx sums every effect return into its output bins at
         * X:0xC00 (bin b at 0xC00 + 32 b), partly in scale-up mode, and
         * never clears them: they start each frame empty. */
        for (uint32_t a = 0; a < GP_FX_OUT_WORDS && !resuming; a++)
            dsp_write_memory(d->gp.dsp, 'X', GP_FX_OUT_BASE + a, 0);

        cyc = dsp_run_frame(d->gp.dsp, GP_FRAME_CYCLE_CAP);
        g_dbg.gp.cycles = cyc;
        stat_gp_cycles += cyc;
        if (dsp_get_fault(d->gp.dsp))
            dsp_fail("the GP program did something the emulation cannot"
                     " follow (see the fault above)");
        if (cyc >= GP_FRAME_CYCLE_CAP) {
            if (++s_gp_over_cap >= GP_WEDGED_FRAMES)
                dsp_fail("the GP program stopped idling at the end of"
                         " its frame");
        } else {
            s_gp_over_cap = 0;
        }
        s_gp_resume = cyc >= GP_FRAME_CYCLE_CAP;

        /* A frame the GP did not finish has half-summed effect bins: that
         * frame plays dry (the passthrough below), not those. */
        if (!s_dsp_failed && !resuming && cyc < GP_FRAME_CYCLE_CAP) {
            gp_ran = 1;
            for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
                int16_t *dst = d->monitor.frame_buf[off + i];
                for (int c = 0; c < 6; c++) {
                    uint32_t v = dsp_read_memory(d->gp.dsp, 'X',
                        GP_FX_OUT_BASE + c * NUM_SAMPLES_PER_FRAME + i);
                    int32_t wet = (int32_t)(v << 8) >> 8;
                    dst[c] = pcm16(mixbins[c][i] + int24_to_float(wet));
                    if (s_dsp_levels)
                        lvl_out[c] += ((double)dst[c] / 32768.0) * (dst[c] / 32768.0);
                }
            }
        }

        if (s_ep_run && d->ep.dsp && proc_running(d->ep.regs[NV_PAPU_EPRST]) &&
            d->ep_frame_div % 8 == 0) {
            static int ep_capped;
            uint32_t ec = dsp_run_frame(d->ep.dsp, EP_FRAME_CYCLE_CAP);
            g_dbg.ep.cycles = ec;
            stat_ep_cycles += ec;
            if (dsp_get_fault(d->ep.dsp)) {
                s_ep_run = 0;
                fprintf(stderr, "[APU] DSP: EP stopped after a fault; the GP"
                                " carries on\n");
            }
            /* 0.5.5: an EP that never idles burns the whole cap every
             * period for output that is sunk anyway, and pushed the frame
             * past its budget. 16 capped periods in a row stop it; the GP
             * mix the host plays does not depend on it. */
            ep_capped = ec >= EP_FRAME_CYCLE_CAP ? ep_capped + 1 : 0;
            if (s_ep_run && ep_capped >= 16) {
                s_ep_run = 0;
                fprintf(stderr, "[APU] DSP: EP stopped, it ran to the cycle cap"
                                " %d periods in a row; the GP carries on\n",
                        ep_capped);
            }
        }

        {
            int64_t t1 = qemu_clock_get_us(QEMU_CLOCK_REALTIME);
            int64_t f0 = d->frame_t0_us && d->frame_t0_us <= t0
                         ? d->frame_t0_us : t0;
            stat_us += (uint64_t)(t1 - t0);
            stat_frame_us += (uint64_t)(t1 - f0);
        }
        stat_frames++;
        if (!stat_t0) {
            stat_t0 = t0;
            stat_under0 = xa2_underruns();
        }
        if (t0 - stat_t0 >= 10000000) {
            double us = (double)stat_us / stat_frames;
            double frame_us = (double)stat_frame_us / stat_frames;
            if (stat_reports < 30) {
                stat_reports++;
                fprintf(stderr, "[APU] DSP: %u frames in %.1f s, GP %llu cycles"
                                "/frame, EP %llu cycles/period, host %.1f us/frame"
                                " DSP, %.1f with the VP (budget 667)\n",
                        stat_frames, (t0 - stat_t0) / 1e6,
                        (unsigned long long)(stat_gp_cycles / stat_frames),
                        (unsigned long long)(stat_ep_cycles * 8 / stat_frames),
                        us, frame_us);
                /* RMS per mixbin in and per speaker out, full scale 1. */
                if (s_dsp_levels) {
                    double n = (double)stat_frames * NUM_SAMPLES_PER_FRAME;
                    char line[1024];
                    int len = 0;
                    for (int b = 0; b < NUM_MIXBINS; b++)
                        len += snprintf(line + len, sizeof(line) - len,
                                        " %d:%.4f", b, sqrt(lvl_in[b] / n));
                    fprintf(stderr, "[APU] DSP levels in:%s\n", line);
                    len = 0;
                    for (int c = 0; c < 6; c++)
                        len += snprintf(line + len, sizeof(line) - len,
                                        " %d:%.4f", c, sqrt(lvl_out[c] / n));
                    fprintf(stderr, "[APU] DSP levels out:%s\n", line);
                }
            }
            memset(lvl_in, 0, sizeof(lvl_in));
            memset(lvl_out, 0, sizeof(lvl_out));
            /* A frame is 667 us of audio, and the frame thread runs the VP
             * and the GP in it. Past 600 on average for the two together
             * the device starves, so a CPU too slow for the interpreter
             * gets the passthrough instead. Two windows in a row: one busy
             * spell elsewhere on the machine should not take the effects
             * away for the whole session. */
            stat_slow = frame_us > 600.0 ? stat_slow + 1 : 0;
            if (stat_slow >= 2)
                dsp_fail("too slow for real time on this CPU (the VP and the"
                         " GP over 600 us a frame for 20 s)");
            /* (0.5.5) The average can sit well under 600 and the device
             * still run dry: on a busy machine the frame thread is not
             * scheduled often enough and the GP's ~450 us a frame is what
             * leaves no slack (measured: ~60 dry spells in 2 minutes with
             * the effects, none with the passthrough, same run). 3 or more
             * dry spells in each of two windows in a row -> passthrough.
             * RECOMP_FIX_APU_DSP_DRY=0 keeps the effects regardless. */
            {
                unsigned u = xa2_underruns();
                if (s_dry_check < 0)
                    s_dry_check = xbox_RecompFix("APU_DSP_DRY");
                stat_dry = (u - stat_under0) >= 3 ? stat_dry + 1 : 0;
                stat_under0 = u;
                if (s_dry_check && stat_dry >= 2)
                    dsp_fail("the sound device ran dry 3+ times in each of"
                             " two 10 s windows with the effects on"
                             " (RECOMP_FIX_APU_DSP_DRY=0 keeps them)");
            }
            stat_t0 = t0;
            stat_gp_cycles = stat_ep_cycles = stat_us = stat_frame_us = 0;
            stat_frames = 0;
        }
    }

    if (!gp_ran && d->monitor.point != MCPX_APU_DEBUG_MON_VP)
        dsp_passthrough(d, mixbins, off);
}
