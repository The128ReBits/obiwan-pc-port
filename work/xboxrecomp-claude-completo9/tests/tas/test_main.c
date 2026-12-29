/* The recorder and player of tas.c, offline.
 *
 * Compiles the port's own tas.c over a fake guest memory and a small game
 * whose result depends on exactly what the real one depends on: the pad, the
 * clock (read from several places, with a wait that spins on it), the random
 * seed and the frame in which a voice ends. Each "process" of the real title (one per level) is a child
 * process here, because tas.c counts segments through the environment.
 *
 *   tas_test                   runs everything
 *   tas_test game <opts>       one process of the fake game (internal):
 *       pad=<n>    seed of the pad the player "presses"
 *       frames=<n> frames before it leaves (a level change)
 *       extra=<n>  from this frame, one clock read more and one more random
 *                  number than the recording had (a desync)
 *       slow=<us>  host time per frame
 *       old=1      records no voices, as before 2026-12-22
 */
#include <windows.h>
#include "recomp_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

RECOMP_TLS uint32_t g_esp, g_eax, g_ecx, g_esi;
uint8_t *guest;
#include "tas.c"
#include "perfil.c"

#define GUEST_SIZE 0x600000u
#define STACK 0x00100000u
#define WORLD 0x00200000u
#define PADST 0x00210000u
#define CHANNEL 0x00230000u

size_t xbox_GetMappedSize(void) { return GUEST_SIZE; }

static unsigned opt_pad, opt_frames = 200, opt_extra, opt_slow, opt_old, frame;
static uint32_t digest = 2166136261u;
static uint32_t rnd_pad;
static double last_t;
static volatile LONG stop_thread;
static int thread_back;

static void mix(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    while (n--) digest = (digest ^ *b++) * 16777619u;
}

/* 0x2DEC4A: stdcall, stores the counter at [esp+4]. */
void obiwan_qpc_orig(void)
{
    LARGE_INTEGER c;
    uint32_t at = MEM32(g_esp + 4);
    QueryPerformanceCounter(&c);
    MEM32(at) = (uint32_t)c.LowPart;
    MEM32(at + 4) = (uint32_t)c.HighPart;
    g_eax = 1;
    g_esp += 8;
}

/* 0xDB3F0 as in the generated code: seconds as a double. */
static double now(uint32_t caller)
{
    uint32_t esp = g_esp;
    int64_t v;
    g_esp -= 4; MEM32(g_esp) = caller;
    g_esp -= 12;                          /* 8 bytes and esi */
    g_esp -= 4; MEM32(g_esp) = g_esp + 8;
    g_esp -= 4; MEM32(g_esp) = CLOCK_RET;
    {
        uint32_t at = MEM32(g_esp + 4);
        sub_002DEC4A();
        v = (int64_t)(MEM32(at) | (uint64_t)MEM32(at + 4) << 32);
    }
    g_esp = esp;
    return (double)v * 1e-7;
}

/* 0x2CAFA0: a voice plays for 25 ms of the host's time, whatever the frames
 * do meanwhile; the game starts it again some frames after it has ended. */
static LARGE_INTEGER voice_began;
static unsigned voice_rest;

void obiwan_voice_orig(void)
{
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c);
    QueryPerformanceFrequency(&f);
    g_eax = (c.QuadPart - voice_began.QuadPart) * 1000 / f.QuadPart < 25;
    g_esp += 4;
}

static void voice(void)
{
    if (voice_rest) {
        if (!--voice_rest) QueryPerformanceCounter(&voice_began);
        return;
    }
    g_ecx = 0x00220000u;
    g_esi = CHANNEL;
    g_esp -= 4; MEM32(g_esp) = opt_old ? 0x00001234u : VOICE_RET;
    sub_002CAFA0();
    if (!g_eax) { voice_rest = 3; mix(&frame, sizeof frame); }
}

static uint32_t rnd(void)
{
    uint32_t s = MEM32(SEED_A) * 0x343FDu + 0x269EC3u;
    MEM32(SEED_A) = s;
    return s >> 16;
}

