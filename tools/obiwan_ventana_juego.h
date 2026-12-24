/* The launcher owns the top-level window across the game's Xbox reboots.
 * Each game process supplies an ordinary child window for its swap chain. */
#include "../work/xboxrecomp-claude-completo9/src/video/fb_host_window.h"

typedef struct {
    HANDLE ready, thread, job;
    HWND hwnd, view;
    RECT windowed;
    int fullscreen;
} VentanaJuego;

/* Issue #11 (2026-12-08): the host may change how Windows frames the window
 * (the settings tool asks for rounded corners and a coloured border, which
 * Windows 11 keeps drawing on a borderless window that fills the monitor).
 * Called with the new mode before the style and size change. */
#ifndef VENTANA_MODO_CAMBIADO
#define VENTANA_MODO_CAMBIADO(hwnd, fullscreen) ((void)(hwnd), (void)(fullscreen))
#endif

typedef struct { unsigned remaining; HMONITOR found; } VentanaMonitor;

static BOOL CALLBACK ventana_buscar_monitor(HMONITOR monitor, HDC dc, LPRECT bounds, LPARAM data)
{
    VentanaMonitor *pick = (VentanaMonitor *)data;
    (void)dc; (void)bounds;
    if (--pick->remaining) return TRUE;
    pick->found = monitor;
    return FALSE;
}

static int ventana_env_numero(const wchar_t *key, int fallback, int min, int max)
{
    wchar_t value[24], *end;
    DWORD n = GetEnvironmentVariableW(key, value, ARRAYSIZE(value));
    long v;
    if (!n || n >= ARRAYSIZE(value)) return fallback;
    v = wcstol(value, &end, 10);
    return end != value && !*end && v >= min && v <= max ? (int)v : fallback;
}

static RECT ventana_marco(const wchar_t *value, int scale, unsigned monitor)
{
    wchar_t *end;
    float aspect = 4.0f / 3.0f;
    VentanaMonitor pick = { monitor, NULL };
    MONITORINFO mi = { sizeof mi };
    RECT desktop, frame;
    int dpi;
    if (*value) {
        float width = (float)wcstod(value, &end);
        float height = *end == L':' ? (float)wcstod(end + 1, &end) : 1.0f;
        if (!*end && height > 0 && width / height >= 4.0f / 3.0f && width / height < 6.0f)
            aspect = width / height;
    }
    if (pick.remaining) EnumDisplayMonitors(NULL, NULL, ventana_buscar_monitor, (LPARAM)&pick);
    if (!pick.found) {
        POINT origin = { 0, 0 };
        pick.found = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    }
    if (GetMonitorInfoW(pick.found, &mi)) desktop = mi.rcWork;
    else SetRect(&desktop, 0, 0, 1920, 1080);
    dpi = obiwan_dpi(pick.found);
    for (;;) {
        LONG h = MulDiv(480 * scale, dpi, 96), w = (LONG)(h * aspect + 0.5f);
        SetRect(&frame, 0, 0, w, h);
        obiwan_window_frame(&frame, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, dpi);
        if (scale <= 1 || (frame.right - frame.left <= desktop.right - desktop.left &&
                          frame.bottom - frame.top <= desktop.bottom - desktop.top))
            break;
        scale--;
    }
    OffsetRect(&frame, (desktop.left + desktop.right - frame.left - frame.right) / 2,
                       (desktop.top + desktop.bottom - frame.top - frame.bottom) / 2);
    return frame;
}

static RECT ventana_inicio(int *fullscreen)
{
    wchar_t value[32] = L"";
    DWORD n = GetEnvironmentVariableW(L"RECOMP_ASPECT", value, ARRAYSIZE(value));
    if (n >= ARRAYSIZE(value)) value[0] = 0;
    *fullscreen = ventana_env_numero(L"RECOMP_FULLSCREEN", 0, 0, 1);
    return ventana_marco(value, ventana_env_numero(L"RECOMP_WINDOW_SCALE", 2, 1, 8),
                         (unsigned)ventana_env_numero(L"RECOMP_MONITOR", 0, 0, 8));
}

static void ventana_ajustar_vista(HWND hwnd, HWND view)
{
    if (view && !IsIconic(hwnd)) PostMessageW(view, OBIWAN_HOST_RESIZE, 0, 0);
}

static void ventana_pantalla_completa(VentanaJuego *v)
{
    HWND hwnd = v->hwnd;
    RECT target = v->windowed;
    LONG_PTR style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    if (!v->fullscreen) {
        MONITORINFO mi = { sizeof mi };
        if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        if (!GetWindowRect(hwnd, &v->windowed)) return;
        target = mi.rcMonitor;
        style = WS_POPUP | WS_CLIPCHILDREN;
    }
    v->fullscreen = !v->fullscreen;
    VENTANA_MODO_CAMBIADO(hwnd, v->fullscreen);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | (IsWindowVisible(hwnd) ? WS_VISIBLE : 0));
    SetWindowPos(hwnd, NULL, target.left, target.top, target.right - target.left,
                 target.bottom - target.top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
}

