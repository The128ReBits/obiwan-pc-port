/**
 * Show the guest framebuffer in a window.
 *
 * The title renders into its own framebuffer in guest RAM and tells the kernel
 * where it is through AvSetDisplayMode; on hardware the CRTC scans that memory
 * out. Nothing here scans anything out, so however much of the GPU is
 * implemented, none of it is observable. This is the other half: a window that
 * reads that memory and puts it on screen.
 *
 * Deliberately plain GDI rather than the D3D8 layer. The point is to display
 * whatever the guest actually wrote, so the fewer stages between guest memory
 * and the screen the better -- and it must keep working while the D3D8 layer
 * is busy with something else, such as the FMV player's own window.
 * RECOMP_D3D_PRESENT=1 shows the same frames through a D3D11 swap chain of
 * the window's own instead (gpu_present.c): scaled on the GPU, vsync-paced.
 *
 * The window opens at RECOMP_WINDOW_SCALE times the frame (default 2, made
 * smaller until it fits the desktop) and can be resized; the frame is
 * letterboxed to its 4:3 shape. F11 or Alt+Enter toggles borderless
 * fullscreen, RECOMP_FULLSCREEN=1 starts in it. Closing the window ends the
 * process, as the SDL window does.
 *
 * Off unless RECOMP_FB_WINDOW is set.
 */
#include <stdint.h>

#if defined(_WIN32)
#include <windows.h>
#include <dxgi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
/* Which keys are down, for the pad stand-in in src/input: this window
 * records them in the shared key table (src/input/keyboard.c).
 *
 * GetAsyncKeyState looked like the cheaper way to ask and does not work
 * here: it reads a state Wine keeps for the X server, and a guest process
 * drawing through GDI never sees it change. The window that has the focus
 * is the thing that receives the keys, so that is what has to remember
 * them. */
#include "keyboard.h"   /* src/input */
#include "mkb_input.h"
#include <xinput.h>
#pragma comment(lib, "synchronization.lib")
#include "gpu_present.h"
#include "fb_host_window.h"
#include "../kernel/gpu_tt/video/gfx_menu.h"
#include "recomp_exit_hook.h"   /* src/platform */
#include <stdbool.h>
#include "pvideo_scanout.h"
#include "../nv2a/nv2a_mmio_hook.h"

extern ptrdiff_t xbox_GetMemoryOffset(void);

static volatile LONG s_fb_running;
static uint32_t      s_fb_va, s_fb_pitch, s_fb_width = 640, s_fb_height = 480;
static uint32_t     *s_rgb;           /* converted 32-bit copy for GDI */

/* A finished frame, taken at the flip and shown until the next one.
 *
 * The window used to convert straight out of guest memory every 16 ms. Even
 * pointed at the buffer the title had just finished, that races the executor
 * drawing the next frame into the other one and, whenever the two swap, puts
 * a half-drawn image on the screen -- which is the flicker. Copying the
 * finished frame once per flip means the window never reads memory the
 * rasteriser is writing, so what it shows cannot be half of anything.
 *
 * Two buffers and an index, swapped after the copy completes, so the window
 * thread is never reading the one being filled. */
static uint32_t     *s_present[2];
static volatile LONG s_present_idx = -1;   /* -1 until the first flip */

/* The window, for a renderer that draws into it itself (nv2a_gpu_tt.c, the
 * Direct3D 11 renderer from The Two Towers Recompiled). While it owns the
 * window the copies and blits below stand aside. */
static HWND          s_fb_hwnd;
static volatile LONG s_fb_gpu;
static volatile LONG s_gpu_inspect_request;

/* 2026-11-29 (Codex completo-9): hand off an unchanged window to the
 * next process at reboot. The window thread owns placement and visibility. */
enum {
    FB_WM_RELAUNCH_SNAPSHOT = WM_APP + 21,
    FB_WM_RELAUNCH_PRESENT,
    FB_RELAUNCH_FULL = 1,
    FB_RELAUNCH_MAXIMIZED = 2,
    FB_RELAUNCH_MINIMIZED = 4,
    FB_RELAUNCH_FOCUSED = 8
};
enum {
    FB_RELAUNCH_IDLE,
    FB_RELAUNCH_HIDDEN,
    FB_RELAUNCH_SHOW_QUEUED,
    FB_RELAUNCH_VISIBLE,
    FB_RELAUNCH_ACK_QUEUED
};
typedef struct {
    RECT bounds, monitor;
    RECT windowed_bounds;
    WINDOWPLACEMENT placement;
    DWORD windowed_style, pid, flags;
    UINT_PTR hwnd;
    ULONGLONG tick;
    char event_name[80];
} FbRelaunchState;

static volatile LONG s_fb_retiring, s_relaunch_stage;
static int s_fb_fullscreen;
static RECT s_fb_windowed_bounds;
static WINDOWPLACEMENT s_fb_windowed_placement;
static LONG_PTR s_fb_windowed_style;
static FbRelaunchState s_relaunch_out, s_relaunch_in;
static HANDLE s_relaunch_ready;
static HWND s_fb_host;
static volatile LONG s_menu_paused, s_menu_parked;
static volatile LONG s_menu_pad_held;

int xbox_HostMenuPaused(void)
{
    return s_menu_paused != 0;
}

int xbox_HostMenuFrameParked(void)
{
    return s_menu_paused && s_menu_parked != 0;
}

WORD xbox_HostMenuHeldButtons(void)
{
    return (WORD)s_menu_pad_held;
}

void xbox_HostMenuWaitAtFrameEnd(void)
{
    LONG paused = 1;
    if (!s_menu_paused) return;
    InterlockedIncrement(&s_menu_parked);
    while (s_menu_paused)
        WaitOnAddress(&s_menu_paused, &paused, sizeof paused, INFINITE);
    InterlockedDecrement(&s_menu_parked);
}

static void fb_menu_poll(HWND hwnd, HWND foreground)
{
    static ULONGLONG next, since[2 * XBOX_MAX_CONTROLLERS + 1];
    static unsigned char sent[ARRAYSIZE(since)];
    WORD buttons[ARRAYSIZE(since)], combined = 0;
    const WORD both = XINPUT_GAMEPAD_BACK | XINPUT_GAMEPAD_START;
    ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 30;
    if (!s_menu_paused && foreground != s_fb_host) {
        memset(since, 0, sizeof since);
        return;
    }

    if (!xbox_InputMenuRead(buttons)) return;
    /* Tab+Intro sigue disponible incluso si el juego no está leyendo el mando. */
    buttons[ARRAYSIZE(since) - 1] = foreground == s_fb_host &&
        GetAsyncKeyState(VK_TAB) < 0 && GetAsyncKeyState(VK_RETURN) < 0 ? both : 0;
    for (size_t i = 0; i < ARRAYSIZE(since); ++i) {
        if (i < 2 * XBOX_MAX_CONTROLLERS) combined |= buttons[i];
        if ((buttons[i] & both) != both) {
            since[i] = 0;
            sent[i] = 0;
        } else if (s_menu_paused) {
            sent[i] = 1;
        } else if (!since[i]) {
            since[i] = now;
        } else if (!sent[i] && now - since[i] >= 1000 &&
                   PostMessageW(s_fb_host, OBIWAN_HOST_MENU, (WPARAM)hwnd, 0)) {
            sent[i] = 1;
        }
    }

    if (s_menu_paused) {
        InterlockedExchange(&s_menu_pad_held, combined);
        PostMessageW(s_fb_host, OBIWAN_HOST_MENU_PAD, (WPARAM)hwnd, (LPARAM)combined);
    } else if (s_menu_pad_held) {
        InterlockedAnd(&s_menu_pad_held, combined);
    }
}