/* mando.c around the title's XInputGetState. */
static void read_pad(void)
{
    unsigned i;
    rnd_pad = rnd_pad * 0x343FDu + 0x269EC3u;
    if (frame % 7 == 0)
        for (i = 0; i < 22; i++) MEM8(PADST + i) = (uint8_t)(rnd_pad >> (i % 16));
    g_eax = 0;
    tas_pad(0x000CBE00u, PADST);
}

void obiwan_frame_orig(void)
{
    double t = now(0x0021C04Au), w;
    float dt = (float)(t - last_t);
    uint32_t r, i;
    if (dt > 0.1f) dt = 0.1f;
    last_t = t;
    *(volatile float *)(guest + WORLD + 0x138) += dt;
    MEM32(FRAME_COUNT)++;
    read_pad();
    for (i = 0; i < 1 + (uint32_t)(MEM8(PADST + 4) & 3); i++) {
        r = rnd();
        mix(&r, 4);
        w = now(0x00030000u + i * 16) - t;
        mix(&w, 8);
    }
    voice();
    if (opt_extra && frame >= opt_extra) { rnd(); now(0x00099990u); }
    if (frame % 50 == 10) {               /* a wait of 1 ms that spins */
        w = now(0x000E4E1Cu);
        while (now(0x000E4E1Cu) - w < 0.001) { }
    }
    if (opt_slow) {
        LARGE_INTEGER a, b, f;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&a);
        do QueryPerformanceCounter(&b);
        while ((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart < opt_slow);
    }
    mix(guest + PADST, 22);
    mix(guest + WORLD + 0x138, 4);
    mix(&dt, 4);
}

static DWORD WINAPI other_thread(void *arg)
{
    double prev = 0;
    (void)arg;
    g_esp = STACK + 0x10000;
    while (!stop_thread) {
        double t = now(0x00111110u);
        if (t < prev) thread_back = 1;
        prev = t;
        Sleep(1);
    }
    return 0;
}

static int game(int argc, char **argv)
{
    int i;
    HANDLE h;
    LARGE_INTEGER c;
    for (i = 2; i < argc; i++) {
        if (!strncmp(argv[i], "pad=", 4)) opt_pad = (unsigned)atoi(argv[i] + 4);
        if (!strncmp(argv[i], "frames=", 7)) opt_frames = (unsigned)atoi(argv[i] + 7);
        if (!strncmp(argv[i], "extra=", 6)) opt_extra = (unsigned)atoi(argv[i] + 6);
        if (!strncmp(argv[i], "old=", 4)) opt_old = (unsigned)atoi(argv[i] + 4);
        if (!strncmp(argv[i], "slow=", 5)) opt_slow = (unsigned)atoi(argv[i] + 5);
    }
    guest = (uint8_t *)calloc(1, GUEST_SIZE);
    g_esp = STACK;
    MEM32(WORLD_PTR) = WORLD;
    *(float *)(guest + CHANNEL + 0x10) = 0.025f;   /* the sound's length */
    QueryPerformanceCounter(&c);
    MEM32(SEED_A) = (uint32_t)c.LowPart;   /* a seed no two runs share */
    rnd_pad = opt_pad;
    tas_start();
    now(0x00001000u);                      /* before the first frame */
    h = CreateThread(NULL, 0, other_thread, NULL, 0, NULL);
    for (frame = 0; frame < opt_frames; frame++) sub_0021BFF0();
    stop_thread = 1;
    WaitForSingleObject(h, 5000);
    printf("digest %08x back %d seed %u clock %u pad %u voice %u\n", digest, thread_back, dev_seed, dev_clock,
           dev_pad, dev_voice);
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);  /* as the level change does */
    return 0;
}

/* ---- the parent --------------------------------------------------------- */

static char self[MAX_PATH], work[MAX_PATH];
static int failed;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failed = 1;
}

