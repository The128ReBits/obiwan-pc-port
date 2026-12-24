#ifndef OBIWAN_FB_HOST_WINDOW_H
#define OBIWAN_FB_HOST_WINDOW_H

#include <windows.h>
#include <stdlib.h>
#include <wchar.h>

#define OBIWAN_HOST_ENV L"OBIWAN_PRESENT_HOST"
#define OBIWAN_HOST_CLASS L"ObiWanRecomp.HostWindow"
#define OBIWAN_HOST_PID_PROP L"ObiWanRecomp.GuestPid"
#define OBIWAN_HOST_PAUSE_PROP L"ObiWanRecomp.SettingsOpen"

/* Private messages between the launcher and its child framebuffer. */
enum {
    OBIWAN_HOST_ATTACH = WM_APP + 60,
    OBIWAN_HOST_FOCUS,
    OBIWAN_HOST_FULLSCREEN,
    OBIWAN_HOST_TITLE,
    OBIWAN_HOST_STOP,
    OBIWAN_HOST_MENU,          /* Vista → lanzador: pide abrir los ajustes. */
    OBIWAN_HOST_PAUSE,         /* Lanzador → vista: wParam indica pausa. */
    OBIWAN_HOST_MENU_PAD,      /* Vista → lanzador: HWND y botones XInput. */
    OBIWAN_HOST_RESIZE,        /* Lanzador → vista: ajusta al cliente actual. */
};

int xbox_HostMenuPaused(void);
int xbox_HostMenuFrameParked(void);
WORD xbox_HostMenuHeldButtons(void);
void xbox_HostMenuWaitAtFrameEnd(void);
/* Recibe 2 * XBOX_MAX_CONTROLLERS botones, separados por dispositivo y backend. */
int xbox_InputMenuRead(WORD *buttons);

/* Ctrl+Mayús+M permite usar el menú en teclados sin F7. */
static inline int obiwan_menu_shortcut(UINT message, WPARAM key, LPARAM flags)
{
    return message == WM_KEYDOWN && !(flags & (1L << 30)) &&
           (key == VK_F7 || (key == 'M' && GetKeyState(VK_CONTROL) < 0 &&
                             GetKeyState(VK_SHIFT) < 0));
}

static inline int obiwan_fullscreen_shortcut(UINT message, WPARAM key, LPARAM flags)
{
    return !(flags & (1L << 30)) &&
           ((message == WM_KEYDOWN && key == VK_F11) ||
            (message == WM_SYSKEYDOWN && key == VK_RETURN && (flags & (1L << 29))));
}

static inline int obiwan_dpi_on(void)
{
    wchar_t value[4];
    return GetEnvironmentVariableW(L"RECOMP_FIX_DPI", value, ARRAYSIZE(value)) != 1 || value[0] != L'0';
}

/* 2026-12-23: with Windows' display scale above 100 % (200 % is usual at 4K)
 * the window of a program that says nothing about it is made smaller, and
 * Windows stretches it: at 200 % a 4K screen got a 1920x1080 picture. The game
 * and its launcher both say they work in real pixels, so the picture has as
 * many as the screen; the size of the window is what takes the scale into
 * account (obiwan_dpi). To be called before the process makes any window; a
 * process whose manifest says it already keeps that. RECOMP_FIX_DPI=0: off.
 * Looked up when it runs: Windows before 10 1703 do not have it. */
static inline void obiwan_dpi_init(void)
{
    typedef BOOL (WINAPI *SetContext)(HANDLE);
    SetContext set = (SetContext)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"),
                                                        "SetProcessDpiAwarenessContext");
    if (!obiwan_dpi_on()) return;
    if (set) set((HANDLE)(LONG_PTR)-4);   /* per monitor, version 2 */
}

/* The scale this process has to apply itself on that screen, 96 = 100 %;
 * always 96 in a process Windows stretches, and with the switch off. */
static inline int obiwan_dpi(HMONITOR monitor)
{
    typedef HRESULT (WINAPI *GetDpi)(HMONITOR, int, UINT *, UINT *);
    HMODULE shcore = obiwan_dpi_on() ? LoadLibraryW(L"shcore.dll") : NULL;
    GetDpi get = shcore ? (GetDpi)(void *)GetProcAddress(shcore, "GetDpiForMonitor") : NULL;
    UINT x = 96, y = 96;
    if (!get || get(monitor, 0 /* effective */, &x, &y) < 0) y = 96;
    if (shcore) FreeLibrary(shcore);
    return y >= 96 && y <= 960 ? (int)y : 96;
}

/* AdjustWindowRect for a window of that scale; as before with the switch off. */
static inline void obiwan_window_frame(RECT *r, DWORD style, int dpi)
{
    typedef BOOL (WINAPI *Adjust)(RECT *, DWORD, BOOL, DWORD, UINT);
    Adjust adjust = obiwan_dpi_on()
        ? (Adjust)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi") : NULL;
    if (!adjust || !adjust(r, style, FALSE, 0, (UINT)dpi)) AdjustWindowRect(r, style, FALSE);
}

/* WM_DPICHANGED, the window is now on a screen of another scale: the size
 * Windows proposes, which keeps the one it had to the eye, or all of that
 * screen when it covers it. */
static inline void obiwan_dpi_changed(HWND hwnd, const RECT *proposed, int fullscreen)
{
    MONITORINFO mi = { sizeof mi };
    RECT r = *proposed;
    if (!obiwan_dpi_on()) return;
    if (fullscreen && GetMonitorInfoW(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &mi)) r = mi.rcMonitor;
    SetWindowPos(hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

static inline HWND obiwan_host_from_env(void)
{
    wchar_t value[32], cls[64], *end;
    DWORD n = GetEnvironmentVariableW(OBIWAN_HOST_ENV, value, ARRAYSIZE(value));
    HWND hwnd;
    if (!n || n >= ARRAYSIZE(value)) return NULL;
    hwnd = (HWND)(UINT_PTR)_wcstoui64(value, &end, 10);
    if (end == value || *end || !GetClassNameW(hwnd, cls, ARRAYSIZE(cls))) return NULL;
    return wcscmp(cls, OBIWAN_HOST_CLASS) == 0 ? hwnd : NULL;
}

#endif
