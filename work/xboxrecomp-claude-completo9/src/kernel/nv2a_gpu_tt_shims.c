/*
 * What the Two Towers renderer (nv2a_gpu_tt.c) expects from its own runtime
 * and ours does not have. Values are The Two Towers Recompiled's defaults
 * (video/gfx_menu.c, 81d11ad) with its title-specific extras off: no
 * Ultra texture pack, no options overlay, toasts or banners, no HUD moves.
 *
 * Environment (as in The Two Towers): RECOMP_RENDER_SCALE (1-12),
 * RECOMP_ANISO (1-16), RECOMP_MIPMAPS (0/1), RECOMP_AA (0 off, 1 fxaa,
 * 2/3/4 msaa 2/4/8, 5/6 msaa 4/8 + fxaa), RECOMP_VSYNC (0/1),
 * RECOMP_HW_VP=0 (vertex programs on the CPU), RECOMP_ASPECT (4:3 default),
 * RECOMP_SHOW_FPS (0 off, 1/2 frame counter top left/right; see below).
 */
#if defined(_WIN32)
#include <windows.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "gpu_tt/video/gfx_menu.h"
#pragma comment(lib, "gdi32.lib")   /* the frame counter (xbox_BannerRender) */

/* ---- options (gfx_menu.c) ---- */

volatile long xbox_gfx_rev = 1;
volatile int xbox_frontend_hint = -1;
/* (Claude completo-9, 2026-12-12, issue #9) 1 from a first boot until the
 * title opens its next Flash movie: the LucasArts logo (obiwan_frontend_boot
 * in the port's desbloqueo.c sets it, kernel_bridge.c clears it). The
 * presenter shows it without side panels. */
volatile int xbox_boot_logo;

/* (0.6.0) How polished the floors of each level are, for the optional
 * reflections (nv2a_d3d11_light.inc). The picture does not say what a floor is
 * made of, so it is told here: the levels left out are earth, sand, grass or
 * rock, or already draw their own mirrored floor or water. A level is known by
 * the first file the title opens for it, d:\data\levels\chapter_n\...\lXX_Y.tan. */
volatile int xbox_floor_shine;
void xbox_level_opened(const char *path)
{
    static const struct { const char *level; int shine; } floors[] = {
        { "l01_1", 100 },    /* The Shadows of Coruscant */
        { "l01_4", 80 },     /* The Informant */
        { "l01_8", 100 },    /* Secret of the Black Heth */
        { "l02_4", 60 },     /* Escape! */
        { "l03_2", 100 },    /* Betrayal */
        { "l03_4", 80 },     /* Stowaway */
        { "l05_4", 50 },     /* Grounded! */
        { "l05_6", 100 },    /* Valuable Assistance */
    };
    size_t n = strlen(path), i;
    const char *name;
    if (n < 12 || _stricmp(path + n - 4, ".tan") || !(name = strrchr(path, '\\'))) return;
    xbox_floor_shine = 0;
    for (i = 0; i < sizeof floors / sizeof *floors; i++)
        if (!_strnicmp(name + 1, floors[i].level, strlen(floors[i].level))) xbox_floor_shine = floors[i].shine;
}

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
    case GFX_CONTACT: return env_int("RECOMP_GFX_CONTACT", 0, 0, 3);   /* (2026-12-22) contact shadows */
    case GFX_GLOW: return env_int("RECOMP_GFX_GLOW", 0, 0, 3);   /* (2026-12-22) glow of bright things */
    case GFX_BOUNCE: return env_int("RECOMP_GFX_BOUNCE", 0, 0, 3);   /* (2026-12-22) bright things light what is near */
    case GFX_REFLECT: return env_int("RECOMP_GFX_REFLECT", 0, 0, 3);   /* (0.6.0) polished floors */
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

/* (Claude, 0.5.6) Optional frame counter in a top corner, like the FPS
 * overlays of other recompiled ports. RECOMP_SHOW_FPS=1 puts it top left,
 * 2 top right; unset or 0 draws nothing and the picture stays as before.
 * The D3D11 presenter calls xbox_BannerRender once per shown frame
 * (nv2a_d3d11.inc, after the menus and toasts), so the time between calls
 * is the frame time. Twice a second "N FPS | max M ms" (frames shown in the
 * window, longest frame in it) is drawn with GDI into a small bitmap; the
 * presenter uploads it again only when its version changes. The window
 * title already shows FPS, but only in a window. */
static int s_fps_corner = -1;
static struct {
    LARGE_INTEGER freq, last, window;
    unsigned frames, ver;
    double worst_ms;
    int font_h, w, h;
    uint32_t *px;
    HDC dc;
    HBITMAP bmp;
    HFONT font;
    char text[64];   /* what the bitmap says (the test reads it) */
} s_fps;

