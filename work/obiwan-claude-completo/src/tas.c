/* TAS: records what the player does and plays it back, frame by frame, so a
 * performance test always goes through the same scenes (2026-12-22).
 * A development tool: it is switched on only by environment
 * variables, never by the configurator, and does nothing without them.
 *
 *   RECOMP_TAS_GRABAR=<folder>       record into <folder>\segNNN.tas
 *   RECOMP_TAS_REPRODUCIR=<folder>   play it back
 *   RECOMP_TAS_RITMO=libre           play back flat out (default: at the
 *                                    recorded pace, waiting when ahead)
 *   RECOMP_TAS_CSV=<file prefix>     per-frame times of a playback
 *   RECOMP_TAS_COPIA=<folder>        also record the playback itself, as it
 *                                    went, into <folder>: an old recording
 *                                    comes out with its voices
 *   RECOMP_TAS_TRAZA=<seg>:<a>-<b>   to find why a playback differs: prints who
 *                                    read the clock out of turn, and who drew
 *                                    each random number in frames a to b of
 *                                    that segment; it stops after frame b
 *   RECOMP_TAS_PAGINAS=<file>        with TRAZA: a hash of every page of the
 *                                    title's memory for each of those frames
 *   RECOMP_TAS_VOCES=<file>          when each voice starts and ends in a
 *                                    playback, with the title's own data on it
 *   RECOMP_TAS_PARAR=<n>             stop a playback n frames after the first
 *                                    one that differs (tools/tas/voces.py)
 *
 * What makes two runs differ, and what is done about each:
 *  - The pad. The title reads it in Xbe_XInputGetState (keyboard and mouse
 *    are already merged there). mando.c hands every read to tas_pad.
 *  - Time. Every clock the title uses goes through 0x2DEC4A
 *    (QueryPerformanceCounter). Each value the main thread gets is recorded
 *    with the address that asked and handed back in the same order. Other
 *    threads (audio, streaming) get the same time line, advanced by the host.
 *  - Randomness. One global seed at 0x4C0D88 (and one at 0x5131C8). Its value
 *    is kept for every frame: a playback compares it, counts the frames where
 *    it differs, and puts the recorded one back.
 *  - Voices. The title asks the sound hardware every frame whether each voice
 *    is still playing (0x2CAFA0, asked from 0x2C4D50), and scripts and radio
 *    messages wait for that. A voice ends by the host's time, not by the
 *    frame, so each change of answer is recorded and given back in its frame.
 *    A recording made before 2026-12-22 has none. For it the end is worked
 *    out: the title keeps each sound's length (channel +0x10, seconds), and
 *    the recorded clock says when that much time has gone by. That is right
 *    to within a frame; <folder>\segNNN.voces sets the exact end of single
 *    voices, one "start-frame order end-frame" a line.
 * What the disk finishes, and when, is not controlled.
 * That is why a playback reports its own differences instead of being
 * trusted blindly.
 *
 * A frame is one call of 0x21BFF0, the body of the title's main loop, for the
 * menus and for the levels. A level change starts a new process: each process
 * is a segment, numbered through RECOMP_TAS_SEG. The host's frame limiter and
 * settings are left alone; the wait of a playback is never applied to a
 * normal game.
 *
 * CMake renames the generated 0x21BFF0, 0x2DEC4A and 0x2CAFA0, as for
 * panoramica.c.
 * Test: xboxrecomp-claude-completo9/tests/tas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "guest_ram.h"
#include "tas.h"
#include "menu_secreto.h"

void obiwan_frame_orig(void);
void obiwan_qpc_orig(void);
void obiwan_voice_orig(void);

#ifdef _WIN32
#include <windows.h>

#define SEED_A 0x4C0D88u
#define SEED_B 0x5131C8u
#define WORLD_PTR 0x49B960u
#define FRAME_COUNT 0x49B974u
#define CLOCK_RET 0x000DB429u   /* 0x2DEC4A called from 0xDB3F0 */

#define VOICE_RET 0x002C4DC9u   /* 0x2CAFA0 called from 0x2C4D50 */
#define VOICES 8192u            /* a power of two */

#define PAD_BYTES 22u           /* packet, buttons, 8 analog, 4 sticks */
#define RUN_MAX 64u             /* identical sites in a row kept in full */
#define TAIL_SECONDS 30         /* wait for the level change after the end */

enum { EV_FRAME = 0, EV_CLOCK = 1, EV_CLOCK_LAST = 2, EV_PAD = 3, EV_PAD_SAME = 4,
       EV_VOICE = 5, EV_SEED = 6 };
enum { TAS_OFF = 0, TAS_REC = 1, TAS_PLAY = 2 };

typedef struct { uint32_t site; int64_t val; int last; } ClockEv;
typedef struct { uint32_t site, result; uint8_t st[PAD_BYTES]; } PadEv;
typedef struct { uint32_t voice, answer; int used; } VoiceEv;
typedef struct {
    uint32_t seed_a, seed_b, world, count;
    int64_t host_us;
    uint32_t set_a, set_b;      /* what the frame ran with: a copy put it there */
} FrameEv;

static int tas_mode;
static DWORD tas_main;          /* the thread that runs the frames */
static unsigned tas_seg, tas_frames;
static char tas_dir[MAX_PATH];
static HANDLE tas_file = INVALID_HANDLE_VALUE;
static int64_t tas_freq;

/* Recording */
static uint8_t *out_buf;
static size_t out_len, out_cap;
static int out_bad;
static int64_t rec_prev, run_val;
static uint32_t run_site;
static unsigned run_n;
static int run_pending;
static PadEv rec_pad;
static int copying;             /* a playback that is being recorded too */

