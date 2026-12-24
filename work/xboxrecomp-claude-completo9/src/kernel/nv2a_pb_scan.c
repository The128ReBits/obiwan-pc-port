/*
 * Read-only survey of the pushbuffer a title submits.
 *
 * The title builds NV2A commands in guest RAM and advances DMA_PUT; nothing
 * here executes them, so the framebuffer stays black however far the game
 * gets. Before any of that can be made to draw, the question is what it
 * actually asks for -- which methods, on which object classes, how many of
 * them -- because that is the difference between "the existing PGRAPH
 * translator nearly covers this" and "this needs a real one".
 *
 * Purely a reader: it walks the buffer and counts, and never writes to guest
 * memory or to the GPU state. Enabled with RECOMP_PB_SCAN.
 *
 * Pushbuffer encoding (NV20/NV2A), one dword per command header:
 *   (w & 0xE0030003) == 0x00000000  increasing methods
 *   (w & 0xE0030003) == 0x40000000  non-increasing (same method, count params)
 *   (w & 0x00000003) == 0x00000001  jump
 *   (w & 0x00000003) == 0x00000002  call
 *   (w & 0xFFFF0003) == 0x00020000  return
 * For a method header: count = (w >> 18) & 0x7FF, subchannel = (w >> 13) & 7,
 * method = w & 0x1FFC.
 */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>   /* ptrdiff_t */
#include <stdlib.h>
#include <string.h>

extern ptrdiff_t xbox_GetMemoryOffset(void);

#define PB_MAX_METHODS 4096

static struct { uint32_t method, subch, count; } s_seen[PB_MAX_METHODS];
static int s_seen_count;

/* Parse health. An inventory is only worth reading if the walk stayed in step
 * with the command stream: a decoder that desynchronises produces plausible
 * looking method numbers out of parameter data, and the counts then describe
 * nothing. Unrecognised words are the tell. */
static uint32_t s_tot_words, s_tot_unknown, s_tot_jumps, s_tot_segments;
static uint32_t s_tot_calls;

/* Executing is opt-in separately from surveying: a survey is read-only, while
 * the executor writes to guest memory. */
extern void nv2a_pb_exec_method(uint32_t subch, uint32_t method, uint32_t param);
extern void nv2a_pb_exec_report(void);
extern int nv2a_pb_exec_stream(uint32_t method, const uint32_t *words, uint32_t count, int noninc);
#if defined(_WIN32)
extern uint8_t tt_same_ok[0x800];
extern uint32_t tt_mlast[0x800];
#endif
extern void nv2a_pb_exec_walk_begin(void);
static int s_exec_enabled = -1;
static int s_scan_enabled = -1;
extern int xbox_RecompFix(const char *name);
static int s_fix_pb_inventory = -1; /* (Claude completo-9) Diagnostic inventory only. */

/* Acknowledge a CPU cache flush while decoding long submissions.
 * This does not advance GET or release the guest's fences. */
extern void xbox_Nv2aAckBusyBits(void);
static uint32_t s_ack_tick;

static void pb_ack_tick(void)
{
    if ((++s_ack_tick & 0xFFu) == 0)
        xbox_Nv2aAckBusyBits();
}

/* Either switch, read once. The answer "not set" has to be cached as well as
 * "set": this runs on every pass of the NV2A poll loop, and on the default
 * path -- neither switch set -- a cache that only remembered "set" called
 * getenv on every pass, which walks the whole environment. */
static int pb_walk_enabled(void)
{
    if (s_exec_enabled < 0)
        s_exec_enabled = getenv("RECOMP_PB_EXEC") != NULL;
    if (s_scan_enabled < 0)
        s_scan_enabled = getenv("RECOMP_PB_SCAN") != NULL;
    if (s_fix_pb_inventory < 0) s_fix_pb_inventory = xbox_RecompFix("PB_INVENTORY_GATE");
    return s_exec_enabled || s_scan_enabled;
}

/* Slot + 1 of each (subchannel, method) in s_seen. note() runs for every
 * pushbuffer word, so a linear search here was the executor's largest cost
 * (about 40% of its thread in X-Men Legends' levels). */
static uint16_t s_seen_slot[8][0x2000 / 4];

static void note(uint32_t subch, uint32_t method)
{
    uint16_t *slot = &s_seen_slot[subch & 7][(method & 0x1FFC) / 4];

    if (*slot) {
        s_seen[*slot - 1].count++;
        return;
    }
    if (s_seen_count >= PB_MAX_METHODS) {
        /* Silently dropping past the cap is how a truncated inventory reads as
         * "the title never does that" -- exactly the wrong conclusion when the
         * inventory is being used to decide what to implement. */
        static int warned;
        if (!warned) {
            warned = 1;
            fprintf(stderr, "[PB] method table full at %d -- inventory is"
                            " truncated\n", PB_MAX_METHODS);
        }
    }
    if (s_seen_count < PB_MAX_METHODS) {
        s_seen[s_seen_count].method = method;
        s_seen[s_seen_count].subch  = subch;
        s_seen[s_seen_count].count  = 1;
        s_seen_count++;
        *slot = (uint16_t)s_seen_count;
    }
}

/* NV097 (Kelvin 3D class) methods worth naming. The point of the survey is to
 * decide what a translator has to implement, and a bare method number does not
 * answer that -- "0x1818 x412" only means something once it reads
 * INLINE_ARRAY. Unnamed ones still get counted. */
