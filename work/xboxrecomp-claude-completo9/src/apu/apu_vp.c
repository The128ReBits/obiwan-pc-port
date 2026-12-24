/*
 * MCPX APU Voice Processor - Standalone extraction from xemu
 *
 * Copyright (c) 2012 espes
 * Copyright (c) 2018-2019 Jannik Vogel
 * Copyright (c) 2019-2025 Matt Borgerson
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, see <http://www.gnu.org/licenses/>.
 */

#include "apu_state.h"
#include "apu.h"
#include "fpconv.h"

/* #define DEBUG_MCPX */

#ifdef DEBUG_MCPX
#define DPRINTF(fmt, ...) fprintf(stderr, fmt, ## __VA_ARGS__)
#else
#define DPRINTF(fmt, ...) do { } while (0)
#endif

/* ============================================================
 * Voice list register table
 * ============================================================ */

static const struct {
    hwaddr top, current, next;
} voice_list_regs[] = {
    { NV_PAPU_TVL2D, NV_PAPU_CVL2D, NV_PAPU_NVL2D }, /* 2D */
    { NV_PAPU_TVL3D, NV_PAPU_CVL3D, NV_PAPU_NVL3D }, /* 3D */
    { NV_PAPU_TVLMP, NV_PAPU_CVLMP, NV_PAPU_NVLMP }, /* MP */
};

/* ============================================================
 * Notify status helper
 * ============================================================ */

static void set_notify_status(MCPXAPUState *d, uint32_t v, int notifier,
                              int status)
{
    hwaddr notify_offset = d->regs[NV_PAPU_FENADDR];
    notify_offset += 16 * (MCPX_HW_NOTIFIER_BASE_OFFSET +
                           v * MCPX_HW_NOTIFIER_COUNT + notifier);
    notify_offset += 15;

    stb_phys(address_space_memory, notify_offset, (uint8_t)status);
    stb_phys(address_space_memory, notify_offset - 1, 1);

    qatomic_or(&d->regs[NV_PAPU_ISTS],
               NV_PAPU_ISTS_FEVINTSTS | NV_PAPU_ISTS_FENINTSTS);
    d->set_irq = true;
}

/* ============================================================
 * (Claude completo-3, 2026-11-05) Stream voices: RECOMP_FIX_STREAM_STALE and
 * the RECOMP_APU_STREAMS measurement.
 *
 * DirectSound (Obi-Wan USA, DSOUND 0x003B10F6) loads an SSL only while its
 * own count for that SSL is 0, and it zeroes the count only when the SSL's
 * DONE notifier fires (0x003B1284). It never writes a count of 0 to the
 * hardware, so an SSL is never meant to play twice. The VP kept the count of
 * a finished SSL. When the title had not loaded it again by the time the
 * other SSL ended (no packet ready yet, or its DPC late), the voice played
 * the old segments again -- or, their buffers already refilled, pieces of
 * later audio -- and a load that came mid-replay was joined at the replay's
 * segment, its start skipped.
 *
 * Fix on: a finished SSL's count is zeroed before its DONE is notified, so
 * the voice waits on the empty SSL (persist) or ends (no persist), the
 * existing count==0 path, and a waiting voice notifies its empty SSL once
 * instead of at every fetch. RECOMP_FIX_STREAM_STALE=0 brings the old
 * behaviour back.
 *
 * RECOMP_APU_STREAMS=1 (also on with RECOMP_MEDIR=1): [APU-STREAM] lines, one
 * when a stream voice starts, one a second for each stream voice that
 * played, one when it ends. RECOMP_APU_STREAMS=dump also writes the source
 * samples of each play (s16 stereo at the voice's own rate) to
 * %LOCALAPPDATA%\ObiWanRecomp-dev\logs\streams-<date>\ (or
 * RECOMP_APU_STREAMS_DIR). Diagnostic only; nothing in it changes the sound.
 * ============================================================ */
extern int xbox_RecompFix(const char *name);   /* kernel_bridge.c */

/* (0.5.5) Switches for the front-end trap fixes, so each can be turned off
 * (RECOMP_FIX_<name>=0) without a rebuild. Off = the 0.5.2 behaviour. */
static int apu_fix(volatile LONG *slot, const char *name)
{
    LONG s = *slot;
    if (s < 0) {
        s = xbox_RecompFix(name) ? 1 : 0;
        InterlockedExchange(slot, s);
    }
    return (int)s;
}
static volatile LONG s_fix_trap_running = -1, s_fix_decode_hold = -1,
                     s_fix_idle_rr = -1, s_fix_self_link = -1;
#define FIX_TRAP_RUNNING() apu_fix(&s_fix_trap_running, "APU_TRAP_ONLY_RUNNING")
#define FIX_DECODE_HOLD()  apu_fix(&s_fix_decode_hold, "APU_DECODE_HOLD")
#define FIX_IDLE_RR()      apu_fix(&s_fix_idle_rr, "APU_IDLE_RR")
#define FIX_SELF_LINK()    apu_fix(&s_fix_self_link, "APU_SELF_LINK")

/* Bounded VOICE_LOCK waits that ran out (see mcpx_apu_vp_frame). */
static volatile LONG s_lock_wait_expired;

typedef struct {
    /* written on the title's thread (FE methods) */
    volatile LONG loaded[2];        /* SSL written since it last finished */
    volatile LONGLONG done_us[2];   /* when it finished, 0 = not waiting */
    volatile LONG lat_n, lat_max_us;
    volatile LONGLONG lat_sum_us;
    volatile LONG on_seq;           /* last VOICE_ON's number, 0 = none */
    uint32_t on_fmt;
    /* frame thread */
    LONG seq;                       /* play being counted, 0 = none */
    float rate;
    unsigned frames, outs, short_frames, src, sw, late, starve, ended_empty,
             off_env, frames_t, outs_t, short_t, src_t, sw_t, late_t,
             starve_t, secs;
    LONGLONG starve_since_us, starve_us, starve_us_t;
    unsigned lat_n_t, lat_max_t;
    LONGLONG lat_sum_t;
    FILE *dump;
} StreamStat;
static StreamStat s_ss[MCPX_HW_MAX_VOICES];
static volatile LONG s_ss_notified[MCPX_HW_MAX_VOICES]; /* bit por cada SSL */
static int s_ss_on = -1;            /* 0 off, 1 lines, 2 lines + dump */
static int s_ss_fix = -1;
static volatile LONG s_ss_seq;
static unsigned s_ss_frames;
static char s_ss_dir[600];

static LONGLONG ss_now_us(void)
{
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (c.QuadPart / f.QuadPart) * 1000000 +
           (c.QuadPart % f.QuadPart) * 1000000 / f.QuadPart;
}

static int ss_fix_on(void)
{
    if (s_ss_fix < 0)
        s_ss_fix = xbox_RecompFix("STREAM_STALE");
    return s_ss_fix;
}

/* Las voces persistentes ya esperan. Extenderlo a voces finitas
 * debe ser opcional para poder comprobar los finales de cinemática. */
static int ss_wait_on_empty(void)
{
    static int enabled = -1;
    if (enabled < 0)
        enabled = apu_env_on("RECOMP_APU_STREAM_WAIT");
    return enabled;
}

/* Claude completo-4 (2026-11-05), RECOMP_FIX_LAST_SAMPLE. The fetch loop in
 * voice_get_samples runs while cbo <= ebo: ebo is the last sample, inclusive.
 * A fetch that filled its request with cbo == ebo had not read that sample
 * yet, but the end test after the loop (cbo >= ebo) moved on to the next
 * segment or the loop point anyway, and the sample was never played. Music
 * recorded in a play session matched its .wav bit for bit except for exactly
 * one missing sample at regular points (23 times, all of one sample; 255 in
 * the in-game recording). On, the segment ends once cbo is past ebo. */
static int last_sample_fix_on(void)
{
    static int s = -1;
    if (s < 0)
        s = xbox_RecompFix("LAST_SAMPLE");
    return s;
}

static int ss_on(void)
{
    if (s_ss_on < 0) {
        const char *e = getenv("RECOMP_APU_STREAMS");
        if (e && !strcmp(e, "dump")) s_ss_on = 2;
        else if (apu_env_on("RECOMP_APU_STREAMS") || apu_env_on("RECOMP_MEDIR")) s_ss_on = 1;
        else s_ss_on = 0;
        if (s_ss_on == 2) {
            const char *dir = getenv("RECOMP_APU_STREAMS_DIR");
            const char *la = getenv("LOCALAPPDATA");
            if (dir && *dir) {
                snprintf(s_ss_dir, sizeof(s_ss_dir), "%s", dir);
            } else {
                SYSTEMTIME t;
                char base[520];
                GetLocalTime(&t);
                snprintf(base, sizeof(base), "%s\\ObiWanRecomp-dev",
                         la && *la ? la : ".");
                CreateDirectoryA(base, NULL);
                snprintf(base + strlen(base), sizeof(base) - strlen(base),
                         "\\logs");
                CreateDirectoryA(base, NULL);
                snprintf(s_ss_dir, sizeof(s_ss_dir),
                         "%s\\streams-%04u%02u%02u-%02u%02u%02u", base,
                         t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
                         t.wSecond);
            }
            CreateDirectoryA(s_ss_dir, NULL);
        }
        if (s_ss_on)
            fprintf(stderr, "[APU-STREAM] measuring stream voices%s%s"
                    " (RECOMP_APU_STREAMS)\n",
                    s_ss_on == 2 ? ", source dump in " : "",
                    s_ss_on == 2 ? s_ss_dir : "");
    }
    return s_ss_on;
}

/* Title's thread, VOICE_ON of a stream voice. */
static void ss_voice_on(MCPXAPUState *d, uint16_t v, uint32_t fmt)
{
    StreamStat *s = &s_ss[v];
    InterlockedExchange(&s_ss_notified[v], 0);
    if (!(fmt & NV_PAVS_VOICE_CFG_FMT_DATA_TYPE) || s_ss_on <= 0)
        return;
    LONG seq = InterlockedIncrement(&s_ss_seq);
    s->on_fmt = fmt;
    fprintf(stderr, "[APU-STREAM] #%ld start voice %u: %s, %u-bit, %s%s, "
            "SSL A %u seg%s, SSL B %u seg%s\n", (long)seq, (unsigned)v,
            (fmt & NV_PAVS_VOICE_CFG_FMT_STEREO) ? "stereo" : "mono",
            8u * (1u + ((fmt & NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE) >> 28)),
            (fmt & NV_PAVS_VOICE_CFG_FMT_PERSIST) ? "persist" : "no persist",
            v < 64 ? ", 3D voice" : "",
            d->vp.ssl[v].count[0], s->loaded[0] ? " (loaded)" : "",
            d->vp.ssl[v].count[1], s->loaded[1] ? " (loaded)" : "");
    InterlockedExchange(&s->on_seq, seq);
}

/* Claude completo-4 (2026-11-05), measure. A stream segment's descriptor
 * carries its own container size (cs), samples-per-block (spb) and stereo
 * bit. The fetch takes cs from the segment but samples-per-block from the
 * voice FMT. This prints, once per voice start and whenever it changes, what
 * the segment said next to what the voice says, with "DIFFERS" where the two
 * samples-per-block disagree: the case in which an ADPCM stream would read
 * blocks of the wrong size. Only with RECOMP_APU_STREAMS / RECOMP_MEDIR. */
static void ss_segfmt(uint16_t v, uint32_t seg_offset, uint32_t seg_length,
                      unsigned voice_spb, uint32_t voice_fmt)
{
    static uint32_t last_len[MCPX_HW_MAX_VOICES];
    static LONG last_seq[MCPX_HW_MAX_VOICES];
    StreamStat *s = &s_ss[v];
    uint32_t key = seg_length & 0xFFFF0000u;
    unsigned seg_cs = (seg_length >> 16) & 3, seg_spb = (seg_length >> 18) & 0x1f;
    unsigned seg_s = (seg_length >> 23) & 1;
    if (s_ss_on <= 0 || v >= MCPX_HW_MAX_VOICES)
        return;
    if (last_seq[v] == s->on_seq && last_len[v] == key)
        return;
    last_seq[v] = s->on_seq;
    last_len[v] = key;
    fprintf(stderr, "[APU-STREAM] #%ld voice %u segment format: container %u,"
            " samples/block field %u (%u), stereo bit %u, length %u at 0x%08X;"
            " voice FMT samples/block %u, container %u, stereo %u%s\n",
            (long)s->on_seq, (unsigned)v, seg_cs, seg_spb, seg_spb + 1, seg_s,
            (unsigned)(seg_length & 0xffff), (unsigned)seg_offset, voice_spb,
            (unsigned)((voice_fmt & NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE) >> 30),
            (voice_fmt & NV_PAVS_VOICE_CFG_FMT_STEREO) ? 1u : 0u,
            (seg_spb + 1 != voice_spb) ? " DIFFERS" : "");
}

/* Title's thread, SSL_A / SSL_B written. */
static void ss_ssl_loaded(uint16_t v, int ssl, uint8_t count)
{
    StreamStat *s = &s_ss[v];
    if (!count) return;
    InterlockedAnd(&s_ss_notified[v], ~(1L << ssl));
    if (s_ss_on <= 0)
        return;
    InterlockedExchange(&s->loaded[ssl], 1);
    LONGLONG t0 = InterlockedExchange64(&s->done_us[ssl], 0);
    if (t0) {
        LONGLONG us = ss_now_us() - t0;
        InterlockedIncrement(&s->lat_n);
        InterlockedExchangeAdd64(&s->lat_sum_us, us);
        if (us > s->lat_max_us)
            InterlockedExchange(&s->lat_max_us, (LONG)(us > 0x7FFFFFFF ? 0x7FFFFFFF : us));
    }
}

/* Frame thread: the SSL `done` finished, the voice moves to `next`. */
static void ss_switch(uint16_t v, int done, int next)
{
    StreamStat *s = &s_ss[v];
    if (s_ss_on <= 0 || !s->seq)
        return;
    s->sw++;
    if (!s->loaded[next])
        s->late++;          /* the next SSL was not loaded again in time */
    InterlockedExchange(&s->loaded[done], 0);
    InterlockedExchange64(&s->done_us[done], ss_now_us());
}

/* Frame thread: source samples fetched from a stream voice. */
static void ss_fetch(uint16_t v, float samples[][2], int n)
{
    StreamStat *s = &s_ss[v];
    if (s_ss_on <= 0 || !s->seq || n <= 0)
        return;
    s->src += (unsigned)n;
    if (s->starve_since_us) {
        s->starve_us += ss_now_us() - s->starve_since_us;
        s->starve_since_us = 0;
    }
    if (s_ss_on == 2) {
        if (!s->dump) {
            char path[700];
            snprintf(path, sizeof(path), "%s\\stream_%04ld_v%03u_%uHz.raw",
                     s_ss_dir, (long)s->seq, (unsigned)v,
                     (unsigned)(48000.0f / (s->rate > 0.0f ? s->rate : 1.0f) + 0.5f));
            s->dump = fopen(path, "wb");
        }
        if (s->dump) {
            int16_t buf[NUM_SAMPLES_PER_FRAME * 8][2];
            for (int i = 0; i < n; ) {
                int k = 0;
                for (; k < NUM_SAMPLES_PER_FRAME * 8 && i < n; k++, i++) {
                    for (int c = 0; c < 2; c++) {
                        float x = samples[i][c] * 32768.0f;
                        buf[k][c] = (int16_t)(x > 32767.0f ? 32767 :
                                              x < -32768.0f ? -32768 : (int)x);
                    }
                }
                fwrite(buf, sizeof(buf[0]), (size_t)k, s->dump);
            }
        }
    }
}

