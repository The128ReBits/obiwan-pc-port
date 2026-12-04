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