static const struct { uint32_t m; const char *name; } NV097_NAMES[] = {
    { 0x0000, "SET_OBJECT" },
    { 0x0100, "NO_OPERATION" },
    { 0x0104, "SET_WARNING_ENABLE" },
    { 0x0130, "SET_FLIP_READ" },
    { 0x0200, "SET_SURFACE_CLIP_HORIZONTAL" },
    { 0x0204, "SET_SURFACE_CLIP_VERTICAL" },
    { 0x0208, "SET_SURFACE_FORMAT" },
    { 0x020C, "SET_SURFACE_PITCH" },
    { 0x0210, "SET_SURFACE_COLOR_OFFSET" },
    { 0x0214, "SET_SURFACE_ZETA_OFFSET" },
    { 0x0300, "SET_ALPHA_TEST_ENABLE" },
    { 0x0304, "SET_BLEND_ENABLE" },
    { 0x030C, "SET_DEPTH_TEST_ENABLE" },
    { 0x0310, "SET_DITHER_ENABLE" },
    { 0x0314, "SET_LIGHTING_ENABLE" },
    { 0x033C, "SET_CULL_FACE_ENABLE" },
    { 0x0340, "SET_DEPTH_MASK" },
    { 0x0350, "SET_CLEAR_DEPTH_VALUE" },
    { 0x1D8C, "SET_CLEAR_DEPTH" },
    { 0x1D90, "SET_COLOR_CLEAR_VALUE" },
    { 0x1D94, "CLEAR_SURFACE" },
    { 0x1D6C, "SET_ZSTENCIL_CLEAR" },
    { 0x0B80, "SET_TRANSFORM_PROGRAM" },
    { 0x0B00, "SET_TRANSFORM_CONSTANT" },
    { 0x1720, "SET_VERTEX_DATA_ARRAY_OFFSET" },
    { 0x1760, "SET_VERTEX_DATA_ARRAY_FORMAT" },
    { 0x17FC, "SET_BEGIN_END" },
    { 0x1800, "ARRAY_ELEMENT16" },
    { 0x1808, "ARRAY_ELEMENT32" },
    { 0x1810, "DRAW_ARRAYS" },
    { 0x1818, "INLINE_ARRAY" },
    { 0x1B00, "SET_TEXTURE_OFFSET" },
    { 0x1B04, "SET_TEXTURE_FORMAT" },
    { 0x1B08, "SET_TEXTURE_ADDRESS" },
    { 0x1B0C, "SET_TEXTURE_CONTROL0" },
    { 0x1B14, "SET_TEXTURE_IMAGE_RECT" },
    { 0x0FD8, "SET_COMBINER_*" },
    { 0x0000, NULL },
};

static const char *nv097_name(uint32_t m)
{
    int i;
    for (i = 0; NV097_NAMES[i].name; i++)
        if (NV097_NAMES[i].m == m)
            return NV097_NAMES[i].name;
    return "";
}

void nv2a_pb_scan_report(void)
{
    int i;

    if (s_exec_enabled > 0) {
        nv2a_pb_exec_report();
        fprintf(stderr, "[PB] %u pushbuffer calls followed\n", s_tot_calls);
    }
    if (!s_seen_count || !getenv("RECOMP_PB_SCAN"))
        return;
    fprintf(stderr, "[PB] %u segments, %u words, %u jumps, %u calls,"
                    " %u unrecognised -- %d distinct (subchannel, method)"
                    " pairs\n",
            s_tot_segments, s_tot_words, s_tot_jumps, s_tot_calls,
            s_tot_unknown, s_seen_count);
    for (i = 0; i < s_seen_count; i++)
        fprintf(stderr, "  [PB]   subch %u  method 0x%04X  x%-6u %s\n",
                s_seen[i].subch, s_seen[i].method, s_seen[i].count,
                nv097_name(s_seen[i].method));
    fflush(stderr);
}

/* Walk the pushbuffer the way the GPU's DMA engine does, from our own read
 * position up to the title's DMA_PUT.
 *
 * This used to scan only the bytes between the previous PUT and this one,
 * stop at the first jump, skip subroutine calls, and skip the whole segment
 * whenever PUT wrapped back to the start of the ring. Each of those drops
 * commands: XDK D3D sends state and vertex-program uploads through CALLs into
 * pre-built pushbuffers, and every wrap lost a segment. What survived drew
 * with stale state -- untransformed meshes run through the pre-transformed
 * pass-through program, garbled text.
 *
 * So: keep a GET of our own (physical, like the register), follow JUMP and
 * CALL/RETURN (NV2A has one level of subroutine), and stop when GET reaches
 * PUT. Addresses are physical; the contiguous window at XBOX_CONTIG_BASE is
 * the physical view.
 *
 * ponytail: if the walk desynchronises (a run of words that decode as
 * nothing), GET snaps to PUT rather than wandering through guest RAM. */
#define PB_PHYS_MASK 0x0FFFFFFCu
#define PB_RAM_BYTES (64u * 1024u * 1024u)   /* XBOX_CONTIG_SIZE */

/* A jump or call outside RAM means the walk is reading data as commands. */
/* The last command headers decoded, so a desync can be traced back to the
 * command that caused it. */
#define PB_HIST 8
static struct { uint32_t at, w; } s_hist[PB_HIST];
static unsigned s_hist_n;
/* The last jumps/calls/returns taken, and resyncs (w = 0xFFFFFFFF). */
static struct { uint32_t at, w, to; } s_flow[PB_HIST];
static unsigned s_flow_n;
static void pb_flow(uint32_t at, uint32_t w, uint32_t to)
{
    s_flow[s_flow_n % PB_HIST].at = at;
    s_flow[s_flow_n % PB_HIST].w = w;
    s_flow[s_flow_n % PB_HIST].to = to;
    s_flow_n++;
}