/* Frame thread: a persist voice found its SSL empty. */
static void ss_starve(uint16_t v)
{
    StreamStat *s = &s_ss[v];
    if (s_ss_on <= 0 || !s->seq)
        return;
    if (!s->starve_since_us) {
        s->starve++;
        s->starve_since_us = ss_now_us();
    }
}

static void ss_line(uint16_t v, StreamStat *s, const char *what,
                    unsigned frames, unsigned outs, unsigned short_frames,
                    unsigned src, unsigned sw, unsigned late, unsigned starve,
                    LONGLONG starve_us, unsigned lat_n, LONGLONG lat_sum,
                    unsigned lat_max)
{
    double hz = 48000.0 / (s->rate > 0.0f ? s->rate : 1.0f);
    double want = frames * (double)NUM_SAMPLES_PER_FRAME;
    fprintf(stderr, "[APU-STREAM] #%ld voice %u %s: %.0f Hz, %u frames, "
            "output %u/%.0f (%.1f%% silent, %u short frames), source %u "
            "(%.1f%% of real time), SSL done x%u, next SSL not reloaded x%u, "
            "waits x%u %.0f ms, reload after DONE avg %.1f ms max %.1f ms (n=%u)\n",
            (long)s->seq, (unsigned)v, what, hz, frames, outs, want,
            want > 0 ? 100.0 * (want - outs) / want : 0.0, short_frames, src,
            frames ? 100.0 * src / (hz * frames * NUM_SAMPLES_PER_FRAME / 48000.0) : 0.0,
            sw, late, starve, starve_us / 1000.0,
            lat_n ? lat_sum / 1000.0 / lat_n : 0.0, lat_max / 1000.0, lat_n);
}

static void ss_end(uint16_t v, const char *why)
{
    StreamStat *s = &s_ss[v];
    if (!s->seq)
        return;
    if (s->starve_since_us) {
        s->starve_us += ss_now_us() - s->starve_since_us;
        s->starve_since_us = 0;
    }
    ss_line(v, s, why, s->frames_t + s->frames, s->outs_t + s->outs,
            s->short_t + s->short_frames, s->src_t + s->src, s->sw_t + s->sw,
            s->late_t + s->late, s->starve_t + s->starve,
            s->starve_us_t + s->starve_us, s->lat_n_t, s->lat_sum_t,
            s->lat_max_t);
    if (s->ended_empty || s->off_env)
        fprintf(stderr, "[APU-STREAM] #%ld voice %u: ended on an empty SSL x%u,"
                " turned off by its envelope x%u\n", (long)s->seq,
                (unsigned)v, s->ended_empty, s->off_env);
    if (s->dump)
        fclose(s->dump);
    s->dump = NULL;
    s->seq = 0;
}

/* Frame thread, voice_process of an active stream voice: `outs` of the 32
 * outputs were made. */
static void ss_frame(MCPXAPUState *d, uint16_t v, float rate, int outs)
{
    StreamStat *s = &s_ss[v];
    LONG on = s->on_seq;
    (void)d;
    if (s_ss_on <= 0 || !on)
        return;
    if (on != s->seq) {
        ss_end(v, "end (restarted)");
        LONG keep_on = s->on_seq;
        uint32_t keep_fmt = s->on_fmt;
        LONG l0 = s->loaded[0], l1 = s->loaded[1];
        LONGLONG d0 = s->done_us[0], d1 = s->done_us[1];
        memset((void *)s, 0, sizeof(*s));
        s->on_seq = keep_on; s->on_fmt = keep_fmt;
        s->loaded[0] = l0; s->loaded[1] = l1;
        s->done_us[0] = d0; s->done_us[1] = d1;
        s->seq = on;
    }
    s->rate = rate;
    s->frames++;
    s->outs += (unsigned)(outs < 0 ? 0 : outs);
    if (outs < NUM_SAMPLES_PER_FRAME)
        s->short_frames++;
}

static void ss_note_end(uint16_t v, int env)
{
    StreamStat *s = &s_ss[v];
    if (s_ss_on <= 0 || !s->seq)
        return;
    if (env) s->off_env++; else s->ended_empty++;
}

/* Frame thread, once a frame: a line a second per stream voice that played,
 * and the end of plays whose voice went inactive. */
static void ss_tick(MCPXAPUState *d)
{
    if (s_ss_on <= 0 || ++s_ss_frames % 1500)
        return;
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        StreamStat *s = &s_ss[v];
        if (!s->seq)
            continue;
        hwaddr va = d->regs[NV_PAPU_VPVADDR] + v * NV_PAVS_SIZE;
        uint32_t st = ldl_le_phys(address_space_memory, va + NV_PAVS_VOICE_PAR_STATE);
        unsigned lat_n = (unsigned)InterlockedExchange(&s->lat_n, 0);
        LONGLONG lat_sum = InterlockedExchange64(&s->lat_sum_us, 0);
        unsigned lat_max = (unsigned)InterlockedExchange(&s->lat_max_us, 0);
        if (s->starve_since_us) {
            LONGLONG now = ss_now_us();
            s->starve_us += now - s->starve_since_us;
            s->starve_since_us = now;
        }
        if (s->frames || s->starve_us) {
            s->secs++;
            ss_line((uint16_t)v, s, "1 s", s->frames, s->outs, s->short_frames,
                    s->src, s->sw, s->late, s->starve, s->starve_us, lat_n,
                    lat_sum, lat_max);
        }
        s->frames_t += s->frames; s->outs_t += s->outs;
        s->short_t += s->short_frames; s->src_t += s->src; s->sw_t += s->sw;
        s->late_t += s->late; s->starve_t += s->starve;
        s->starve_us_t += s->starve_us;
        s->lat_n_t += lat_n; s->lat_sum_t += lat_sum;
        if (lat_max > s->lat_max_t) s->lat_max_t = lat_max;
        s->frames = s->outs = s->short_frames = s->src = s->sw = 0;
        s->late = s->starve = 0;
        s->starve_us = 0;
        if (!(st & NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE))
            ss_end((uint16_t)v, "end (totals)");
    }
}

static void ss_finalize(void)
{
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        if (s_ss[v].dump)
            fclose(s_ss[v].dump);
    }
    memset((void *)s_ss, 0, sizeof(s_ss));
    memset((void *)s_ss_notified, 0, sizeof(s_ss_notified));
    s_ss_on = -1;
    s_ss_frames = 0;
}

/* ============================================================
 * Filter helpers
 * ============================================================ */

static void voice_reset_filters(MCPXAPUState *d, uint16_t v)
{
    assert(v < MCPX_HW_MAX_VOICES);
    memset(&d->vp.filters[v].svf, 0, sizeof(d->vp.filters[v].svf));
    d->vp.filters[v].gain_valid = false;     /* a new voice starts at its level */
    hrtf_filter_clear_history(&d->vp.filters[v].hrtf);
    if (d->vp.filters[v].resampler) {
        src_reset(d->vp.filters[v].resampler);
    }
    d->vp.filters[v].rs_have = 0;
    d->vp.filters[v].rs_pos = 0.0f;
    memset(d->vp.filters[v].rs_ring, 0, sizeof(d->vp.filters[v].rs_ring));
    d->vp.filters[v].rs_ring_pos = 0;
}

static bool voice_should_mute(uint16_t v)
{
    bool m = (g_dbg_voice_monitor >= 0) && (v != g_dbg_voice_monitor);
    return m || mcpx_apu_debug_is_muted(v);
}

/* ============================================================
 * Utility functions
 * ============================================================ */

static float clampf(float v, float mn, float mx)
{
    if (v < mn) return mn;
    if (v > mx) return mx;
    return v;
}

static float attenuate(uint16_t vol)
{
    vol &= 0xFFF;
    return (vol == 0xFFF) ? 0.0f : powf(10.0f, vol / (64.0f * -20.0f));
}

/* ============================================================
 * Voice register accessors (read/write voice struct in RAM)
 * ============================================================ */

static uint32_t voice_get_mask(MCPXAPUState *d, uint16_t voice_handle,
                               hwaddr offset, uint32_t mask)
{
    hwaddr voice = d->regs[NV_PAPU_VPVADDR] + voice_handle * NV_PAVS_SIZE;
    return (ldl_le_phys(address_space_memory, voice + offset) & mask) >>
           ctz32(mask);
}

static void voice_set_mask(MCPXAPUState *d, uint16_t voice_handle,
                           hwaddr offset, uint32_t mask, uint32_t val)
{
    hwaddr voice = d->regs[NV_PAPU_VPVADDR] + voice_handle * NV_PAVS_SIZE;
    /* (0.5.5) Atomic read-modify-write: the title's thread (PAUSE, OFF via
     * fe_method) and the frame thread (envelope state in voice_process)
     * update different fields of the same dword, and a plain load/store let
     * one of them undo the other -- a PAUSE that never took. */
    volatile LONG *p = (volatile LONG *)mcpx_apu_phys(voice + offset);
    LONG old, upd;
    do {
        old = *p;
        upd = (LONG)(((uint32_t)old & ~mask) | ((val << ctz32(mask)) & mask));
    } while (InterlockedCompareExchange(p, upd, old) != old);
}

/* ============================================================
 * Voice off / lock
 * ============================================================ */

/* (Claude completo) A voice switched off and not yet retired: the frame
 * thread's idle scan (RECOMP_APU_IDLE_SCAN) looks for it between bursts. */
static volatile LONG s_idle_scan_due;

/* Claude completo-9 (2026-12-07), RECOMP_FIX_STREAM_OFF. GitHub #8: the music
 * cut in and out when a fight was retried, and on a second retry there was
 * none at all. DirectSound (Obi-Wan USA) stops a stream voice by clearing
 * PERSIST and writing VOICE_OFF; after that its flush (0x003B12DB) retires
 * both SSLs with E_ABORT and sets its current SSL back to A, so to the title
 * a stopped voice holds no segments. The VP kept both counts (xemu does the
 * same). VOICE_ON resets only the position, so when the voice was started
 * again and the title's next packet was late, the voice moved on from the new
 * SSL A into the old SSL B -- the previous play's segments, or new audio
 * already written to those buffers -- and the real SSL B, once loaded, was
 * joined at the old one's segment, its start skipped. Played out of turn, the
 * old B also leaves the VP on a different SSL from the one DirectSound loads
 * next.
 *
 * Fix on: VOICE_OFF of a stream voice empties both SSLs, after notifying the
 * current one as before, and waits while the frame thread is fetching that
 * voice (voice_spin_lock), so the counts never change under a fetch. A
 * restarted voice then plays only what it is given, like a fresh voice.
 * RECOMP_FIX_STREAM_OFF=0 brings the old behaviour back.
 * Test: tests/apu_stream. */
static int stream_off_fix_on(void)
{
    static int s = -1;
    if (s < 0)
        s = xbox_RecompFix("STREAM_OFF");
    return s;
}

static void voice_off(MCPXAPUState *d, uint16_t v)
{
    voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                   NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 0);
    InterlockedExchange(&s_idle_scan_due, 1);
    mcpx_apu_idle_wake(d);

    bool stream = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                 NV_PAVS_VOICE_CFG_FMT_DATA_TYPE) != 0;
    int notifier = MCPX_HW_NOTIFIER_SSLA_DONE;
    if (stream) {
        assert(v < MCPX_HW_MAX_VOICES);
        assert(d->vp.ssl[v].ssl_index <= 1);
        notifier += d->vp.ssl[v].ssl_index;
        if (stream_off_fix_on()) {
            d->vp.ssl[v].count[0] = 0;
            d->vp.ssl[v].count[1] = 0;
            d->vp.ssl[v].ssl_seg = 0;
            d->vp.ssl[v].ssl_index = 0;
            /* RECOMP_APU_STREAMS: nothing is loaded or waiting any more. */
            InterlockedExchange(&s_ss[v].loaded[0], 0);
            InterlockedExchange(&s_ss[v].loaded[1], 0);
            InterlockedExchange64(&s_ss[v].done_us[0], 0);
            InterlockedExchange64(&s_ss[v].done_us[1], 0);
        }
    }
    set_notify_status(d, v, notifier, NV1BA0_NOTIFICATION_STATUS_DONE_SUCCESS);
}

/* Per voice, as in xemu. A title's VOICE_LOCK arrives on its own thread while
 * the frame thread holds d->lock across every voice of a frame, so taking
 * d->lock here made each lock wait out the whole frame. The title only has to
 * wait while the voice processor is working on the voice it locks. */
static void voice_spin_lock(MCPXAPUState *d, uint16_t v)
{
    while (InterlockedCompareExchange(&d->vp.voice_spin[v], 1, 0))
        SwitchToThread();
}

static void voice_spin_unlock(MCPXAPUState *d, uint16_t v)
{
    InterlockedExchange(&d->vp.voice_spin[v], 0);
}

static void voice_lock(MCPXAPUState *d, uint16_t v, bool lock)
{
    assert(v < MCPX_HW_MAX_VOICES);
    voice_spin_lock(d, v);
    d->vp.voice_locked[v] = lock;
    voice_spin_unlock(d, v);
    qemu_cond_signal(&d->cond);
}

static bool is_voice_locked(MCPXAPUState *d, uint16_t v)
{
    assert(v < MCPX_HW_MAX_VOICES);
    return d->vp.voice_locked[v] != 0;
}

/* ============================================================
 * HRIR coefficient setter
 * ============================================================ */

static void set_hrir_coeff_tar(MCPXAPUState *d, int channel, int coeff_idx,
                               int8_t value)
{
    int entry = d->vp.hrtf.current_entry;
    d->vp.hrtf.entries[entry].hrir[channel][coeff_idx] = int8_to_float(value);
}

/* ============================================================
 * Front-End method dispatch
 * ============================================================ */

/* RECOMP_APU_FE_NOTIFY, read once: fe_method runs for every PIO method. */
static int apu_fe_notify_on(void)
{
    static int on = -1;
    if (on < 0)
        on = apu_env_on("RECOMP_APU_FE_NOTIFY");
    return on;
}
static int s_fe_notify_said;