/* Playback */
static uint8_t *in_buf;
static size_t in_len, in_pos;
static int64_t in_prev;
static PadEv in_pad, pad_now;
static FrameEv fr, fr_next;
static int have_next, play_end, play_free, next_seg_exists;
static ClockEv *ck;
static size_t ck_n, ck_cap, ck_i;
static PadEv *pads;
static size_t pads_n, pads_cap, pads_i;
static VoiceEv *vo;
static size_t vo_n, vo_cap;
static int vo_recorded;         /* this recording knows about voices */
static unsigned dev_voice;
static uint32_t trunc_site;
static unsigned first_dev, stop_after;     /* first frame that differs, counted from 1; 0 = none */
static unsigned dev_clock, dev_pad, dev_seed, dev_frame_clock, dev_frame_pad;
static int seed_same, world_same;
static HANDLE csv = INVALID_HANDLE_VALUE;
static int64_t host_first, host_begin, host_wait, rec_first, tail_began;

static unsigned trace_from, trace_to, trace_lines;

/* The last answer for each voice, by its address (0: free slot). */
typedef struct { uint32_t voice, answer; } VoiceSlot;
static VoiceSlot voices[VOICES], voices_copied[VOICES];

/* The time line every thread sees in a playback. */
static SRWLOCK line_lock = SRWLOCK_INIT;
static int64_t line_val, line_real, line_other;

static int64_t host_now(void)
{
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart;
}

static int64_t to_us(int64_t ticks)
{
    return ticks / tas_freq * 1000000 + ticks % tas_freq * 1000000 / tas_freq;
}

/* ---- the file: a header, then varints ---------------------------------- */

static void out_byte(uint8_t b)
{
    if (out_len == out_cap) {
        size_t cap = out_cap ? out_cap * 2 : 65536;
        uint8_t *p = (uint8_t *)realloc(out_buf, cap);
        if (!p) { out_bad = 1; return; }
        out_buf = p;
        out_cap = cap;
    }
    out_buf[out_len++] = b;
}

static void out_u(uint64_t v)
{
    while (v >= 0x80) { out_byte((uint8_t)(v | 0x80)); v >>= 7; }
    out_byte((uint8_t)v);
}

static void out_s(int64_t v) { out_u(((uint64_t)v << 1) ^ (uint64_t)(v >> 63)); }

/* Handed to Windows at every frame: a level change ends the process without
 * telling us, and a crash must not lose the recording either. */
static void out_flush(void)
{
    DWORD wrote = 0;
    if (!out_len) return;
    if (out_bad || !WriteFile(tas_file, out_buf, (DWORD)out_len, &wrote, NULL) || wrote != out_len) {
        fprintf(stderr, "[TAS] no se pudo escribir la grabacion (error %lu): se para de grabar\n",
                (unsigned long)GetLastError());
        fflush(stderr);
        if (tas_mode == TAS_REC) tas_mode = TAS_OFF;
        copying = 0;
    }
    out_len = 0;
}

static int in_u(uint64_t *v)
{
    unsigned shift = 0;
    *v = 0;
    while (in_pos < in_len && shift < 64) {
        uint8_t b = in_buf[in_pos++];
        *v |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) return 1;
        shift += 7;
    }
    return 0;
}

static int in_s(int64_t *v)
{
    uint64_t u;
    if (!in_u(&u)) return 0;
    *v = (int64_t)(u >> 1) ^ -(int64_t)(u & 1);
    return 1;
}

static int in_u32(uint32_t *v)
{
    uint64_t u;
    if (!in_u(&u) || u > 0xFFFFFFFFu) return 0;
    *v = (uint32_t)u;
    return 1;
}

static void *grow(void *p, size_t n, size_t *cap, size_t size)
{
    size_t c;
    void *q;
    if (n < *cap) return p;
    c = *cap ? *cap * 2 : 256;
    q = realloc(p, c * size);
    if (!q) return NULL;
    *cap = c;
    return q;
}

/* Where the answer for a voice is kept. A new one takes a free slot only if
 * add is set. NULL: not there, or no room. */
static uint32_t *voice_slot(VoiceSlot *table, uint32_t voice, int add, int *known)
{
    uint32_t i = voice * 0x9E3779B1u >> 19, n;
    for (n = 0; n < VOICES; n++, i = (i + 1) & (VOICES - 1)) {
        if (table[i].voice == voice) { *known = 1; return &table[i].answer; }
        if (!table[i].voice) {
            *known = 0;
            if (!add) return NULL;
            table[i].voice = voice;
            return &table[i].answer;
        }
    }
    *known = 0;
    return NULL;
}

static int read_frame_head(FrameEv *f)
{
    if (!in_u32(&f->seed_a) || !in_u32(&f->seed_b) || !in_u32(&f->world) ||
        !in_u32(&f->count) || !in_s(&f->host_us)) return 0;
    f->set_a = f->seed_a;
    f->set_b = f->seed_b;
    return 1;
}

/* Loads the events of the frame whose head is in fr_next. A file cut in the
 * middle of a frame (the game was killed) ends with the last whole one. */
