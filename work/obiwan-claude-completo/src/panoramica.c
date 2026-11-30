/* Real widescreen (2026-11-29). On a picture wider than 4:3 the horizontal
 * angle of the game's view is opened so that its tangent grows by
 * aspect/(4/3) and the vertical one is kept: the same image as on the Xbox,
 * with more on both sides instead of stretched. The renderer already draws
 * the wider surface (g_rsx) and shows 3D frames wide once g_ws_cam_tick is
 * set; the 2D HUD and text stay at 4:3 proportions.
 *
 * Where it is done (read in the generated code):
 *  - 0x2F7A0 (thiscall: ecx = camera, [esp+4] horizontal and [esp+8]
 *    vertical angle in the game's units) stores the angles at +0x38/+0x48
 *    and 1/tan of each half angle at +0x3C/+0x4C, times the half viewport
 *    at +0x44/+0x54; those are what the culling and the screen-space code
 *    use.
 *  - Every frame 0x20B940 hands +0x38/+0x48 to the device's projection
 *    builder 0x118540 (vtable 0x3C6704, slot 0x4C; it calls back to
 *    0x20BA48), which turns them into the projection matrix.
 *
 * The first version widened the angle given to 0x2F7A0, so +0x38 held the
 * widened value. In Theed (L01_1), after the first door, the picture opened
 * further and further until it was white and streaked; with
 * RECOMP_FIX_PANORAMICA=0 the same walk stays right (measured). The game
 * reads +0x38 back every frame (0x20B940); the likeliest cause, not traced
 * to the exact code, is a path that hands that already widened angle to
 * 0x2F7A0 again. Now +0x38 keeps the game's own angle: the widening is applied to
 * the two places that draw and cull, 1/tan at +0x3C/+0x44 after 0x2F7A0,
 * and the angle given to the projection builder only on the main view's
 * call. Neither feeds back into what the game stores, so nothing can widen
 * twice.
 *
 * The idea of widening the camera comes from Star Wars: Obi Comp
 * (onedeck-launcher/star-wars-obi-comp); this code is ours.
 *
 * The generated functions keep their bodies: CMake compiles the files that
 * hold them with sub_0002F7A0 renamed to obiwan_fov_orig and sub_00118540 to
 * obiwan_proj_orig, so every direct call and the dispatch table reach these
 * wrappers. RECOMP_FIX_PANORAMICA=0 turns it off (the old 4:3 picture,
 * stretched by the renderer on a wide aspect). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"

extern volatile uint64_t g_ws_cam_tick;
extern float xbox_GfxAspect(void);
void obiwan_fov_orig(void);
void obiwan_proj_orig(void);
void sub_0002F7A0(void);
void sub_00118540(void);

#define MAIN_VIEW_RET 0x0020BA48u   /* 0x20B940's call to the projection builder */

static int pan_on = -1, pan_log;
static float pan_r;

static void pan_init(void)
{
    const char *f, *l;
    if (pan_on >= 0) return;
    f = getenv("RECOMP_FIX_PANORAMICA");
    l = getenv("RECOMP_PANORAMICA_LOG");
    pan_log = l && l[0] == '1';
    pan_r = xbox_GfxAspect() / (4.0f / 3.0f);
    pan_on = !(f && f[0] == '0') && pan_r > 1.005f && pan_r < 4.5f;
}

/* Half angle h*k (radians) is widened only well inside a quarter turn. */
static int pan_ok(float h, float k) { return k > 0.0f && h > 0.0f && h * k < 1.5f; }

void sub_0002F7A0(void)
{
    static unsigned long calls;
    uint32_t cam = g_ecx;
    float k, h;
    pan_init();
    calls++;
    k = MEMF(0x3BBD90) * MEMF(0x48BE90);   /* units -> half angle in radians */
    h = MEMF(g_esp + 4);
    if (pan_log && (calls < 40 || (calls & (calls - 1)) == 0))
        fprintf(stderr, "  [PANORAMICA] fov %lu cam %08X ret %08X h %g v %g k %g r %g\n", calls,
                (unsigned)cam, (unsigned)MEM32(g_esp), (double)h, (double)MEMF(g_esp + 8), (double)k, (double)pan_r);
    obiwan_fov_orig();
    if (pan_on && pan_ok(h, k)) {
        MEMF(cam + 0x3C) /= pan_r;   /* 1/tan(h') = 1/(tan(h) * r) */
        MEMF(cam + 0x44) /= pan_r;
        g_ws_cam_tick++;
    }
}

void sub_00118540(void)
{
    static unsigned long calls;
    pan_init();
    calls++;
    if (pan_on && MEM32(g_esp) == MAIN_VIEW_RET) {
        float k = MEMF(0x4C4794) * MEMF(0x3BBD90);   /* the builder's own units -> half angle */
        float h = MEMF(g_esp + 4);
        if (pan_log && (calls < 40 || (calls & (calls - 1)) == 0))
            fprintf(stderr, "  [PANORAMICA] proj %lu h %g v %g k %g\n", calls, (double)h, (double)MEMF(g_esp + 8), (double)k);
        if (pan_ok(h, k)) {
            MEMF(g_esp + 4) = atanf(tanf(h * k) * pan_r) / k;   /* the caller's copy, popped by the callee */
            g_ws_cam_tick++;
        }
    }
    obiwan_proj_orig();
}