/* Runs one process of the game; its output (both streams) goes to out. */
static double run(const char *mode, const char *dir, int seg, const char *pace, const char *args,
                  char *out, size_t cap)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    STARTUPINFOA si = { sizeof si };
    PROCESS_INFORMATION pi;
    HANDLE r, w;
    DWORD got;
    size_t n = 0;
    char cmd[2 * MAX_PATH], num[16], csvp[MAX_PATH];
    ULONGLONG began = GetTickCount64();
    SetEnvironmentVariableA("RECOMP_TAS_GRABAR", strcmp(mode, "rec") ? NULL : dir);
    SetEnvironmentVariableA("RECOMP_TAS_REPRODUCIR", strcmp(mode, "play") ? NULL : dir);
    snprintf(num, sizeof num, "%d", seg);
    SetEnvironmentVariableA("RECOMP_TAS_SEG", num);
    SetEnvironmentVariableA("RECOMP_TAS_RITMO", pace);
    snprintf(csvp, sizeof csvp, "%s\\play", work);
    SetEnvironmentVariableA("RECOMP_TAS_CSV", csvp);
    snprintf(cmd, sizeof cmd, "\"%s\" game %s", self, args);
    CreatePipe(&r, &w, &sa, 0);
    SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = si.hStdError = w;
    out[0] = 0;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi)) return -1;
    CloseHandle(w);
    while (n + 1 < cap && ReadFile(r, out + n, (DWORD)(cap - 1 - n), &got, NULL) && got) n += got;
    out[n] = 0;
    WaitForSingleObject(pi.hProcess, 60000);
    CloseHandle(r); CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    return (double)(GetTickCount64() - began);
}

static const char *digest_of(const char *out, char *buf)
{
    const char *p = strstr(out, "digest ");
    strcpy(buf, "none");
    if (p) { memcpy(buf, p + 7, 8); buf[8] = 0; }
    return buf;
}

static long file_size(const char *path)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExA(path, GetFileExInfoStandard, &a) ? (long)a.nFileSizeLow : -1;
}

/* RECOMP_PROFILE_SLOW: which samples count. */
static uint32_t seen(uint64_t rip)
{
    uint32_t i;
    for (i = 0; i < SLOTS; i++)
        if (table[i].count && (table[i].key & 0xFFFFFF) == rip) return table[i].count;
    return 0;
}

static void sample(uint64_t rip)
{
    pending[pend_n].rip = rip; pending[pend_n].thread = 0;
    pending[pend_n++].stretch = (uint32_t)stretch;
}

static void slow_samples(void)
{
    unsigned i;
    nthreads = 1;
    profile_frame_done(50); profile_frame_go();
    check(stretch == 0, "without RECOMP_PROFILE_SLOW the profiler is not told");
    slow_ms = 10;
    sample(1); settle();
    check(pend_n == 1 && !seen(1), "a sample waits for its frame to end");
    profile_frame_done(4); sample(2); profile_frame_go(); sample(3); settle();
    check(pend_n == 1 && !seen(1) && !seen(2), "a quick frame and a wait do not count");
    sample(3); profile_frame_done(12); sample(2); settle(); profile_frame_go();
    check(seen(3) == 2 && threads[0].samples == 2 && slow_frames == 1, "a slow frame counts whole");
    sample(4); profile_frame_done(5000); profile_frame_go(); settle();
    check(!seen(4) && !seen(2) && !pend_n && slow_frames == 1, "a level loading does not count");
    sample(5);
    for (i = 0; i < VERDICTS; i++) { profile_frame_done(12); profile_frame_go(); }
    settle();
    check(!seen(5) && lost == 1 && !pend_n, "a sample too old for its verdict is lost, not guessed");
    slow_ms = 0;
}