static int fb_relaunch_snapshot(HWND hwnd)
{
    FbRelaunchState *state = &s_relaunch_out;
    MONITORINFO mi = { sizeof mi };
    BOOL iconic = IsIconic(hwnd);

    memset(state, 0, sizeof *state);
    state->placement.length = sizeof state->placement;
    if ((!IsWindowVisible(hwnd) && !s_menu_paused) || !GetWindowRect(hwnd, &state->bounds) ||
        !GetWindowPlacement(hwnd, &state->placement) ||
        !GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi))
        return 0;
    state->monitor = mi.rcMonitor;
    state->hwnd = (UINT_PTR)hwnd;
    state->pid = GetCurrentProcessId();
    state->tick = GetTickCount64();
    snprintf(state->event_name, sizeof state->event_name, "Local\\ObiWanRecomp.Handoff.%lu.%llu",
             (unsigned long)state->pid, (unsigned long long)state->tick);
    if (s_fb_fullscreen) {
        state->flags |= FB_RELAUNCH_FULL;
        state->bounds = mi.rcMonitor;
        state->windowed_bounds = s_fb_windowed_bounds;
        state->windowed_style = (DWORD)s_fb_windowed_style;
        state->placement = s_fb_windowed_placement;
    } else if (iconic) {
        if (state->placement.flags & WPF_RESTORETOMAXIMIZED) {
            state->flags |= FB_RELAUNCH_MAXIMIZED;
            state->bounds = mi.rcWork;
        } else {
            state->bounds = state->placement.rcNormalPosition;
            OffsetRect(&state->bounds, mi.rcWork.left - mi.rcMonitor.left,
                       mi.rcWork.top - mi.rcMonitor.top);
        }
    } else if (IsZoomed(hwnd)) {
        state->flags |= FB_RELAUNCH_MAXIMIZED;
    }
    if (iconic) state->flags |= FB_RELAUNCH_MINIMIZED;
    if (GetForegroundWindow() == hwnd) state->flags |= FB_RELAUNCH_FOCUSED;
    return 1;
}

HANDLE xbox_FramebufferPrepareRelaunch(void)
{
    static const char hex[] = "0123456789ABCDEF";
    HWND hwnd = s_fb_hwnd;
    DWORD_PTR captured;
    char packet[2 * sizeof s_relaunch_out + 1];
    const unsigned char *bytes = (const unsigned char *)&s_relaunch_out;
    HANDLE ready;
    size_t i;

    if (!hwnd || !SendMessageTimeoutA(hwnd, FB_WM_RELAUNCH_SNAPSHOT, 0, 0,
                                      SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT, 500, &captured)
        || !captured)
        return NULL;
    ready = CreateEventA(NULL, TRUE, FALSE, s_relaunch_out.event_name);
    if (!ready) return NULL;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(ready);
        return NULL;
    }
    /* The child is the same executable and uses the same Win32 structure
     * layout. Hex keeps the packet self-contained in the child environment. */
    for (i = 0; i < sizeof s_relaunch_out; ++i) {
        packet[2 * i] = hex[bytes[i] >> 4];
        packet[2 * i + 1] = hex[bytes[i] & 15];
    }
    packet[2 * i] = 0;
    if (!SetEnvironmentVariableA(XBOX_RELAUNCH_WINDOW_ENV, packet)) {
        CloseHandle(ready);
        return NULL;
    }
    return ready;
}

void xbox_FramebufferRetireForRelaunch(void)
{
    InterlockedExchange(&s_fb_retiring, 1);
}

static int fb_relaunch_hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int fb_relaunch_read(void)
{
    char packet[2 * sizeof s_relaunch_in + 1];
    unsigned char *bytes = (unsigned char *)&s_relaunch_in;
    DWORD n = GetEnvironmentVariableA(XBOX_RELAUNCH_WINDOW_ENV, packet, sizeof packet);
    size_t i;

    if (!n) return 0;
    SetEnvironmentVariableA(XBOX_RELAUNCH_WINDOW_ENV, NULL);
    if (n != sizeof packet - 1) return 0;
    for (i = 0; i < sizeof s_relaunch_in; ++i) {
        int hi = fb_relaunch_hex(packet[2 * i]), lo = fb_relaunch_hex(packet[2 * i + 1]);
        if (hi < 0 || lo < 0) return 0;
        bytes[i] = (unsigned char)((hi << 4) | lo);
    }
    if (s_relaunch_in.bounds.left >= s_relaunch_in.bounds.right ||
        s_relaunch_in.bounds.top >= s_relaunch_in.bounds.bottom ||
        s_relaunch_in.placement.length != sizeof s_relaunch_in.placement ||
        s_relaunch_in.event_name[sizeof s_relaunch_in.event_name - 1] != 0)
        return 0;
    s_relaunch_ready = OpenEventA(EVENT_MODIFY_STATE, FALSE, s_relaunch_in.event_name);
    return 1;  /* The placement is still useful if the parent timed out. */
}

static HWND fb_relaunch_old_window(void)
{
    HWND hwnd = (HWND)s_relaunch_in.hwnd;
    DWORD pid = 0;
    return GetWindowThreadProcessId(hwnd, &pid) && pid == s_relaunch_in.pid ? hwnd : NULL;
}

static int fb_relaunch_show(HWND hwnd)
{
    if (s_fb_host) {
        if (GetPropW(s_fb_host, OBIWAN_HOST_PAUSE_PROP))
            return PostMessageW(s_fb_host, OBIWAN_HOST_ATTACH, (WPARAM)hwnd, 0) != 0;
        if (!SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0,
                          SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW))
            return 0;
        return PostMessageW(s_fb_host, OBIWAN_HOST_ATTACH, (WPARAM)hwnd, 0) != 0;
    }
    HWND old = fb_relaunch_old_window();
    HWND above_old = old ? GetWindow(old, GW_HWNDPREV) : NULL;
    UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW;
    if (above_old == hwnd) flags |= SWP_NOZORDER;
    if (s_relaunch_in.flags & FB_RELAUNCH_MINIMIZED) {
        ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
    } else if (!SetWindowPos(hwnd, above_old ? above_old : HWND_TOP, 0, 0, 0, 0, flags)) {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    }
    return IsWindowVisible(hwnd);
}

static void fb_relaunch_finish(HWND hwnd, const char *reason, int confirmed)
{
    HWND old = fb_relaunch_old_window();
    BOOL focused = FALSE;
    if (old && GetForegroundWindow() == old &&
        (s_relaunch_in.flags & (FB_RELAUNCH_FOCUSED | FB_RELAUNCH_MINIMIZED)) ==
            FB_RELAUNCH_FOCUSED)
        focused = SetForegroundWindow(hwnd);
    InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_IDLE);
    fprintf(stderr, "  [HANDOFF] child pid %lu: %s after %llu ms; foreground=%d\n",
            (unsigned long)GetCurrentProcessId(), reason,
            (unsigned long long)(GetTickCount64() - s_relaunch_in.tick), (int)focused);
    fflush(stderr);
    if (s_relaunch_ready) {
        if (confirmed) {
            /* The new button has appeared. Retire the old one with the window
             * once a frame is available, then let the old process exit. */
            if (old) ShowWindowAsync(old, SW_HIDE);
            SetEvent(s_relaunch_ready);
        }
        CloseHandle(s_relaunch_ready);
        s_relaunch_ready = NULL;
    }
}