static int pb_bad_target(uint32_t w, uint32_t at, uint32_t target, uint32_t put)
{
    static unsigned total;
    unsigned k;
    if (target < PB_RAM_BYTES)
        return 0;
    if (++total <= 16 || total % 100 == 0) {
        fprintf(stderr, "  [PB] bad target #%u 0x%08X from word 0x%08X at 0x%08X"
                        " (PUT 0x%08X); resync\n", total, target, w, at, put);
        if (total <= 4)
            for (k = 0; k < PB_HIST && k < s_hist_n; k++) {
                unsigned i = (s_hist_n - 1 - k) % PB_HIST;
                fprintf(stderr, "  [PB]   earlier header 0x%08X at 0x%08X\n",
                        s_hist[i].w, s_hist[i].at);
            }
        if (total <= 4)
            for (k = 0; k < PB_HIST && k < s_flow_n; k++) {
                unsigned i = (s_flow_n - 1 - k) % PB_HIST;
                fprintf(stderr, "  [PB]   earlier flow 0x%08X at 0x%08X -> 0x%08X\n",
                        s_flow[i].w, s_flow[i].at, s_flow[i].to);
            }
    }
    return 1;
}
static uint32_t s_get = 0xFFFFFFFFu, s_ret;
static int      s_in_call;

/* A method whose parameters the walk has not all reached: the header said
 * `count` words and PUT came first. The DMA engine stalls at PUT and carries
 * on with the same method when PUT moves; reading the next word as a new
 * header instead would decode vertex data as commands. (D3D streams large
 * inline arrays across several kicks, so this is routine, not a desync.) */
static uint32_t s_pend_left, s_pend_i, s_pend_method, s_pend_subch;
static int      s_pend_noninc;

/* DMA_GET is the GPU's fetch pointer: nothing at or past it has been read, and
 * XDK D3D relies on exactly that. Its fence wait reads GET and, when the fence
 * is far enough on, patches a "wake me" software method into the pushbuffer at
 * the fence and sleeps on an event. If GET lagged the executor -- it used to
 * move only when the walk reached PUT -- D3D patched commands the executor had
 * already passed and slept for good. So under RECOMP_PB_EXEC the walk publishes
 * its position before every command (s_pub is the last value it wrote); a GET
 * that is not what it last wrote means the title moved it, and the walk
 * follows. */
extern volatile uint32_t *xbox_Nv2aRegPtr(uint32_t offset);
#define NV2A_USER_DMA_GET 0x800044u
static uint32_t s_pub = 0xFFFFFFFFu;

/* The title moved GET itself: XDK D3D resets the ring by writing DMA_PUT and
 * DMA_GET together (CDevice::KickOff's restart path). Walking on from the old
 * position would read whatever lies between as commands. */
void nv2a_pb_resync(uint32_t get_phys)
{
    if (!pb_walk_enabled())
        return;
    pb_flow(s_get, 0xFFFFFFFFu, get_phys & PB_PHYS_MASK);
    s_get = get_phys & PB_PHYS_MASK;
    s_in_call = 0;
    s_pend_left = 0;
    s_pub = s_get;
}

/* Feed the parameters of the method in progress to the survey and the
 * executor, up to PUT. */
static void pb_consume(const uint8_t *mem, uint32_t put, uint32_t *words)
{
    while (s_pend_left && s_get < PB_RAM_BYTES && s_get != put) {
        uint32_t m = s_pend_noninc ? s_pend_method : s_pend_method + s_pend_i * 4;
        uint32_t param = *(const uint32_t *)(mem + (0x80000000u | s_get));

        if (!s_fix_pb_inventory || s_scan_enabled > 0) note(s_pend_subch, m);
        /* Same walk, two consumers: the survey counts, the executor
         * acts. Keeping them on one decode means they can never
         * disagree about what the stream said. */
        if (s_exec_enabled) {
            pb_ack_tick();
            nv2a_pb_exec_method(s_pend_subch, m, param);
        }
        s_get = (s_get + 4) & PB_PHYS_MASK;
        s_pend_i++;
        s_pend_left--;
        (*words)++;
    }
}