static void fe_method(MCPXAPUState *d, uint32_t method, uint32_t argument)
{
    unsigned int slot;

    /* (0.5.5) The decoded method/argument pair is what DirectSound's ISR
     * reads after an idle-voice trap (0x8000 + the voice handle). On the
     * console the front end is halted while trapped and PIO methods wait in
     * the FIFO; here the title's thread runs them at once, so a PIO write
     * between the trap and the ISR replaced the pair -- the ISR then dropped
     * the trap, or read the new argument as a voice handle. While trapped
     * the pair stays as the trap left it; the lock closes the gap between
     * that check and the frame thread setting a trap. */
    static SRWLOCK decode_lock = SRWLOCK_INIT;
    if (method != SE2FE_IDLE_VOICE) {
        AcquireSRWLockExclusive(&decode_lock);
        if (!FIX_DECODE_HOLD() ||
            (d->regs[NV_PAPU_FECTL] & NV_PAPU_FECTL_FEMETHMODE)
                != NV_PAPU_FECTL_FEMETHMODE_TRAPPED) {
            d->regs[NV_PAPU_FEDECMETH] = method;
            d->regs[NV_PAPU_FEDECPARAM] = argument;
        }
        ReleaseSRWLockExclusive(&decode_lock);
    }
    unsigned int selected_handle, list;

    /* 2026-12-13: these methods index per-voice or per-HRTF-entry state
     * with a handle the title chose; the asserts below vanish in release
     * builds. A handle past the tables is dropped instead of writing past
     * them (DirectSound never sends one; a stray write could). */
    switch (method) {
    case NV1BA0_PIO_VOICE_ON:
    case NV1BA0_PIO_VOICE_RELEASE:
    case NV1BA0_PIO_VOICE_OFF:
    case NV1BA0_PIO_VOICE_PAUSE:
        if ((argument & 0xFFFFu) >= MCPX_HW_MAX_VOICES)
            return;
        break;
    case NV1BA0_PIO_VOICE_LOCK:
    case NV1BA0_PIO_SET_VOICE_SSL_A:
    case NV1BA0_PIO_SET_VOICE_SSL_B:
        if (d->regs[NV_PAPU_FECV] >= MCPX_HW_MAX_VOICES)
            return;
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_HRTF: {
        unsigned int handle =
            GET_MASK(argument, NV1BA0_PIO_SET_VOICE_TAR_HRTF_HANDLE);
        if (d->regs[NV_PAPU_FECV] >= MCPX_HW_MAX_VOICES ||
            (handle != HRTF_NULL_HANDLE && handle >= HRTF_ENTRY_COUNT))
            return;
        break;
    }
    default:
        if (((method >= NV1BA0_PIO_SET_HRIR && method < NV1BA0_PIO_SET_HRIR_X) ||
             method == NV1BA0_PIO_SET_HRIR_X) &&
            (unsigned int)d->vp.hrtf.current_entry >= HRTF_ENTRY_COUNT)
            return;
        break;
    }

    switch (method) {
    case NV1BA0_PIO_VOICE_LOCK:
        voice_lock(d, (uint16_t)d->regs[NV_PAPU_FECV], argument & 1);
        break;

    case NV1BA0_PIO_SET_ANTECEDENT_VOICE:
        d->regs[NV_PAPU_FEAV] = argument;
        break;

    case NV1BA0_PIO_VOICE_ON: {
        selected_handle = argument & NV1BA0_PIO_VOICE_ON_HANDLE;

        bool locked = is_voice_locked(d, (uint16_t)selected_handle);
        if (!locked) voice_lock(d, (uint16_t)selected_handle, true);

        list = GET_MASK(d->regs[NV_PAPU_FEAV], NV_PAPU_FEAV_LST);
        if (list != NV1BA0_PIO_SET_ANTECEDENT_VOICE_LIST_INHERIT) {
            unsigned int top_reg = voice_list_regs[list - 1].top;
            voice_set_mask(d, (uint16_t)selected_handle,
                           NV_PAVS_VOICE_TAR_PITCH_LINK,
                           NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE,
                           d->regs[top_reg]);
            d->regs[top_reg] = selected_handle;
        } else {
            unsigned int antecedent_voice =
                GET_MASK(d->regs[NV_PAPU_FEAV], NV_PAPU_FEAV_VALUE);
            assert(antecedent_voice != 0xFFFF);

            uint32_t next_handle = voice_get_mask(
                d, (uint16_t)antecedent_voice, NV_PAVS_VOICE_TAR_PITCH_LINK,
                NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE);
            voice_set_mask(d, (uint16_t)selected_handle,
                           NV_PAVS_VOICE_TAR_PITCH_LINK,
                           NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE,
                           next_handle);
            voice_set_mask(d, (uint16_t)antecedent_voice,
                           NV_PAVS_VOICE_TAR_PITCH_LINK,
                           NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE,
                           selected_handle);
        }

        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_OFFSET,
                       NV_PAVS_VOICE_PAR_OFFSET_CBO, 0);
        d->vp.ssl[selected_handle].ssl_seg = 0;
        d->vp.ssl[selected_handle].ssl_index = 0;

        unsigned int ea_start = GET_MASK(argument, NV1BA0_PIO_VOICE_ON_ENVA);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_STATE,
                       NV_PAVS_VOICE_PAR_STATE_EACUR, ea_start);
        if (ea_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_DELAY) {
            uint16_t delay_time =
                (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
                    NV_PAVS_VOICE_CFG_ENV0, NV_PAVS_VOICE_CFG_ENV0_EA_DELAYTIME);
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EACOUNT, delay_time * 16);
        } else if (ea_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_ATTACK) {
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EACOUNT, 0);
        } else if (ea_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_HOLD) {
            uint16_t hold_time =
                (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
                    NV_PAVS_VOICE_CFG_ENVA, NV_PAVS_VOICE_CFG_ENVA_EA_HOLDTIME);
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EACOUNT, hold_time * 16);
        }

        unsigned int ef_start = GET_MASK(argument, NV1BA0_PIO_VOICE_ON_ENVF);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_STATE,
                       NV_PAVS_VOICE_PAR_STATE_EFCUR, ef_start);
        if (ef_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_DELAY) {
            uint16_t delay_time =
                (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
                    NV_PAVS_VOICE_CFG_ENV1, NV_PAVS_VOICE_CFG_ENV0_EA_DELAYTIME);
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EFCOUNT, delay_time * 16);
        } else if (ef_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_ATTACK) {
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EFCOUNT, 0);
        } else if (ef_start == NV_PAVS_VOICE_PAR_STATE_EFCUR_HOLD) {
            uint16_t hold_time =
                (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
                    NV_PAVS_VOICE_CFG_ENVF, NV_PAVS_VOICE_CFG_ENVA_EA_HOLDTIME);
            voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                           NV_PAVS_VOICE_CUR_ECNT_EFCOUNT, hold_time * 16);
        }

        voice_reset_filters(d, (uint16_t)selected_handle);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_STATE,
                       NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE, 1);
        ss_voice_on(d, (uint16_t)selected_handle,      /* completo-3 */
                    voice_get_mask(d, (uint16_t)selected_handle,
                                   NV_PAVS_VOICE_CFG_FMT, 0xFFFFFFFF));

        if (!locked) voice_lock(d, (uint16_t)selected_handle, false);
        break;
    }

    case NV1BA0_PIO_VOICE_RELEASE: {
        selected_handle = argument & NV1BA0_PIO_VOICE_ON_HANDLE;

        bool locked = is_voice_locked(d, (uint16_t)selected_handle);
        if (!locked) voice_lock(d, (uint16_t)selected_handle, true);

        uint16_t rr;
        rr = (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
            NV_PAVS_VOICE_TAR_LFO_ENV, NV_PAVS_VOICE_TAR_LFO_ENV_EA_RELEASERATE);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                       NV_PAVS_VOICE_CUR_ECNT_EACOUNT, rr * 16);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_STATE,
                       NV_PAVS_VOICE_PAR_STATE_EACUR,
                       NV_PAVS_VOICE_PAR_STATE_EFCUR_RELEASE);

        rr = (uint16_t)voice_get_mask(d, (uint16_t)selected_handle,
            NV_PAVS_VOICE_CFG_MISC, NV_PAVS_VOICE_CFG_MISC_EF_RELEASERATE);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_CUR_ECNT,
                       NV_PAVS_VOICE_CUR_ECNT_EFCOUNT, rr * 16);
        voice_set_mask(d, (uint16_t)selected_handle, NV_PAVS_VOICE_PAR_STATE,
                       NV_PAVS_VOICE_PAR_STATE_EFCUR,
                       NV_PAVS_VOICE_PAR_STATE_EFCUR_RELEASE);

        if (!locked) voice_lock(d, (uint16_t)selected_handle, false);
        break;
    }

    case NV1BA0_PIO_VOICE_OFF: {
        uint16_t h = (uint16_t)(argument & NV1BA0_PIO_VOICE_OFF_HANDLE);
        /* RECOMP_FIX_STREAM_OFF: not while the frame thread fetches it. The
         * frame thread never comes here (its voice_off calls are inside its
         * own spin), so this cannot wait on itself. */
        bool spin = h < MCPX_HW_MAX_VOICES && stream_off_fix_on();
        if (spin) voice_spin_lock(d, h);
        voice_off(d, h);
        if (spin) voice_spin_unlock(d, h);
        break;
    }

    case NV1BA0_PIO_VOICE_PAUSE:
        voice_set_mask(d, (uint16_t)(argument & NV1BA0_PIO_VOICE_PAUSE_HANDLE),
                       NV_PAVS_VOICE_PAR_STATE, NV_PAVS_VOICE_PAR_STATE_PAUSED,
                       (argument & NV1BA0_PIO_VOICE_PAUSE_ACTION) != 0);
        break;

    case NV1BA0_PIO_SET_CURRENT_HRTF_ENTRY:
        d->vp.hrtf.current_entry =
            GET_MASK(argument, NV1BA0_PIO_SET_CURRENT_HRTF_ENTRY_HANDLE);
        break;

    case NV1BA0_PIO_SET_CURRENT_VOICE:
        d->regs[NV_PAPU_FECV] = argument;
        break;

    case NV1BA0_PIO_SET_VOICE_CFG_VBIN:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_VBIN, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_FMT:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_FMT, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_ENV0:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_ENV0, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_ENVA:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_ENVA, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_ENV1:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_ENV1, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_ENVF:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_ENVF, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_MISC:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CFG_MISC, 0xFFFFFFFF, argument);
        break;

    case NV1BA0_PIO_SET_VOICE_TAR_HRTF: {
        int handle = GET_MASK(argument, NV1BA0_PIO_SET_VOICE_TAR_HRTF_HANDLE);
        int current_voice = d->regs[NV_PAPU_FECV];
        voice_set_mask(d, (uint16_t)current_voice,
                       NV_PAVS_VOICE_CFG_HRTF_TARGET,
                       NV_PAVS_VOICE_CFG_HRTF_TARGET_HANDLE, handle);
        if (current_voice < MCPX_HW_MAX_3D_VOICES &&
            handle != HRTF_NULL_HANDLE) {
            assert(handle < HRTF_ENTRY_COUNT);
            hrtf_filter_set_target_params(&d->vp.filters[current_voice].hrtf,
                                          d->vp.hrtf.entries[handle].hrir,
                                          d->vp.hrtf.entries[handle].itd);
        }
        break;
    }

    case NV1BA0_PIO_SET_VOICE_TAR_VOLA:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_VOLA, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_VOLB:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_VOLB, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_VOLC:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_VOLC, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_LFO_ENV:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_LFO_ENV, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_FCA:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_FCA, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_FCB:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_FCB, 0xFFFFFFFF, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_TAR_PITCH:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_TAR_PITCH_LINK,
                       NV_PAVS_VOICE_TAR_PITCH_LINK_PITCH,
                       (argument & NV1BA0_PIO_SET_VOICE_TAR_PITCH_STEP) >> 16);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_BUF_BASE:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CUR_PSL_START,
                       NV_PAVS_VOICE_CUR_PSL_START_BA, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_BUF_LBO:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_CUR_PSH_SAMPLE,
                       NV_PAVS_VOICE_CUR_PSH_SAMPLE_LBO, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_BUF_CBO:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_PAR_OFFSET,
                       NV_PAVS_VOICE_PAR_OFFSET_CBO, argument);
        break;
    case NV1BA0_PIO_SET_VOICE_CFG_BUF_EBO:
        voice_set_mask(d, (uint16_t)d->regs[NV_PAPU_FECV],
                       NV_PAVS_VOICE_PAR_NEXT,
                       NV_PAVS_VOICE_PAR_NEXT_EBO, argument);
        break;

    case NV1BA0_PIO_SET_CURRENT_INBUF_SGE:
        d->vp.inbuf_sge_handle = argument & NV1BA0_PIO_SET_CURRENT_INBUF_SGE_HANDLE;
        break;

    case NV1BA0_PIO_SET_CURRENT_INBUF_SGE_OFFSET: {
        hwaddr sge_address =
            d->regs[NV_PAPU_VPSGEADDR] + d->vp.inbuf_sge_handle * 8;
        stl_le_phys(address_space_memory, sge_address,
                    argument & NV1BA0_PIO_SET_CURRENT_INBUF_SGE_OFFSET_PARAMETER);
        break;
    }

    case NV1BA0_PIO_SET_CURRENT_OUTBUF_SGE:
        d->vp.outbuf_sge_handle =
            argument & NV1BA0_PIO_SET_CURRENT_OUTBUF_SGE_HANDLE;
        break;

    case NV1BA0_PIO_SET_CURRENT_OUTBUF_SGE_OFFSET: {
        hwaddr sge_address =
            d->regs[NV_PAPU_VPSGEADDR] + d->vp.outbuf_sge_handle * 8;
        stl_le_phys(address_space_memory, sge_address,
                    argument & NV1BA0_PIO_SET_CURRENT_OUTBUF_SGE_OFFSET_PARAMETER);
        break;
    }

    case NV1BA0_PIO_SET_VOICE_SSL_A: {
        int ssl = 0;
        int current_voice = d->regs[NV_PAPU_FECV];
        assert(current_voice < MCPX_HW_MAX_VOICES);
        d->vp.ssl[current_voice].base[ssl] =
            GET_MASK(argument, NV1BA0_PIO_SET_VOICE_SSL_A_BASE);
        d->vp.ssl[current_voice].count[ssl] =
            (uint8_t)GET_MASK(argument, NV1BA0_PIO_SET_VOICE_SSL_A_COUNT);
        ss_ssl_loaded((uint16_t)current_voice, ssl, d->vp.ssl[current_voice].count[ssl]);
        break;
    }
    case NV1BA0_PIO_SET_VOICE_SSL_B: {
        int ssl = 1;
        int current_voice = d->regs[NV_PAPU_FECV];
        assert(current_voice < MCPX_HW_MAX_VOICES);
        d->vp.ssl[current_voice].base[ssl] =
            GET_MASK(argument, NV1BA0_PIO_SET_VOICE_SSL_A_BASE);
        d->vp.ssl[current_voice].count[ssl] =
            (uint8_t)GET_MASK(argument, NV1BA0_PIO_SET_VOICE_SSL_A_COUNT);
        ss_ssl_loaded((uint16_t)current_voice, ssl, d->vp.ssl[current_voice].count[ssl]);
        break;
    }

    case NV1BA0_PIO_SET_CURRENT_SSL: {
        assert((argument & 0x3f) == 0);
        assert(argument < (MCPX_HW_MAX_SSL_PRDS * NV_PSGE_SIZE));
        d->vp.ssl_base_page = argument;
        break;
    }

    case NV1BA0_PIO_SET_HRTF_SUBMIXES:
        d->vp.hrtf_submix[0] = (uint8_t)((argument >> 0) & 0x1f);
        d->vp.hrtf_submix[1] = (uint8_t)((argument >> 8) & 0x1f);
        d->vp.hrtf_submix[2] = (uint8_t)((argument >> 16) & 0x1f);
        d->vp.hrtf_submix[3] = (uint8_t)((argument >> 24) & 0x1f);
        break;

    case NV1BA0_PIO_SET_HRTF_HEADROOM:
        d->vp.hrtf_headroom = (uint8_t)(argument & NV1BA0_PIO_SET_HRTF_HEADROOM_AMOUNT);
        break;

    case NV1BA0_PIO_FE_NOTIFY:
        /* RECOMP_APU_FE_NOTIFY=1 (opt-in): complete the front-end notifier
         * the title waits on. Methods here complete synchronously (PIO_FREE
         * always reads 0x80), so by the time this one is seen every method
         * before it has been consumed -- which is what the title asks the
         * notifier to confirm. Unhandled, the byte stays IN_PROGRESS and
         * every such call spins its full 667 x KeStall(1) before giving up.
         * Only the status byte the title polls is written, entry 0 of the
         * FENADDR array (voice notifiers start at entry 2), and no interrupt
         * is raised: the title polls, it does not wait for one. */
        if (apu_fe_notify_on()) {
            hwaddr n = d->regs[NV_PAPU_FENADDR];
            if (n) {
                stb_phys(address_space_memory, n + 15,
                         NV1BA0_NOTIFICATION_STATUS_DONE_SUCCESS);
                if (!s_fe_notify_said) {
                    s_fe_notify_said = 1;
                    fprintf(stderr, "[APU] front-end notify 0x104 (arg %u)"
                            " completed in place, notifier at 0x%08X"
                            " (RECOMP_APU_FE_NOTIFY)\n", argument,
                            (uint32_t)n);
                    fflush(stderr);
                }
            }
        }
        break;

    case SE2FE_IDLE_VOICE:
        if (d->regs[NV_PAPU_FETFORCE1] & NV_PAPU_FETFORCE1_SE2FE_IDLE_VOICE) {
            /* (0.5.5) The title writes FECTL from its own thread (halt,
             * resume) outside decode_lock, so the trap goes in with one CAS:
             * four separate read-modify-writes could lose a halt or resume
             * landing in between. A front end that is halted or already
             * trapped takes no trap (APU_TRAP_ONLY_RUNNING): the trap
             * rewrote HALTED as TRAPPED and raised an interrupt DirectSound
             * was not expecting, typically during a level teardown when it
             * stops many voices and halts the front end. xemu does not trap
             * a stopped front end either. */
            int trapped = 0;
            int only_running = FIX_TRAP_RUNNING();
            volatile LONG *fectl = (volatile LONG *)&d->regs[NV_PAPU_FECTL];
            AcquireSRWLockExclusive(&decode_lock);
            for (;;) {
                LONG old = *fectl;
                if (only_running &&
                    ((uint32_t)old & NV_PAPU_FECTL_FEMETHMODE)
                        != NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING)
                    break;
                d->regs[NV_PAPU_FEDECMETH] = method;
                d->regs[NV_PAPU_FEDECPARAM] = argument;
                LONG nv = (LONG)(((uint32_t)old &
                              ~(NV_PAPU_FECTL_FEMETHMODE |
                                NV_PAPU_FECTL_FETRAPREASON)) |
                             NV_PAPU_FECTL_FEMETHMODE_TRAPPED |
                             NV_PAPU_FECTL_FETRAPREASON_REQUESTED);
                if (InterlockedCompareExchange(fectl, nv, old) == old) {
                    trapped = 1;
                    break;
                }
            }
            ReleaseSRWLockExclusive(&decode_lock);
            if (trapped) {
                /* Latched here, once per trap; update_irq no longer
                 * re-derives it from FECTL (see there). */
                qatomic_or(&d->regs[NV_PAPU_ISTS], NV_PAPU_ISTS_FETINTSTS);
                d->set_irq = true;
                apu_irq_stats.traps++;
            }
        }
        break;

    default:
        /* Handle range-based cases that can't use case ranges in MSVC */
        if (method >= NV1BA0_PIO_SET_HRIR && method < NV1BA0_PIO_SET_HRIR_X) {
            assert(d->vp.hrtf.current_entry < HRTF_ENTRY_COUNT);
            slot = (method - NV1BA0_PIO_SET_HRIR) / 4;
            int8_t left0 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_LEFT0);
            int8_t right0 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_RIGHT0);
            int8_t left1 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_LEFT1);
            int8_t right1 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_RIGHT1);
            int coeff_idx = slot * 2;
            set_hrir_coeff_tar(d, 0, coeff_idx, left0);
            set_hrir_coeff_tar(d, 1, coeff_idx, right0);
            set_hrir_coeff_tar(d, 0, coeff_idx + 1, left1);
            set_hrir_coeff_tar(d, 1, coeff_idx + 1, right1);
        } else if (method == NV1BA0_PIO_SET_HRIR_X) {
            assert(d->vp.hrtf.current_entry < HRTF_ENTRY_COUNT);
            int8_t left30 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_X_LEFT30);
            int8_t right30 = (int8_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_X_RIGHT30);
            int16_t itd = (int16_t)GET_MASK(argument, NV1BA0_PIO_SET_HRIR_X_ITD);
            set_hrir_coeff_tar(d, 0, 30, left30);
            set_hrir_coeff_tar(d, 1, 30, right30);
            d->vp.hrtf.entries[d->vp.hrtf.current_entry].itd = s6p9_to_float(itd);
        } else if (method >= NV1BA0_PIO_SET_SSL_SEGMENT_OFFSET &&
                   method < NV1BA0_PIO_SET_SSL_SEGMENT_LENGTH + 8 * 64) {
            assert((method & 0x3) == 0);
            hwaddr addr = d->regs[NV_PAPU_VPSSLADDR]
                          + (d->vp.ssl_base_page * 8)
                          + (method - NV1BA0_PIO_SET_SSL_SEGMENT_OFFSET);
            stl_le_phys(address_space_memory, addr, argument);
        } else if (method >= NV1BA0_PIO_SET_SUBMIX_HEADROOM &&
                   method <= NV1BA0_PIO_SET_SUBMIX_HEADROOM + 4 * (NUM_MIXBINS - 1)) {
            assert((method & 3) == 0);
            slot = (method - NV1BA0_PIO_SET_SUBMIX_HEADROOM) / 4;
            d->vp.submix_headroom[slot] =
                (uint8_t)(argument & NV1BA0_PIO_SET_SUBMIX_HEADROOM_AMOUNT);
        } else if ((method >= NV1BA0_PIO_SET_OUTBUF_BA &&
                    method < NV1BA0_PIO_SET_OUTBUF_BA + 32) ||
                   (method >= NV1BA0_PIO_SET_OUTBUF_LEN &&
                    method < NV1BA0_PIO_SET_OUTBUF_LEN + 32)) {
            /* Outbuf base/length - ignore for now */
        } else {
            /* Unknown method - silently ignore */
            DPRINTF("Unknown FE method: 0x%08X arg=0x%08X\n", method, argument);
        }
        break;
    }
}

