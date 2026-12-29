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
#include <string.h>
#include "recomp_types.h"
#include "guest_ram.h"

extern volatile uint64_t g_ws_cam_tick;
extern volatile int xbox_opening_crawl;
#ifdef _WIN32
extern volatile int xbox_frontend_hint;
#endif
extern float xbox_GfxAspect(void);
extern int xbox_RecompFix(const char *name);
void obiwan_fov_orig(void);
void obiwan_proj_orig(void);
void obiwan_frustum_orig(void);
void sub_00036750(void);
void obiwan_letterbox_orig(void);
void sub_0007F550(void);
void sub_0002F7A0(void);
void sub_00118540(void);

#define MAIN_VIEW_RET 0x0020BA48u /* Projection built from the active camera. */
#define MAIN_FRUSTUM_RET 0x0020BA83u /* The same camera builds its culling planes. */

static RECOMP_TLS int pan_on = -1, pan_log, pan_cutscene_fill, pan_menu_fix;
static RECOMP_TLS float pan_r, fov_scale, distance_scale;

/* Development only, while a recording is played back (tas.c). What the camera
 * counts as visible also decides which characters move, so a game recorded at
 * 4:3 drifts on a wide picture. RECOMP_TAS_VISTA=1 widens only what is drawn. */
static RECOMP_TLS int pan_view;

static float camera_scale(const char *name, unsigned min, unsigned max)
{
    const char *value = getenv(name);
    char *end;
    unsigned long percent;
    if (!value || !*value) return 1.0f;
    percent = strtoul(value, &end, 10);
    if (*end || percent < min || percent > max) return 1.0f;
    return (float)percent / 100.0f;
}

static void pan_init(void)
{
    const char *f, *film, *l;
    if (pan_on >= 0) return;
    f = getenv("RECOMP_FIX_PANORAMICA");
    l = getenv("RECOMP_PANORAMICA_LOG");
    pan_log = l && l[0] == '1';
    film = getenv("RECOMP_MOVIE_FILL");
    pan_cutscene_fill = film && (!strcmp(film, "1") || !strcmp(film, "2"));
    pan_r = xbox_GfxAspect() / (4.0f / 3.0f);
    pan_on = !(f && f[0] == '0') && pan_r > 1.005f && pan_r < 4.5f;
    fov_scale = camera_scale("RECOMP_FOV_PERCENT", 60, 150);
    distance_scale = camera_scale("RECOMP_DRAW_DISTANCE_PERCENT", 50, 200);
    pan_menu_fix = xbox_RecompFix("MENU_CAMERA");
    if (getenv("RECOMP_TAS_REPRODUCIR") && (f = getenv("RECOMP_TAS_VISTA")) != NULL) pan_view = !strcmp(f, "1");
}

/* Claude completo-9 (2026-12-07), issue #9 (the menu and the LucasArts logo
 * in widescreen). Since 0.5.0 the presenter shows every front-end frame
 * (xbox_frontend_hint == 1) at 4:3, as on the Xbox, while this file still
 * opened the angle of the 3D drawn there (the logo, the city behind the
 * menus): the picture then held the wider view squeezed into 4:3, with
 * whatever the authors kept off screen at its sides. The front end now keeps
 * the authored camera, like the opening crawl. Gameplay runs in a relaunched
 * process (NextLevel reboots the title), where the hint is never 1.
 * RECOMP_FIX_MENU_CAMERA=0 widens there again (0.5.0).
 * Test: xboxrecomp-claude-completo9/tests/panoramica_menu. */
static int pan_front_end(void)
{
#ifdef _WIN32
    return pan_menu_fix && xbox_frontend_hint == 1;
#else
    return 0;
#endif
}

/* The USA XBE keeps its COpeningCrawl instance at 0x49B864. The
 * OpeningCrawlOn/Off script handlers set/clear its active byte at +0x10.
 * Use the authored camera and clip distance for this staged scene. */
static int opening_crawl_active(void)
{
    uint32_t overlay = MEM32(0x49B864u);
    return overlay >= 0x10000u && overlay <= GUEST_RAM_END - 0x74u &&
           MEM32(overlay) == 0x003C1214u &&
           MEM8(overlay + 0x10u) != 0;
}

/* Half angle h*k (radians) is widened only well inside a quarter turn. */
static int pan_ok(float h, float k) { return k > 0.0f && h > 0.0f && h * k < 1.5f; }