static int load_frame(void)
{
    uint64_t tag;
    if (!have_next) return 0;
    fr = fr_next;
    have_next = 0;
    ck_n = ck_i = pads_n = pads_i = 0;
    /* What the last frame did not ask about still changed. */
    for (size_t i = 0; i < vo_n; i++) {
        int known;
        uint32_t *a = vo[i].used ? NULL : voice_slot(voices, vo[i].voice, 1, &known);
        if (a) *a = vo[i].answer;
    }
    vo_n = 0;
    while (in_pos < in_len) {
        if (!in_u(&tag)) return 0;
        if (tag == EV_FRAME) {
            have_next = read_frame_head(&fr_next);
            return 1;
        }
        if (tag == EV_CLOCK || tag == EV_CLOCK_LAST) {
            ClockEv e, *p;
            int64_t d;
            if (!in_u32(&e.site) || !in_s(&d)) return 0;
            e.val = in_prev += d;
            e.last = tag == EV_CLOCK_LAST;
            p = (ClockEv *)grow(ck, ck_n, &ck_cap, sizeof *ck);
            if (!p) return 0;
            ck = p;
            ck[ck_n++] = e;
        } else if (tag == EV_PAD || tag == EV_PAD_SAME) {
            PadEv *p;
            if (tag == EV_PAD) {
                if (!in_u32(&in_pad.site) || !in_u32(&in_pad.result) ||
                    in_len - in_pos < PAD_BYTES) return 0;
                memcpy(in_pad.st, in_buf + in_pos, PAD_BYTES);
                in_pos += PAD_BYTES;
            }
            p = (PadEv *)grow(pads, pads_n, &pads_cap, sizeof *pads);
            if (!p) return 0;
            pads = p;
            pads[pads_n++] = in_pad;
        } else if (tag == EV_VOICE) {
            VoiceEv e, *p;
            if (!in_u32(&e.voice) || !in_u32(&e.answer) || !e.voice) return 0;
            e.used = 0;
            p = (VoiceEv *)grow(vo, vo_n, &vo_cap, sizeof *vo);
            if (!p) return 0;
            vo = p;
            vo[vo_n++] = e;
            vo_recorded = 1;
        } else if (tag == EV_SEED) {
            if (!in_u32(&fr.set_a) || !in_u32(&fr.set_b)) return 0;
        } else {
            fprintf(stderr, "[TAS] grabacion danada en el byte %llu\n", (unsigned long long)in_pos);
            return 0;
        }
    }
    return 1;
}

/* ---- start and end ------------------------------------------------------ */

static void seg_path(char *out, unsigned seg)
{
    snprintf(out, MAX_PATH, "%s\\seg%03u.tas", tas_dir, seg);
}

static void tas_quit(const char *why)
{
    fprintf(stderr, "[TAS] fin de la reproduccion: %s; segmento %u, %u fotogramas, "
                    "azar distinto en %u, reloj distinto %u, mando distinto %u, %s %u\n",
            why, tas_seg, tas_frames, dev_seed, dev_clock, dev_pad,
            vo_recorded ? "voces desconocidas" : "grabacion sin voces,", dev_voice);
    fflush(NULL);
    if (csv != INVALID_HANDLE_VALUE) CloseHandle(csv);
    TerminateProcess(GetCurrentProcess(), 0);
}

static int load_segment(void)
{
    char path[MAX_PATH];
    LARGE_INTEGER size;
    DWORD got = 0;
    HANDLE f;
    uint64_t tag, freq;
    int64_t start;

    seg_path(path, tas_seg);
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return 0;
    if (!GetFileSizeEx(f, &size) || size.QuadPart < 8 || size.QuadPart > 0x40000000 ||
        !(in_buf = (uint8_t *)malloc((size_t)size.QuadPart)) ||
        !ReadFile(f, in_buf, (DWORD)size.QuadPart, &got, NULL)) {
        CloseHandle(f);
        return 0;
    }
    CloseHandle(f);
    in_len = got;
    if (in_len < 8 || memcmp(in_buf, "OBITAS1\n", 8)) return 0;
    in_pos = 8;
    if (!in_u(&freq) || !in_s(&start) || freq != (uint64_t)tas_freq) return 0;
    in_prev = start;
    line_val = line_other = start;
    line_real = host_now();
    have_next = in_u(&tag) && tag == EV_FRAME && read_frame_head(&fr_next);
    seg_path(path, tas_seg + 1);
    next_seg_exists = GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    return have_next;
}

static HANDLE pages_file = INVALID_HANDLE_VALUE;
static FILE *voice_log;

static void rec_head(void)
{
    for (const char *m = "OBITAS1\n"; *m; m++) out_byte((uint8_t)*m);
    out_u((uint64_t)tas_freq);
    out_s(rec_prev);
}