/* ============================================================
 * VP MMIO read/write (exposed to apu_core.c)
 * ============================================================ */

uint64_t mcpx_apu_vp_read(void *opaque, hwaddr addr, unsigned int size)
{
    (void)opaque; (void)size;

    switch (addr) {
    case NV1BA0_PIO_FREE:
        return 0x80; /* Always pretend queue is empty */
    default:
        break;
    }
    return 0;
}

void mcpx_apu_vp_write(void *opaque, hwaddr addr, uint64_t val,
                        unsigned int size)
{
    MCPXAPUState *d = (MCPXAPUState *)opaque;
    (void)size;

    /* Dispatch known methods through fe_method */
    fe_method(d, (uint32_t)addr, (uint32_t)val);
}

/* ============================================================
 * SGE data pointer resolution
 * ============================================================ */

static hwaddr get_data_ptr(hwaddr sge_base, unsigned int max_sge, uint32_t addr)
{
    unsigned int entry = addr / TARGET_PAGE_SIZE;
    assert(entry <= max_sge);
    uint32_t prd_address =
        ldl_le_phys(address_space_memory, sge_base + entry * 4 * 2);
    return prd_address + addr % TARGET_PAGE_SIZE;
}

/* ============================================================
 * Envelope processing
 * ============================================================ */

static float voice_step_envelope(MCPXAPUState *d, uint16_t v, uint32_t reg_0,
                           uint32_t reg_a, uint32_t rr_reg, uint32_t rr_mask,
                           uint32_t lvl_reg, uint32_t lvl_mask,
                           uint32_t count_mask, uint32_t cur_mask)
{
    uint8_t cur = (uint8_t)voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask);
    switch (cur) {
    case NV_PAVS_VOICE_PAR_STATE_EFCUR_OFF:
        voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, 0);
        voice_set_mask(d, v, lvl_reg, lvl_mask, 0xFF);
        return 1.0f;

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_DELAY: {
        uint16_t count =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask);
        voice_set_mask(d, v, lvl_reg, lvl_mask, 0x00);
        if (count == 0) {
            cur++;
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask, cur);
        } else {
            count--;
        }
        voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, count);
        return 0.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_ATTACK: {
        uint16_t count =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask);
        uint16_t attack_rate =
            (uint16_t)voice_get_mask(d, v, reg_0, NV_PAVS_VOICE_CFG_ENV0_EA_ATTACKRATE);
        float value;
        if (attack_rate == 0) {
            value = 255.0f;
        } else {
            if (count <= (uint32_t)(attack_rate * 16)) {
                value = (count * 0xFF) / (float)(attack_rate * 16);
            } else {
                value = 255.0f;
            }
        }
        voice_set_mask(d, v, lvl_reg, lvl_mask, (uint32_t)value);
        if (count == (uint32_t)(attack_rate * 16)) {
            cur++;
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask, cur);
            uint16_t hold_time =
                (uint16_t)voice_get_mask(d, v, reg_a, NV_PAVS_VOICE_CFG_ENVA_EA_HOLDTIME);
            count = hold_time * 16;
        } else {
            count++;
        }
        voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, count);
        return value / 255.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_HOLD: {
        uint16_t count =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask);
        voice_set_mask(d, v, lvl_reg, lvl_mask, 0xFF);
        if (count == 0) {
            cur++;
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask, cur);
            uint16_t decay_rate =
                (uint16_t)voice_get_mask(d, v, reg_a, NV_PAVS_VOICE_CFG_ENVA_EA_DECAYRATE);
            count = decay_rate * 16;
        } else {
            count--;
        }
        voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, count);
        return 1.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_DECAY: {
        uint16_t count =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask);
        uint16_t decay_rate =
            (uint16_t)voice_get_mask(d, v, reg_a, NV_PAVS_VOICE_CFG_ENVA_EA_DECAYRATE);
        uint8_t sustain_level =
            (uint8_t)voice_get_mask(d, v, reg_a, NV_PAVS_VOICE_CFG_ENVA_EA_SUSTAINLEVEL);
        float value;
        if (decay_rate == 0) {
            value = 0.0f;
        } else {
            value = 255.0f * powf(0.99988799f, (decay_rate * 16 - count) *
                                                   4096.0f / decay_rate);
        }
        if (value <= (sustain_level + 0.2f) || (value > 255.0f)) {
            cur++;
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask, cur);
        } else {
            count--;
            voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, count);
            voice_set_mask(d, v, lvl_reg, lvl_mask, (uint32_t)value);
        }
        return value / 255.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_SUSTAIN: {
        uint8_t sustain_level =
            (uint8_t)voice_get_mask(d, v, reg_a, NV_PAVS_VOICE_CFG_ENVA_EA_SUSTAINLEVEL);
        voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, 0x00);
        voice_set_mask(d, v, lvl_reg, lvl_mask, sustain_level);
        return sustain_level / 255.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_RELEASE: {
        uint16_t count =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask);
        uint16_t release_rate = (uint16_t)voice_get_mask(d, v, rr_reg, rr_mask);
        if (release_rate == 0) count = 0;
        float value = 0;
        if (count == 0) {
            voice_set_mask(d, v, NV_PAVS_VOICE_PAR_STATE, cur_mask, ++cur);
        } else {
            float pos = clampf(1 - count / (release_rate * 16.0f), 0, 1);
            uint8_t lvl = (uint8_t)voice_get_mask(d, v, lvl_reg, lvl_mask);
            value = powf((float)M_E, -6.91f * pos) * lvl;
            count--;
            voice_set_mask(d, v, NV_PAVS_VOICE_CUR_ECNT, count_mask, count);
        }
        return value / 255.0f;
    }

    case NV_PAVS_VOICE_PAR_STATE_EFCUR_FORCE_RELEASE:
        if (count_mask == NV_PAVS_VOICE_CUR_ECNT_EACOUNT) {
            voice_off(d, v);
        }
        return 0.0f;

    default:
        fprintf(stderr, "[APU] Unknown envelope state 0x%x\n", cur);
        return 0.0f;
    }
}

/* ============================================================
 * Per-voice source statistics (RECOMP_APU_TRACE)
 *
 * What each voice fed the mixer over the last second: its format word, where
 * its data was read from and how that address resolved, the amplitude
 * envelope and the first two volumes/bins, plus the RMS and zero-crossing
 * rate of the fetched samples. The zero-crossing rate separates music
 * (~0.1-0.2) from white noise (~0.5) without a spectrum, so a voice that
 * reads garbage shows up by itself.
 *
 * RECOMP_APU_VOICE_DUMP=<voice> also writes that voice's fetched samples,
 * before gain, as raw s16 stereo 48 kHz to RECOMP_APU_VOICE_DUMP_FILE
 * (default voice_dump.raw in the working directory).
 * ============================================================ */

struct VpVoiceStat {
    uint32_t frames, zc;
    double   sq;
    float    last, ea, rate;
    uint32_t addr, fmt;
    uint16_t vol0, vol1;
    uint8_t  bin0, bin1;
    const char *cls;
};
static struct VpVoiceStat s_vstat[MCPX_HW_MAX_VOICES];
static int s_vstat_on = -1;
static int s_vdump_voice = -1;      /* -2: every voice, one file each */
static FILE *s_vdump;
static FILE *s_vdump_all[MCPX_HW_MAX_VOICES];
static uint8_t s_vdump_failed[MCPX_HW_MAX_VOICES]; /* open failed: no retry */
static char s_vdump_prefix[512];
static unsigned s_vstat_frames, s_vstat_secs;

static void vp_stat_init(void)
{
    const char *e;
    s_vstat_on = apu_env_on("RECOMP_APU_TRACE");
    e = getenv("RECOMP_APU_VOICE_DUMP");
    if (e && *e) {
        const char *path = getenv("RECOMP_APU_VOICE_DUMP_FILE");
        if (!strcmp(e, "all")) {
            /* RECOMP_APU_VOICE_DUMP=all: <file>.<voice>.raw for each voice
             * that renders anything (voice slots are not stable between
             * runs, so a sound cannot be picked by number in advance). */
            s_vdump_voice = -2;
            snprintf(s_vdump_prefix, sizeof(s_vdump_prefix), "%s",
                     path && *path ? path : "voice_dump");
            fprintf(stderr, "[APU] voice dump: every voice -> %s.<voice>.raw\n",
                    s_vdump_prefix);
            return;
        }
        s_vdump_voice = atoi(e);
        s_vdump = fopen(path && *path ? path : "voice_dump.raw", "wb");
        fprintf(stderr, "[APU] voice dump: voice %d -> %s\n", s_vdump_voice,
                s_vdump ? (path && *path ? path : "voice_dump.raw") : "(open failed)");
    }
}