LONG xbox_FramebufferRelaunchPresentStage(void)
{
    return s_relaunch_stage;
}

static int fb_relaunch_minimized(void)
{
    return s_fb_host ? IsIconic(s_fb_host) != 0
                     : (s_relaunch_in.flags & FB_RELAUNCH_MINIMIZED) != 0;
}

void xbox_FramebufferRelaunchPresented(HWND hwnd, LONG stage, HRESULT result)
{
    LONG queued;
    if (stage == FB_RELAUNCH_HIDDEN && (result == S_OK || result == DXGI_STATUS_OCCLUDED))
        queued = FB_RELAUNCH_SHOW_QUEUED;
    else if (stage == FB_RELAUNCH_VISIBLE &&
             (result == S_OK || (result == DXGI_STATUS_OCCLUDED && fb_relaunch_minimized())))
        queued = FB_RELAUNCH_ACK_QUEUED;
    else
        return;
    if (InterlockedCompareExchange(&s_relaunch_stage, queued, stage) == stage &&
        !PostMessageA(hwnd, FB_WM_RELAUNCH_PRESENT, (WPARAM)queued, (LPARAM)result))
        InterlockedCompareExchange(&s_relaunch_stage, stage, queued);
}

int xbox_FramebufferTakeGpuInspect(void)
{
    return s_gpu_inspect_request && InterlockedExchange(&s_gpu_inspect_request, 0) != 0;
}
HWND xbox_FramebufferHwnd(void) { return s_fb_retiring ? NULL : s_fb_hwnd; }
void xbox_FramebufferSetGpuOwned(int on) { InterlockedExchange(&s_fb_gpu, on); }

/* The last PVIDEO frame shown. A frame stays on screen until the next one or
 * STOP, but once its bank is consumed the title may reuse the memory, so the
 * pixels are kept here rather than read again. */
static uint8_t      *s_pvideo_source;
static size_t        s_pvideo_bytes;
static unsigned      s_pvideo_bank;
static uint32_t      s_pvideo_regs[0x1000 / 4];

/* Draw the video overlay over s_rgb: a newly submitted bank if there is one
 * (copied, drawn, then handed back to the title), else the last frame. */
static void fb_overlay(void)
{
    uint32_t regs[0x1000 / 4];
    unsigned bank;
    bool presented = false;

    if (!s_rgb || !nv2a_hook_pvideo_snapshot(regs)) return;
    if ((regs[NV_PVIDEO_STOP / 4] & 1u) ||
        (s_pvideo_source &&
         regs[(NV_PVIDEO_SIZE_IN + s_pvideo_bank * 4) / 4] == UINT32_MAX)) {
        free(s_pvideo_source);
        s_pvideo_source = NULL;
        if (regs[NV_PVIDEO_STOP / 4] & 1u) return;
    }
    for (bank = 0; bank < 2; ++bank) {
        uint64_t physical = (uint64_t)regs[(NV_PVIDEO_BASE + bank * 4) / 4] +
                            regs[(NV_PVIDEO_OFFSET + bank * 4) / 4];
        unsigned pitch = regs[(NV_PVIDEO_FORMAT + bank * 4) / 4] & NV_PVIDEO_FORMAT_PITCH;
        unsigned height = (regs[(NV_PVIDEO_SIZE_IN + bank * 4) / 4] >> 16) & 0x7ff;
        uint64_t bytes = (uint64_t)pitch * height;
        uintptr_t va;
        MEMORY_BASIC_INFORMATION mapping;
        uint8_t *snapshot;

        if (!(regs[NV_PVIDEO_BUFFER / 4] & (1u << (bank * 4u)))) continue;
        if (!bytes || physical + bytes > 0x04000000u) continue;
        va = (uintptr_t)(0x80000000u + (uint32_t)physical) +
             (uintptr_t)xbox_GetMemoryOffset();
        if (!VirtualQuery((const void *)va, &mapping, sizeof(mapping)) ||
            mapping.State != MEM_COMMIT ||
            (mapping.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
            bytes > mapping.RegionSize - (size_t)(va - (uintptr_t)mapping.BaseAddress))
            continue;
        snapshot = (uint8_t *)malloc((size_t)bytes);
        if (!snapshot) continue;
        memcpy(snapshot, (const void *)va, (size_t)bytes);
        if (!pvideo_scanout(regs, snapshot, (size_t)bytes, s_rgb,
                            s_fb_width, s_fb_height, bank)) {
            free(snapshot);
            continue;
        }
        free(s_pvideo_source);
        s_pvideo_source = snapshot;
        s_pvideo_bytes = (size_t)bytes;
        s_pvideo_bank = bank;
        memcpy(s_pvideo_regs, regs, sizeof(s_pvideo_regs));
        presented = true;
        nv2a_hook_pvideo_consume(bank);
    }
    if (!presented && s_pvideo_source)
        pvideo_scanout(s_pvideo_regs, s_pvideo_source, s_pvideo_bytes, s_rgb,
                       s_fb_width, s_fb_height, s_pvideo_bank);
}

void xbox_FramebufferWindowSet(uint32_t fb_va, uint32_t pitch)
{
    /* RECOMP_FB_VA pins the window to one guest address instead of following
     * whichever surface is being drawn into. A black window cannot distinguish
     * "the read path is broken" from "the title rendered black", and pointing
     * it at memory known to have content settles that. */
    const char *pin = getenv("RECOMP_FB_VA");

    s_fb_va = pin ? (uint32_t)strtoul(pin, NULL, 0) : fb_va;
    if (pitch)
        s_fb_pitch = pitch;
}

/* Vertical anti-aliasing factor of the surface being shown: 2 for 2x2, where
 * the surface has twice the rows as well as twice the columns, and 1 for
 * everything else (2x1 included). Only the pushbuffer executor knows it. */
static uint32_t s_fb_aa_sy = 1;

void xbox_FramebufferWindowSetAA(uint32_t sy)
{
    s_fb_aa_sy = sy ? sy : 1;
}

/* Called by the pushbuffer executor when the title flips. */
void xbox_FramebufferWindowPresent(uint32_t fb_va, uint32_t pitch)
{
    const uint8_t *src;
    LONG next;
    uint32_t bpp, x, y;

    if (!s_fb_running || s_fb_retiring || !fb_va || !pitch || s_fb_gpu)
        return;
    if (getenv("RECOMP_FB_VA"))
        return;                       /* pinned: leave the old path alone */
    next = (s_present_idx == 0) ? 1 : 0;
    if (!s_present[next]) {
        s_present[next] = (uint32_t *)calloc((size_t)s_fb_width * s_fb_height,
                                             4);
        if (!s_present[next])
            return;
    }
    bpp = pitch / s_fb_width;
    src = (const uint8_t *)((uintptr_t)fb_va + xbox_GetMemoryOffset());
    for (y = 0; y < s_fb_height; y++) {
        const uint8_t *row = src + (size_t)y * pitch * (bpp == 8 ? s_fb_aa_sy : 1);
        uint32_t *dst = s_present[next] + (size_t)y * s_fb_width;

        if (bpp == 4) {
            memcpy(dst, row, (size_t)s_fb_width * 4);
        } else if (bpp == 8) {
            /* 2x-wide anti-aliased 32-bit surface: every other pixel, as in
             * fb_convert. */
            const uint32_t *p = (const uint32_t *)row;
            for (x = 0; x < s_fb_width; x++)
                dst[x] = p[x * 2];
        } else if (bpp == 2) {
            const uint16_t *p = (const uint16_t *)row;
            for (x = 0; x < s_fb_width; x++) {
                uint16_t v = p[x];
                uint32_t r = (uint32_t)((v >> 11) & 0x1F) * 255u / 31u;
                uint32_t g = (uint32_t)((v >>  5) & 0x3F) * 255u / 63u;
                uint32_t b = (uint32_t)( v        & 0x1F) * 255u / 31u;
                dst[x] = (r << 16) | (g << 8) | b;
            }
        } else {
            memset(dst, 0, (size_t)s_fb_width * 4);
        }
    }
    /* Published only once it is whole. */
    InterlockedExchange(&s_present_idx, next);
}

/* Title bar, the way ps3recomp's window shows it. Written by the flip,
 * read once a second by the window thread; a torn read shows one stale
 * number for a second, which nobody can tell apart from a real one. */
static wchar_t       s_title[48] = L"Xbox Recomp";
static volatile LONG s_flips;
static volatile LONG s_frame_draws;

void xbox_FramebufferWindowSetTitle(const uint16_t *name, int max_chars)
{
    int i;
    for (i = 0; i < max_chars && i < 47 && name[i]; i++)
        s_title[i] = (wchar_t)name[i];
    if (i)
        s_title[i] = 0;
}

void xbox_FramebufferWindowFrameStats(uint32_t draws)
{
    InterlockedIncrement(&s_flips);
    InterlockedExchange(&s_frame_draws, (LONG)draws);
}

/* Alt+Enter / F11: borderless fullscreen on the window's monitor, and back.
 * (DXGI's own Alt+Enter, exclusive mode at the frame's 640x480, is off --
 * gpu_present.c; both presenters letterbox to any size.) */
static void fb_toggle_fullscreen(HWND h)
{
    if (!s_fb_fullscreen) {
        MONITORINFO mi;
        mi.cbSize = sizeof mi;
        if (!GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi))
            return;
        GetWindowRect(h, &s_fb_windowed_bounds);
        s_fb_windowed_placement.length = sizeof s_fb_windowed_placement;
        GetWindowPlacement(h, &s_fb_windowed_placement);
        s_fb_windowed_style = GetWindowLongPtrA(h, GWL_STYLE);
        SetWindowLongPtrA(h, GWL_STYLE, (s_fb_windowed_style & ~WS_OVERLAPPEDWINDOW) | WS_POPUP);
        SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                     mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_SHOWWINDOW);
        s_fb_fullscreen = 1;
    } else {
        const RECT *saved = &s_fb_windowed_bounds;
        SetWindowLongPtrA(h, GWL_STYLE, s_fb_windowed_style);
        SetWindowPos(h, NULL, saved->left, saved->top, saved->right - saved->left,
                     saved->bottom - saved->top, SWP_FRAMECHANGED | SWP_NOZORDER | SWP_SHOWWINDOW);
        if (s_relaunch_in.flags & FB_RELAUNCH_FULL) {
            SetWindowPlacement(h, &s_fb_windowed_placement);
            s_relaunch_in.flags &= ~FB_RELAUNCH_FULL;
        }
        s_fb_fullscreen = 0;
    }
}

