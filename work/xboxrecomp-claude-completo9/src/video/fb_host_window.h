#ifndef OBIWAN_FB_HOST_WINDOW_H
#define OBIWAN_FB_HOST_WINDOW_H

#include <windows.h>
#include <stdlib.h>
#include <wchar.h>

#define OBIWAN_HOST_ENV L"OBIWAN_PRESENT_HOST"
#define OBIWAN_HOST_CLASS L"ObiWanRecomp.HostWindow"
#define OBIWAN_HOST_PID_PROP L"ObiWanRecomp.GuestPid"

/* Private messages between the launcher and its child framebuffer. */
enum {
    OBIWAN_HOST_ATTACH = WM_APP + 60,
    OBIWAN_HOST_FOCUS,
    OBIWAN_HOST_FULLSCREEN,
    OBIWAN_HOST_TITLE,
    OBIWAN_HOST_STOP,
};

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