static void vp_stat_samples(uint32_t v, const float samples[][2], int n,
                            hwaddr first_addr, uint32_t fmt)
{
    struct VpVoiceStat *s = &s_vstat[v];
    if (s_vstat_on < 0) vp_stat_init();
    if (!s_vstat_on && (int)v != s_vdump_voice && s_vdump_voice != -2) return;
    if (n <= 0) return;
    if (s->frames == 0) {
        s->addr = (uint32_t)first_addr;
        s->cls = mcpx_apu_phys_class(first_addr);
        s->fmt = fmt;
    }
    for (int i = 0; i < n; i++) {
        float x = samples[i][0];
        s->sq += (double)x * x;
        if ((x < 0) != (s->last < 0)) s->zc++;
        s->last = x;
    }
    s->frames += (uint32_t)n;
    if (s_vdump_voice == -2 && !s_vdump_all[v] && !s_vdump_failed[v]) {
        char name[600];
        snprintf(name, sizeof(name), "%s.%u.raw", s_vdump_prefix, (unsigned)v);
        s_vdump_all[v] = fopen(name, "wb");
        s_vdump_failed[v] = s_vdump_all[v] == NULL;
    }
    {
        FILE *df = s_vdump_voice == -2 ? s_vdump_all[v]
                 : (int)v == s_vdump_voice ? s_vdump : NULL;
        int16_t out[NUM_SAMPLES_PER_FRAME * 2];
        int m = n < NUM_SAMPLES_PER_FRAME ? n : NUM_SAMPLES_PER_FRAME;
        if (!df)
            return;
        for (int i = 0; i < m; i++) {
            for (int c = 0; c < 2; c++) {
                float x = samples[i][c] * 32767.0f;
                if (x > 32767.0f) x = 32767.0f;
                if (x < -32768.0f) x = -32768.0f;
                out[2 * i + c] = (int16_t)x;
            }
        }
        fwrite(out, sizeof(int16_t) * 2, (size_t)m, df);
    }
}

static void vp_stat_report(void)
{
    if (s_vstat_on <= 0 && s_vdump_voice == -1) return;
    if (++s_vstat_frames % 1500) return;
    /* Flush the dumps once a second, trace or not: a watchdog _exit or a
     * crash skips the stdio buffers. */
    if (s_vdump) fflush(s_vdump);
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++)
        if (s_vdump_all[v]) fflush(s_vdump_all[v]);
    if (s_vstat_on <= 0) return;
    s_vstat_secs++;
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        struct VpVoiceStat *s = &s_vstat[v];
        if (!s->frames) continue;
        fprintf(stderr, "[APU-VSTAT] t=%us v=%u fmt=%08X stream=%u st=%u ss=%u cs=%u spb=%u"
                " rate=%.3f ea=%.2f vol=%03X/%03X bin=%u/%u addr=%08X %s"
                " frames=%u rms=%.0f zcr=%.2f\n",
                s_vstat_secs, v, s->fmt,
                (unsigned)((s->fmt & NV_PAVS_VOICE_CFG_FMT_DATA_TYPE) != 0),
                (unsigned)((s->fmt & NV_PAVS_VOICE_CFG_FMT_STEREO) != 0),
                (unsigned)((s->fmt & NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE) >> ctz32(NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE)),
                (unsigned)((s->fmt & NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE) >> ctz32(NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE)),
                (unsigned)((s->fmt & NV_PAVS_VOICE_CFG_FMT_SAMPLES_PER_BLOCK) >> ctz32(NV_PAVS_VOICE_CFG_FMT_SAMPLES_PER_BLOCK)),
                s->rate, s->ea, s->vol0, s->vol1, s->bin0, s->bin1, s->addr,
                s->cls ? s->cls : "?", s->frames,
                sqrt(s->sq / s->frames) * 32768.0, (double)s->zc / s->frames);
        s->frames = 0; s->zc = 0; s->sq = 0;
    }
}

/* ============================================================
 * Ring monitor (RECOMP_APU_RING)
 *
 * A title that streams compressed audio decodes it on the CPU into a looping
 * PCM buffer voice and keeps writing ahead of the play cursor. If the writer
 * falls behind, the VP plays the previous lap's data again: no digital zero,
 * nothing a check on the mix can see, and only a stutter to the ear.
 *
 * Each looping PCM buffer is split into 1 KB blocks, and the samples the VP
 * fetches are hashed per block as it plays them. When the cursor leaves a
 * block it played whole, that hash is compared with the one from the
 * block's previous play. Once some block of a buffer has played differently
 * on two laps, the buffer is a ring (one loaded once and looped -- a sound
 * effect -- never changes and is never judged). In a ring, a non-silent
 * block that plays exactly as it did one lap before is a stale-lap replay.
 *
 * "lead" is how far ahead of the cursor the writer is: the blocks after the
 * one being entered whose memory has changed since they were last played,
 * in source frames.
 *
 *   [APU-RING] stale v=<voice> blk=<b>/<n> lap=<laps> ms=<wall ms>
 *       first 200 stale-lap replays
 *   [APU-RING] t=<s> v=<voice> bytes=<ring size> entries=<blocks played>
 *       stale=<this second> stale_total=<run> lead_min=<frames> lead_avg=<frames>
 *       once a VP second for each ring that played
 * ============================================================ */

#define RING_BLK      1024u
#define RING_MAX_BLKS 1024u

struct VpRing {
    uint32_t ba, bytes, nblk;
    uint32_t cur;                 /* block being played, ~0: none */
    uint32_t cur_frames;          /* frames of it played so far */
    uint64_t acc;                 /* hash of those frames */
    bool     acc_sound;
    uint32_t laps;
    bool     dynamic;
    uint32_t entries, stale, stale_total;
    uint32_t lead_min, lead_n;
    uint64_t lead_sum;
    uint64_t played[RING_MAX_BLKS];   /* hash of its last whole play */
    uint64_t mem[RING_MAX_BLKS];      /* memory hash when it was last entered */
    uint8_t  seen[RING_MAX_BLKS];     /* bit 0: played, bit 1: mem valid */
};
static struct VpRing *s_ring[MCPX_HW_MAX_VOICES];
static int s_ring_on = -1;
static unsigned s_ring_logged;
static unsigned s_ring_frames, s_ring_secs;

static uint64_t ring_hash_block(MCPXAPUState *d, uint32_t ba, uint32_t off,
                                uint32_t len)
{
    uint64_t h = 0x9E3779B97F4A7C15ull;
    while (len) {
        uint32_t lin = ba + off;
        uint32_t run = TARGET_PAGE_SIZE - lin % TARGET_PAGE_SIZE;
        if (run > len) run = len;
        const uint8_t *p = mcpx_apu_phys(
            get_data_ptr(d->regs[NV_PAPU_VPSGEADDR], 0xFFFFFFFF, lin));
        uint32_t i = 0;
        for (; i + 8 <= run; i += 8) {
            uint64_t w;
            memcpy(&w, p + i, 8);
            h = (h ^ w) * 0x100000001B3ull;
            h ^= h >> 29;
        }
        for (; i < run; i++)
            h = (h ^ p[i]) * 0x100000001B3ull;
        off += run;
        len -= run;
    }
    return h;
}

/* The cursor left block r->cur. */
static void ring_close_block(struct VpRing *r, uint32_t v, uint32_t frames_per_blk)
{
    uint32_t b = r->cur;
    if (b == ~0u || r->cur_frames < frames_per_blk)
        return;                              /* not played whole */
    if (r->seen[b] & 1) {
        if (r->acc != r->played[b]) {
            r->dynamic = true;
        } else if (r->dynamic && r->acc_sound) {
            r->stale++;
            r->stale_total++;
            if (s_ring_logged < 200) {
                s_ring_logged++;
                fprintf(stderr, "[APU-RING] stale v=%u blk=%u/%u lap=%u ms=%llu\n",
                        v, b, r->nblk, r->laps,
                        (unsigned long long)(qemu_clock_get_us(QEMU_CLOCK_REALTIME) / 1000));
            }
        }
    }
    r->played[b] = r->acc;
    r->seen[b] |= 1;
}

/* The VP fetched n frames of a looping PCM buffer voice, the first at
 * offset first; frames are frame_bytes apart in the buffer. */
static void vp_ring_check(MCPXAPUState *d, uint32_t v, uint32_t ba,
                          uint32_t ebo, uint32_t frame_bytes, uint32_t first,
                          const float samples[][2], int n)
{
    struct VpRing *r;
    uint32_t bytes = (ebo + 1) * frame_bytes;
    uint32_t fpb;

    if (s_ring_on < 0)
        s_ring_on = apu_env_on("RECOMP_APU_RING");
    if (!s_ring_on || v >= MCPX_HW_MAX_VOICES || bytes < 2 * RING_BLK ||
        frame_bytes == 0 || RING_BLK % frame_bytes)
        return;
    fpb = RING_BLK / frame_bytes;
    r = s_ring[v];
    if (!r) {
        r = s_ring[v] = calloc(1, sizeof(*r));
        if (!r) return;
        r->ba = ~0u;
    }
    if (r->ba != ba || r->bytes != bytes) {   /* a new buffer on this voice */
        uint32_t keep_total = r->stale_total;
        memset(r, 0, sizeof(*r));
        r->ba = ba;
        r->bytes = bytes;
        r->nblk = bytes / RING_BLK;           /* a partial last block is skipped */
        if (r->nblk > RING_MAX_BLKS) r->nblk = RING_MAX_BLKS;
        r->cur = ~0u;
        r->lead_min = ~0u;
        r->stale_total = keep_total;
    }

    for (int i = 0; i < n; i++) {
        uint32_t b = (first + (uint32_t)i) / fpb;
        if (b != r->cur) {
            ring_close_block(r, v, fpb);
            if (b < r->cur && r->cur != ~0u)
                r->laps++;
            r->cur = b;
            r->cur_frames = 0;
            r->acc = 0x9E3779B97F4A7C15ull;
            r->acc_sound = false;
            if (b < r->nblk) {
                /* Entering b: the writer's lead, then b's memory hash. */
                uint64_t h = ring_hash_block(d, ba, b * RING_BLK, RING_BLK);
                r->entries++;
                if (r->dynamic) {
                    uint32_t k, lead = 0;
                    for (k = 1; k < r->nblk; k++) {
                        uint32_t bb = (b + k) % r->nblk;
                        if (!(r->seen[bb] & 2))
                            break;
                        if (ring_hash_block(d, ba, bb * RING_BLK, RING_BLK) == r->mem[bb])
                            break;
                        lead++;
                    }
                    lead *= fpb;
                    if (lead < r->lead_min) r->lead_min = lead;
                    r->lead_sum += lead;
                    r->lead_n++;
                }
                r->mem[b] = h;
                r->seen[b] |= 2;
            }
        }
        if (b >= r->nblk)
            continue;
        {
            uint32_t w[2];
            memcpy(w, samples[i], sizeof(w));
            r->acc = (r->acc ^ (((uint64_t)w[0] << 32) | w[1])) * 0x100000001B3ull;
            r->acc ^= r->acc >> 29;
            if (w[0] | w[1]) r->acc_sound = true;
            r->cur_frames++;
        }
    }
}

static void vp_ring_report(unsigned secs)
{
    if (s_ring_on <= 0) return;
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        struct VpRing *r = s_ring[v];
        if (!r || !r->entries || !r->dynamic) {
            if (r) r->entries = 0;
            continue;
        }
        fprintf(stderr, "[APU-RING] t=%us v=%u bytes=%u entries=%u stale=%u"
                " stale_total=%u lead_min=%u lead_avg=%llu\n",
                secs, v, r->bytes, r->entries, r->stale, r->stale_total,
                r->lead_n ? r->lead_min : 0,
                (unsigned long long)(r->lead_n ? r->lead_sum / r->lead_n : 0));
        r->entries = 0;
        r->stale = 0;
        r->lead_min = ~0u;
        r->lead_sum = 0;
        r->lead_n = 0;
    }
}

/* ============================================================
 * Sample fetching from voice buffers
 * ============================================================ */