static void fb_sync_host_pause(HWND hwnd)
{
    if (!s_fb_host || s_fb_retiring ||
        (DWORD)(UINT_PTR)GetPropW(s_fb_host, OBIWAN_HOST_PID_PROP) != GetCurrentProcessId())
        return;

    if (GetPropW(s_fb_host, OBIWAN_HOST_PAUSE_PROP)) {
        if (s_menu_paused) return;
        InterlockedExchange(&s_menu_paused, 1);
        xbox_InputKeysClear();
        mkb_update_capture(hwnd, 0);
        if (GetCapture() == hwnd) ReleaseCapture();
        ShowWindow(hwnd, SW_HIDE);
        if (s_relaunch_stage != FB_RELAUNCH_IDLE)
            fb_relaunch_finish(hwnd, "vista lista con el menú abierto", 1);
    } else if (s_menu_paused || s_relaunch_stage >= FB_RELAUNCH_VISIBLE) {
        if (s_menu_paused || !IsWindowVisible(hwnd)) {
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            if (GetForegroundWindow() == s_fb_host) SetFocus(hwnd);
        }
        if (s_menu_paused) {
            InterlockedExchange(&s_menu_paused, 0);
            WakeByAddressAll((PVOID)&s_menu_paused);
        }
    }
}

static LRESULT CALLBACK fb_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == OBIWAN_HOST_STOP && s_fb_host) m = WM_CLOSE;
    if (m == OBIWAN_HOST_RESIZE && s_fb_host) {
        RECT client;
        if (!IsIconic(s_fb_host) && GetClientRect(s_fb_host, &client))
            SetWindowPos(h, NULL, 0, 0, client.right, client.bottom, SWP_NOACTIVATE | SWP_NOZORDER);
        return 0;
    }
    if (m == OBIWAN_HOST_PAUSE && s_fb_host) {
        /* El mensaje solo despierta a la vista. La propiedad es la
         * petición vigente incluso si se cruzan dos mensajes o un relevo. */
        fb_sync_host_pause(h);
        if (!s_menu_paused && GetForegroundWindow() == s_fb_host && IsWindowVisible(h))
            SetFocus(h);
        return 0;
    }
    if (m == OBIWAN_HOST_FOCUS && s_fb_host && !s_menu_paused && GetForegroundWindow() == s_fb_host) {
        SetFocus(h);
        return 0;
    }
    if (m == FB_WM_RELAUNCH_SNAPSHOT)
        return fb_relaunch_snapshot(h);
    if (m == FB_WM_RELAUNCH_PRESENT) {
        if (w == FB_RELAUNCH_SHOW_QUEUED && s_relaunch_stage == FB_RELAUNCH_SHOW_QUEUED) {
            if (!fb_relaunch_show(h)) {
                InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_HIDDEN);
            } else if (fb_relaunch_minimized()) {
                fb_relaunch_finish(h, "minimized window ready", 1);
            } else {
                fprintf(stderr, "  [HANDOFF] child window shown after hidden Present (0x%08lX)\n",
                        (unsigned long)(HRESULT)l);
                InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_VISIBLE);
            }
        } else if (w == FB_RELAUNCH_ACK_QUEUED && s_relaunch_stage == FB_RELAUNCH_ACK_QUEUED) {
            fb_relaunch_finish(h, l == DXGI_STATUS_OCCLUDED ? "minimized window ready"
                                                          : "first visible Present ready", 1);
        }
        return 0;
    }
    /* Keep the retiring window in its last mode while it still covers the screen. */
    if (s_fb_retiring && (m == WM_KEYDOWN || m == WM_SYSKEYDOWN))
        return DefWindowProcA(h, m, w, l);
    /* First press only (bit 30: the key was already down), and with Alt held
     * (bit 29) for Enter; neither reaches the key table. */
    if (obiwan_fullscreen_shortcut(m, w, l)) {
        if (s_fb_host) PostMessageW(s_fb_host, OBIWAN_HOST_FULLSCREEN, (WPARAM)h, 0);
        else fb_toggle_fullscreen(h);
        return 0;
    }
    if (m == WM_SYSKEYDOWN && w == VK_RETURN)
        return 0;                       /* auto-repeat of Alt+Enter */
    if (s_fb_host && obiwan_menu_shortcut(m, w, l)) {
        if (!s_menu_paused) PostMessageW(s_fb_host, OBIWAN_HOST_MENU, (WPARAM)h, 0);
        return 0;
    }
    /* With the keyboard as a pad (RECOMP_MKB, which the launcher always sets,
     * or RECOMP_KEYBOARD) Alt and F10 are game keys -- the configurator lets
     * the player bind Left Alt -- and Windows' keyboard menu must not take
     * them: a bare Alt or F10 puts the window in menu mode, where the keys
     * after it go to a menu this window does not have, and Alt+Space opens
     * the system menu. Alt+F4 is SC_CLOSE and Alt+Enter is handled above, so
     * both still work. From upstream PR #405. RECOMP_FIX_NO_KEYMENU=0 off. */
    if (m == WM_SYSCOMMAND && (w & 0xFFF0) == SC_KEYMENU) {
        static int on = -1;
        if (on < 0) {
            const char *f = getenv("RECOMP_FIX_NO_KEYMENU");
            const char *mk = getenv("RECOMP_MKB");
            const char *kb = getenv("RECOMP_KEYBOARD");
            on = !(f && f[0] == '0') &&
                 ((mk && *mk && *mk != '0') || (kb && *kb && *kb != '0'));
        }
        if (on) return 0;
    }
    if (m == WM_SETCURSOR && LOWORD(l) == HTCLIENT && mkb_cursor_captured()) {
        SetCursor(NULL);
        return TRUE;
    }
    /* (Claude completo-4) RECOMP_CAPTURA_FRAME: F12 asks for the same capture.
     * F9 is also MKB's mouse/keyboard capture toggle (mkb_input.c,
     * MKB_TOGGLE_VK, read on the input thread), so with RECOMP_MKB=1 -- which
     * the launchers always set -- F9 captured a frame and released the mouse. */
    if ((m == WM_KEYDOWN || m == WM_KEYUP) && w == VK_F12 && s_fb_gpu
            && getenv("RECOMP_CAPTURA_FRAME") && getenv("RECOMP_GPU_INSPECT_DIR")) {
        if (m == WM_KEYDOWN && !(l & (1 << 30)))
            InterlockedExchange(&s_gpu_inspect_request, 1);
        return 0;
    }
    if ((m == WM_KEYDOWN || m == WM_KEYUP) && w == VK_F9 && s_fb_gpu
            && getenv("RECOMP_GPU_INSPECT_DIR")) {
        if (m == WM_KEYDOWN && !(l & (1 << 30)))
            InterlockedExchange(&s_gpu_inspect_request, 1);
        return 0;
    }
    switch (m) {
    case WM_DPICHANGED:
        if (!s_fb_host) obiwan_dpi_changed(h, (const RECT *)l, s_fb_fullscreen);
        return 0;

    case WM_CLOSE:
    case WM_DESTROY:
        mkb_update_capture(h, 0);
        /* Closing the window ends the run. Only stopping this thread left
         * every other one running -- audio played on, and the process had
         * to be ended from Task Manager. The guest has no exit path of its
         * own to ask. TerminateProcess rather than ExitProcess: the guest
         * threads are still running, and ExitProcess's cleanup can wait on
         * a lock one of them held. The exit hook does the reporting that
         * would otherwise be skipped. RECOMP_CLOSE_KEEPS_RUNNING=1 only
         * closes the window, as before. */
        InterlockedExchange(&s_fb_running, 0);
        if (!getenv("RECOMP_CLOSE_KEEPS_RUNNING")) {
            fprintf(stderr, "  [FBWIN] window closed: exiting\n");
            recomp_exit_hook_run("window");
            fflush(stdout);
            fflush(stderr);
            TerminateProcess(GetCurrentProcess(), 0);
        }
        return 0;

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        xbox_InputKeySet((int)w, 1);
        /* A Shift, Ctrl or Alt is also its side's key, for bindings to
         * "lshift" and the like; wParam stays the either-side one. */
        {
            int side = xbox_InputWin32SideVk((int)w, (uint32_t)l);
            if (side)
                xbox_InputKeySet(side, 1);
        }
        /* RECOMP_KEY_TRACE: each key as it arrives, edge-triggered.
         *
         * The obvious diagnostic -- sampling which keys are held, once a
         * second, from the input path -- cannot tell a key that was never
         * pressed from one that was tapped: a 100 ms press is caught about
         * one time in ten. That ambiguity is expensive when the only way
         * to test is to ask someone to press a key and describe what
         * happened. This answers "did it arrive" on its own. */
        if (getenv("RECOMP_KEY_TRACE")) {
            static unsigned n;
            if (n++ < 40) {
                fprintf(stderr, "  [KEY] down vk=0x%02X\n", (unsigned)w);
                fflush(stderr);
            }
        }
        /* System keys still go to Windows, or Alt+F4 stops closing us. */
        return m == WM_SYSKEYDOWN ? DefWindowProcA(h, m, w, l) : 0;

    case WM_KEYUP:
    case WM_SYSKEYUP:
        xbox_InputKeySet((int)w, 0);
        {
            int side = xbox_InputWin32SideVk((int)w, (uint32_t)l);
            if (side)
                xbox_InputKeySet(side, 0);
            /* With both Shifts down Windows sends one key-up, for the
             * last released, so the other side would stay held. Autorepeat
             * sets a Shift still down again. */
            if (w == VK_SHIFT) {
                xbox_InputKeySet(VK_LSHIFT, 0);
                xbox_InputKeySet(VK_RSHIFT, 0);
            }
        }
        return m == WM_SYSKEYUP ? DefWindowProcA(h, m, w, l) : 0;

    /* Mouse buttons go in the same table, for bindings that name them.
     * Capturing the mouse while one is down delivers its release even
     * outside the window. */
    case WM_LBUTTONDOWN: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONUP:
        {
            int down = 0;
            int vk = xbox_InputWin32MouseVk(m, (uint32_t)w, &down);
            if (vk)
                xbox_InputKeySet(vk, down);
            if (down)
                SetCapture(h);
            else if (!(w & (MK_LBUTTON | MK_RBUTTON | MK_MBUTTON | MK_XBUTTON1 | MK_XBUTTON2)))
                ReleaseCapture();
        }
        return m == WM_XBUTTONDOWN || m == WM_XBUTTONUP ? TRUE : 0;

    /* Alt-tabbing away with a key held would leave it held for ever. */
    case WM_KILLFOCUS:
        xbox_InputKeysClear();
        return 0;
    }
    return DefWindowProcA(h, m, w, l);
}

