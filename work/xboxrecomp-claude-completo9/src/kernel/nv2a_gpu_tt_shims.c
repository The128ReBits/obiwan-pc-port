/*
 * What the Two Towers renderer (nv2a_gpu_tt.c) expects from its own runtime
 * and ours does not have. Values are The Two Towers Recompiled's defaults
 * (video/gfx_menu.c, 81d11ad) with its title-specific extras off: no
 * Ultra texture pack, no options overlay, toasts or banners, no HUD moves.
 *
 * Environment (as in The Two Towers): RECOMP_RENDER_SCALE (1-12),
 * RECOMP_ANISO (1-16), RECOMP_MIPMAPS (0/1), RECOMP_AA (0 off, 1 fxaa,
 * 2/3/4 msaa 2/4/8, 5/6 msaa 4/8 + fxaa), RECOMP_VSYNC (0/1),
 * RECOMP_HW_VP=0 (vertex programs on the CPU), RECOMP_ASPECT (4:3 default).
 */
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "gpu_tt/video/gfx_menu.h"

/* ---- options (gfx_menu.c) ---- */

volatile long xbox_gfx_rev = 1;
volatile int xbox_frontend_hint = -1;
/* (Claude completo-9, 2026-12-12, issue #9) 1 from a first boot until the
 * title opens its next Flash movie: the LucasArts logo (obiwan_frontend_boot
 * in the port's desbloqueo.c sets it, kernel_bridge.c clears it). The
 * presenter shows it without side panels. */
volatile int xbox_boot_logo;

static int env_int(const char *name, int def, int lo, int hi)
{
    const char *e = getenv(name);
    int v;
    if (!e || !*e) return def;
    v = atoi(e);
    return v < lo ? lo : v > hi ? hi : v;
}

static float env_float(const char *name, float def, float lo, float hi)
{
    const char *value = getenv(name);
    char *end;
    float result;
    if (!value || !*value) return def;
    result = strtof(value, &end);
    return !*end && isfinite(result) && result >= lo && result <= hi ? result : def;
}

static int aa_index(void) { return env_int("RECOMP_AA", 0, 0, 6); }

float xbox_GfxScaleF(void)
{
    const char *value = getenv("RECOMP_RENDER_SCALE");
    char *end;
    float scale;
    if (!value) return 1.0f;
    scale = strtof(value, &end);
    if (end == value || *end || !isfinite(scale) || scale < 1.0f) return 1.0f;
    return scale > 12.0f ? 12.0f : scale;
}

int xbox_GfxMsaa(void)
{
    static const int v[7] = { 1, 1, 2, 4, 8, 4, 8 };
    return v[aa_index()];
}

int xbox_GfxFxaa(void)
{
    int i = aa_index();
    return i == 1 || i == 5 || i == 6;
}

int xbox_GfxGet(int id)
{
    switch (id) {
    case GFX_SCALE: return (int)xbox_GfxScaleF();
    case GFX_ANISO: return env_int("RECOMP_ANISO", 1, 1, 16);
    case GFX_MIPS:  return env_int("RECOMP_MIPMAPS", 1, 0, 1);
    case GFX_AA:    return aa_index();
    case GFX_VSYNC: return env_int("RECOMP_VSYNC", 0, 0, 1);
    case GFX_STRETCH: return env_int("RECOMP_PRESENT_STRETCH", 0, 0, 1);
    case GFX_VP:    return env_int("RECOMP_HW_VP", 1, 0, 1);
    /* Obi-Wan's menus already fill the 640x480 source frame. */
    case GFX_MENUFILL: return 1;
    case GFX_LOOKSTR: return 3;
    case GFX_LOOK: return env_int("RECOMP_GFX_LOOK", 0, 0, 3);
    case GFX_HDR: return env_int("RECOMP_GFX_HDR", 0, 0, 1);
    case GFX_MOVIEFILL: return env_int("RECOMP_MOVIE_FILL", 0, 0, 2);   /* (2026-11-29) movies: 0 original, 1 fill width, 2 stretched */
    default:       return 0;   /* fps 0, stretch off, HUD at edges, Ultra/E3/HDR off */
    }
}

float xbox_GfxGetF(int id)
{
    static float options[GFX_N];
    static int ready;
    if (!ready) {
        options[GFX_BRIGHT]   = env_float("RECOMP_GFX_BRIGHTNESS", 100, 50, 150) / 100.0f;
        options[GFX_SHARP]    = env_float("RECOMP_GFX_SHARPNESS", 0, 0, 100) / 100.0f;
        options[GFX_COLOR]    = env_float("RECOMP_GFX_SATURATION", 100, 0, 200) / 100.0f;
        options[GFX_LOOKSTR]  = env_float("RECOMP_GFX_LOOK_STRENGTH", 100, 0, 100) / 100.0f;
        options[GFX_LOD]      = env_float("RECOMP_GFX_LOD_BIAS", 0, -1, 1);
        options[GFX_HDRPAPER] = env_float("RECOMP_GFX_HDR_WHITE", 200, 80, 400);
        ready = 1;
    }
    return (unsigned)id < GFX_N ? options[id] : 0.0f;
}