static int voice_get_samples(MCPXAPUState *d, uint32_t v, float samples[][2],
                       int num_samples_requested)
{
    assert(v < MCPX_HW_MAX_VOICES);
    bool stereo = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                                 NV_PAVS_VOICE_CFG_FMT_STEREO) != 0;
    unsigned int channels = stereo ? 2 : 1;
    unsigned int sample_size = voice_get_mask(
        d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE);
    unsigned int container_sizes[4] = { 1, 2, 0, 4 };
    unsigned int container_size_index = voice_get_mask(
        d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE);
    unsigned int container_size = container_sizes[container_size_index];
    bool stream = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                                 NV_PAVS_VOICE_CFG_FMT_DATA_TYPE) != 0;
    bool paused = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_STATE,
                                 NV_PAVS_VOICE_PAR_STATE_PAUSED) != 0;
    bool loop = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                               NV_PAVS_VOICE_CFG_FMT_LOOP) != 0;
    uint32_t ebo = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_NEXT,
                                  NV_PAVS_VOICE_PAR_NEXT_EBO);
    uint32_t cbo = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_OFFSET,
                                  NV_PAVS_VOICE_PAR_OFFSET_CBO);
    uint32_t lbo = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CUR_PSH_SAMPLE,
                                  NV_PAVS_VOICE_CUR_PSH_SAMPLE_LBO);
    uint32_t ba = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CUR_PSL_START,
                                 NV_PAVS_VOICE_CUR_PSL_START_BA);
    unsigned int samples_per_block =
        1 + voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                           NV_PAVS_VOICE_CFG_FMT_SAMPLES_PER_BLOCK);
    bool persist = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                                  NV_PAVS_VOICE_CFG_FMT_PERSIST) != 0;

    int ssl_index = 0, ssl_seg = 0, page = 0, count = 0;
    int seg_len = 0, seg_cs = 0, seg_spb = 0, seg_s = 0;
    hwaddr segment_offset = 0;
    uint32_t segment_length = 0;
    size_t block_size;

    int adpcm_block_index = -1;
    /* Room for the largest block the MCPX accepts (see the check below). */
    uint32_t adpcm_block[36 * ADPCM_MAX_BLOCKS / 4];
    int16_t adpcm_decoded[65 * ADPCM_MAX_BLOCKS * 2];

    voice_set_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_STATE,
                   NV_PAVS_VOICE_PAR_STATE_NEW_VOICE, 0);

    if (paused) return -1;

    if (stream) {
        if (!persist) {
            int eacur = voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_STATE,
                                       NV_PAVS_VOICE_PAR_STATE_EACUR);
            if (eacur < NV_PAVS_VOICE_PAR_STATE_EFCUR_RELEASE) {
                ss_note_end((uint16_t)v, 1);                /* completo-3 */
                voice_off(d, (uint16_t)v);
                return -1;
            }
        }

        assert(!loop);
        ssl_index = d->vp.ssl[v].ssl_index;
        ssl_seg = d->vp.ssl[v].ssl_seg;
        page = d->vp.ssl[v].base[ssl_index] + ssl_seg;
        count = d->vp.ssl[v].count[ssl_index];

        /* Upstream sp00nznet/xboxrecomp PR #342, opt-in
         * (RECOMP_APU_SSL_ADVANCE=1): if the current SSL is empty but the
         * title loaded the other one, play that one instead of waiting on
         * the empty list. Our end-of-list path already zeroes a finished
         * list (RECOMP_FIX_STREAM_STALE), the other half of that PR. */
        if (count == 0 && ssl_seg == 0) {
            static int adv = -1;
            if (adv < 0)
                adv = apu_env_on("RECOMP_APU_SSL_ADVANCE");
            int other = (ssl_index + 1) % 2;
            if (adv && d->vp.ssl[v].count[other] > 0) {
                ss_switch((uint16_t)v, ssl_index, other);
                d->vp.ssl[v].ssl_index = ssl_index = other;
                d->vp.ssl[v].ssl_seg = ssl_seg = 0;
                page = d->vp.ssl[v].base[ssl_index];
                count = d->vp.ssl[v].count[ssl_index];
            }
        }

        if (count == 0) {
            voice_set_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_OFFSET,
                           NV_PAVS_VOICE_PAR_OFFSET_CBO, 0);
            d->vp.ssl[v].ssl_seg = 0;
            if (!persist && !ss_wait_on_empty()) {
                ss_note_end((uint16_t)v, 0);
                /* La notificación de fin corresponde al SSL vacío actual. */
                voice_off(d, (uint16_t)v);
                d->vp.ssl[v].ssl_index = 0;
            } else {
                LONG bit = 1L << ssl_index;
                if (!ss_fix_on() || !(InterlockedOr(&s_ss_notified[v], bit) & bit))
                    set_notify_status(d, v, MCPX_HW_NOTIFIER_SSLA_DONE + ssl_index,
                                      NV1BA0_NOTIFICATION_STATUS_DONE_SUCCESS);
                ss_starve((uint16_t)v);
            }
            return -1;
        }

        hwaddr addr = d->regs[NV_PAPU_VPSSLADDR] + page * 8;
        segment_offset = ldl_le_phys(address_space_memory, addr);
        segment_length = ldl_le_phys(address_space_memory, addr + 4);
        assert(segment_offset != 0);
        assert(segment_length != 0);
        seg_len = (segment_length >> 0) & 0xffff;
        seg_cs = (segment_length >> 16) & 3;
        seg_spb = (segment_length >> 18) & 0x1f;
        seg_s = (segment_length >> 23) & 1;
        container_size_index = seg_cs;
        if (seg_cs == NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_ADPCM) {
            sample_size = NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S24;
        }
        assert(seg_len > 0);
        ebo = seg_len - 1;
        ss_segfmt((uint16_t)v, (uint32_t)segment_offset, segment_length,
                  samples_per_block,
                  voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                                 0xFFFFFFFF));
    }

    bool adpcm =
        (container_size_index == NV_PAVS_VOICE_CFG_FMT_CONTAINER_SIZE_ADPCM);

    if (adpcm) {
        /* The block is 36 bytes per channel times the descriptor's 5-bit
         * samples-per-block field, read into the fixed buffers above. A
         * value past what they hold overran the stack. */
        if (samples_per_block > ADPCM_MAX_BLOCKS) {
            static int warned;
            if (!warned++)
                fprintf(stderr, "[APU] voice %u: ADPCM samples per block %u "
                        "is above %d; voice skipped\n",
                        v, samples_per_block, ADPCM_MAX_BLOCKS);
            return -1;
        }
        block_size = 36;
    } else {
        block_size = container_size;
    }
    block_size *= samples_per_block;

    int sample_count = 0;
    hwaddr stat_addr = 0;
    for (; (sample_count < num_samples_requested) && (cbo <= ebo);
         sample_count++, cbo++) {
        if (sample_count == 0 && s_vstat_on != 0) {
            uint32_t lin = adpcm ? (cbo / ADPCM_SAMPLES_PER_BLOCK) * (uint32_t)block_size
                                 : cbo * (uint32_t)block_size;
            stat_addr = stream ? segment_offset + lin
                               : get_data_ptr(d->regs[NV_PAPU_VPSGEADDR],
                                              0xFFFFFFFF, ba + lin);
        }
        if (adpcm) {
            unsigned int block_index = cbo / ADPCM_SAMPLES_PER_BLOCK;
            unsigned int block_position = cbo % ADPCM_SAMPLES_PER_BLOCK;
            if (adpcm_block_index != (int)block_index) {
                uint32_t linear_addr = block_index * (uint32_t)block_size;
                if (stream) {
                    hwaddr addr = segment_offset + linear_addr;
                    memcpy(adpcm_block, mcpx_apu_phys(addr),
                           block_size);
                } else {
                    linear_addr += ba;
                    for (unsigned int word_index = 0;
                         word_index < (9 * samples_per_block); word_index++) {
                        hwaddr addr = get_data_ptr(d->regs[NV_PAPU_VPSGEADDR],
                                                   0xFFFFFFFF, linear_addr);
                        adpcm_block[word_index] =
                            ldl_le_phys(address_space_memory, addr);
                        linear_addr += 4;
                    }
                }
                adpcm_decode_block(adpcm_decoded, (uint8_t *)adpcm_block,
                                   block_size, channels);
                adpcm_block_index = block_index;
            }

            samples[sample_count][0] =
                int16_to_float(adpcm_decoded[block_position * channels]);
            if (stereo) {
                samples[sample_count][1] = int16_to_float(
                    adpcm_decoded[block_position * channels + 1]);
            }
        } else {
            hwaddr addr;
            if (stream) {
                addr = segment_offset + cbo * block_size;
            } else {
                uint32_t linear_addr = ba + cbo * (uint32_t)block_size;
                addr = get_data_ptr(d->regs[NV_PAPU_VPSGEADDR], 0xFFFFFFFF,
                                    linear_addr);
            }

            for (unsigned int channel = 0; channel < channels; channel++) {
                uint32_t ival;
                float fval;
                switch (sample_size) {
                case NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_U8:
                    ival = ldub_phys(address_space_memory, addr);
                    fval = uint8_to_float((uint8_t)(ival & 0xff));
                    break;
                case NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S16:
                    ival = lduw_le_phys(address_space_memory, addr);
                    fval = int16_to_float((int16_t)(ival & 0xffff));
                    break;
                case NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S24:
                    ival = ldl_le_phys(address_space_memory, addr);
                    fval = int24_to_float(ival);
                    break;
                case NV_PAVS_VOICE_CFG_FMT_SAMPLE_SIZE_S32:
                    ival = ldl_le_phys(address_space_memory, addr);
                    fval = int32_to_float(ival);
                    break;
                default:
                    fval = 0.0f;
                    break;
                }
                samples[sample_count][channel] = fval;
                addr += container_size;
            }
        }

        if (!stereo) {
            samples[sample_count][1] = samples[sample_count][0];
        }
    }

    if (stream)
        ss_fetch((uint16_t)v, samples, sample_count);   /* completo-3 */
    vp_stat_samples(v, samples, sample_count, stat_addr,
                    voice_get_mask(d, (uint16_t)v, NV_PAVS_VOICE_CFG_FMT,
                                   0xFFFFFFFF));
    if (!stream && loop && !adpcm && sample_count > 0)
        vp_ring_check(d, v, ba, ebo, (uint32_t)block_size,
                      cbo - (uint32_t)sample_count, samples, sample_count);

    if (cbo > ebo || (cbo == ebo && !last_sample_fix_on())) {
        if (stream) {
            d->vp.ssl[v].ssl_seg += 1;
            cbo = 0;
            if (d->vp.ssl[v].ssl_seg < d->vp.ssl[v].count[ssl_index]) {
                /* Move to next segment */
            } else {
                int next_index = (ssl_index + 1) % 2;
                /* RECOMP_FIX_STREAM_STALE (see ss_*): the finished SSL is
                 * empty until the title loads it again. Zeroed before its
                 * DONE is notified, so a load the title makes on that DONE
                 * is never overwritten. */
                if (ss_fix_on()) {
                    d->vp.ssl[v].count[ssl_index] = 0;
                    InterlockedOr(&s_ss_notified[v], 1L << ssl_index);
                }
                ss_switch((uint16_t)v, ssl_index, next_index);
                d->vp.ssl[v].ssl_index = next_index;
                d->vp.ssl[v].ssl_seg = 0;
                set_notify_status(d, v, MCPX_HW_NOTIFIER_SSLA_DONE + ssl_index,
                                  NV1BA0_NOTIFICATION_STATUS_DONE_SUCCESS);
            }
        } else {
            if (loop) {
                cbo = lbo;
            } else {
                cbo = ebo;
                voice_off(d, (uint16_t)v);
            }
        }
    }

    voice_set_mask(d, (uint16_t)v, NV_PAVS_VOICE_PAR_OFFSET,
                   NV_PAVS_VOICE_PAR_OFFSET_CBO, cbo);
    return sample_count;
}

/* ============================================================
 * Voice resampling (linear interpolation in place of libsamplerate)
 *
 * libsamplerate is stubbed; voice_resample below interpolates linearly
 * between source frames at the pitch's ratio, keeping its position and
 * the last frame across calls in the voice's filter state.
 * ============================================================ */

/* A fetch stops at one SSL segment (or at the loop boundary). A resampler
 * request may cross that boundary while the next segment is already ready.
 * Fill it before padding an output frame with silence, as the xemu callback
 * does. Stop on zero progress or inactive voice; never spin on an empty SSL. */
static int voice_fetch_contiguous(MCPXAPUState *d, uint16_t v,
                                  float samples[][2], int requested)
{
    int total = 0;
    while (total < requested) {
        int active = voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                    NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE);
        if (!active) break;
        int count = voice_get_samples(d, v, samples + total, requested - total);
        if (count <= 0) return total ? total : count;
        total += count;
    }
    return total ? total : -1;
}

/* RECOMP_APU_RESAMPLER=sinc (upstream PR #407, sp00nznet/xboxrecomp):
 * interpolate with a Kaiser-windowed sinc instead of linearly. Linear
 * interpolation (the default) passes the images of the source spectrum: a
 * 15 kHz tone in 44.1 kHz material at the 48 kHz frame rate comes out with
 * an 18.9 kHz alias 15 dB below it, and the top octave droops by up to
 * 3-4 dB. 8 zero crossings a side, 16 taps for a voice at or below its
 * source rate; images about 80 dB down, roughly 40 multiply-adds an output
 * frame instead of 4. Read once. */
static int s_rs_sinc = -1;

static bool apu_rs_sinc(void)
{
    if (s_rs_sinc < 0) {
        const char *e = getenv("RECOMP_APU_RESAMPLER");
        s_rs_sinc = e && strcmp(e, "sinc") == 0;
    }
    return s_rs_sinc != 0;
}

#define RS_SINC_HALF     8      /* zero crossings each side at full band */
#define RS_SINC_PHASES   256    /* table points per unit of the kernel */
#define RS_SINC_MAX_STEP 4      /* widest stretch: two octaves up */
#define RS_SINC_BETA     8.0    /* Kaiser window shape: about 80 dB */

/* Half the kernel, h(t) for t = i / RS_SINC_PHASES in [0, RS_SINC_HALF],
 * with a zero past the end for the interpolation between points. */
static float s_rs_kernel[RS_SINC_HALF * RS_SINC_PHASES + 2];
static volatile LONG s_rs_kernel_ready;

static double rs_bessel_i0(double x)
{
    double sum = 1.0, term = 1.0, q = x * x / 4.0;
    for (int k = 1; k < 64 && term > sum * 1e-12; k++) {
        term *= q / ((double)k * k);
        sum += term;
    }
    return sum;
}

static void rs_sinc_build_kernel(void)
{
    const int n = RS_SINC_HALF * RS_SINC_PHASES;
    const double norm = rs_bessel_i0(RS_SINC_BETA);
    const double pi = 3.14159265358979323846;
    for (int i = 0; i <= n; i++) {
        double t = (double)i / RS_SINC_PHASES;
        double r = t / RS_SINC_HALF;
        double w = rs_bessel_i0(RS_SINC_BETA * sqrt(fmax(0.0, 1.0 - r * r))) / norm;
        double s = i == 0 ? 1.0 : sin(pi * t) / (pi * t);
        s_rs_kernel[i] = (float)(s * w);
    }
    s_rs_kernel[n] = 0.0f;
    s_rs_kernel[n + 1] = 0.0f;
    /* Same values whoever builds it; publish after the table is written. */
    InterlockedExchange(&s_rs_kernel_ready, 1);
}

static inline void rs_sinc_push(MCPXAPUVoiceFilter *f, const float s[2])
{
    int p = f->rs_ring_pos;
    f->rs_ring[p][0] = f->rs_ring[p + RS_SINC_RING][0] = s[0];
    f->rs_ring[p][1] = f->rs_ring[p + RS_SINC_RING][1] = s[1];
    f->rs_ring_pos = (p + 1) & (RS_SINC_RING - 1);
}

/* One output frame at rs_pos past the ring's centre frame. The centre (the
 * linear path's rs_last) is RS_SINC_RING / 2 - 1 frames behind the newest,
 * so the sinc path plays 31 source frames (0.7 ms at 44.1 kHz) later than
 * the linear one; the window never reaches past either end. A voice at or
 * below its source rate (step <= 1) is filtered at the source's Nyquist;
 * one pitched up is filtered at the output's, the kernel stretched by the
 * step (up to RS_SINC_MAX_STEP; past that its highest octaves alias). */
static inline void rs_sinc_out(const MCPXAPUVoiceFilter *f, float out[2],
                               float fc, int half)
{
    const float (*x)[2] = &f->rs_ring[f->rs_ring_pos + RS_SINC_RING / 2 - 1];
    const float scale = fc * RS_SINC_PHASES;
    float l = 0.0f, r = 0.0f;
    for (int m = -half + 1; m <= half; m++) {
        float a = fabsf(f->rs_pos - (float)m) * scale;
        int i = (int)a;
        if (i >= RS_SINC_HALF * RS_SINC_PHASES) continue;
        float c = s_rs_kernel[i] + (a - (float)i) * (s_rs_kernel[i + 1] - s_rs_kernel[i]);
        l += c * x[m][0];
        r += c * x[m][1];
    }
    out[0] = l * fc;
    out[1] = r * fc;
}