/* The display formats an Xbox front buffer is actually set to. The pitch says
 * how wide a row is in bytes, so pitch/width gives the pixel size; the exact
 * component layout only matters for 16-bit, where 5:6:5 and 1:5:5:5 differ. */
static void fb_convert(const uint8_t *src, uint32_t bpp)
{
    uint32_t x, y;

    for (y = 0; y < s_fb_height; y++) {
        const uint8_t *row = src + (size_t)y * s_fb_pitch
                           * (bpp == 8 ? s_fb_aa_sy : 1);
        uint32_t *dst = s_rgb + (size_t)y * s_fb_width;

        if (bpp == 4) {
            memcpy(dst, row, (size_t)s_fb_width * 4);
        } else if (bpp == 8) {
            /* A 2x-wide anti-aliased 32-bit surface (pitch = 2 * width * 4):
             * take every other pixel. X-Men Legends renders its 640-wide
             * frame into a 1280-wide surface, which read as "8 bytes per
             * pixel" and showed black. */
            const uint32_t *p = (const uint32_t *)row;
            for (x = 0; x < s_fb_width; x++)
                dst[x] = p[x * 2];
        } else if (bpp == 2) {
            const uint16_t *p = (const uint16_t *)row;
            for (x = 0; x < s_fb_width; x++) {
                uint16_t v = p[x];
                uint32_t r = (uint32_t)((v >> 11) & 0x1F) * 255u / 31u;
                uint32_t g = (uint32_t)((v >>  5) & 0x3F) * 255u / 63u;
                uint32_t b = (uint32_t)( v        & 0x1F) * 255u / 31u;
                dst[x] = (r << 16) | (g << 8) | b;
            }
        } else {
            memset(dst, 0, (size_t)s_fb_width * 4);
        }
    }
}

