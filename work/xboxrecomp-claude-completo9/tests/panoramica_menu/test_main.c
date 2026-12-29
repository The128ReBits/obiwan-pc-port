/* Issue #9 (the menu and the LucasArts logo in widescreen), offline.
 *
 * Compiles the port's own panoramica.c and desbloqueo.c over a fake guest
 * memory and plays the order of a boot: main() -> the logo (drawn by
 * LoadOptionalStartupBundle before the front end) -> RunFrontEndFlow (the
 * menus) -> a level, and then a relaunched process (every level change).
 * Each "frame" is what the game does with its camera: 0x2F7A0 stores the
 * angles, then the main view hands them to the projection builder 0x118540.
 *
 *   panoramica_menu_test         the fix: the logo and the menus keep the
 *                                authored 4:3 camera, the levels are widened
 *   panoramica_menu_test --old   with RECOMP_FIX_MENU_CAMERA=0 and
 *                                RECOMP_FIX_BOOT_MENU=0: 0.5.0, where the logo
 *                                and the menus were drawn with the widened
 *                                camera (Leo's report). */
#include "recomp_types.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define GUEST_SIZE 0x500000u
#define STACK 0x00100000u
#define CAM 0x00200000u
#define H 60.0f /* horizontal angle in the game's units (degrees x2 here) */
#define V 45.0f

uint32_t g_esp, g_ecx;
uint8_t *guest;
volatile uint64_t g_ws_cam_tick;
volatile int xbox_opening_crawl;
volatile int xbox_frontend_hint = -1; /* as in nv2a_gpu_tt_shims.c */
volatile int xbox_boot_logo;          /* as in nv2a_gpu_tt_shims.c */

float xbox_GfxAspect(void) { return 16.0f / 9.0f; }
size_t xbox_GetMappedSize(void) { return GUEST_SIZE; }

int xbox_RecompFix(const char *name)
{
    char var[64];
    const char *v;
    snprintf(var, sizeof var, "RECOMP_FIX_%s", name);
    v = getenv(var);
    return !(v && *v == '0');
}

/* 0x2F7A0 as read in the generated code: the angles at +0x38/+0x48 and
 * 1/tan of each half angle at +0x3C/+0x4C, times the half viewport at
 * +0x44/+0x54. */
void obiwan_fov_orig(void)
{
    uint32_t cam = g_ecx;
    float k = MEMF(0x3BBD90) * MEMF(0x48BE90);
    float h = MEMF(g_esp + 4), v = MEMF(g_esp + 8);
    MEMF(cam + 0x38) = h;
    MEMF(cam + 0x3C) = 1.0f / tanf(h * k);
    MEMF(cam + 0x44) = 320.0f / tanf(h * k);
    MEMF(cam + 0x48) = v;
    MEMF(cam + 0x4C) = 1.0f / tanf(v * k);
    MEMF(cam + 0x54) = 240.0f / tanf(v * k);
}

static float seen_h, seen_v;
void obiwan_proj_orig(void)
{
    seen_h = MEMF(g_esp + 4);
    seen_v = MEMF(g_esp + 8);
}
void obiwan_frustum_orig(void) {}
void obiwan_letterbox_orig(void) {}
void obiwan_lps_orig(void) {}

/* The code under test. */
#include "../../../obiwan-claude-completo/src/panoramica.c"
#include "../../../obiwan-claude-completo/src/desbloqueo.c"

struct shot {
    float proj_h, proj_v, cot;
    int ticked;
};

static struct shot frame(void)
{
    struct shot s;
    uint64_t before = g_ws_cam_tick;
    g_esp = STACK;
    g_ecx = CAM;
    MEM32(g_esp) = 0x0020B9A0u; /* some caller inside 0x20B940 */
    MEMF(g_esp + 4) = H;
    MEMF(g_esp + 8) = V;
    sub_0002F7A0();
    s.cot = MEMF(CAM + 0x3C);
    MEM32(g_esp) = MAIN_VIEW_RET;
    MEMF(g_esp + 4) = H;
    MEMF(g_esp + 8) = V;
    MEMF(g_esp + 12) = 1.0f;
    MEMF(g_esp + 16) = 1000.0f;
    sub_00118540();
    s.proj_h = seen_h;
    s.proj_v = seen_v;
    s.ticked = g_ws_cam_tick != before;
    return s;
}