static int voice_resample(MCPXAPUState *d, uint16_t v, float samples[][2],
                          int requested_num, float rate)
{
    /* Linear interpolation in place of libsamplerate. `rate` is the output
     * to source ratio the VP's pitch encodes (libsamplerate's src_ratio):
     * 1.088 for 44.1 kHz material at the 48 kHz frame rate, so
     * each output consumes 1/rate source samples. Fetching one source sample
     * per output, as the stub before did, played everything a semitone and a
     * half high, 8.8 % too fast -- and drained each stream buffer faster than
     * the title filled it, which is where the periodic dropouts came from.
     *
     * State per voice: the two source samples the output sits between
     * (rs_last at 0, rs_next at 1) and the output's position rs_pos in
     * [0,1). Source samples arrive from voice_get_samples in the voice's own
     * units; a shortfall (the voice ended or its stream ran dry) returns the
     * outputs that could be made, and a fetch failure with nothing made is
     * passed through as it was. */
    MCPXAPUVoiceFilter *f = &d->vp.filters[v];
    float src[NUM_SAMPLES_PER_FRAME * 4 + 2][2];
    const int max_src = (int)(sizeof(src) / sizeof(src[0]));
    const bool sinc = apu_rs_sinc();
    float step, fc = 1.0f;
    int need, got, in, out, half = RS_SINC_HALF;

    if (!(rate > 0.0f)) rate = 1.0f;
    step = 1.0f / rate;
    if (sinc) {
        /* The sinc path fetches exactly the same source frames at the same
         * times, so streams drain at the same pace; it keeps them in the
         * voice's ring and plays them a fixed 31 frames later. */
        float stretch = step < 1.0f ? 1.0f
                      : step > (float)RS_SINC_MAX_STEP ? (float)RS_SINC_MAX_STEP
                      : step;
        if (!s_rs_kernel_ready) rs_sinc_build_kernel();
        fc = 1.0f / stretch;
        half = (int)ceilf((float)RS_SINC_HALF * stretch);
    }

    if (f->rs_have < 2) {
        int wanted = 2 - f->rs_have;
        got = voice_fetch_contiguous(d, v, src, wanted);
        if (got <= 0) return got;
        if (sinc)
            for (int k = 0; k < got; k++) rs_sinc_push(f, src[k]);
        if (!f->rs_have) {
            f->rs_last[0] = src[0][0];
            f->rs_last[1] = src[0][1];
        }
        f->rs_have += got;
        if (f->rs_have < 2) return 0;
        f->rs_next[0] = src[got - 1][0];
        f->rs_next[1] = src[got - 1][1];
        f->rs_pos = 0.0f;
    }

    /* Source samples the next requested_num outputs will step past, exactly:
     * output k sits at rs_pos + k * step, and every whole unit that position
     * reaches before the last output is a source sample consumed. The last
     * output's own step is left pending in rs_pos for the next call, so
     * nothing fetched here goes unused -- fetching floor(rs_pos + n * step)
     * instead over-read by up to one sample a frame, which was dropped: the
     * music came out 3 % fast. A step above about 4.2 (rate below 0.24, a
     * voice pitched more than two octaves up) wants more than the 130-frame
     * buffer holds over 31 steps; make fewer outputs rather than lose
     * source, so such a voice comes out short (and late) each frame. */
    for (;;) {
        need = (int)floorf(f->rs_pos + (float)(requested_num - 1) * step);
        if (need <= max_src || requested_num <= 1) break;
        requested_num /= 2;
    }
    if (need > max_src) need = max_src;
    if (need < 0) need = 0;

    got = need > 0 ? voice_fetch_contiguous(d, v, src, need) : 0;
    if (got < 0) got = 0;

    for (in = 0, out = 0; out < requested_num; out++) {
        while (f->rs_pos >= 1.0f) {
            if (in >= got) goto done;
            if (sinc) {
                rs_sinc_push(f, src[in]);
            } else {
                f->rs_last[0] = f->rs_next[0]; f->rs_last[1] = f->rs_next[1];
                f->rs_next[0] = src[in][0];    f->rs_next[1] = src[in][1];
            }
            in++;
            f->rs_pos -= 1.0f;
        }
        if (sinc) {
            rs_sinc_out(f, samples[out], fc, half);
        } else {
            samples[out][0] = f->rs_last[0] + f->rs_pos * (f->rs_next[0] - f->rs_last[0]);
            samples[out][1] = f->rs_last[1] + f->rs_pos * (f->rs_next[1] - f->rs_last[1]);
        }
        f->rs_pos += step;
    }
done:
    if (out == 0 && got == 0) {
        /* Nothing new and nothing left to interpolate: the voice has stopped
         * or its stream is empty. voice_process treats 0 as an underrun and
         * a negative as the end; the voice's active bit says which. */
        int active = voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                    NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE);
        return active ? 0 : -1;
    }
    return out;
}

/* ============================================================
 * Voice processing (main per-voice function)
 * ============================================================ */

static void voice_process(MCPXAPUState *d,
                          float mixbins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME],
                          float sample_buf[NUM_SAMPLES_PER_FRAME][2],
                          uint16_t v, int voice_list)
{
    assert(v < MCPX_HW_MAX_VOICES);
    bool stereo = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                 NV_PAVS_VOICE_CFG_FMT_STEREO) != 0;
    unsigned int channels = stereo ? 2 : 1;
    bool paused = voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                 NV_PAVS_VOICE_PAR_STATE_PAUSED) != 0;

    struct McpxApuDebugVoice *dbg = &g_dbg.vp.v[v];
    dbg->active = true;
    dbg->stereo = stereo;
    dbg->paused = paused;

    if (paused) return;

    /* Step filter envelope */
    float ef_value = voice_step_envelope(
        d, v, NV_PAVS_VOICE_CFG_ENV1, NV_PAVS_VOICE_CFG_ENVF,
        NV_PAVS_VOICE_CFG_MISC, NV_PAVS_VOICE_CFG_MISC_EF_RELEASERATE,
        NV_PAVS_VOICE_PAR_NEXT, NV_PAVS_VOICE_PAR_NEXT_EFLVL,
        NV_PAVS_VOICE_CUR_ECNT_EFCOUNT, NV_PAVS_VOICE_PAR_STATE_EFCUR);
    if (ef_value < 0.0f) ef_value = 0.0f;
    if (ef_value > 1.0f) ef_value = 1.0f;

    int16_t p = (int16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                                         NV_PAVS_VOICE_TAR_PITCH_LINK_PITCH);
    int8_t ps = (int8_t)voice_get_mask(d, v, NV_PAVS_VOICE_CFG_ENV0,
                                        NV_PAVS_VOICE_CFG_ENV0_EF_PITCHSCALE);
    float rate = 1.0f / powf(2.0f, (p + ps * 32 * ef_value) / 4096.0f);
    dbg->rate = rate;

    /* Step amplitude envelope */
    float ea_value = voice_step_envelope(
        d, v, NV_PAVS_VOICE_CFG_ENV0, NV_PAVS_VOICE_CFG_ENVA,
        NV_PAVS_VOICE_TAR_LFO_ENV, NV_PAVS_VOICE_TAR_LFO_ENV_EA_RELEASERATE,
        NV_PAVS_VOICE_PAR_OFFSET, NV_PAVS_VOICE_PAR_OFFSET_EALVL,
        NV_PAVS_VOICE_CUR_ECNT_EACOUNT, NV_PAVS_VOICE_PAR_STATE_EACUR);
    if (ea_value < 0.0f) ea_value = 0.0f;
    if (ea_value > 1.0f) ea_value = 1.0f;

    float samples[NUM_SAMPLES_PER_FRAME][2];
    memset(samples, 0, sizeof(samples));
    int produced = NUM_SAMPLES_PER_FRAME;   /* completo-3, ss_frame */

    bool multipass = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                    NV_PAVS_VOICE_CFG_FMT_MULTIPASS) != 0;
    dbg->multipass = multipass;

    if (multipass) {
        /* Read from multipass bin */
        int mp_bin = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                    NV_PAVS_VOICE_CFG_FMT_MULTIPASS_BIN);
        dbg->multipass_bin = (uint8_t)mp_bin;
        for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            samples[i][0] = mixbins[mp_bin][i];
            samples[i][1] = mixbins[mp_bin][i];
        }
        bool clear_mix = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                        NV_PAVS_VOICE_CFG_FMT_CLEAR_MIX) != 0;
        if (clear_mix) {
            memset(&mixbins[mp_bin][0], 0, sizeof(mixbins[0]));
        }
    } else {
        int empty = 0;
        int sample_count = 0;
        for (; sample_count < NUM_SAMPLES_PER_FRAME;) {
            int active = voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                        NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE);
            /* (0.5.5) A voice that ended inside this frame still mixes the
             * samples it produced before the end: returning here dropped
             * the tail of every one-shot sound (up to 31 samples, a click
             * at the cut). */
            if (!active) {
                if (sample_count > 0) break;
                return;
            }
            int count = voice_resample(d, v, &samples[sample_count],
                                       NUM_SAMPLES_PER_FRAME - sample_count, rate);
            if (count < 0) break;
            /* An active voice that keeps producing nothing is an underrun,
             * not a reason to spin. Asking it again at once cannot change the
             * answer, and this loop holds d->lock: Burnout 3's vehicle select
             * sat here indefinitely while the title waited in voice_lock. */
            if (count == 0 && ++empty > 4) break;
            sample_count += count;
        }
        produced = sample_count;
    }

    int active = voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE);
    if (!active && (multipass || produced <= 0)) return;
    if (active && s_ss_on > 0 && voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT,
                                      NV_PAVS_VOICE_CFG_FMT_DATA_TYPE))
        ss_frame(d, v, rate, produced);                 /* completo-3 */

    /* Get volume bins */
    int bin[8];
    bin[0] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V0BIN);
    bin[1] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V1BIN);
    bin[2] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V2BIN);
    bin[3] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V3BIN);
    bin[4] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V4BIN);
    bin[5] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_VBIN, NV_PAVS_VOICE_CFG_VBIN_V5BIN);
    bin[6] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_V6BIN);
    bin[7] = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_FMT, NV_PAVS_VOICE_CFG_FMT_V7BIN);

    if (v < MCPX_HW_MAX_3D_VOICES) {
        bin[0] = d->vp.hrtf_submix[0];
        bin[1] = d->vp.hrtf_submix[1];
        bin[2] = d->vp.hrtf_submix[2];
        bin[3] = d->vp.hrtf_submix[3];
    }

    uint16_t vol[8];
    vol[0] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME0);
    vol[1] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME1);
    vol[2] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME2);
    vol[3] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME3);
    vol[4] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLC, NV_PAVS_VOICE_TAR_VOLC_VOLUME4);
    vol[5] = (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLC, NV_PAVS_VOICE_TAR_VOLC_VOLUME5);
    vol[6] = (uint16_t)(voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLC, NV_PAVS_VOICE_TAR_VOLC_VOLUME6_B11_8) << 8);
    vol[6] |= (uint16_t)(voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME6_B7_4) << 4);
    vol[6] |= (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME6_B3_0);
    vol[7] = (uint16_t)(voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLC, NV_PAVS_VOICE_TAR_VOLC_VOLUME7_B11_8) << 8);
    vol[7] |= (uint16_t)(voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLB, NV_PAVS_VOICE_TAR_VOLB_VOLUME7_B7_4) << 4);
    vol[7] |= (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_TAR_VOLA, NV_PAVS_VOICE_TAR_VOLA_VOLUME7_B3_0);

    for (int i = 0; i < 8; i++) {
        dbg->bin[i] = (uint8_t)bin[i];
        dbg->vol[i] = vol[i];
    }
    if (s_vstat_on > 0) {
        s_vstat[v].ea = ea_value;
        s_vstat[v].rate = rate;
        s_vstat[v].vol0 = vol[0]; s_vstat[v].vol1 = vol[1];
        s_vstat[v].bin0 = (uint8_t)bin[0]; s_vstat[v].bin1 = (uint8_t)bin[1];
    }

    if (voice_should_mute(v)) return;

    /* Low-pass filter */
    int fmode = voice_get_mask(d, v, NV_PAVS_VOICE_CFG_MISC,
                               NV_PAVS_VOICE_CFG_MISC_FMODE);
    bool lpf = false;
    if (v < MCPX_HW_MAX_3D_VOICES) {
        lpf = (fmode == 1);
    } else {
        lpf = stereo ? (fmode == 1) : (fmode & 1) != 0;
    }
    if (lpf) {
        for (int ch = 0; ch < 2; ch++) {
            int16_t fc = (int16_t)voice_get_mask(
                d, v, NV_PAVS_VOICE_TAR_FCA + (ch % channels) * 4,
                NV_PAVS_VOICE_TAR_FCA_FC0);
            float fc_f = clampf(powf(2, fc / 4096.0f), 0.003906f, 1.0f);
            uint16_t q = (uint16_t)voice_get_mask(
                d, v, NV_PAVS_VOICE_TAR_FCA + (ch % channels) * 4,
                NV_PAVS_VOICE_TAR_FCA_FC1);
            float q_f = clampf(q / (1.0f * 0x8000), 0.079407f, 1.0f);
            sv_filter *filter = &d->vp.filters[v].svf[ch];
            setup_svf(filter, fc_f, q_f, F_LP);
            for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
                samples[i][ch] = run_svf(filter, samples[i][ch]);
                samples[i][ch] = fminf(fmaxf(samples[i][ch], -1.0f), 1.0f);
            }
        }
    }

    /* HRTF processing for 3D voices. RECOMP_APU_HRTF=0 turns it off: it is
     * on by default (xemu's), and so far checked on one title. */
    static int hrtf_on = -1;
    if (hrtf_on < 0) {
        const char *e = getenv("RECOMP_APU_HRTF");
        hrtf_on = !(e && e[0] == '0');
    }
    if (v < MCPX_HW_MAX_3D_VOICES && g_config.audio.hrtf && hrtf_on) {
        uint16_t hrtf_handle =
            (uint16_t)voice_get_mask(d, v, NV_PAVS_VOICE_CFG_HRTF_TARGET,
                                     NV_PAVS_VOICE_CFG_HRTF_TARGET_HANDLE);
        if (hrtf_handle != HRTF_NULL_HANDLE) {
            hrtf_filter_process(&d->vp.filters[v].hrtf, samples, samples);
        }
    }

    /* Mix into bins */
    for (int b = 0; b < 8; b++) {
        float g = ea_value;
        float hr;
        if ((v < MCPX_HW_MAX_3D_VOICES) && (b < 4)) {
            hr = (float)(1 << d->vp.hrtf_headroom);
        } else {
            hr = (float)(1 << d->vp.submix_headroom[bin[b]]);
        }
        g *= attenuate(vol[b]) / hr;
        /* The volumes are target registers: the hardware moves the level
         * toward them rather than jumping. Stepping to each frame's level
         * every 32 samples turned a voice whose volume the title changes
         * every frame (an engine that follows the revs) into a buzz at the
         * frame rate. Ramp from the gain the last frame ended on. */
        MCPXAPUVoiceFilter *f = &d->vp.filters[v];
        float g0 = f->gain_valid ? f->gain_prev[b] : g;
        float step = (g - g0) / NUM_SAMPLES_PER_FRAME;
        f->gain_prev[b] = g;
        for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            mixbins[bin[b]][i] += (g0 + step * (i + 1)) * samples[i][b % channels];
        }
    }
    d->vp.filters[v].gain_valid = true;

    /* VP monitor mix */
    if (d->monitor.point == MCPX_APU_DEBUG_MON_VP) {
        float g = 0.0f;
        for (int b = 0; b < 8; b++) {
            float hr = (float)(1 << d->vp.submix_headroom[bin[b]]);
            float bg = attenuate(vol[b]) / hr;
            if (bg > g) g = bg;
        }
        g *= ea_value;
        for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            sample_buf[i][0] += g * samples[i][0];
            sample_buf[i][1] += g * samples[i][1];
        }
    }

    (void)voice_list;
}

/* ============================================================
 * VP Frame - Process all voice lists
 *
 * Simplified single-threaded version (no worker threads initially)
 * ============================================================ */