/* Write what the window is currently showing to a 24-bit BMP.
 *
 * A black window is ambiguous: it means either that the read path is wrong or
 * that the title really did render black. Dumping the same converted pixels
 * the window draws settles which, and does it without a screenshot. */
int xbox_FramebufferDumpBmp(const char *path)
{
    FILE *f;
    uint32_t row = ((s_fb_width * 3u) + 3u) & ~3u;
    uint32_t img = row * s_fb_height, total = 54u + img, y, x;
    uint8_t hdr[54], *line;

    if (!s_rgb || !s_fb_va)
        return -1;
    f = fopen(path, "wb");
    if (!f)
        return -1;
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    memcpy(hdr + 2, &total, 4);
    hdr[10] = 54; hdr[14] = 40;
    memcpy(hdr + 18, &s_fb_width, 4);
    memcpy(hdr + 22, &s_fb_height, 4);
    hdr[26] = 1; hdr[28] = 24;
    memcpy(hdr + 34, &img, 4);
    fwrite(hdr, 1, sizeof(hdr), f);

    line = (uint8_t *)calloc(1, row);
    for (y = 0; y < s_fb_height; y++) {
        const uint32_t *src = s_rgb + (size_t)(s_fb_height - 1 - y) * s_fb_width;
        for (x = 0; x < s_fb_width; x++) {
            line[x * 3 + 0] = (uint8_t)(src[x] & 0xFF);
            line[x * 3 + 1] = (uint8_t)((src[x] >> 8) & 0xFF);
            line[x * 3 + 2] = (uint8_t)((src[x] >> 16) & 0xFF);
        }
        fwrite(line, 1, row, f);
    }
    free(line);
    fclose(f);
    fprintf(stderr, "  [FBWIN] wrote %s (%ux%u from 0x%08X)\n",
            path, s_fb_width, s_fb_height, s_fb_va);
    return 0;
}

/* GDI: the frame letterboxed into the client area, like the D3D11
 * presenter; the borders are cleared when the size changes. */
static int gdi_blit(HWND hwnd, HDC hdc, const BITMAPINFO *bi)
{
    static LONG lw, lh;
    RECT c;
    LONG cw, ch, w, h;
    int lines;
    if (!GetClientRect(hwnd, &c))
        return 0;
    cw = c.right - c.left; ch = c.bottom - c.top;
    if (cw <= 0 || ch <= 0)
        return 0;
    if (cw != lw || ch != lh) {
        FillRect(hdc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH));
        lw = cw; lh = ch;
    }
    if ((long long)cw * s_fb_height <= (long long)ch * s_fb_width) {
        w = cw; h = (LONG)((long long)cw * s_fb_height / s_fb_width);
    } else {
        h = ch; w = (LONG)((long long)ch * s_fb_width / s_fb_height);
    }
    SetStretchBltMode(hdc, HALFTONE);
    SetBrushOrgEx(hdc, 0, 0, NULL);     /* HALFTONE wants it after the mode */
    lines = StretchDIBits(hdc, (cw - w) / 2, (ch - h) / 2, w, h,
                         0, 0, (int)s_fb_width, (int)s_fb_height,
                         s_rgb, bi, DIB_RGB_COLORS, SRCCOPY);
    return lines > 0;
}

/* The converted frame in s_rgb, on screen: D3D11 when it is up (which waits
 * for vsync, so returns 1 when the loop is already paced), else GDI. */
static int fb_show(HWND hwnd, HDC hdc, const BITMAPINFO *bi, int complete_frame)
{
    if (s_relaunch_stage == FB_RELAUNCH_HIDDEN && !complete_frame)
        return 0;
    if (gpu_present_active())
        return gpu_present_frame(s_rgb);
    if (s_relaunch_stage == FB_RELAUNCH_HIDDEN) {
        /* GDI draws directly to a window DC. Prepare the pixels while
         * hidden, then show and blit on the same window-thread turn. */
        if (!fb_relaunch_show(hwnd))
            return 0;
        if (fb_relaunch_minimized()) {
            fb_relaunch_finish(hwnd, "minimized window ready", 1);
            return 0;
        }
        InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_VISIBLE);
    }
    if (gdi_blit(hwnd, hdc, bi) && s_relaunch_stage == FB_RELAUNCH_VISIBLE) {
        GdiFlush();
        fb_relaunch_finish(hwnd, "first GDI frame ready", 1);
    }
    return 0;
}

/* (Claude completo-4, option) RECOMP_MONITOR=N: open the window on the Nth
 * screen in the order EnumDisplayMonitors lists them (1 = the first); F11 and
 * RECOMP_FULLSCREEN then fill that screen, since fb_toggle_fullscreen takes
 * the screen the window is on. Unset, 0, or a screen that is not there: the
 * main screen's work area, as before. */
typedef struct { int want, seen, found; RECT work; } FbMonPick;

static BOOL CALLBACK fb_mon_enum(HMONITOR m, HDC dc, LPRECT r, LPARAM p)
{
    FbMonPick *k = (FbMonPick *)p;
    MONITORINFO mi;
    (void)dc; (void)r;
    if (++k->seen != k->want)
        return TRUE;
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoA(m, &mi)) {
        k->work = mi.rcWork;
        k->found = 1;
    }
    return FALSE;
}

static int fb_monitor_work(RECT *work)
{
    const char *e = getenv("RECOMP_MONITOR");
    FbMonPick k;
    if (!e || atoi(e) < 1)
        return 0;
    memset(&k, 0, sizeof k);
    k.want = atoi(e);
    EnumDisplayMonitors(NULL, NULL, fb_mon_enum, (LPARAM)&k);
    if (!k.found) {
        fprintf(stderr, "  [FBWIN] RECOMP_MONITOR=%s: there is no such screen; using the main one\n", e);
        return 0;
    }
    *work = k.work;
    fprintf(stderr, "  [FBWIN] window on screen %d (RECOMP_MONITOR)\n", k.want);
    return 1;
}