void tas_start(void)
{
    const char *rec = getenv("RECOMP_TAS_GRABAR"), *play = getenv("RECOMP_TAS_REPRODUCIR");
    const char *seg = getenv("RECOMP_TAS_SEG"), *pace = getenv("RECOMP_TAS_RITMO");
    const char *csv_name = getenv("RECOMP_TAS_CSV"), *dir;
    char path[MAX_PATH], next[16];
    LARGE_INTEGER f;

    if (!(rec && *rec) && !(play && *play)) return;
    dir = play && *play ? play : rec;
    if (strlen(dir) > MAX_PATH - 20) {
        fprintf(stderr, "[TAS] ruta demasiado larga\n");
        return;
    }
    strcpy(tas_dir, dir);
    tas_seg = seg ? (unsigned)strtoul(seg, NULL, 10) : 0;
    snprintf(next, sizeof next, "%u", tas_seg + 1);
    SetEnvironmentVariableA("RECOMP_TAS_SEG", next);   /* for the relaunched process */
    QueryPerformanceFrequency(&f);
    tas_freq = f.QuadPart;

    if (play && *play) {
        const char *trace = getenv("RECOMP_TAS_TRAZA");
        unsigned trace_seg = 0;
        if (trace && (sscanf(trace, "%u:%u-%u", &trace_seg, &trace_from, &trace_to) != 3 ||
                      trace_seg != tas_seg)) trace_to = 0;
        if (trace_to && getenv("RECOMP_TAS_PAGINAS"))
            pages_file = CreateFileA(getenv("RECOMP_TAS_PAGINAS"), GENERIC_WRITE, FILE_SHARE_READ, NULL,
                                     CREATE_ALWAYS, 0, NULL);
        if (getenv("RECOMP_TAS_VOCES")) voice_log = fopen(getenv("RECOMP_TAS_VOCES"), "a");
        play_free = pace && !strcmp(pace, "libre");
        stop_after = getenv("RECOMP_TAS_PARAR") ? (unsigned)strtoul(getenv("RECOMP_TAS_PARAR"), NULL, 10) : 0;
        if (!load_segment()) {
            /* A level change that the recording did not have, or no file. */
            tas_quit("no hay grabacion valida para este segmento");
            return;
        }
        if (csv_name && *csv_name) {
            snprintf(path, sizeof path, "%s-seg%03u.csv", csv_name, tas_seg);
            csv = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, 0, NULL);
            if (csv != INVALID_HANDLE_VALUE) {
                static const char head[] =
                    "frame,rec_ms,host_ms,wait_ms,body_ms,seed_ok,world_ok,clock_dev,pad_dev,buttons,kcycles\n";
                DWORD wrote;
                WriteFile(csv, head, sizeof head - 1, &wrote, NULL);
            }
        }
        if (tas_seg && getenv("RECOMP_TAS_PUNTOS")) {
            /* Keeps where this level starts (the launch page and the saves),
             * before the title has opened anything. */
            char cmd[1024];
            snprintf(cmd, sizeof cmd, "%s %u", getenv("RECOMP_TAS_PUNTOS"), tas_seg);
            if (system(cmd)) fprintf(stderr, "[TAS] no se ha guardado el punto de partida %u\n", tas_seg);
        }
        if (getenv("RECOMP_TAS_COPIA")) {
            snprintf(path, sizeof path, "%s\\seg%03u.tas", getenv("RECOMP_TAS_COPIA"), tas_seg);
            tas_file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
            copying = tas_file != INVALID_HANDLE_VALUE;
            fprintf(stderr, copying ? "[TAS] copia en %s\n" : "[TAS] no puedo crear la copia %s\n", path);
            rec_prev = in_prev;
            if (copying) rec_head();
        }
        tas_mode = TAS_PLAY;
        fprintf(stderr, "[TAS] reproduciendo %s, segmento %u, ritmo %s\n",
                tas_dir, tas_seg, play_free ? "libre" : "grabado");
    } else {
        seg_path(path, tas_seg);
        /* CREATE_NEW: a recording is never overwritten. */
        tas_file = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, 0, NULL);
        if (tas_file == INVALID_HANDLE_VALUE) {
            fprintf(stderr, "[TAS] no puedo crear %s (error %lu): no se graba\n",
                    path, (unsigned long)GetLastError());
            return;
        }
        rec_prev = host_now();
        rec_head();
        tas_mode = TAS_REC;
        out_flush();
        fprintf(stderr, "[TAS] grabando en %s, segmento %u\n", tas_dir, tas_seg);
    }
    fflush(stderr);
}

int tas_active(void) { return tas_mode; }

/* ---- tracing a difference ----------------------------------------------- */

static HANDLE trace_go, trace_done;
static int trace_arm;
static uint32_t trace_began;

/* The guest's return addresses still on its stack, newest first. A value counts
 * as one when a call instruction ends right there in the title's code. */
static void trace_stack(const char *what, uint32_t a, uint32_t b)
{
    char line[400];
    uint32_t sp = g_esp, i;
    int n, found = 0;
    n = snprintf(line, sizeof line, "[TAS-TRAZA] %u %s %08X %08X <-", tas_frames, what, a, b);
    for (i = 0; i < 1024 && found < 18 && sp + i * 4 < GUEST_RAM_END - 4; i++) {
        uint32_t v = MEM32(sp + i * 4);
        if (v < 0x11010u || v >= 0x3A0000u) continue;
        if (MEM8(v - 5) != 0xE8 && MEM8(v - 6) != 0xFF && MEM8(v - 3) != 0xFF && MEM8(v - 2) != 0xFF) continue;
        n += snprintf(line + n, sizeof line - (size_t)n, " %X", v);
        found++;
    }
    fprintf(stderr, "%s\n", line);
}

/* The draws of the frame under way and of the one before, kept so that only a
 * frame that went wrong is printed, next to a good one. */
#define DRAWS 4096u
#define DRAW_DEPTH 7
static uint32_t draws[2][DRAWS][DRAW_DEPTH];
static unsigned draws_n[2], draws_now, draws_told;

static void trace_draw(void)
{
    uint32_t sp = g_esp, i, *d;
    int found = 0;
    if (draws_n[draws_now] >= DRAWS) return;
    d = draws[draws_now][draws_n[draws_now]++];
    memset(d, 0, sizeof draws[0][0]);
    for (i = 0; i < 160 && found < DRAW_DEPTH && sp + i * 4 < GUEST_RAM_END - 4; i++) {
        uint32_t v = MEM32(sp + i * 4);
        if (v < 0x11010u || v >= 0x3A0000u) continue;
        if (MEM8(v - 5) != 0xE8 && MEM8(v - 6) != 0xFF && MEM8(v - 3) != 0xFF && MEM8(v - 2) != 0xFF) continue;
        d[found++] = v;
    }
}

static unsigned draws_between(uint32_t a, uint32_t b)
{
    unsigned n = 0;
    while (a != b && n < 100000) { a = a * 0x343FDu + 0x269EC3u; n++; }
    return n;
}

/* Called at the start of a frame, with the seeds the last one began and should
 * have ended with. */
