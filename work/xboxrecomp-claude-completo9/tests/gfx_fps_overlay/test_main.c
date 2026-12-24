/* gfx_fps_overlay: the optional frame counter (RECOMP_SHOW_FPS) that
 * src/kernel/nv2a_gpu_tt_shims.c draws through xbox_BannerRender. */
#include "nv2a_gpu_tt_shims.c"

size_t xbox_GetMappedSize(void) { return 64u << 20; }

static int failures;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) failures++;
}

static void reset(const char *value)
{
    _putenv_s("RECOMP_SHOW_FPS", value ? value : "");
    s_fps_corner = -1;
    s_fps.freq.QuadPart = 0;
    s_fps.frames = 0;
    s_fps.worst_ms = 0;
    s_fps.ver = 0;
}

/* Calls the presenter's hook every `ms` for `count` frames; returns the last answer. */
static int frames(int count, int ms, int scw, int sch, const uint32_t **px, int *w, int *h, unsigned *ver, int *x, int *y)
{
    int i, r = 0;
    for (i = 0; i < count; i++) {
        r = xbox_BannerRender(scw, sch, px, w, h, ver, x, y);
        if (ms) Sleep((DWORD)ms);
    }
    return r;
}

int main(void)
{
    const uint32_t *px = NULL; int w = 0, h = 0, x = -1, y = -1, i, opaque = 0, box = 0, clear = 0;
    unsigned ver = 0, ver1;

    reset(NULL);
    check(!frames(40, 15, 1920, 1080, &px, &w, &h, &ver, &x, &y), "unset: nothing drawn");
    reset("0");
    check(!frames(40, 15, 1920, 1080, &px, &w, &h, &ver, &x, &y), "0: nothing drawn");
    reset("abc");
    check(!frames(40, 15, 1920, 1080, &px, &w, &h, &ver, &x, &y), "junk value: nothing drawn");

    reset("1");
    check(!frames(10, 10, 1920, 1080, &px, &w, &h, &ver, &x, &y), "1: nothing before the first half second");
    check(frames(50, 10, 1920, 1080, &px, &w, &h, &ver, &x, &y), "1: counter after half a second");
    check(px && w > 100 && h > 20 && w < 1920 / 2 && h < 1080 / 8, "1: small bitmap");
    check(x == s_fps.font_h / 2 && y == s_fps.font_h / 2, "1: top left corner");
    check(ver >= 1, "1: version set");
    for (i = 0; px && i < w * h; i++) {
        unsigned a = px[i] >> 24, c = px[i] & 0xFF;
        if (a == 255 && c == 255) opaque++;
        else if (a == 150 && c == 0) box++;
        else if (a < 150) clear++;
    }
    printf("  %dx%d: %d white, %d box, %d below the box\n", w, h, opaque, box, clear);
    check(opaque > 50 && box > w * h / 2 && clear == 0, "1: white text on a translucent box");
    ver1 = ver;
    check(frames(60, 10, 1920, 1080, &px, &w, &h, &ver, &x, &y) && ver > ver1, "1: text redrawn twice a second");

    reset("2");
    frames(60, 10, 1920, 1080, &px, &w, &h, &ver, &x, &y);
    check(x + w + s_fps.font_h / 2 == 1920 && y == s_fps.font_h / 2, "2: top right corner");
    {
        int w1 = w, h1 = h;
        frames(60, 10, 3840, 2160, &px, &w, &h, &ver, &x, &y);
        check(w > w1 && h > h1 && x + w + s_fps.font_h / 2 == 3840, "2: larger at 2160 lines");
    }

    /* The text gives the frames of the window and its longest frame. */
    reset("1");
    ver = 0;
    frames(1, 0, 1280, 720, &px, &w, &h, &ver, &x, &y);
    while (!ver) {
        double fps = 0, worst = 0;
        frames(1, 10, 1280, 720, &px, &w, &h, &ver, &x, &y);
        if (s_fps.frames == 5) { Sleep(150); }
        if (ver && sscanf(s_fps.text, "%lf FPS | max %lf ms", &fps, &worst) == 2) {
            printf("  text: %s\n", s_fps.text);
            check(worst >= 140 && worst < 400, "text: longest frame of the window");
            check(fps > 5 && fps < 100, "text: frames per second of the window");
        }
    }
    check(s_fps.text[0] != 0, "text: checked");
    printf("%s\n", failures ? "FAILED" : "ALL PASS");
    return failures ? 1 : 0;
}