static HWND fb_relaunch_create_window(void)
{
    FbRelaunchState *state = &s_relaunch_in;
    RECT bounds = state->bounds;
    MONITORINFO mi = { sizeof mi };
    DWORD style = WS_OVERLAPPEDWINDOW;
    HWND hwnd;

    if (state->flags & FB_RELAUNCH_FULL) {
        style = WS_POPUP;
        if (GetMonitorInfoA(MonitorFromRect(&state->monitor, MONITOR_DEFAULTTONEAREST), &mi))
            bounds = mi.rcMonitor;
    } else if (state->flags & FB_RELAUNCH_MAXIMIZED) {
        style |= WS_MAXIMIZE;
    }
    /* A display can disappear between processes. Favor a usable work area
     * over reproducing a normal rectangle that is now entirely off-screen. */
    if (!MonitorFromRect(&bounds, MONITOR_DEFAULTTONULL) &&
        GetMonitorInfoA(MonitorFromRect(&bounds, MONITOR_DEFAULTTONEAREST), &mi)) {
        if (state->flags & FB_RELAUNCH_MAXIMIZED) {
            bounds = mi.rcWork;
        } else {
            LONG w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
            LONG work_w = mi.rcWork.right - mi.rcWork.left;
            LONG work_h = mi.rcWork.bottom - mi.rcWork.top;
            if (w > work_w) w = work_w;
            if (h > work_h) h = work_h;
            bounds.left = mi.rcWork.left + (work_w - w) / 2;
            bounds.top = mi.rcWork.top + (work_h - h) / 2;
            bounds.right = bounds.left + w;
            bounds.bottom = bounds.top + h;
        }
    }
    hwnd = CreateWindowExA(0, "XboxRecompFramebuffer", "Xbox Recomp - Framebuffer", style,
                          bounds.left, bounds.top, bounds.right - bounds.left,
                          bounds.bottom - bounds.top, NULL, NULL, GetModuleHandleA(NULL), NULL);
    if (!hwnd) return NULL;
    if (state->flags & FB_RELAUNCH_FULL) {
        s_fb_fullscreen = 1;
        s_fb_windowed_bounds = state->windowed_bounds;
        s_fb_windowed_placement = state->placement;
        s_fb_windowed_style = (LONG_PTR)state->windowed_style;
    } else if (state->flags & FB_RELAUNCH_MAXIMIZED) {
        WINDOWPLACEMENT placement = state->placement;
        placement.showCmd = SW_HIDE;
        SetWindowPlacement(hwnd, &placement);
        SetWindowPos(hwnd, NULL, bounds.left, bounds.top, bounds.right - bounds.left,
                     bounds.bottom - bounds.top, SWP_NOACTIVATE | SWP_NOZORDER);
    }
    GetWindowRect(hwnd, &bounds);
    GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_HIDDEN);
    fprintf(stderr, "  [HANDOFF] child pid %lu hidden; rect %ld,%ld-%ld,%ld; monitor %ld,%ld-%ld,%ld;"
                    " mode=%s minimized=%d\n",
            (unsigned long)GetCurrentProcessId(), bounds.left, bounds.top, bounds.right, bounds.bottom,
            mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom,
            (state->flags & FB_RELAUNCH_FULL) ? "borderless" : IsZoomed(hwnd) ? "maximized" : "windowed",
            !!(state->flags & FB_RELAUNCH_MINIMIZED));
    return hwnd;
}

/* First thing in main(): the picture in real pixels (fb_host_window.h). */
void xbox_DpiInit(void)
{
    obiwan_dpi_init();
}