float xbox_GfxAspect(void)
{
    const char *e = getenv("RECOMP_ASPECT");
    char *end;
    float aspect;
    if (!e || !strcmp(e, "4:3")) return 4.0f / 3.0f;
    if (!strcmp(e, "16:9")) return 16.0f / 9.0f;
    if (!strcmp(e, "16:10")) return 16.0f / 10.0f;
    if (!strcmp(e, "21:9")) return 21.0f / 9.0f;
    aspect = strtof(e, &end);
    if (end != e && !*end && aspect > 1.34f && aspect < 6.0f) {
        /* Older launchers passed rounded decimals. */
        if (fabsf(aspect - 16.0f / 9.0f) < 0.0001f) return 16.0f / 9.0f;
        if (fabsf(aspect - 21.0f / 9.0f) < 0.0001f) return 21.0f / 9.0f;
        return aspect;
    }
    return 4.0f / 3.0f;
}

void xbox_GfxMenuSetAvailable(int on) { (void)on; }

int xbox_GfxMenuRender(int scw, int sch, const uint32_t **px, int *w, int *h, unsigned *ver)
{
    (void)scw; (void)sch; (void)px; (void)w; (void)h; (void)ver;
    return 0;
}

int xbox_ToastRender(int scw, int sch, const uint32_t **px, int *w, int *h, unsigned *ver, int *x, int *y)
{
    (void)scw; (void)sch; (void)px; (void)w; (void)h; (void)ver; (void)x; (void)y;
    return 0;
}

int xbox_BannerRender(int scw, int sch, const uint32_t **px, int *w, int *h, unsigned *ver, int *x, int *y)
{
    (void)scw; (void)sch; (void)px; (void)w; (void)h; (void)ver; (void)x; (void)y;
    return 0;
}

/* ---- runtime counters the renderer's reports read (not kept here) ---- */

volatile unsigned g_apu_periods, g_apu_short, g_apu_feheld;
volatile int g_apu_list_n[3], g_apu_list_active[3];
volatile uint32_t g_pb_runs;
volatile long long g_perf_pb_ticks, g_perf_rt_ticks;

int xbox_bridge_handles_used(void) { return 0; }
uint32_t xbox_ContiguousFreeBytes(void) { return 0; }

/* Depth uploads also need the real mapped extent for their bounds check. */
extern size_t xbox_GetMappedSize(void);
size_t xbox_GetMemorySize(void) { return xbox_GetMappedSize(); }
/* Only the renderer's capture replay (RECOMP_REPLAY) uses this. */
void xbox_ContiguousSetAllocatedBytes(uint32_t n) { (void)n; }

/* The renderer widens nothing while a film plays; ours has no such state
 * to report, and the picture stays 4:3. */
int xbox_MoviePlaying(void) { return 0; }

/* getenv with the answer kept: the renderer asks in its hot paths. Names
 * are string literals, so the pointer is the key. */
const char *recomp_cgetenv(const char *name)
{
    enum { N = 512, HOT = 256 };
    static const char *volatile keys[N];
    static const char *vals[N];
    static volatile LONG used;
    /* The renderer repeats a small group of queries in its draw loop.
     * A thread-local front cache keeps the shared process answers and avoids
     * scanning the full list on every use of a hot option. */
    static _Thread_local struct { const char *key, *value; } fast[HOT];
    uintptr_t address = (uintptr_t)name;
    unsigned slot = (unsigned)((address >> 3) ^ (address >> 11)) & (HOT - 1);
    if (fast[slot].key == name) return fast[slot].value;
    LONG i, n = used;
    const char *v;
    for (i = 0; i < n && i < N; i++) {
        if (keys[i] == name) {
            v = vals[i];
            goto found;
        }
    }
    v = getenv(name);
    i = InterlockedIncrement(&used) - 1;
    if (i < N) { vals[i] = v; MemoryBarrier(); keys[i] = name; }
found:
    fast[slot].value = v;
    fast[slot].key = name;
    return v;
}
/* The presentation thread keeps a high-resolution timer for the coarse
 * part of the wait and polls QPC only for the last 120 microseconds. */
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
void xbox_precise_wait_until(LONGLONG deadline)
{
    static _Thread_local LARGE_INTEGER frequency;
    static _Thread_local HANDLE timer;
    static _Thread_local int checked;
    LARGE_INTEGER now;

    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    if (!checked) {
        const char *setting = getenv("RECOMP_FIX_PRESENT_TIMER");
        checked = 1;
        if (!setting || setting[0] != '0')
            timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                           TIMER_MODIFY_STATE | SYNCHRONIZE);
    }
    const LONGLONG margin = frequency.QuadPart * 120 / 1000000;
    for (;;) {
        QueryPerformanceCounter(&now);
        LONGLONG left = deadline - now.QuadPart;
        if (left <= 0) return;
        if (timer) {
            if (left > margin) {
                LARGE_INTEGER relative;
                relative.QuadPart = -(left - margin) * 10000000 / frequency.QuadPart;
                if (relative.QuadPart < 0) {
                    if (SetWaitableTimer(timer, &relative, 0, NULL, NULL, FALSE) &&
                        WaitForSingleObject(timer, INFINITE) == WAIT_OBJECT_0) continue;
                    CloseHandle(timer);
                    timer = NULL;
                }
            }
        } else if (left > margin) {
            /* Un Sleep(1) puede durar un tick completo. Deja correr
             * otros hilos y reserva la espera activa para el final. */
            if (left > frequency.QuadPart / 50) Sleep(1);
            else SwitchToThread();
            continue;
        }
        YieldProcessor();
    }
}
#endif /* _WIN32 */