static int fps_corner(void)
{
    if (s_fps_corner < 0) s_fps_corner = env_int("RECOMP_SHOW_FPS", 0, 0, 2);
    return s_fps_corner;
}

/* Draws the text into s_fps.px: white letters on a translucent black box,
 * colours not premultiplied (the presenter blends SRC_ALPHA). */
static int fps_draw(const char *text, int sch)
{
    int font_h = sch / 36, i, n;
    SIZE size;
    RECT rc;
    if (font_h < 14) font_h = 14;
    if (font_h > 64) font_h = 64;
    if (!s_fps.dc) {
        s_fps.dc = CreateCompatibleDC(NULL);
        if (!s_fps.dc) return 0;
    }
    if (font_h != s_fps.font_h) {
        BITMAPINFO bi;
        void *bits = NULL;
        HFONT font = CreateFontA(-font_h, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                                 FIXED_PITCH | FF_MODERN, "Consolas");
        if (!font) return 0;
        SelectObject(s_fps.dc, font);
        if (s_fps.font) DeleteObject(s_fps.font);
        s_fps.font = font;
        /* One size for every value: the texture is made once per font. */
        if (!GetTextExtentPoint32A(s_fps.dc, "9999 FPS | max 999.9 ms", 23, &size)) return 0;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = size.cx + font_h;
        bi.bmiHeader.biHeight = -(size.cy + font_h / 3);   /* top-down */
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        {
            HBITMAP bmp = CreateDIBSection(s_fps.dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
            if (!bmp || !bits) { if (bmp) DeleteObject(bmp); s_fps.font_h = 0; return 0; }
            SelectObject(s_fps.dc, bmp);
            if (s_fps.bmp) DeleteObject(s_fps.bmp);
            s_fps.bmp = bmp;
        }
        s_fps.px = (uint32_t *)bits;
        s_fps.w = bi.bmiHeader.biWidth;
        s_fps.h = -bi.bmiHeader.biHeight;
        s_fps.font_h = font_h;
        SetBkMode(s_fps.dc, TRANSPARENT);
        SetTextColor(s_fps.dc, RGB(255, 255, 255));
    }
    n = s_fps.w * s_fps.h;
    memset(s_fps.px, 0, (size_t)n * 4);
    rc.left = 0; rc.top = 0; rc.right = s_fps.w; rc.bottom = s_fps.h;
    DrawTextA(s_fps.dc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    for (i = 0; i < n; i++) {
        /* green = how much of the pixel the letters cover (greyscale AA) */
        unsigned cover = (s_fps.px[i] >> 8) & 0xFF, box = 150;
        unsigned alpha = cover + (255 - cover) * box / 255;
        unsigned colour = alpha ? cover * 255 / alpha : 0;
        s_fps.px[i] = (alpha << 24) | (colour << 16) | (colour << 8) | colour;
    }
    return 1;
}

int xbox_BannerRender(int scw, int sch, const uint32_t **px, int *w, int *h, unsigned *ver, int *x, int *y)
{
    LARGE_INTEGER now;
    int corner = fps_corner();
    if (!corner) return 0;
    QueryPerformanceCounter(&now);
    if (!s_fps.freq.QuadPart) {
        QueryPerformanceFrequency(&s_fps.freq);
        s_fps.last = s_fps.window = now;
        return 0;
    }
    {
        double ms = (double)(now.QuadPart - s_fps.last.QuadPart) * 1000.0 / (double)s_fps.freq.QuadPart;
        s_fps.last = now;
        s_fps.frames++;
        if (ms > s_fps.worst_ms) s_fps.worst_ms = ms;
    }
    if (now.QuadPart - s_fps.window.QuadPart >= s_fps.freq.QuadPart / 2) {
        double secs = (double)(now.QuadPart - s_fps.window.QuadPart) / (double)s_fps.freq.QuadPart;
        double fps = secs > 0 ? s_fps.frames / secs : 0;
        if (fps > 9999) fps = 9999;
        if (s_fps.worst_ms > 999.9) s_fps.worst_ms = 999.9;
        snprintf(s_fps.text, sizeof s_fps.text, "%.0f FPS | max %.1f ms", fps, s_fps.worst_ms);
        if (fps_draw(s_fps.text, sch)) s_fps.ver++;
        s_fps.window = now;
        s_fps.frames = 0;
        s_fps.worst_ms = 0;
    }
    if (!s_fps.ver || !s_fps.px) return 0;
    *px = s_fps.px; *w = s_fps.w; *h = s_fps.h; *ver = s_fps.ver;
    *x = corner == 1 ? s_fps.font_h / 2 : scw - s_fps.w - s_fps.font_h / 2;
    *y = s_fps.font_h / 2;
    if (*x < 0) *x = 0;
    return 1;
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