static DWORD WINAPI fb_thread(LPVOID unused)
{
    HWND hwnd = NULL;
    HDC hdc;
    BITMAPINFO bi;
    RECT r;
    int fb_pinned;
    const char *test_headless = getenv("RECOMP_FB_HEADLESS");
    int headless = test_headless && test_headless[0] == '1';
    { extern void xbox_DiagNameSelf(const char *); xbox_DiagNameSelf("ventana"); }   /* (Claude, 0.5.0) RECOMP_DIAG */

    (void)unused;

    {
        WNDCLASSA wc;
        memset(&wc, 0, sizeof(wc));
        wc.lpfnWndProc   = fb_wndproc;
        wc.hInstance     = GetModuleHandleA(NULL);
        wc.hCursor       = LoadCursorA(NULL, IDC_ARROW);
        wc.lpszClassName = "XboxRecompFramebuffer";
        RegisterClassA(&wc);
    }
    int relaunch = fb_relaunch_read();
    s_fb_host = obiwan_host_from_env();
    if (s_fb_host && GetClientRect(s_fb_host, &r)) {
        /* A minimized host has no client area. A zero-sized child can't
         * present, and the host only resizes it after the first Present. */
        if (r.right <= 0 || r.bottom <= 0) {
            if (relaunch)
                SetRect(&r, 0, 0, s_relaunch_in.bounds.right - s_relaunch_in.bounds.left,
                                s_relaunch_in.bounds.bottom - s_relaunch_in.bounds.top);
            else
                SetRect(&r, 0, 0, s_fb_width, s_fb_height);
        }
        hwnd = CreateWindowExA(0, "XboxRecompFramebuffer", "Star Wars Obi-Wan",
                              WS_CHILD | WS_CLIPSIBLINGS, 0, 0, r.right, r.bottom,
                              s_fb_host, NULL, GetModuleHandleA(NULL), NULL);
        if (hwnd) {
            if (!relaunch) s_relaunch_in.tick = GetTickCount64();
            InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_HIDDEN);
            fprintf(stderr, "  [WINDOW] game pid %lu host %p child %p\n",
                    (unsigned long)GetCurrentProcessId(), (void *)s_fb_host, (void *)hwnd);
        }
    }
    if (!hwnd) s_fb_host = NULL;
    if (!hwnd && relaunch) {
        hwnd = fb_relaunch_create_window();
        if (!hwnd) {
            fprintf(stderr, "  [HANDOFF] hidden window creation failed; using normal startup\n");
            if (s_relaunch_ready) CloseHandle(s_relaunch_ready);
            s_relaunch_ready = NULL;
        }
    }
    if (!hwnd) {
        /* RECOMP_WINDOW_SCALE (1-8, default 2, as in the SDL window): the
         * client height is the frame height times this. Use the selected
         * aspect for the width, then fit the window on the selected monitor. */
        const char *e = getenv("RECOMP_WINDOW_SCALE");
        int scale = e ? atoi(e) : 2, dpi;
        float aspect = getenv("RECOMP_ASPECT") ? xbox_GfxAspect()
                                               : (float)s_fb_width / s_fb_height;
        RECT work;
        if (scale < 1 || scale > 8)
            scale = 2;
        if (!fb_monitor_work(&work) && !SystemParametersInfoA(SPI_GETWORKAREA, 0, &work, 0)) {
            work.left = work.top = 0; work.right = 1920; work.bottom = 1080;
        }
        dpi = obiwan_dpi(MonitorFromRect(&work, MONITOR_DEFAULTTOPRIMARY));
        for (;; scale--) {
            r.left = 0; r.top = 0;
            r.bottom = MulDiv((int)s_fb_height * scale, dpi, 96);
            r.right = (LONG)(r.bottom * aspect + 0.5f);
            obiwan_window_frame(&r, WS_OVERLAPPEDWINDOW, dpi);
            if (scale <= 1 || (r.right - r.left <= work.right - work.left
                               && r.bottom - r.top <= work.bottom - work.top))
                break;
        }
        hwnd = CreateWindowExA(headless ? WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW : 0,
                               "XboxRecompFramebuffer", "Xbox Recomp - Framebuffer",
                               WS_OVERLAPPEDWINDOW | (headless ? 0 : WS_VISIBLE),
                               work.left + ((work.right - work.left) - (r.right - r.left)) / 2,
                               work.top + ((work.bottom - work.top) - (r.bottom - r.top)) / 2,
                               r.right - r.left, r.bottom - r.top,
                               NULL, NULL, GetModuleHandleA(NULL), NULL);
    }
    if (!hwnd) {
        InterlockedExchange(&s_fb_running, 0);
        return 0;
    }
    s_fb_hwnd = hwnd;
    hdc = GetDC(hwnd);
    if (s_relaunch_stage == FB_RELAUNCH_IDLE && !headless) {
        const char *fs = getenv("RECOMP_FULLSCREEN");
        if (fs && *fs && *fs != '0')
            fb_toggle_fullscreen(hwnd);
    }

    memset(&bi, 0, sizeof(bi));
    bi.bmiHeader.biSize        = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth       = (LONG)s_fb_width;
    bi.bmiHeader.biHeight      = -(LONG)s_fb_height;   /* top-down */
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    s_rgb = (uint32_t *)calloc((size_t)s_fb_width * s_fb_height, 4);
    /* A window pinned to one address shows that memory and nothing else. */
    fb_pinned = getenv("RECOMP_FB_VA") != NULL;

    fprintf(stderr, "  [FBWIN] framebuffer window open (%ux%u)\n",
            s_fb_width, s_fb_height);
    if (gpu_present_enabled())
        gpu_present_init(hwnd, s_fb_width, s_fb_height);

    while (InterlockedCompareExchange(&s_fb_running, 1, 1)) {
        MSG msg;
        int paced = 0;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        fb_sync_host_pause(hwnd);
        if (s_relaunch_stage != FB_RELAUNCH_IDLE &&
            GetTickCount64() - s_relaunch_in.tick >= XBOX_RELAUNCH_HANDOFF_TIMEOUT_MS) {
            if (IsWindowVisible(hwnd) || fb_relaunch_show(hwnd))
                fb_relaunch_finish(hwnd, "timeout; using visible window", 0);
        }
        {
            HWND fg = GetForegroundWindow();
            int activa = !s_fb_retiring && !s_menu_paused && IsWindowVisible(hwnd) &&
                         (s_fb_host ? fg == s_fb_host &&
                          (DWORD)(UINT_PTR)GetPropW(s_fb_host, OBIWAN_HOST_PID_PROP) == GetCurrentProcessId()
                          : fg == hwnd);
            mkb_update_capture(hwnd, activa);
            if (s_fb_host && !s_fb_retiring &&
                (DWORD)(UINT_PTR)GetPropW(s_fb_host, OBIWAN_HOST_PID_PROP) == GetCurrentProcessId())
                fb_menu_poll(hwnd, fg);
        }
        if (s_menu_paused) {
            MsgWaitForMultipleObjectsEx(0, NULL, 16, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        if (s_fb_retiring) {
            if (!s_fb_gpu && s_rgb && (s_present_idx >= 0 || (s_fb_va && s_fb_pitch)))
                fb_show(hwnd, hdc, &bi, 1);
            MsgWaitForMultipleObjectsEx(0, NULL, 16, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        if (s_fb_gpu) {
            /* the renderer presents on its own */
        } else if (s_present_idx >= 0 && s_rgb) {
            /* A finished frame, published by the flip. Copied into s_rgb so
             * the dump path and GDI see one consistent image even if the
             * next flip lands mid-blit. */
            LONG idx = s_present_idx;
            if (s_present[idx])
                memcpy(s_rgb, s_present[idx],
                       (size_t)s_fb_width * s_fb_height * 4);
            if (!fb_pinned)
                fb_overlay();
            paced = fb_show(hwnd, hdc, &bi, 1);
        } else if (s_fb_va && s_fb_pitch && s_rgb) {
            /* No flip yet, or pinned with RECOMP_FB_VA: read guest memory as
             * before, which is also what a title that never flips needs. */
            const uint8_t *src =
                (const uint8_t *)((uintptr_t)s_fb_va + xbox_GetMemoryOffset());
            fb_convert(src, s_fb_pitch / s_fb_width);
            if (!fb_pinned)
                fb_overlay();
            paced = fb_show(hwnd, hdc, &bi, fb_pinned);
        }
        {
            /* One dump a few seconds in, so the title has had time to render
             * something rather than catching the first blank frame.
             *
             * RECOMP_FB_WINDOW_DUMP_EVERY=<frames> dumps repeatedly instead.
             * This window follows the address AvSetDisplayMode gave, which is
             * what the CRTC scans and therefore what a person sees; the
             * pushbuffer executor's own dump follows its draw surface. With
             * double buffering those are different buffers, and measuring
             * progress from the executor's dump reports a blank screen while
             * the window is showing the title's logo. Ask the window. */
            const char *dump = getenv("RECOMP_FB_DUMP");
            const char *every = getenv("RECOMP_FB_WINDOW_DUMP_EVERY");
            static int frames;
            int period = every ? atoi(every) : 0;
            frames++;
            if (dump && period > 0) {
                if (frames % period == 0)
                    xbox_FramebufferDumpBmp(dump);
            } else if (dump && frames == 600) {
                xbox_FramebufferDumpBmp(dump);
            }
        }
        {
            static DWORD t0;
            static LONG f0;
            DWORD now = GetTickCount();
            if (now - t0 >= 1000) {
                LONG f = s_flips;
                wchar_t tb[128];
                _snwprintf(tb, 127, L"%ls | FPS: %.1f | draws: %ld", s_title,
                           t0 ? (f - f0) * 1000.0 / (now - t0) : 0.0,
                           (long)s_frame_draws);
                tb[127] = 0;
                SetWindowTextW(hwnd, tb);
                if (s_fb_host) PostMessageW(s_fb_host, OBIWAN_HOST_TITLE, (WPARAM)hwnd, 0);
                t0 = now; f0 = f;
            }
        }
        if (!paced)
            MsgWaitForMultipleObjectsEx(0, NULL, 16, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }

    mkb_update_capture(hwnd, 0);
    s_fb_hwnd = NULL;
    InterlockedExchange(&s_relaunch_stage, FB_RELAUNCH_IDLE);
    if (s_relaunch_ready) {
        CloseHandle(s_relaunch_ready);
        s_relaunch_ready = NULL;
    }
    gpu_present_shutdown();
    ReleaseDC(hwnd, hdc);
    DestroyWindow(hwnd);
    free(s_rgb);
    s_rgb = NULL;
    free(s_pvideo_source);
    s_pvideo_source = NULL;
    return 0;
}

void xbox_FramebufferWindowStart(void)
{
    HANDLE th;

    if (!getenv("RECOMP_FB_WINDOW"))
        return;
    if (InterlockedCompareExchange(&s_fb_running, 1, 0) != 0)
        return;
    th = CreateThread(NULL, 0, fb_thread, NULL, 0, NULL);
    if (th)
        CloseHandle(th);
    else
        InterlockedExchange(&s_fb_running, 0);
}

#endif /* _WIN32: POSIX hosts get the SDL2 window in fb_present_sdl.c */