static void trace_frame(int same, uint32_t began, uint32_t expected)
{
    unsigned k, i, j;
    if (!same && draws_told < 4) {
        draws_told++;
        for (k = 0; k < 2; k++) {
            unsigned b = k ? draws_now : !draws_now;
            fprintf(stderr, "[TAS-TRAZA] %u %s: %u tiradas", tas_frames, k ? "MAL" : "anterior", draws_n[b]);
            if (k) fprintf(stderr, ", la grabacion hizo %u", draws_between(began, expected));
            fprintf(stderr, "\n");
            for (i = 0; i < draws_n[b]; i++) {
                fprintf(stderr, "[TAS-TIRADA] %u %u", tas_frames, k);
                for (j = 0; j < DRAW_DEPTH; j++) fprintf(stderr, " %X", draws[b][i][j]);
                fprintf(stderr, "\n");
            }
        }
    }
    draws_now = !draws_now;
    draws_n[draws_now] = 0;
}

/* One hash per 4 KB page of the title's memory at the start of each traced
 * frame, to compare two playbacks page by page: 16384 words per frame. */

static void trace_pages(void)
{
    static uint32_t h[16384];
    static uint8_t readable[16384];
    unsigned p, i;
    DWORD wrote;
    if (tas_frames % 64 == 0 || tas_frames == trace_from) {
        for (p = 0; p < 16384; ) {
            MEMORY_BASIC_INFORMATION m;
            uintptr_t at = (uintptr_t)&MEM8(p * 4096u);
            unsigned n = 1;
            int ok = 0;
            if (VirtualQuery((void *)at, &m, sizeof m)) {
                n = (unsigned)(((uintptr_t)m.BaseAddress + m.RegionSize - at) / 4096u);
                ok = m.State == MEM_COMMIT && !(m.Protect & (PAGE_NOACCESS | PAGE_GUARD));
            }
            if (!n) n = 1;
            while (n-- && p < 16384) readable[p++] = (uint8_t)ok;
        }
    }
    for (p = 0; p < 16384; p++) {
        const uint64_t *q = (const uint64_t *)(uintptr_t)&MEM8(p * 4096u);
        uint64_t a = 1, b = 2, c = 3, d = 4;
        if (!readable[p]) { h[p] = 0; continue; }
        for (i = 0; i < 512; i += 4) {
            a = (a ^ q[i]) * 0x9E3779B97F4A7C15u;     b = (b ^ q[i + 1]) * 0xC2B2AE3D27D4EB4Fu;
            c = (c ^ q[i + 2]) * 0x165667B19E3779F9u; d = (d ^ q[i + 3]) * 0x27D4EB2F165667C5u;
        }
        a ^= a >> 29; b ^= b >> 31; c ^= c >> 33; d ^= d >> 30;
        h[p] = (uint32_t)((a + b * 3 + c * 5 + d * 7) >> 32);
    }
    WriteFile(pages_file, h, sizeof h, &wrote, NULL);
}

/* Reports every write to the seed, from a data breakpoint: the generator is
 * inlined in more than a hundred functions. */
static LONG CALLBACK trace_veh(EXCEPTION_POINTERS *e)
{
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP ||
        !(e->ContextRecord->Dr6 & 1) || GetCurrentThreadId() != tas_main)
        return EXCEPTION_CONTINUE_SEARCH;
    e->ContextRecord->Dr6 = 0;
    trace_draw();
    return EXCEPTION_CONTINUE_EXECUTION;
}

/* A thread cannot set its own debug registers safely: this one does it. */
static DWORD WINAPI trace_thread(LPVOID unused)
{
    HANDLE t = OpenThread(THREAD_GET_CONTEXT | THREAD_SET_CONTEXT | THREAD_SUSPEND_RESUME, FALSE, tas_main);
    (void)unused;
    while (t && WaitForSingleObject(trace_go, INFINITE) == WAIT_OBJECT_0) {
        CONTEXT c;
        memset(&c, 0, sizeof c);
        c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        SuspendThread(t);
        if (GetThreadContext(t, &c)) {
            c.Dr0 = (DWORD64)(uintptr_t)&MEM32(SEED_A);
            c.Dr6 = 0;
            c.Dr7 = trace_arm ? 0x000D0001u : 0;    /* DR0, writes, 4 bytes */
            SetThreadContext(t, &c);
        }
        ResumeThread(t);
        SetEvent(trace_done);
    }
    SetEvent(trace_done);
    return 0;
}

static void trace_set(int arm)
{
    if (!trace_go) {
        trace_go = CreateEventA(NULL, FALSE, FALSE, NULL);
        trace_done = CreateEventA(NULL, FALSE, FALSE, NULL);
        AddVectoredExceptionHandler(1, trace_veh);
        CloseHandle(CreateThread(NULL, 0, trace_thread, NULL, 0, NULL));
    }
    trace_arm = arm;
    SetEvent(trace_go);
    WaitForSingleObject(trace_done, 2000);
}

/* ---- the clock ---------------------------------------------------------- */

static void rec_clock(int tag, uint32_t site, int64_t v)
{
    out_u((uint64_t)tag);
    out_u(site);
    out_s(v - rec_prev);
    rec_prev = v;
}

static void rec_run_end(void)
{
    if (run_pending) rec_clock(EV_CLOCK_LAST, run_site, run_val);
    run_pending = 0;
    run_n = 0;
    run_site = 0;
}

/* A wait that spins on the clock would fill the file: past RUN_MAX reads in a
 * row from one place only the last one, which ended the wait, is kept. */
static void rec_clock_read(uint32_t site, int64_t v)
{
    if (site != run_site) {
        rec_run_end();
        run_site = site;
    }
    if (++run_n > RUN_MAX) {
        run_pending = 1;
        run_val = v;
        return;
    }
    rec_clock(EV_CLOCK, site, v);
}

static int64_t line_now(int64_t real)
{
    return line_val + (real > line_real ? real - line_real : 0);
}