void nv2a_pb_scan(uint32_t put_phys)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t put = put_phys & PB_PHYS_MASK;
    volatile uint32_t *get_reg = NULL;
    uint32_t words = 0, jumps = 0, unknown = 0;

    if (!pb_walk_enabled())
        return;
    if (s_get == 0xFFFFFFFFu) {               /* never resynced: start at PUT */
        s_get = put, s_pend_left = 0;
        return;
    }
    if (s_exec_enabled) {
        get_reg = xbox_Nv2aRegPtr(NV2A_USER_DMA_GET);
        if (s_get != put)
            nv2a_pb_exec_walk_begin();
    }

    pb_consume(mem, put, &words);             /* the method PUT stalled inside */

    while (s_get != put) {
        uint32_t at, target;
        uint32_t w;

        if (get_reg) {
            uint32_t g = *get_reg;

            if (g != s_pub) {                 /* the title moved GET mid-walk */
                pb_flow(s_get, 0xFFFFFFFFu, g & PB_PHYS_MASK);
                s_get = g & PB_PHYS_MASK;
                s_in_call = 0;
                s_pend_left = 0;
                s_pub = s_get;
                continue;
            }
            *get_reg = s_get;
            s_pub = s_get;
        }
        at = s_get;

        /* Keep answering kickoffs while executing; see xbox_Nv2aAckBusyBits. */
        if (s_exec_enabled)
            pb_ack_tick();

        if (s_get >= PB_RAM_BYTES) {
            s_get = put, s_pend_left = 0;
            break;
        }
        w = *(const uint32_t *)(mem + (0x80000000u | s_get));
        s_hist[s_hist_n % PB_HIST].at = at;
        s_hist[s_hist_n % PB_HIST].w = w;
        s_hist_n++;

        if (++words > 0x400000u || unknown > 64) {
            s_get = put, s_pend_left = 0;                      /* lost sync, or runaway */
            break;
        }
        s_get = (s_get + 4) & PB_PHYS_MASK;

        if ((w & 0xE0000003u) == 0x20000000u) {         /* old-style jump */
            target = w & 0x1FFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            pb_flow(at, w, target);
            s_get = target;
            jumps++;
            continue;
        }
        if ((w & 3u) == 1u) {                            /* jump */
            target = w & 0xFFFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            pb_flow(at, w, target);
            s_get = target;
            jumps++;
            continue;
        }
        if ((w & 3u) == 2u) {                            /* call */
            target = w & 0xFFFFFFFCu;
            if (pb_bad_target(w, at, target, put)) { s_get = put, s_pend_left = 0; break; }
            if (s_in_call) {
                /* One level only: the hardware raises a CALL error and stops
                 * the pusher. Taking it would overwrite the return address
                 * and send the first RETURN to the wrong place. */
                s_in_call = 0;
                s_get = put, s_pend_left = 0;
                break;
            }
            s_ret = s_get;
            s_in_call = 1;
            s_tot_calls++;
            pb_flow(at, w, target);
            s_get = target;
            continue;
        }
        if ((w & 0xFFFF0003u) == 0x00020000u) {          /* return */
            if (s_in_call) {
                pb_flow(at, w, s_ret);
                s_get = s_ret;
                s_in_call = 0;
            }
            continue;
        }
        if ((w & 0x00030003u) == 0u) {
            uint32_t count  = (w >> 18) & 0x7FFu;
            uint32_t subch  = (w >> 13) & 7u;
            uint32_t method =  w & 0x1FFCu;
            int noninc = (w & 0xE0000000u) == 0x40000000u;

            /* PUT bounds the parameters too. A count that runs past it must
             * not carry s_get beyond PUT (the outer loop would then replay a
             * lap of stale ring contents), nor be forgotten (the leftover
             * parameters would be read as headers): the method stays pending
             * and the next walk finishes it. */
            s_pend_left = count;
            s_pend_i = 0;
            s_pend_method = method;
            s_pend_subch = subch;
            s_pend_noninc = noninc;
            pb_consume(mem, put, &words);
            unknown = 0;
            continue;
        }
        unknown++;
    }

    if (get_reg) {                            /* what the poll thread writes too */
        *get_reg = s_get;
        s_pub = s_get;
    }
    s_tot_words += words;
    s_tot_unknown += unknown;
    s_tot_jumps += jumps;
    s_tot_segments++;
}

/* RECOMP_PB_WALK=dma selects the DMA-engine walk above. The default is the
 * segment scan below, which is what the executor did before the walk existed.
 *
 * The walk is the more faithful of the two: it follows JUMPs and ring wraps,
 * keeps its own GET, publishes it before every command, and answers kickoffs
 * mid-walk. That fidelity changes what XDK D3D does. Told exactly how far the
 * GPU has got, D3D's fence code takes its "GPU far behind" path: it patches a
 * software method (NO_OPERATION with a value) into the pushbuffer and sleeps
 * on an event that the GPU's interrupt for that method signals. A runtime that
 * does not deliver that interrupt leaves the title asleep for good -- a title
 * that ran under the segment scan froze on the first screen whose pushbuffer
 * made the walk long enough. So the walk is opt-in, for projects that deliver
 * the GPU's software-method interrupt. */
int nv2a_pb_dma_walk(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_PB_WALK");
        on = e && !strcmp(e, "dma");
    }
    return on;
}

/* The segment scan: walk commands from va to end_va. Returns the words
 * consumed.
 *
 * A CALL runs a subroutine -- a pushbuffer somewhere else in memory -- up to
 * its RETURN, then carries on after the CALL. RenderWare on the Xbox compiles
 * static geometry into pushbuffers and draws it with a CALL, so skipping CALLs
 * loses whole meshes. The NV2A has one level of subroutine, so a CALL inside a
 * call is not followed. A JUMP outside a call ends the segment: the ring's
 * wrap is handled by the caller, which scans the two pieces separately.
 * Addresses are physical, like PUT's, and reach guest memory through the
 * contiguous window. */
/* Whether the walk is inside a pushbuffer CALL, for the executor: a flip
 * hold is only armed at the top level (nv2a_pb_exec.c). */
static int s_in_call;
int nv2a_pb_scan_in_call(void) { return s_in_call; }

/* (Claude completo-6, RECOMP_FIX_PB_BOUNDS) A CALL or a JUMP inside a call
 * goes wherever its word says, and nothing checked that this was guest RAM.
 * v7's F12 capture held the render thread for 1.3 s per frame; by the time
 * the walk reached a CALL, the title had reused the subroutine's memory, a
 * stale word read as a JUMP to 0x0A6A6B4C (166 MB, past the 64 MB of RAM) and
 * the walk faulted there (host exception in pb_walk_segment, the game closed).
 * Now a target outside RAM ends that subroutine, and the subroutine's end is
 * clamped to the end of RAM. RECOMP_FIX_PB_BOUNDS=0: as before. */
extern size_t g_xbox_total_ram;                 /* xbox_memory_layout.c */
extern int xbox_RecompFix(const char *name);    /* kernel_bridge.c */
/* (Claude completo-9, 2026-11-29) Where a PB_BOUNDS word came from, for its
 * log line: the segment being walked, the word's place, the last method header
 * before it. A measure only; two stores per method header. */
static uint32_t s_dbg_seg_a, s_dbg_seg_b, s_dbg_at, s_dbg_hdr_va, s_dbg_hdr_w;
/* (Claude completo-9, 2026-11-29) RECOMP_PB_SNAP=1, a measure: the segment as it
 * was when its walk began, and how many words the walk read that the title had
 * rewritten by then (s_snap_stale: commands lost to the race PB_GET_LIVE fixes). */
static uint8_t *s_snap;
static int s_snap_on = -1;
static unsigned s_snap_stale;