int main(int argc, char **argv)
{
    static char out[65536];
    char a[16], b[16], c[16], dir[MAX_PATH], p[MAX_PATH], tmp[MAX_PATH];
    double ms_rec, ms;
    long full;
    if (argc > 1 && !strcmp(argv[1], "game")) return game(argc, argv);
    GetModuleFileNameA(NULL, self, MAX_PATH);
    GetTempPathA(MAX_PATH, tmp);
    snprintf(work, sizeof work, "%sobiwan-tas-%lu", tmp, (unsigned long)GetCurrentProcessId());
    CreateDirectoryA(work, NULL);
    snprintf(dir, sizeof dir, "%s\\rec", work);
    CreateDirectoryA(dir, NULL);

    slow_samples();
    run("off", dir, 0, NULL, "pad=1", out, sizeof out); digest_of(out, a);
    run("off", dir, 0, NULL, "pad=1", out, sizeof out); digest_of(out, b);
    check(strcmp(a, "none") && strcmp(a, b), "without the tool two runs differ");
    check(!strstr(out, "[TAS]"), "without the variables it says and does nothing");

    ms_rec = run("rec", dir, 0, NULL, "pad=1 slow=2000", out, sizeof out); digest_of(out, a);
    check(strstr(out, "grabando") && strcmp(a, "none"), "records");
    run("rec", dir, 1, NULL, "pad=5 frames=80", out, sizeof out); digest_of(out, c);
    snprintf(p, sizeof p, "%s\\seg000.tas", dir);
    full = file_size(p);
    check(full > 1000 && full < 60000, "the file is small (the spinning wait is cut)");

    /* Another pad and another seed: only the recording can give this. */
    ms = run("play", dir, 0, "libre", "pad=99 frames=200", out, sizeof out); digest_of(out, b);
    check(!strcmp(a, b), "plays back the same game, flat out");
    check(strstr(out, " back 0 ") != NULL, "the clock never goes back on another thread");
    check(strstr(out, " clock 0 pad 0 voice 0") != NULL, "no difference in clock, pad or voices");
    check(ms < ms_rec * 0.8, "flat out is faster than the recording");
    ms = run("play", dir, 0, NULL, "pad=99 frames=200", out, sizeof out); digest_of(out, b);
    check(!strcmp(a, b), "plays back the same game at the recorded pace");
    check(ms > ms_rec * 0.8 && ms < ms_rec * 1.3 + 100, "the recorded pace is kept");
    run("play", dir, 1, "libre", "pad=99 frames=500", out, sizeof out);
    check(strstr(out, "grabacion completa") && strstr(out, "segmento 1, 80 fotogramas"),
          "the last segment closes the game at its end");
    check(strcmp(a, c) != 0, "the segments are different games");
    snprintf(p, sizeof p, "%s\\play-seg001.csv", work);
    check(file_size(p) > 80 * 20, "writes the times of every frame");

    run("play", dir, 0, "libre", "pad=99 frames=200 extra=100", out, sizeof out); digest_of(out, b);
    check(strcmp(a, "none") && strstr(out, " clock 100 ") != NULL, "counts the clock reads that were not recorded");
    check(strstr(out, " seed 100 ") || strstr(out, " seed 99 "), "counts the frames whose random seed had moved");
    run("play", dir, 2, "libre", "pad=99", out, sizeof out);
    check(strstr(out, "no hay grabacion valida") && !strstr(out, "digest"), "a level change that was not recorded ends it");

    /* A recording without voices: their end comes from the recorded clock, so
     * every playback is the same whatever the host's speed; a line of
     * segNNN.voces moves one of them. */
    snprintf(tmp, sizeof tmp, "%s\\old", work);
    CreateDirectoryA(tmp, NULL);
    run("rec", tmp, 0, NULL, "pad=1 slow=2000 old=1", out, sizeof out);
    run("play", tmp, 0, "libre", "pad=99", out, sizeof out); digest_of(out, b);
    run("play", tmp, 0, NULL, "pad=99", out, sizeof out); digest_of(out, c);
    check(strcmp(b, "none") && !strcmp(b, c), "an old recording plays back the same flat out and at its pace");
    /* The playback recorded: a recording with voices, equal to what it copied. */
    snprintf(p, sizeof p, "%s\\copy", work);
    CreateDirectoryA(p, NULL);
    SetEnvironmentVariableA("RECOMP_TAS_COPIA", p);
    run("play", tmp, 0, NULL, "pad=99 extra=150", out, sizeof out); digest_of(out, c);
    SetEnvironmentVariableA("RECOMP_TAS_COPIA", NULL);
    check(strstr(out, "copia en") && !strstr(out, " seed 0 "), "a playback that differs is copied");
    run("play", p, 0, "libre", "pad=7 extra=150", out, sizeof out); digest_of(out, a);
    check(strcmp(c, "none") && !strcmp(a, c), "the copy plays back as the playback went");
    /* One: the fake game starts on a seed of its own in every process. */
    check(strstr(out, " seed 1 clock 0 pad 0 voice 0") != NULL, "the copy has its own seeds, clock, pad and voices");
    strcat(p, "\\seg000.tas"); DeleteFileA(p);
    *strrchr(p, '\\') = 0; RemoveDirectoryA(p);
    snprintf(p, sizeof p, "%s\\seg000.voces", tmp);
    {
        FILE *f = fopen(p, "w");
        fprintf(f, "1 0 40\n");
        fclose(f);
    }
    run("play", tmp, 0, "libre", "pad=99", out, sizeof out); digest_of(out, c);
    check(strcmp(c, "none") && strcmp(b, c), "a correction moves the end of one voice");
    SetEnvironmentVariableA("RECOMP_TAS_PARAR", "20");
    run("play", tmp, 0, "libre", "pad=99", out, sizeof out);
    {
        unsigned first = 0, frames = 0;
        const char *q = strstr(out, "primera diferencia: segmento 0, fotograma "), *e;
        if (q) sscanf(q, "primera diferencia: segmento 0, fotograma %u", &first);
        if ((e = strstr(out, "fin de la reproduccion")) != NULL && (e = strstr(e, "segmento 0, ")) != NULL)
            sscanf(e, "segmento 0, %u", &frames);
        check(strstr(out, "parada tras la primera") && q && frames == first + 20,
              "stops the asked number of frames after the first difference");
    }
    SetEnvironmentVariableA("RECOMP_TAS_PARAR", NULL);
    DeleteFileA(p);
    snprintf(p, sizeof p, "%s\\seg000.tas", tmp); DeleteFileA(p);
    RemoveDirectoryA(tmp);

    /* Never overwrites. */
    snprintf(p, sizeof p, "%s\\seg000.tas", dir);
    run("rec", dir, 0, NULL, "pad=3", out, sizeof out);
    check(strstr(out, "no se graba") && file_size(p) == full, "a recording is never overwritten");

    /* A file cut in the middle, and one that is not ours. */
    {
        HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        DWORD wrote;
        SetFilePointer(f, full / 2, NULL, FILE_BEGIN);
        SetEndOfFile(f);
        CloseHandle(f);
        snprintf(tmp, sizeof tmp, "%s\\seg001.tas", dir);
        DeleteFileA(tmp);
        run("play", dir, 0, "libre", "pad=99 frames=500", out, sizeof out);
        check(strstr(out, "grabacion completa") != NULL, "a recording cut short plays up to the cut");
        f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        WriteFile(f, "not a recording", 15, &wrote, NULL);
        CloseHandle(f);
        run("play", dir, 0, "libre", "pad=99", out, sizeof out);
        check(strstr(out, "no hay grabacion valida") != NULL, "a file that is not a recording is refused");
        DeleteFileA(p);
    }
    snprintf(p, sizeof p, "%s\\play-seg000.csv", work); DeleteFileA(p);
    snprintf(p, sizeof p, "%s\\play-seg001.csv", work); DeleteFileA(p);
    RemoveDirectoryA(dir);
    RemoveDirectoryA(work);
    printf("%s\n", failed ? "FAILED" : "all passed");
    return failed;
}