static int64_t play_clock_main(uint32_t site, int64_t real)
{
    size_t i = ck_i, end = ck_n - ck_i > 256 ? ck_i + 256 : ck_n;
    int64_t v;
    while (i < end && ck[i].site != site) i++;
    if (trace_to && i != ck_i && trunc_site != site && trace_lines < 400) {
        trace_lines++;
        trace_stack(i < end ? "reloj-salta" : "reloj-sobra", site, ck_i < ck_n ? ck[ck_i].site : 0);
    }
    if (i < end && (i == ck_i || trunc_site != site)) {
        if (i != ck_i) { dev_clock++; dev_frame_clock++; }
        ck_i = i + 1;
        trunc_site = ck[i].last ? site : 0;
        v = ck[i].val;
    } else {
        /* Not in the recording: go on from the last value with the host's
         * time, so that a wait on the clock still ends. */
        if (trunc_site != site) { dev_clock++; dev_frame_clock++; }
        v = line_now(real);
    }
    AcquireSRWLockExclusive(&line_lock);
    line_val = v;
    line_real = real;
    ReleaseSRWLockExclusive(&line_lock);
    return v;
}

void sub_002DEC4A(void)
{
    uint32_t ret, site, at;
    int64_t v;
    int main_thread;

    if (!tas_mode) { obiwan_qpc_orig(); return; }
    ret = MEM32(g_esp);
    at = MEM32(g_esp + 4);
    /* 0xDB3F0 holds esi and 8 bytes above the argument, then who asked. */
    site = ret == CLOCK_RET ? MEM32(g_esp + 20) : ret;
    main_thread = tas_main && GetCurrentThreadId() == tas_main;
    obiwan_qpc_orig();
    v = (int64_t)((uint64_t)MEM32(at) | (uint64_t)MEM32(at + 4) << 32);
    if (tas_mode == TAS_REC) {
        if (main_thread) rec_clock_read(site, v);
        return;
    }
    if (main_thread && !play_end) {
        v = play_clock_main(site, v);
        if (copying) rec_clock_read(site, v);
    } else {
        AcquireSRWLockExclusive(&line_lock);
        v = line_now(v);
        if (v < line_other) v = line_other;
        line_other = v;
        ReleaseSRWLockExclusive(&line_lock);
    }
    MEM32(at) = (uint32_t)v;
    MEM32(at + 4) = (uint32_t)((uint64_t)v >> 32);
}

/* ---- the voices --------------------------------------------------------- */

static struct { uint32_t voice, answer, chan; unsigned frame; } voice_seen[1024];

static void voice_dump(uint32_t at, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        fprintf(voice_log, " %08X", at >= 0x10000u && at < GUEST_RAM_END - n * 4 ? MEM32(at + i * 4) : 0);
}

/* A line when a voice is first asked about, and when its answer changes. */
static void voice_note(uint32_t voice, uint32_t chan, uint32_t answer)
{
    unsigned i = (voice >> 2) * 0x9E3779B1u >> 22, n;
    for (n = 0; n < 1024 && voice_seen[i].voice && voice_seen[i].voice != voice; n++) i = (i + 1) & 1023;
    if (n == 1024) return;
    if (voice_seen[i].voice != voice || voice_seen[i].chan != chan ||
        voice_seen[i].frame + 1 != tas_frames || voice_seen[i].answer != answer) {
        fprintf(voice_log, "%u %u %08X %08X %d %lld %lld |", tas_seg, tas_frames, voice, chan, (int)answer,
                (long long)fr.host_us, (long long)to_us(host_now()));
        voice_dump(chan, 24);
        fputs(" |", voice_log);
        voice_dump(voice, 32);
        fputc('\n', voice_log);
        fflush(voice_log);
    }
    voice_seen[i].voice = voice;
    voice_seen[i].chan = chan;
    voice_seen[i].answer = answer;
    voice_seen[i].frame = tas_frames;
}

/* ---- the end of a voice in a recording that has none --------------------- */

/* How much sooner than its length a voice is seen to end, from the first time
 * the title asks about it. Measured over 1535 voices: this gives the exact
 * frame for 53 % of them, and one frame off at most for 93 %. */
#define VOICE_EARLY_US 2500
/* A voice silent this long before its time was stopped by the title. */
#define VOICE_STOPPED_US 100000

static struct {
    uint32_t voice, chan;
    unsigned frame, begun;      /* last asked about; first asked about */
    unsigned end;               /* from segNNN.voces, or 0 */
    int order, over;
    int64_t rec_us, host_us;    /* when it began: recorded clock, host's */
} model[1024];
static struct { unsigned frame, end; int order; } *fixes;
static size_t fixes_n, fixes_cap;
static unsigned order_frame;
static int order_n, fixes_read;

static void read_fixes(void)
{
    char path[MAX_PATH], line[64];
    FILE *f;
    fixes_read = 1;
    snprintf(path, sizeof path, "%s\\seg%03u.voces", tas_dir, tas_seg);
    if (!(f = fopen(path, "r"))) return;
    while (fgets(line, sizeof line, f)) {
        unsigned frame, end;
        int order;
        void *p;
        if (sscanf(line, "%u %d %u", &frame, &order, &end) != 3) continue;
        if (!(p = grow(fixes, fixes_n, &fixes_cap, sizeof *fixes))) break;
        fixes = p;
        fixes[fixes_n].frame = frame;
        fixes[fixes_n].order = order;
        fixes[fixes_n++].end = end;
    }
    fclose(f);
    fprintf(stderr, "[TAS] %llu voces corregidas en %s\n", (unsigned long long)fixes_n, path);
}