/* (Claude completo-9, 2026-11-29, RECOMP_FIX_PB_GET_LIVE) DMA_GET during a
 * segment walk. Only the ack thread wrote it, after the walk, so for the whole
 * walk (close to a second per segment in busy levels: [PORTPERF] walk_ms ~1000
 * per 1000 ms) it said the GPU was still at the segment's start -- while the
 * semaphore releases the walk executes said it was far past it. Obi-Wan's D3D
 * MakeSpace (sub_003706A0) trusts both: it waits on the fences to go on past
 * GET, writes to the end of the ring, jumps back to its start, and there finds
 * GET -- still the old segment start, now ahead of it -- with "room" up to it
 * (put < GET, GET > put + need, 0x370773), so it writes over the part of the
 * segment the walk had not read yet. RECOMP_PB_SNAP measured it: in SA_03 and
 * SA_08 segments were rewritten while walked, and the PB_BOUNDS CALL/JUMPs past
 * RAM were index data written over method words that were valid when the walk
 * began (00A500A3 -> 0CEE0FB6). The GPU's GET moves as it fetches; now the walk
 * publishes the address of the next top-level word before reading it, so GET
 * and the semaphore tell D3D the same story. Inside a CALL GET stays at the
 * CALL, behind the walk, which is safe. RECOMP_FIX_PB_GET_LIVE=0: as before.
 * Measured (t30/t31, SA_03 + SA_08): PB_BOUNDS 0 (t25..t29: 1..5 per level);
 * the only words still rewritten ahead of the walk are D3D's own fence patches
 * (BlockOnTime turns 00041D90 into the NOP 00040100), which is by design. */
static volatile uint32_t *s_live_get;
static int pb_target_ok(uint32_t target, uint32_t *va, uint32_t *end_va)
{
    static int fix = -1, told;
    uint32_t phys = target & 0x0FFFFFFFu, ram = (uint32_t)g_xbox_total_ram;
    if (fix < 0) fix = xbox_RecompFix("PB_BOUNDS");
    if (fix && ram && phys + 4u > ram) {
        if (told++ < 5) {
            const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
            uint32_t a = s_dbg_at;
            fprintf(stderr, "[FIX] PB_BOUNDS: pushbuffer CALL/JUMP to %08X is past guest RAM (%u MB): subroutine ended\n",
                    target, ram >> 20);
            fprintf(stderr, "  [PBDBG] word at %08X (%s), segment %08X..%08X, last header %08X at %08X (count %u, method %04X), words %08X %08X [%08X] %08X\n",
                    a & 0x0FFFFFFFu, s_in_call ? "in a CALL" : "top level",
                    s_dbg_seg_a & 0x0FFFFFFFu, s_dbg_seg_b & 0x0FFFFFFFu,
                    s_dbg_hdr_w, s_dbg_hdr_va & 0x0FFFFFFFu,
                    (s_dbg_hdr_w >> 18) & 0x7FFu, s_dbg_hdr_w & 0x1FFCu,
                    *(const uint32_t *)(mem + a - 8), *(const uint32_t *)(mem + a - 4),
                    *(const uint32_t *)(mem + a), *(const uint32_t *)(mem + a + 4));
            if (!s_in_call && s_snap && a >= s_dbg_seg_a && a + 4u <= s_dbg_seg_b)
                fprintf(stderr, "  [PBSNAP] that word when the walk began: %08X (now %08X)\n",
                        *(const uint32_t *)(s_snap + (a - s_dbg_seg_a)), *(const uint32_t *)(mem + a));
            if (!s_in_call) {
                extern void xbox_pb_hist_dump(void);   /* xbox_memory_layout.c */
                xbox_pb_hist_dump();
            }
        }
        return 0;
    }
    *va = 0x80000000u | phys;
    *end_va = *va + 0x400000u;
    if (fix && ram && phys + 0x400000u > ram) *end_va = 0x80000000u | ram;
    return 1;
}

/* (Claude completo-9, 2026-11-29, RECOMP_FIX_PB_SEG_PEND) The segment scan
 * walks last PUT .. PUT and forgot a method whose parameters ran past PUT: the
 * next segment then began on those parameters and decoded them as headers --
 * vertex floats and 16-bit index pairs read as methods and as CALL/JUMPs (the
 * sweep's "[FIX] PB_BOUNDS: pushbuffer CALL/JUMP to 0A460A48" / "3E82D174"
 * lines, and FOG_MODE/FOG_GEN_MODE holding index pairs such as 0x032E032E in
 * SA_07, SA_08, L05_7...). The DMA walk above already keeps such a method
 * pending (s_pend_*), as the DMA engine does: it stalls at PUT and goes on with
 * the same method when PUT moves. The segment scan now does the same: the
 * rest of the method is finished at the start of the next segment when that
 * segment starts where this one stopped; otherwise it is dropped, as before.
 * RECOMP_FIX_PB_SEG_PEND=0: as before (the leftover read as headers). */
static int s_fix_seg_pend = -1;
static struct { uint32_t va, left, i, method, subch; int noninc; } s_seg_pend;
static unsigned s_seg_pend_kept, s_seg_pend_dropped;

static void pb_seg_pend_keep(uint32_t va, uint32_t left, uint32_t i,
                             uint32_t method, uint32_t subch, int noninc)
{
    if (s_fix_seg_pend < 0) s_fix_seg_pend = xbox_RecompFix("PB_SEG_PEND");
    if (!s_fix_seg_pend) return;
    s_seg_pend.va = va; s_seg_pend.left = left; s_seg_pend.i = i;
    s_seg_pend.method = method; s_seg_pend.subch = subch; s_seg_pend.noninc = noninc;
    if (s_seg_pend_kept++ < 5)
        fprintf(stderr, "[FIX] PB_SEG_PEND: method %u:%04X split at PUT %08X: %u of %u words carried to the next segment\n",
                subch, method, va & 0x0FFFFFFFu, left, left + i);
}