void sub_0002F7A0(void)
{
    static RECOMP_TLS unsigned long calls;
    uint32_t cam;
    float k, h;
    pan_init();
    if ((!pan_on && !pan_log && fov_scale == 1.0f) || opening_crawl_active() || pan_front_end()) {
        obiwan_fov_orig();
        return;
    }
    cam = g_ecx;
    k = MEMF(0x3BBD90) * MEMF(0x48BE90);   /* units -> half angle in radians */
    h = MEMF(g_esp + 4);
    if (pan_log && (++calls < 40 || (calls & (calls - 1)) == 0))
        fprintf(stderr, "  [PANORAMICA] fov %lu cam %08X ret %08X h %g v %g k %g r %g\n", calls,
                (unsigned)cam, (unsigned)MEM32(g_esp), (double)h, (double)MEMF(g_esp + 8), (double)k, (double)pan_r);
    obiwan_fov_orig();
    if ((pan_on || fov_scale != 1.0f) && pan_ok(h, k)) {
        float horizontal_scale = fov_scale * (pan_on && !pan_view ? pan_r : 1.0f);
        MEMF(cam + 0x3C) /= horizontal_scale;
        MEMF(cam + 0x44) /= horizontal_scale;
    }
    if (fov_scale != 1.0f && pan_ok(MEMF(cam + 0x48), k)) {
        MEMF(cam + 0x4C) /= fov_scale;
        MEMF(cam + 0x54) /= fov_scale;
    }
}

/* Distance is relative to each scene's far plane. Preserve the original
 * near plane and special values used by nonstandard projections. */
static float camera_far(float near_plane, float far_plane)
{
    if (distance_scale == 1.0f || !isfinite(near_plane) || !isfinite(far_plane) ||
        near_plane < 0.0f || far_plane <= near_plane)
        return far_plane;
    return near_plane + (far_plane - near_plane) * distance_scale;
}

void sub_00118540(void)
{
    static RECOMP_TLS unsigned long calls;
    static RECOMP_TLS float last_h, last_v, last_k, adjusted_h, adjusted_v;
    pan_init();
    if (MEM32(g_esp) == MAIN_VIEW_RET) {
        xbox_opening_crawl = opening_crawl_active();
        if (xbox_opening_crawl || pan_front_end()) {
            obiwan_proj_orig();
            return;
        }
        float h = MEMF(g_esp + 4);
        float v = MEMF(g_esp + 8);
        float k = MEMF(0x4C4794) * MEMF(0x3BBD90);
        float near_plane = MEMF(g_esp + 12);
        float far_plane = MEMF(g_esp + 16);
        if (pan_on || fov_scale != 1.0f) {
            if (h != last_h || v != last_v || k != last_k) {
                last_h = h;
                last_v = v;
                last_k = k;
                adjusted_h = pan_ok(h, k) ?
                    atanf(tanf(h * k) * fov_scale * (pan_on ? pan_r : 1.0f)) / k : h;
                adjusted_v = fov_scale != 1.0f && pan_ok(v, k) ?
                    atanf(tanf(v * k) * fov_scale) / k : v;
            }
            MEMF(g_esp + 4) = adjusted_h;
            MEMF(g_esp + 8) = adjusted_v;
            if (pan_on && pan_ok(h, k)) g_ws_cam_tick++;
        }
        MEMF(g_esp + 16) = camera_far(near_plane, far_plane);
        if (pan_log && (++calls < 40 || (calls & (calls - 1)) == 0))
            fprintf(stderr, "  [PANORAMICA] proj %lu h %g v %g -> %g %g near %g far %g -> %g\n",
                    calls, (double)h, (double)v, (double)MEMF(g_esp + 4), (double)MEMF(g_esp + 8),
                    (double)near_plane, (double)far_plane, (double)MEMF(g_esp + 16));
    }
    obiwan_proj_orig();
}

void sub_00036750(void)
{
    /* The guest callee pops this copy of the arguments (ret 16). */
    if (MEM32(g_esp) == MAIN_FRUSTUM_RET) {
        pan_init();
        if (distance_scale != 1.0f && !xbox_opening_crawl)
            MEMF(g_esp + 8) = camera_far(MEMF(g_esp + 4), MEMF(g_esp + 8));
    }
    obiwan_frustum_orig();
}

/* CLetterboxOverlay::Render, vtable 0x3C1188 slot 4. This method only
 * paints the two opaque rectangles over the already rendered cutscene.
 * Keep the original projection and the rest of the cinematic overlays. */
void sub_0007F550(void)
{
    pan_init();
    if (pan_on && pan_cutscene_fill && g_ws_cam_tick != 0) {
        g_esp += 4;   /* thiscall with no stack arguments */
        return;
    }
    obiwan_letterbox_orig();
}