static LRESULT CALLBACK ventana_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l)
{
    VentanaJuego *v = (VentanaJuego *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        const CREATESTRUCTW *cs = (const CREATESTRUCTW *)l;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        return TRUE;
    }
    if (!v) return DefWindowProcW(hwnd, msg, w, l);
    switch (msg) {
    case OBIWAN_HOST_ATTACH: {
        HWND view = (HWND)w;
        if (view && GetParent(view) == hwnd) {
            DWORD pid = 0;
            GetWindowThreadProcessId(view, &pid);
            if (!pid) return 0;
            v->view = view;
            SetPropW(hwnd, OBIWAN_HOST_PID_PROP, (HANDLE)(UINT_PTR)pid);
            ventana_ajustar_vista(hwnd, view);
            if (!IsWindowVisible(hwnd)) ShowWindow(hwnd, SW_SHOWNORMAL);
            if (GetForegroundWindow() == hwnd) PostMessageW(view, OBIWAN_HOST_FOCUS, 0, 0);
        }
        return 0;
    }
    case OBIWAN_HOST_FULLSCREEN:
        if ((HWND)w == v->view) ventana_pantalla_completa(v);
        return 0;
    case OBIWAN_HOST_TITLE:
        if ((HWND)w == v->view) {
            wchar_t title[160];
            if (GetWindowTextW(v->view, title, ARRAYSIZE(title))) SetWindowTextW(hwnd, title);
        }
        return 0;
    case WM_SIZE:
        ventana_ajustar_vista(hwnd, v->view);
        return 0;
    case WM_DPICHANGED:
        obiwan_dpi_changed(hwnd, (const RECT *)l, v->fullscreen);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE && v->view) PostMessageW(v->view, OBIWAN_HOST_FOCUS, 0, 0);
        break;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (obiwan_fullscreen_shortcut(msg, w, l)) {
            ventana_pantalla_completa(v);
            return 0;
        }
        break;
    case WM_CLOSE:
        TerminateJobObject(v->job, 0);
        DestroyWindow(hwnd);
        return 0;
    case OBIWAN_HOST_STOP:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        RemovePropW(hwnd, OBIWAN_HOST_PID_PROP);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

static DWORD WINAPI ventana_hilo(void *data)
{
    VentanaJuego *v = (VentanaJuego *)data;
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSW cls = { 0 };
    int full;
    RECT r = ventana_inicio(&full);
    MSG msg;
    cls.lpfnWndProc = ventana_proc;
    cls.hInstance = inst;
    cls.hCursor = LoadCursorW(NULL, IDC_ARROW);
    cls.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    cls.hbrBackground = GetSysColorBrush(COLOR_WINDOWTEXT);
    cls.lpszClassName = OBIWAN_HOST_CLASS;
    if (RegisterClassW(&cls)) {
        v->hwnd = CreateWindowW(cls.lpszClassName, L"Star Wars Obi-Wan",
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                r.left, r.top, r.right-r.left, r.bottom-r.top, NULL, NULL, inst, v);
        if (v->hwnd && full) ventana_pantalla_completa(v);
    }
    SetEvent(v->ready);
    if (v->hwnd) {
        while (GetMessageW(&msg, NULL, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return 0;
}

static int ventana_arrancar(VentanaJuego *v, HANDLE job)
{
    wchar_t value[32];
    if (!job || !ventana_env_numero(L"RECOMP_SINGLE_WINDOW", 1, 0, 1)) return 0;
    v->job = job;
    v->ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!v->ready) return 0;
    v->thread = CreateThread(NULL, 0, ventana_hilo, v, 0, NULL);
    if (!v->thread) return 0;
    WaitForSingleObject(v->ready, INFINITE);
    if (!v->hwnd) return 0;
    _snwprintf_s(value, ARRAYSIZE(value), _TRUNCATE, L"%llu", (unsigned long long)(UINT_PTR)v->hwnd);
    return SetEnvironmentVariableW(OBIWAN_HOST_ENV, value) != 0;
}

static void ventana_parar(VentanaJuego *v)
{
    SetEnvironmentVariableW(OBIWAN_HOST_ENV, NULL);
    if (v->thread) {
        if (v->hwnd && WaitForSingleObject(v->thread, 0) == WAIT_TIMEOUT)
            PostMessageW(v->hwnd, OBIWAN_HOST_STOP, 0, 0);
        WaitForSingleObject(v->thread, INFINITE);
        CloseHandle(v->thread);
        v->thread = NULL;
    }
    if (v->ready) {
        CloseHandle(v->ready);
        v->ready = NULL;
    }
}