/* Bytes at va that are the pending method's parameters (0 if none pend there):
 * xbox_memory_layout.c's ring-wrap search must not read them as headers. */
uint32_t nv2a_pb_seg_pend_bytes(uint32_t va)
{
    return s_seg_pend.left && s_seg_pend.va == va ? s_seg_pend.left * 4u : 0u;
}

/* (Claude, 0.5.1 perf) The register runs nv2a_pb_exec_stream also takes in
 * one piece (gpu_tt's tt_pb_exec_regs, RECOMP_FIX_PB_BULK_REGS): vertex-program
 * words, FF matrices/factors, combiner words, vertex-array offsets/formats.
 * The executor refuses what it does not take, and those words then go one at
 * a time below as before. */
static int pb_bulk_regs(uint32_t method, uint32_t count, int noninc)
{
    uint32_t end = noninc ? method + 4u : method + count * 4u;
    return (method >= 0x0400u && end <= 0x0800u) || (method >= 0x0A00u && end <= 0x0B80u) ||
           (method >= 0x0260u && end <= 0x0280u) || (method >= 0x1E40u && end <= 0x1E60u) ||
           (method >= 0x1720u && end <= 0x17A0u);
}

/* Consume only the part published at DMA_PUT. A partial packet continues
 * at the next PUT, and top-level GET remains at the previous packet until
 * all of these words have been read. */
static void pb_segment_params_body(const uint32_t *data, uint32_t count,
                                   uint32_t subch, uint32_t method, int noninc)
{
    static int bulk = -1;
    static int direct = -1;
    int inventory = !s_fix_pb_inventory || s_scan_enabled > 0;
    if (bulk < 0) bulk = xbox_RecompFix("PB_LIVE_BULK");
    if (direct < 0) direct = xbox_RecompFix("PB_DIRECT_PARAMS");
    if (bulk && !inventory && !s_snap_on && s_exec_enabled && !subch &&
        ((count >= 4 &&
          ((method >= 0x0B80u && method < 0x0C00u &&
            (noninc || count <= (0x0C00u - method) / 4)) ||
           (noninc && (method == 0x1800u || method == 0x1808u || method == 0x1818u)))) ||
         (count >= 2 && pb_bulk_regs(method, count, noninc)))) {
        while (count) {
            uint32_t before_ack = 255u - (s_ack_tick & 255u);
            uint32_t chunk = before_ack < count ? before_ack : count;
            if (!chunk) {
                /* Match the scalar order at the boundary: acknowledge
                 * before consuming the next parameter. */
                pb_ack_tick();
                nv2a_pb_exec_method(subch, method, *data);
                data++;
                count--;
                if (!noninc) method += 4;
                continue;
            }
            if (!nv2a_pb_exec_stream(method, data, chunk, noninc)) break;
            s_ack_tick += chunk;
            data += chunk;
            count -= chunk;
            if (!noninc) method += chunk * 4;
        }
    }
    if (direct && !inventory) {
        /* Dispatch only. Keep the ack and live read in the same order as the
         * inventory path; GET still advances at the next packet boundary. */
        uint32_t step = noninc ? 0u : 4u;
        if (s_exec_enabled) {
            for (uint32_t i = 0; i < count; ++i, method += step) {
                pb_ack_tick();
#if defined(_WIN32)
                /* RECOMP_FIX_PB_SAME_VALUE (gpu_tt/kernel/nv2a_pb_exec.c) */
                if (!subch && tt_same_ok[(method >> 2) & 0x7FFu] &&
                    tt_mlast[(method >> 2) & 0x7FFu] == data[i]) continue;
#endif
                nv2a_pb_exec_method(subch, method, data[i]);
            }
        }
        return;
    }
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t m = noninc ? method : method + i * 4;
        if (inventory) note(subch, m);
        if (s_exec_enabled) {
            pb_ack_tick();
            nv2a_pb_exec_method(subch, m, data[i]);
        }
    }
}

/* (Claude, 0.5.1 perf) RECOMP_PERFRT=1, a measure: where the walk's time goes
 * by method. One packet in 8 (xorshift, so a repeating command pattern cannot
 * alias with it) is timed with rdtsc; nv2a_pk_report writes [PORTPERF-PK]
 * with the totals scaled back up. The packet that ends a draw (0x17FC) holds
 * that draw's batch. Off: one test per packet. */
