/* The game and its launcher work in the screen's real pixels, and their window
 * keeps its size at any Windows display scale (fb_host_window.h). Opens no
 * window. On a screen at 100 % both ways give the same sizes; the awareness is
 * checked anyway. --old: RECOMP_FIX_DPI=0. */
#include "../../../../tools/obiwan_ventana_juego.h"
#include <stdio.h>

static int failures;
static void check(const char *what, long got, long want)
{
    printf("%s %s: %ld, expected %ld\n", got == want ? "ok  " : "FAIL", what, got, want);
    failures += got != want;
}

int main(int argc, char **argv)
{
    int old = argc > 1 && !strcmp(argv[1], "--old"), dpi, scale;
    HMONITOR primary;
    DEVMODEW mode = { 0 };
    POINT origin = { 0, 0 };
    MONITORINFO mi = { sizeof mi };

    obiwan_dpi_init();
    check("awareness", (long)GetAwarenessFromDpiAwarenessContext(GetThreadDpiAwarenessContext()),
          old ? DPI_AWARENESS_UNAWARE : DPI_AWARENESS_PER_MONITOR_AWARE);
    if (!old) check("version 2", AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(),
                                                             DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2), 1);
    primary = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    dpi = obiwan_dpi(primary);
    check("scale left to the process", dpi, old ? 96 : (long)GetDpiForSystem());
    if (GetMonitorInfoW(primary, &mi)) {
        mode.dmSize = sizeof mode;
        if (!old && EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &mode)) {
            check("full screen width", mi.rcMonitor.right - mi.rcMonitor.left, (long)mode.dmPelsWidth);
            check("full screen height", mi.rcMonitor.bottom - mi.rcMonitor.top, (long)mode.dmPelsHeight);
        }
        for (scale = 1; scale <= 8; scale++) {
            RECT r = ventana_marco(L"4:3", scale, 0), edge = { 0, 0, 0, 0 };
            long w, h, k;
            obiwan_window_frame(&edge, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, dpi);
            w = (r.right - r.left) - (edge.right - edge.left);
            h = (r.bottom - r.top) - (edge.bottom - edge.top);
            /* the scale asked for, or the largest smaller one that fits */
            for (k = scale; k > 1 && MulDiv(480 * k, dpi, 96) != h; k--) {}
            check("window height", h, MulDiv(480 * k, dpi, 96));
            check("window width", w, MulDiv(640 * k, dpi, 96));
            check("window fits", k == 1 || (r.right - r.left <= mi.rcWork.right - mi.rcWork.left &&
                                            r.bottom - r.top <= mi.rcWork.bottom - mi.rcWork.top), 1);
        }
    }
    /* Sent to another screen: the size proposed, or all of the screen. A
     * window that is never shown. */
    {
        HWND w = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"", WS_POPUP,
                                 mi.rcMonitor.left + 10, mi.rcMonitor.top + 10, 300, 200, NULL, NULL, NULL, NULL);
        RECT want = { mi.rcMonitor.left + 40, mi.rcMonitor.top + 30, mi.rcMonitor.left + 640, mi.rcMonitor.top + 430 }, r;
        int full;
        for (full = 0; full < 2; full++) {
            RECT to = full ? mi.rcMonitor : want;
            obiwan_dpi_changed(w, &want, full);
            GetWindowRect(w, &r);
            check(full ? "fills the new screen" : "takes the size proposed", EqualRect(&r, &to), !old);
        }
        DestroyWindow(w);
    }
    printf("%d failures\n", failures);
    return failures != 0;
}