static uint32_t voice_model(uint32_t voice, uint32_t chan, uint32_t host)
{
    unsigned i = (voice >> 2) * 0x9E3779B1u >> 22, n;
    int64_t len, now = to_us(host_now());
    union { uint32_t u; float f; } secs;
    size_t k;
    if (host == 0xFFFFFFFFu) return host;
    for (n = 0; n < 1024 && model[i].voice && model[i].voice != voice; n++) i = (i + 1) & 1023;
    if (n == 1024) return host;
    if (model[i].voice != voice || model[i].chan != chan || model[i].over ||
        model[i].frame + 1 != tas_frames) {
        if (!fixes_read) read_fixes();
        if (order_frame != tas_frames) { order_frame = tas_frames; order_n = 0; }
        model[i].voice = voice;
        model[i].chan = chan;
        model[i].begun = tas_frames;
        model[i].order = order_n++;
        model[i].end = 0;
        model[i].over = 0;
        model[i].rec_us = fr.host_us;
        model[i].host_us = now;
        for (k = 0; k < fixes_n; k++)
            if (fixes[k].frame == tas_frames && fixes[k].order == model[i].order) model[i].end = fixes[k].end;
    }
    model[i].frame = tas_frames;
    if (MEM8(chan + 0x22)) return host;     /* it loops: only the title stops it */
    secs.u = MEM32(chan + 0x10);
    len = (int64_t)(secs.f * 1e6);
    if (host != 1 && now - model[i].host_us < len - VOICE_STOPPED_US) {
        model[i].over = 1;
        return host;
    }
    if (model[i].end ? tas_frames < model[i].end
                     : fr.host_us - model[i].rec_us < len - VOICE_EARLY_US) return 1;
    model[i].over = 1;
    if (voice_log) fprintf(voice_log, "M %u %u %d %u %08X %.4f\n", tas_seg, model[i].begun, model[i].order,
                           tas_frames, MEM32(chan + 0x14), secs.f);
    return 0;
}

static void rec_voice(VoiceSlot *table, uint32_t voice, uint32_t answer)
{
    int known;
    uint32_t *last = voice_slot(table, voice, 1, &known);
    if (known && *last == answer) return;
    if (last) *last = answer;
    out_u(EV_VOICE);
    out_u(voice);
    out_u(answer);
}

/* Whether a voice is still playing: 1 yes, 0 finished, -1 it has no sound. */
void sub_002CAFA0(void)
{
    uint32_t voice = g_ecx, chan = g_esi, ret = MEM32(g_esp), *last;
    size_t i;
    int known;

    obiwan_voice_orig();
    if (!tas_mode || ret != VOICE_RET || !voice || play_end ||
        !tas_main || GetCurrentThreadId() != tas_main) return;
    if (voice_log) voice_note(voice, chan, g_eax);
    if (tas_mode == TAS_REC) {
        rec_voice(voices, voice, g_eax);
        return;
    }
    for (i = 0; i < vo_n && (vo[i].used || vo[i].voice != voice); i++) { }
    if (i == vo_n && !vo_recorded) {
        g_eax = voice_model(voice, chan, g_eax);
        if (copying) rec_voice(voices_copied, voice, g_eax);
        return;
    }
    last = voice_slot(voices, voice, i < vo_n, &known);
    if (i < vo_n) {
        vo[i].used = 1;
        g_eax = vo[i].answer;
        if (last) *last = g_eax;
    } else if (known) {
        g_eax = *last;
    } else {                /* not in the recording: the host's answer */
        dev_voice++;
    }
    if (copying) rec_voice(voices_copied, voice, g_eax);
}

/* ---- the pad ------------------------------------------------------------ */

static void rec_pad_read(const PadEv *e)
{
    if (e->site == rec_pad.site && e->result == rec_pad.result &&
        !memcmp(e->st, rec_pad.st, PAD_BYTES)) {
        out_u(EV_PAD_SAME);
        return;
    }
    rec_pad = *e;
    out_u(EV_PAD);
    out_u(e->site);
    out_u(e->result);
    for (unsigned i = 0; i < PAD_BYTES; i++) out_byte(e->st[i]);
}

/* Called by mando.c after the title's own XInputGetState. */
void tas_pad(uint32_t site, uint32_t state)
{
    unsigned i;
    if (!tas_mode || !tas_main || GetCurrentThreadId() != tas_main) return;
    if (tas_mode == TAS_REC) {
        PadEv e;
        e.site = site;
        e.result = g_eax;
        for (i = 0; i < PAD_BYTES; i++) e.st[i] = MEM8(state + i);
        rec_pad_read(&e);
        return;
    }
    if (play_end) {                         /* let go of everything */
        memset(&pad_now, 0, sizeof pad_now);
    } else if (pads_i < pads_n) {
        pad_now = pads[pads_i++];
        if (pad_now.site != site) { dev_pad++; dev_frame_pad++; }
    } else {                                /* keep what was held */
        dev_pad++;
        dev_frame_pad++;
    }
    if (copying) {
        PadEv e = pad_now;
        e.site = site;
        rec_pad_read(&e);
    }
    for (i = 0; i < PAD_BYTES; i++) MEM8(state + i) = pad_now.st[i];
    g_eax = pad_now.result;
}

/* ---- the frame ---------------------------------------------------------- */

static uint32_t world_time(void)
{
    uint32_t w = MEM32(WORLD_PTR);
    return w >= 0x10000u && w < GUEST_RAM_END - 0x13Cu ? MEM32(w + 0x138) : 0;
}

/* CPU this thread burned in the frame's own work, not in the pacing wait. The
 * host time of a frame also counts what other programs took from it; this does
 * not, so two builds can be compared while the PC is doing something else. */
static ULONG64 cycles_from;
static ULONG64 cycles_now(void)
{
    ULONG64 c = 0;
    QueryThreadCycleTime(GetCurrentThread(), &c);
    return c;
}