static int hint_in_rfe = -99;
static struct shot menu_shot;
void obiwan_rfe_orig(void)
{
    hint_in_rfe = xbox_frontend_hint;
    menu_shot = frame(); /* the city behind the menus */
}

static int fails;
static float wide_h, cot_authored, cot_wide;

static void expect(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) fails++;
}

static int close_to(float a, float b) { return fabsf(a - b) <= 1e-4f * fabsf(b) + 1e-5f; }

static int is_wide(struct shot s)
{
    return close_to(s.proj_h, wide_h) && close_to(s.proj_v, V) && close_to(s.cot, cot_wide) && s.ticked;
}

static int is_authored(struct shot s)
{
    return close_to(s.proj_h, H) && close_to(s.proj_v, V) && close_to(s.cot, cot_authored) && !s.ticked;
}

static void show(const char *what, struct shot s)
{
    printf("     %-28s proj h %.3f v %.3f  1/tan %.4f  %s\n", what, (double)s.proj_h, (double)s.proj_v,
           (double)s.cot, s.ticked ? "widened" : "authored");
}

int main(int argc, char **argv)
{
    int old = argc > 1 && !strcmp(argv[1], "--old");
    float k, r;
    struct shot s;

    guest = (uint8_t *)calloc(GUEST_SIZE, 1);
    if (!guest) return 2;
    k = (float)(0.5 * M_PI / 180.0); /* units -> half angle in radians */
    MEMF(0x3BBD90) = 1.0f;
    MEMF(0x48BE90) = k;
    MEMF(0x4C4794) = k;
    r = xbox_GfxAspect() / (4.0f / 3.0f);
    wide_h = atanf(tanf(H * k) * r) / k;
    cot_authored = 1.0f / tanf(H * k);
    cot_wide = cot_authored / r;
    _putenv_s("RECOMP_LAUNCH_PAGE", ""); /* a first boot */
    printf("%s; 16:9, widened h = %.3f\n", old ? "switches off (0.5.0)" : "fix on", (double)wide_h);

    /* main(), before the title starts. */
    obiwan_frontend_boot();
    expect(xbox_frontend_hint == (old ? -1 : 1),
           old ? "first boot: hint left at -1 (0.5.0)" : "first boot: counts as front end");

    /* The LucasArts logo, drawn by LoadOptionalStartupBundle before
     * StartFrontEnd reaches RunFrontEndFlow. */
    s = frame();
    show("logo", s);
    expect(old ? is_wide(s) : is_authored(s),
           old ? "logo: widened camera (the bug)" : "logo: authored 4:3 camera");

    /* The menus. */
    RunFrontEndFlow();
    show("menu", menu_shot);
    expect(hint_in_rfe == 1, "RunFrontEndFlow: hint 1 inside");
    expect(old ? is_wide(menu_shot) : is_authored(menu_shot),
           old ? "menu: widened camera in a 4:3 frame (the bug)" : "menu: authored 4:3 camera");
    expect(xbox_frontend_hint == 0, "after the front end: hint 0");

    /* A level in the same process. */
    s = frame();
    show("level", s);
    expect(is_wide(s), "level: widened camera");

    /* A relaunched process (RECOMP_LAUNCH_PAGE kept by title_relaunch). */
    xbox_frontend_hint = -1;
    _putenv_s("RECOMP_LAUNCH_PAGE", "00");
    obiwan_frontend_boot();
    expect(xbox_frontend_hint == -1, "relaunched process: hint untouched");
    s = frame();
    show("relaunched level", s);
    expect(is_wide(s), "relaunched level: widened camera");

    printf(fails ? "FAILED %d\n" : "all passed\n", fails);
    return fails != 0;
}