#if defined(_MSC_VER)
#include <intrin.h>
#endif
static int s_pk_on = -1;
static uint32_t s_pk_rng = 0x9E3779B9u;
static unsigned long long s_pk_ticks[2056];
static unsigned s_pk_n[2056], s_pk_w[2056], s_pk_all, s_pk_words;
static void pb_segment_params(const uint32_t *data, uint32_t count,
                              uint32_t subch, uint32_t method, int noninc)
{
    if (s_pk_on < 0) {
        const char *e = getenv("RECOMP_PERFRT"), *g = getenv("RECOMP_PERFRT_GUIADA");
        s_pk_on = (e && *e && *e != '0') || (g && *g && *g != '0');
    }
    if (s_pk_on > 0) {
        s_pk_all++; s_pk_words += count;
        s_pk_rng ^= s_pk_rng << 13; s_pk_rng ^= s_pk_rng >> 17; s_pk_rng ^= s_pk_rng << 5;
        if ((s_pk_rng & 7u) == 0) {
            uint32_t k = subch ? 2048u + (subch & 7u) : (method >> 2) & 2047u;
            unsigned long long t = __rdtsc();
            pb_segment_params_body(data, count, subch, method, noninc);
            s_pk_ticks[k] += __rdtsc() - t; s_pk_n[k]++; s_pk_w[k] += count;
            return;
        }
    }
    pb_segment_params_body(data, count, subch, method, noninc);
}
void nv2a_pk_report(FILE *f, double ms_per_tick)
{
    unsigned long long all = 0;
    int i, j, top[20];
    if (s_pk_on <= 0 || !s_pk_all) return;
    for (i = 0; i < 2056; i++) all += s_pk_ticks[i];
    for (j = 0; j < 20; j++) {
        unsigned long long best = 0;
        top[j] = -1;
        for (i = 0; i < 2056; i++) {
            int k, taken = 0;
            for (k = 0; k < j; k++) if (top[k] == i) taken = 1;
            if (!taken && s_pk_ticks[i] > best) { best = s_pk_ticks[i]; top[j] = i; }
        }
    }
    fprintf(f, "  [PORTPERF-PK] packets %u words %u; sampled 1/8: all packets ~%.1f ms/s; top (ms/s, packets, words, ns/packet):",
            s_pk_all, s_pk_words, 8.0 * (double)all * ms_per_tick);
    for (j = 0; j < 20 && top[j] >= 0; j++) {
        int k = top[j];
        if (k >= 2048) fprintf(f, " sub%d", k - 2048);
        else fprintf(f, " %04X", k * 4);
        fprintf(f, " %.1f/%u/%u/%.0f", 8.0 * (double)s_pk_ticks[k] * ms_per_tick, 8u * s_pk_n[k], 8u * s_pk_w[k],
                (double)s_pk_ticks[k] * ms_per_tick * 1e6 / (double)s_pk_n[k]);
    }
    fprintf(f, "\n");
    memset(s_pk_ticks, 0, sizeof s_pk_ticks); memset(s_pk_n, 0, sizeof s_pk_n); memset(s_pk_w, 0, sizeof s_pk_w);
    s_pk_all = s_pk_words = 0;
}

/* The pending method's parameters from *va on, up to end_va. */
static uint32_t pb_seg_pend_take(uint32_t *va, uint32_t end_va)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t n = 0;
    if (!s_seg_pend.left) return 0;
    if (*va != s_seg_pend.va) {
        if (s_seg_pend_dropped++ < 5) {
            extern void xbox_pb_hist_dump(void);       /* xbox_memory_layout.c */
            fprintf(stderr, "[FIX] PB_SEG_PEND: next segment starts at %08X, not %08X: %u words of method %04X dropped\n",
                    *va & 0x0FFFFFFFu, s_seg_pend.va & 0x0FFFFFFFu, s_seg_pend.left, s_seg_pend.method);
            xbox_pb_hist_dump();
        }
        s_seg_pend.left = 0;
        return 0;
    }
    if (*va < end_va) {
        uint32_t room = (end_va - *va) / 4;
        uint32_t method = s_seg_pend.method + (s_seg_pend.noninc ? 0 : s_seg_pend.i * 4);
        n = s_seg_pend.left < room ? s_seg_pend.left : room;
        pb_segment_params((const uint32_t *)(mem + *va), n, s_seg_pend.subch, method, s_seg_pend.noninc);
        *va += n * 4;
        s_seg_pend.i += n;
        s_seg_pend.left -= n;
    }
    s_seg_pend.va = *va;
    return n;
}

static uint32_t pb_walk_segment(uint32_t va, uint32_t end_va, int in_call,
                                uint32_t *jumps, uint32_t *unknown)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t words = 0;

    while (va < end_va && words < 0x100000u) {
        uint32_t w;
        if (!in_call && s_live_get)
            *s_live_get = va & 0x0FFFFFFFu;   /* (PB_GET_LIVE) all before va is consumed */
        w = *(const uint32_t *)(mem + va);
        if (s_snap_on > 0 && !in_call && s_snap && va >= s_dbg_seg_a && va + 4u <= s_dbg_seg_b
                && w != *(const uint32_t *)(s_snap + (va - s_dbg_seg_a))) {
            static unsigned said;
            if (said++ < 12)
                fprintf(stderr, "  [PBSNAP] rewritten ahead: %08X was %08X, read %08X (last header %08X at %08X, segment %08X..%08X)\n",
                        va & 0x0FFFFFFFu, *(const uint32_t *)(s_snap + (va - s_dbg_seg_a)), w,
                        s_dbg_hdr_w, s_dbg_hdr_va & 0x0FFFFFFFu,
                        s_dbg_seg_a & 0x0FFFFFFFu, s_dbg_seg_b & 0x0FFFFFFFu);
            s_snap_stale++;
        }
        va += 4;
        words++;

        if ((w & 3u) == 1u || (w & 0xE0000003u) == 0x20000000u) {
            uint32_t target = (w & 3u) == 1u ? (w & 0xFFFFFFFCu)
                                             : (w & 0x1FFFFFFCu);
            (*jumps)++;
            if (!in_call)
                break;                        /* the ring: a jump ends it */
            s_dbg_at = va - 4;
            if (!pb_target_ok(target, &va, &end_va))
                break;
            continue;
        }
        if ((w & 0xFFFF0003u) == 0x00020000u) {  /* RETURN */
            if (in_call)
                break;
            continue;
        }
        if ((w & 3u) == 2u) {                    /* CALL */
            if (!in_call) {
                uint32_t sub, sub_end;
                s_dbg_at = va - 4;
                if (!pb_target_ok(w & 0xFFFFFFFCu, &sub, &sub_end))
                    continue;
                s_tot_calls++;
                s_in_call = 1;
                words += pb_walk_segment(sub, sub_end, 1, jumps, unknown);
                s_in_call = 0;
            }
            continue;
        }
        if ((w & 0x00030003u) == 0u) {
            uint32_t count  = (w >> 18) & 0x7FFu;
            uint32_t subch  = (w >> 13) & 7u;
            uint32_t method =  w & 0x1FFCu;
            int noninc = (w & 0xE0000000u) == 0x40000000u;
            uint32_t available = (end_va - va) / 4;
            uint32_t n = count < available ? count : available;

            s_dbg_hdr_va = va - 4; s_dbg_hdr_w = w;
            pb_segment_params((const uint32_t *)(mem + va), n, subch, method, noninc);
            va += n * 4;
            words += n;
            if (n < count && !in_call)
                pb_seg_pend_keep(va, count - n, n, method, subch, noninc);
            continue;
        }
        (*unknown)++;
    }
    return words;
}