/* RECOMP_APU_TRACE: every 60 VP frames, each active voice's play offset and
 * end offset, in samples (CBO and EBO as the VP holds them). A title that
 * times video or game events off a voice's play position follows this
 * clock; set against the flip count it shows whether audio runs fast or
 * slow relative to the frames. */
static unsigned s_pos_frames;

static void vp_trace_positions(MCPXAPUState *d)
{
    if (s_vstat_on < 0)
        vp_stat_init();
    if (s_vstat_on <= 0 || ++s_pos_frames % 60)
        return;

    for (int list = 0; list < 3; list++) {
        uint32_t h = d->regs[voice_list_regs[list].top];
        for (int i = 0; h != 0xFFFF && i < MCPX_HW_MAX_VOICES; i++) {
            if (h >= MCPX_HW_MAX_VOICES)
                break;  /* a corrupt link: no voice record or lock behind it */
            uint16_t v = (uint16_t)h;
            if (voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                               NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE))
                fprintf(stderr, "[APU] voice %u pos=%u/%u\n", (unsigned)v,
                        voice_get_mask(d, v, NV_PAVS_VOICE_PAR_OFFSET,
                                       NV_PAVS_VOICE_PAR_OFFSET_CBO),
                        voice_get_mask(d, v, NV_PAVS_VOICE_PAR_NEXT,
                                       NV_PAVS_VOICE_PAR_NEXT_EBO));
            h = voice_get_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                               NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE);
        }
    }
}

/* (Claude completo) RECOMP_APU_IDLE_SCAN: the idle-voice half of a VP frame,
 * run by the frame thread while it waits out an EP period.
 *
 * The frame thread renders the eight VP frames of a 256-sample period back to
 * back and then sleeps until the next one, so a voice the title switches off
 * is found idle -- and trapped to DirectSound's service routine -- up to
 * 5.3 ms later; the hardware reaches it within one 32-sample frame (0.67 ms).
 * DirectSound waits for that at DISPATCH (sub_003ADB8F spins on the voice's
 * pending-off bit), once per voice it stops: on a level that stops a few
 * voices a frame that wait was most of the frame. This walks the lists the
 * way mcpx_apu_vp_frame does and traps the first idle voice, the same
 * SE2FE_IDLE_VOICE the frame would raise, one trap at a time. Nothing is
 * rendered and no time advances; the list registers the title can read are
 * left alone. Frame thread only, under d->lock. 1 when it trapped. */
/* (0.5.5) Which idle voice traps next, shared by the idle scan and the frame.
 * Both used to trap the first idle voice in list order. DirectSound only
 * completes a stop on the trap of a buffer's last voice (sub_003ACBDC drops
 * the others) and leaves the other voices listed, so with two idle voices of
 * one buffer the first one took every trap and the last never came:
 * sub_003ADB8F spins at DISPATCH on the pending-off bit for good. The trap
 * now goes to the idle voice nearest after the one trapped last, so every
 * idle voice gets its turn. */
static uint16_t s_idle_cursor;

static void idle_consider(uint16_t v, int *pick, unsigned *best)
{
    if (!FIX_IDLE_RR()) {           /* 0.5.2: the first idle voice listed */
        if (*pick < 0)
            *pick = v;
        return;
    }
    unsigned dist = (unsigned)(v + MCPX_HW_MAX_VOICES - s_idle_cursor)
                    % MCPX_HW_MAX_VOICES;
    if (dist < *best) {
        *best = dist;
        *pick = v;
    }
}

int mcpx_apu_vp_idle_scan_owed(void)
{
    return InterlockedCompareExchange(&s_idle_scan_due, 0, 0) != 0;
}

int mcpx_apu_vp_idle_scan(MCPXAPUState *d)
{
    if (!InterlockedExchange(&s_idle_scan_due, 0))
        return 0;
    if ((d->regs[NV_PAPU_FECTL] & NV_PAPU_FECTL_FEMETHMODE)
            == NV_PAPU_FECTL_FEMETHMODE_TRAPPED) {
        InterlockedExchange(&s_idle_scan_due, 1);   /* after the service */
        return 0;
    }
    /* (0.5.5) Nor while the front end is halted or the APU is stopped: no
     * trap there (see fe_method); look again once it runs. */
    if (FIX_TRAP_RUNNING() &&
        ((d->regs[NV_PAPU_FECTL] & NV_PAPU_FECTL_FEMETHMODE)
             != NV_PAPU_FECTL_FEMETHMODE_FREE_RUNNING ||
         (d->regs[NV_PAPU_SECTL] & NV_PAPU_SECTL_XCNTMODE)
             == NV_PAPU_SECTL_XCNTMODE_OFF)) {
        InterlockedExchange(&s_idle_scan_due, 1);
        return 0;
    }
    int pick = -1;
    unsigned best = MCPX_HW_MAX_VOICES;
    for (int list = 0; list < 3; list++) {
        uint32_t h = d->regs[voice_list_regs[list].top];
        for (int i = 0; h != 0xFFFF && i < MCPX_HW_MAX_VOICES; i++) {
            if (h >= MCPX_HW_MAX_VOICES)
                break;  /* a corrupt link: no voice record or lock behind it */
            uint16_t v = (uint16_t)h;
            uint32_t next = voice_get_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                               NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE);
            if (!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE))
                idle_consider(v, &pick, &best);
            if (next == v && FIX_SELF_LINK())
                break;  /* self-link: DirectSound's retired voice, list ends */
            h = next;
        }
    }
    if (pick < 0)
        return 0;
    {
        uint32_t fectl0 = d->regs[NV_PAPU_FECTL];
        fe_method(d, SE2FE_IDLE_VOICE, (uint16_t)pick);
        if (d->regs[NV_PAPU_FECTL] == fectl0)
            return 0;           /* FETFORCE1 off: frames handle it */
    }
    s_idle_cursor = (uint16_t)((pick + 1) % MCPX_HW_MAX_VOICES);
    /* Others may be idle too: look again once this is served. */
    InterlockedExchange(&s_idle_scan_due, 1);
    return 1;
}

void mcpx_apu_vp_frame(MCPXAPUState *d,
                        float mixbins[NUM_MIXBINS][NUM_SAMPLES_PER_FRAME])
{
    int idle_pick = -1;
    unsigned idle_best = MCPX_HW_MAX_VOICES;
    LARGE_INTEGER lock_f, lock_t0;      /* VOICE_LOCK wait budget, per frame */
    int lock_budget_spent = 0;
    lock_f.QuadPart = 0;
    lock_t0.QuadPart = 0;

    memset(d->vp.sample_buf, 0, sizeof(d->vp.sample_buf));

    for (int list = 0; list < 3; list++) {
        hwaddr top, current, next;
        top = voice_list_regs[list].top;
        current = voice_list_regs[list].current;
        next = voice_list_regs[list].next;

        d->regs[current] = d->regs[top];

        for (int i = 0; d->regs[current] != 0xFFFF; i++) {
            if (i >= MCPX_HW_MAX_VOICES) {
                DPRINTF("Voice list contains invalid entry!\n");
                break;
            }

            uint16_t v = (uint16_t)d->regs[current];
            /* 2026-12-13: the handle comes from guest memory (the previous
             * voice's link) or a list register the title writes. Past the
             * 256 voices it would index the per-voice locks and tables out
             * of bounds; end the walk as for a list that never ends. */
            if (v >= MCPX_HW_MAX_VOICES) {
                DPRINTF("Voice list contains invalid entry!\n");
                break;
            }
            d->regs[next] = voice_get_mask(d, v, NV_PAVS_VOICE_TAR_PITCH_LINK,
                               NV_PAVS_VOICE_TAR_PITCH_LINK_NEXT_VOICE_HANDLE);
            /* (0.5.5) DirectSound links a voice it retires to itself
             * (sub_003AC2EA, at 0x003AC3F8). Followed, that voice was walked 256 times
             * in one frame -- mixed 256 times if still active. A voice is in
             * a list once: a self-link ends it. */
            if (d->regs[next] == v && FIX_SELF_LINK())
                d->regs[next] = 0xFFFF;

            if (!voice_get_mask(d, v, NV_PAVS_VOICE_PAR_STATE,
                                NV_PAVS_VOICE_PAR_STATE_ACTIVE_VOICE)) {
                /* One trap at a time: once the front end is trapped, a second
                 * idle voice in the same frame would overwrite FEDECPARAM
                 * before the ISR has read the first. The rest trap on later
                 * frames, after the ISR has resumed the front end. Which one
                 * is chosen after the walk (idle_consider). */
                idle_consider(v, &idle_pick, &idle_best);
            } else {
                /* (0.5.5) A voice the title has locked is in the middle of
                 * a multi-field update (buffer base, end, pitch...): the
                 * hardware holds off until the unlock, and xemu stalls the
                 * same way. Reading it half-written played the wrong bytes.
                 * The wait is bounded: 0.25 ms for the whole frame, not per
                 * voice (a frame is 32 samples, ~0.67 ms) -- a title that
                 * never unlocks must not stop the audio clock. A voice whose
                 * wait already ran out is not waited for again until it is
                 * seen unlocked, so a lock held across frames costs the
                 * wait once, not every frame. The lock flag is checked with
                 * the voice's spin held (voice_lock needs the spin to change
                 * it), so a VOICE_LOCK cannot slip in between the check and
                 * the mix. */
                static int s_lock_wait = -1;
                static uint8_t s_lock_stuck[MCPX_HW_MAX_VOICES];
                uint8_t stuck_dummy = 0;
                uint8_t *stuck = v < MCPX_HW_MAX_VOICES ? &s_lock_stuck[v] : &stuck_dummy;
                if (s_lock_wait < 0)
                    s_lock_wait = xbox_RecompFix("APU_VOICE_LOCK_WAIT");
                for (;;) {
                    voice_spin_lock(d, v);
                    if (!s_lock_wait || !is_voice_locked(d, v)) {
                        *stuck = 0;
                        break;
                    }
                    if (lock_budget_spent || *stuck)
                        break;
                    voice_spin_unlock(d, v);
                    if (!lock_t0.QuadPart) {
                        QueryPerformanceFrequency(&lock_f);
                        QueryPerformanceCounter(&lock_t0);
                    }
                    SwitchToThread();
                    LARGE_INTEGER t;
                    QueryPerformanceCounter(&t);
                    if ((t.QuadPart - lock_t0.QuadPart) * 4000
                            >= lock_f.QuadPart) {
                        lock_budget_spent = 1;
                        *stuck = 1;
                        InterlockedIncrement(&s_lock_wait_expired);
                    }
                }
                voice_process(d, mixbins, d->vp.sample_buf, v, list);
                voice_spin_unlock(d, v);
            }
            d->regs[current] = d->regs[next];
        }
    }

    if (idle_pick >= 0 &&
        (d->regs[NV_PAPU_FECTL] & NV_PAPU_FECTL_FEMETHMODE)
            != NV_PAPU_FECTL_FEMETHMODE_TRAPPED) {
        uint32_t fectl0 = d->regs[NV_PAPU_FECTL];
        fe_method(d, SE2FE_IDLE_VOICE, (uint16_t)idle_pick);
        if (d->regs[NV_PAPU_FECTL] != fectl0)
            s_idle_cursor = (uint16_t)((idle_pick + 1) % MCPX_HW_MAX_VOICES);
    }

    vp_trace_positions(d);
    vp_stat_report();
    {
        /* Once a second at most, and only when it moved: a wait that ran
         * out cost real time on the frame thread. */
        static unsigned s_lw_frames;
        static LONG s_lw_said;
        if (++s_lw_frames % 1500 == 0 && s_lock_wait_expired != s_lw_said) {
            s_lw_said = s_lock_wait_expired;
            fprintf(stderr, "[APU] VOICE_LOCK wait ran out x%ld"
                    " (RECOMP_FIX_APU_VOICE_LOCK_WAIT)\n", (long)s_lw_said);
            fflush(stderr);
        }
    }
    if (s_ss_on < 0)
        ss_on();
    ss_tick(d);                                         /* completo-3 */
    if (s_ring_on > 0 && ++s_ring_frames % 1500 == 0)
        vp_ring_report(++s_ring_secs);

    /* VP monitor output */
    if (d->monitor.point == MCPX_APU_DEBUG_MON_VP) {
        int16_t isamp[NUM_SAMPLES_PER_FRAME * 2];
        src_float_to_short_array((float *)d->vp.sample_buf, isamp,
                                 NUM_SAMPLES_PER_FRAME * 2);
        int off = (d->ep_frame_div % 8) * NUM_SAMPLES_PER_FRAME;
        for (int i = 0; i < NUM_SAMPLES_PER_FRAME; i++) {
            d->monitor.frame_buf[off + i][0] += isamp[2 * i];
            d->monitor.frame_buf[off + i][1] += isamp[2 * i + 1];
        }
        memset(d->vp.sample_buf, 0, sizeof(d->vp.sample_buf));
        memset(mixbins, 0, sizeof(float) * NUM_MIXBINS * NUM_SAMPLES_PER_FRAME);
    }
}

/* ============================================================
 * VP Init / Finalize / Reset
 * ============================================================ */

void mcpx_apu_vp_init(MCPXAPUState *d)
{
    /* Single-threaded - no worker dispatch needed */
    (void)d;
}

/* Shutdown, after the frame thread has stopped: close the voice dumps, free
 * the ring monitors and clear the statistics, so a new instance reads the
 * switches again and starts from nothing. */
void mcpx_apu_vp_finalize(MCPXAPUState *d)
{
    (void)d;
    if (s_vdump)
        fclose(s_vdump);
    s_vdump = NULL;
    for (unsigned v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        if (s_vdump_all[v])
            fclose(s_vdump_all[v]);
        s_vdump_all[v] = NULL;
        free(s_ring[v]);
        s_ring[v] = NULL;
    }
    memset(s_vdump_failed, 0, sizeof(s_vdump_failed));
    ss_finalize();                                      /* completo-3 */
    memset(s_vstat, 0, sizeof(s_vstat));
    s_vstat_on = -1;
    s_vdump_voice = -1;
    s_vstat_frames = s_vstat_secs = s_pos_frames = 0;
    s_ring_on = -1;
    s_ring_logged = 0;
    s_ring_frames = s_ring_secs = 0;
}

void mcpx_apu_vp_reset(MCPXAPUState *d)
{
    d->vp.ssl_base_page = 0;
    d->vp.hrtf_headroom = 0;
    memset(d->vp.ssl, 0, sizeof(d->vp.ssl));
    for (int v = 0; v < MCPX_HW_MAX_VOICES; v++) {      /* completo-3 */
        s_ss[v].loaded[0] = s_ss[v].loaded[1] = 0;
        s_ss[v].done_us[0] = s_ss[v].done_us[1] = 0;
        InterlockedExchange(&s_ss_notified[v], 0);
    }
    memset(d->vp.hrtf_submix, 0, sizeof(d->vp.hrtf_submix));
    memset(d->vp.submix_headroom, 0, sizeof(d->vp.submix_headroom));
    memset((void *)d->vp.voice_locked, 0, sizeof(d->vp.voice_locked));
    s_idle_cursor = 0;
    for (int v = 0; v < MCPX_HW_MAX_VOICES; v++) {
        hrtf_filter_init(&d->vp.filters[v].hrtf);
    }
}