static void csv_line(int64_t host_end, int64_t body)
{
    char line[200];
    DWORD wrote;
    int n;
    unsigned buttons = pad_now.st[4] | (unsigned)pad_now.st[5] << 8;
    double rec = have_next ? (double)(fr_next.host_us - fr.host_us) / 1000.0 : 0.0;
    if (csv == INVALID_HANDLE_VALUE) return;
    n = snprintf(line, sizeof line, "%u,%.3f,%.3f,%.3f,%.3f,%d,%d,%u,%u,%u,%.0f\n", tas_frames, rec,
                 (double)to_us(host_end - host_begin) / 1000.0, (double)to_us(host_wait) / 1000.0,
                 (double)to_us(body) / 1000.0, seed_same, world_same, dev_frame_clock, dev_frame_pad, buttons,
                 (double)(cycles_now() - cycles_from) / 1000.0);
    WriteFile(csv, line, (DWORD)n, &wrote, NULL);
}

static int64_t body_ticks;

/* perfil.c, RECOMP_PROFILE_SLOW */
void profile_frame_done(double ms);
void profile_frame_go(void);

static void rec_frame_head(int64_t host_us)
{
    out_u(EV_FRAME);
    out_u(MEM32(SEED_A));
    out_u(MEM32(SEED_B));
    out_u(world_time());
    out_u(MEM32(FRAME_COUNT));
    out_s(host_us);
}

static void play_begin(void)
{
    int64_t now = host_now();
    if (tas_frames && !play_end) {
        profile_frame_done((double)(to_us(now - host_begin) - to_us(host_wait)) / 1000.0);
        csv_line(now, body_ticks);
    }
    if (!play_end && !load_frame()) {
        play_end = 1;
        copying = 0;
        ck_n = ck_i = pads_n = pads_i = 0;
        tail_began = now;
        if (!next_seg_exists) tas_quit("grabacion completa");
        fprintf(stderr, "[TAS] fin del segmento %u: espero el cambio de nivel\n", tas_seg);
        fflush(stderr);
    }
    if (play_end) {
        if (now - tail_began > TAIL_SECONDS * tas_freq)
            tas_quit("DESINCRONIZADA, el cambio de nivel no ha llegado");
        return;
    }
    host_begin = now;
    host_wait = 0;
    if (!tas_frames) {
        host_first = now;
        rec_first = fr.host_us;
    } else if (!play_free) {
        int64_t left;
        while ((left = fr.host_us - rec_first - to_us(host_now() - host_first)) > 0)
            if (left > 2500) Sleep(1); else YieldProcessor();
        host_wait = host_now() - now;
    }
    profile_frame_go();
    cycles_from = cycles_now();
    dev_frame_clock = dev_frame_pad = 0;
    trunc_site = 0;
    if (trace_to && tas_frames >= trace_from)
        trace_frame(MEM32(SEED_A) == fr.seed_a, trace_began, fr.seed_a);
    trace_began = fr.set_a;
    if (pages_file != INVALID_HANDLE_VALUE && tas_frames >= trace_from) trace_pages();
    seed_same = MEM32(SEED_A) == fr.seed_a && MEM32(SEED_B) == fr.seed_b;
    world_same = world_time() == fr.world && MEM32(FRAME_COUNT) == fr.count;
    if (!seed_same) dev_seed++;
    if (!first_dev && !(seed_same && world_same)) {
        first_dev = tas_frames + 1;
        fprintf(stderr, "[TAS] primera diferencia: segmento %u, fotograma %u\n", tas_seg, tas_frames);
    }
    if (stop_after && first_dev && tas_frames + 1 >= first_dev + stop_after)
        tas_quit("parada tras la primera diferencia");
    if (trace_to && tas_frames >= trace_to) tas_quit("traza terminada");
    if (copying) {
        rec_frame_head(fr.host_us);
        if (MEM32(SEED_A) != fr.set_a || MEM32(SEED_B) != fr.set_b) {
            out_u(EV_SEED);
            out_u(fr.set_a);
            out_u(fr.set_b);
        }
    }
    MEM32(SEED_A) = fr.set_a;
    MEM32(SEED_B) = fr.set_b;
    if (trace_to && tas_frames + 1 == trace_from && pages_file == INVALID_HANDLE_VALUE) trace_set(1);
    draws_n[draws_now] = 0;             /* putting the seed back is no draw */
    tas_frames++;
}

static void rec_begin(void)
{
    rec_run_end();
    rec_frame_head(to_us(host_now()));
    out_flush();
    tas_frames++;
}

void sub_0021BFF0(void)
{
    if (!tas_mode) {
        if (menu_secreto_on()) menu_secreto_frame(obiwan_frame_orig);
        else obiwan_frame_orig();
        return;
    }
    if (!tas_main) tas_main = GetCurrentThreadId();
    if (tas_mode == TAS_REC) {
        rec_begin();
        obiwan_frame_orig();
        if (tas_mode == TAS_REC) { rec_run_end(); out_flush(); }
        return;
    }
    play_begin();
    {
        int64_t began = host_now();
        obiwan_frame_orig();
        body_ticks = host_now() - began;
        if (copying) { rec_run_end(); out_flush(); }
    }
}

#else
void tas_start(void) { }
int tas_active(void) { return 0; }
void tas_pad(uint32_t site, uint32_t state) { (void)site; (void)state; }
void sub_002DEC4A(void) { obiwan_qpc_orig(); }
void sub_002CAFA0(void) { obiwan_voice_orig(); }
void sub_0021BFF0(void)
{
    if (menu_secreto_on()) menu_secreto_frame(obiwan_frame_orig);
    else obiwan_frame_orig();
}
#endif