/* (Claude completo-8, RECOMP_FIX_PB_WRAP) Where the lap of the ring that starts at va ends:
 * the first top-level JUMP, decoding headers as pb_walk_segment does (a method's parameters
 * skipped, a CALL one word). Returns the JUMP's target and its place in *jump_at, or
 * 0xFFFFFFFF when there is none before limit_va. Nothing is executed. */
uint32_t nv2a_pb_ring_jump(uint32_t va, uint32_t limit_va, uint32_t *jump_at)
{
    const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
    uint32_t n = 0;
    va &= ~3u;
    while (va < limit_va && limit_va - va >= 4u && n++ < 0x100000u) {
        uint32_t w = *(const uint32_t *)(mem + va);
        if ((w & 3u) == 1u || (w & 0xE0000003u) == 0x20000000u) {
            *jump_at = va;
            return (w & 3u) == 1u ? (w & 0xFFFFFFFCu) : (w & 0x1FFFFFFCu);
        }
        va += 4;
        if ((w & 0x00030003u) == 0u) {
            uint32_t skip = ((w >> 18) & 0x7FFu) * 4u;
            if (skip >= limit_va - va) break;       /* no wrap of va */
            va += skip;
        }
    }
    return 0xFFFFFFFFu;
}

void nv2a_pb_scan_segment(uint32_t start_va, uint32_t end_va)
{
    uint32_t words, jumps = 0, unknown = 0;

    if (!pb_walk_enabled() || end_va <= start_va)
        return;
    if (end_va - start_va > 0x400000u)        /* a sane single-frame bound */
        end_va = start_va + 0x400000u;

    if (s_exec_enabled)
        nv2a_pb_exec_walk_begin();
    {   /* (PB_GET_LIVE) GET is only told the truth when the walk executes the
         * title's commands; a scan-only walk leaves GET to the ack thread. */
        static int live = -1;
        if (live < 0) {
            live = s_exec_enabled > 0 && xbox_RecompFix("PB_GET_LIVE");
            if (live) s_live_get = (volatile uint32_t *)xbox_Nv2aRegPtr(0x800044u);
            fprintf(stderr, "[PB_GET_LIVE] %s\n", s_live_get ? "on: the walk moves DMA_GET as it reads" : "off");
        }
    }
    if (s_snap_on < 0) s_snap_on = getenv("RECOMP_PB_SNAP") != NULL;
    s_dbg_seg_a = start_va; s_dbg_seg_b = end_va;
    {   /* (Claude completo-9, 2026-11-29) RECOMP_PB_SNAP=1, a measure: does the title
         * rewrite the segment while it is walked? A copy at the start, compared at the
         * end. Off by default: 4 MB copied per segment costs the walk thread time. */
        uint8_t *snap = NULL;
        static unsigned said, segs, changed_segs, stale_segs;
        const uint8_t *mem = (const uint8_t *)xbox_GetMemoryOffset();
        uint32_t len = end_va - start_va;
        if (s_snap_on > 0) {
            if (!s_snap) s_snap = (uint8_t *)malloc(0x400000u);
            snap = s_snap;
            if (snap) memcpy(snap, mem + start_va, len);
        }
        s_snap_stale = 0;
        words = pb_seg_pend_take(&start_va, end_va);   /* (PB_SEG_PEND) the method PUT split */
        if (start_va < end_va)
            words += pb_walk_segment(start_va, end_va, 0, &jumps, &unknown);
        segs++;
        if (snap) {
            if (s_snap_stale) {
                stale_segs++;
                if (stale_segs <= 10 || (stale_segs & 0xFFu) == 0)
                    fprintf(stderr, "[PBSNAP] segment %08X..%08X: the walk read %u words the title had rewritten ahead of it; %u of %u segments so far\n",
                            s_dbg_seg_a & 0x0FFFFFFFu, end_va & 0x0FFFFFFFu, s_snap_stale, stale_segs, segs);
            }
        }
        if (snap) {
            uint32_t k, n = 0, first = 0, last = 0;
            const uint32_t *a = (const uint32_t *)snap, *b = (const uint32_t *)(mem + s_dbg_seg_a);
            for (k = 0; k < len / 4u; k++)
                if (a[k] != b[k]) { if (!n) first = k; last = k; n++; }
            if (n) {
                changed_segs++;
                if (said++ < 10)
                    fprintf(stderr, "[PBSNAP] segment %08X..%08X: %u words changed while walked (first at %08X, last at %08X); %u of %u segments so far\n",
                            s_dbg_seg_a & 0x0FFFFFFFu, end_va & 0x0FFFFFFFu, n,
                            (s_dbg_seg_a + first * 4u) & 0x0FFFFFFFu, (s_dbg_seg_a + last * 4u) & 0x0FFFFFFFu,
                            changed_segs, segs);
            }
            if ((segs & 0x3FFFu) == 0)   /* changed: also words already read and reused */
                fprintf(stderr, "[PBSNAP] of %u segments %u changed while walked, %u had words rewritten ahead of the walk\n",
                        segs, changed_segs, stale_segs);
        }
    }

    s_tot_words += words;
    s_tot_unknown += unknown;
    s_tot_jumps += jumps;
    s_tot_segments++;
}
