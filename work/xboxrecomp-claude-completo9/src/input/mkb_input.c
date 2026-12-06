/*
 * mkb_input.c -- mouse + keyboard as a virtual Xbox gamepad.
 *
 * A hidden window on its own thread registers for Raw Input with
 * RIDEV_INPUTSINK, so mouse deltas and key presses arrive whether or
 * not the game's own window is the one with focus, and no matter which
 * window the runtime happens to present through (the GDI debug window,
 * the FMV window, a D3D11 swap chain -- the input layer should not
 * have to care).
 *
 * The poll side drains the accumulated deltas and turns them into a
 * stick deflection that is proportional to the movement since the last
 * poll: the title integrates deflection over its own frame, so the
 * total rotation comes out proportional to total mouse travel at any
 * frame rate, which is the property mouse aim has to keep.
 *
 * Small movements get a floor of RECOMP_MKB_DZ of full throw, because
 * every console title applies its own dead zone to the stick, and a
 * mouse correction smaller than it would be silently eaten.
 */

/* Raw input needs a modern _WIN32_WINNT; the toolkit's platform header
 * includes windows.h first, so these have to land before anything else. */
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#define _CRT_SECURE_NO_WARNINGS

#include "mkb_input.h"
#include "keyboard.h"

#include <windows.h>
#include "../video/fb_host_window.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

/* ---- configuration ----------------------------------------------------- */

typedef struct {
    double sens;        /* multiplier on the aim deflection          */
    double dz;          /* assumed game deadzone, 0..1               */
    double acc;         /* aim acceleration exponent, 1 = linear     */
    long   full;        /* mouse counts for full throw, per poll     */
    int    invert_y;    /* invert the vertical aim axis              */
    int    swap_sticks; /* mouse aims with the left stick instead    */
    int    hold_ms;     /* keep the last aim this long without input */
} MkbConfig;

/* (0.4.3) hold_ms: the game polls the pad every frame, 150+ times a second,
 * and a 125 Hz mouse reports less often than that, so with no hold the aim
 * stick dropped to the centre on the frames between two reports while the
 * mouse was still moving, and the saber read the stick as let go. A short
 * hold bridges those gaps; 0 is the old behaviour. */
static MkbConfig s_cfg = { 1.0, 0.18, 1.0, 8, 0, 0, 20 };

/* (Claude completo-4, option) The keys, one per pad control, as Windows
 * virtual-key numbers (0 = no key). The defaults are the keys this file
 * always used, so nothing changes unless mkb.ini or RECOMP_MKB_KEYS
 * ("key_a=32;key_x=82", ';' or ',' between pairs) names another. */
enum {
    MKK_UP, MKK_DOWN, MKK_LEFT, MKK_RIGHT, MKK_A, MKK_B, MKK_X, MKK_Y,
    MKK_WHITE, MKK_BLACK, MKK_START, MKK_START2, MKK_BACK, MKK_LTHUMB,
    MKK_RTHUMB, MKK_DUP, MKK_DDOWN, MKK_DLEFT, MKK_DRIGHT, MKK_LT, MKK_RT, MKK_COUNT
};
/* (0.4.3) The mouse buttons are keys too (VK_LBUTTON 1, VK_RBUTTON 2,
 * VK_MBUTTON 4, VK_XBUTTON1 5, VK_XBUTTON2 6), so any action can take one,
 * and the triggers are bindable, with the buttons they always had. */
static int s_key[MKK_COUNT] = {
    'W', 'S', 'A', 'D', VK_SPACE, 'E', 'R', 0,
    'Q', 'F', VK_RETURN, VK_ESCAPE, VK_TAB, VK_LSHIFT,
    VK_LCONTROL, VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RBUTTON, VK_LBUTTON
};
static const char *const s_key_name[MKK_COUNT] = {
    "key_up", "key_down", "key_left", "key_right", "key_a", "key_b", "key_x", "key_y",
    "key_white", "key_black", "key_start", "key_start2", "key_back", "key_lthumb",
    "key_rthumb", "key_dup", "key_ddown", "key_dleft", "key_dright", "key_lt", "key_rt"
};

/* One "key=value" line; returns 1 when the key was recognised. */
static int mkb_apply_kv(const char *key, const char *val)
{
    double d;
    long   l;
    int    i;

    for (i = 0; i < MKK_COUNT; i++) {
        if (!strcmp(key, s_key_name[i])) {
            l = strtol(val, NULL, 0);
            if (l >= 0 && l < 256 && l != VK_F7 && l != VK_F9 && l != VK_F11 && l != VK_F12)
                s_key[i] = (int)l;
            return 1;
        }
    }
    if (!strcmp(key, "sens")) {
        d = strtod(val, NULL); if (d > 0.0 && d < 100.0) s_cfg.sens = d;
    } else if (!strcmp(key, "dz")) {
        d = strtod(val, NULL); if (d >= 0.0 && d < 0.9) s_cfg.dz = d;
    } else if (!strcmp(key, "acc")) {
        d = strtod(val, NULL); if (d > 0.0 && d < 10.0) s_cfg.acc = d;
    } else if (!strcmp(key, "full")) {
        l = strtol(val, NULL, 0); if (l > 0 && l < 1000) s_cfg.full = l;
    } else if (!strcmp(key, "invert_y")) {
        s_cfg.invert_y = atoi(val) != 0;
    } else if (!strcmp(key, "swap_sticks")) {
        s_cfg.swap_sticks = atoi(val) != 0;
    } else if (!strcmp(key, "hold_ms")) {
        l = strtol(val, NULL, 0); if (l >= 0 && l <= 200) s_cfg.hold_ms = (int)l;
    } else {
        return 0;
    }
    return 1;
}

static void mkb_load_config(void)
{
    static const char *kv[] = {
        "RECOMP_MKB_SENS", "sens",
        "RECOMP_MKB_DZ",   "dz",
        "RECOMP_MKB_ACC",  "acc",
        "RECOMP_MKB_FULL", "full",
        "RECOMP_MKB_INVERT_Y",  "invert_y",
        "RECOMP_MKB_SWAP_STICKS", "swap_sticks",
        "RECOMP_MKB_HOLD_MS", "hold_ms",
        NULL
    };
    char path[MAX_PATH];
    const char *ini;
    DWORD n;
    FILE *f;
    int i;

    for (i = 0; kv[i]; i += 2) {
        const char *v = getenv(kv[i]);
        if (v && *v)
            mkb_apply_kv(kv[i + 1], v);
    }
    {
        /* (Claude completo-4) RECOMP_MKB_KEYS: "key_a=32;key_x=82". */
        const char *keys = getenv("RECOMP_MKB_KEYS");
        char buf[512], *p, *ctx = NULL;
        if (keys && *keys) {
            snprintf(buf, sizeof buf, "%s", keys);
            for (p = strtok_s(buf, ";,", &ctx); p; p = strtok_s(NULL, ";,", &ctx)) {
                char *eq = strchr(p, '=');
                if (eq) {
                    *eq = 0;
                    while (*p == ' ') p++;
                    p[strcspn(p, " ")] = 0;
                    mkb_apply_kv(p, eq + 1);
                }
            }
        }
    }

    ini = getenv("RECOMP_MKB_INI");
    if (ini && *ini) {
        snprintf(path, sizeof path, "%s", ini);
    } else {
        n = GetModuleFileNameA(NULL, path, sizeof path - 12);
        if (!n || n >= sizeof path - 12)
            return;
        snprintf(path + n, 12, "\\..\\mkb.ini");   /* beside the .exe */
    }
    f = fopen(path, "r");
    if (!f)
        return;
    {
        char line[128];
        while (fgets(line, sizeof line, f)) {
            char *eq = strchr(line, '=');
            char *k, *v;
            if (!eq) continue;
            *eq = 0;
            k = line; v = eq + 1;
            while (*k == ' ' || *k == '\t') k++;
            while (*v == ' ' || *v == '\t') v++;
            k[strcspn(k, " \t\r\n")] = 0;
            v[strcspn(v, " \t\r\n")] = 0;
            if (*k && *v)
                mkb_apply_kv(k, v);
        }
    }
    fclose(f);
}

/* ---- raw input thread -------------------------------------------------- */

/* Las pulsaciones cortas y el estado mantenido comparten una instantánea.
 * El hilo de la vista vacía ambos al ceder el control al menú o a otra app. */
static SRWLOCK s_raw_lock = SRWLOCK_INIT;
static ULONG s_physical[8], s_down[8], s_pressed[8];
static LONG s_dx, s_dy, s_wheel, s_wheel_remainder;
static SHORT s_hold_x, s_hold_y;
static ULONGLONG s_hold_until;
static volatile LONG s_packet;
static int s_focused, s_capture, s_active = 1;
static volatile LONG s_thread_up;
static ULONG s_mouse_bound;
static int s_fix_lr = 1;
extern int xbox_RecompFix(const char *name);

static int mkb_mark(UINT vk, int down)
{
    ULONG mask = 1u << (vk & 31);
    UINT slot = vk >> 5;
    int was_down = (s_physical[slot] & mask) != 0;

    if (!down) {
        s_physical[slot] &= ~mask;
        s_down[slot] &= ~mask;
    } else {
        s_physical[slot] |= mask;
        if (!was_down && s_capture) {
            s_down[slot] |= mask;
            s_pressed[slot] |= mask;
        }
    }
    return down && !was_down;
}

static void mkb_handle_raw(HRAWINPUT h)
{
    union { RAWINPUT input; BYTE bytes[sizeof(RAWINPUT) + 64]; } raw;
    UINT size = sizeof raw.bytes;
    RAWINPUT *ri = &raw.input;
    if (GetRawInputData(h, RID_INPUT, raw.bytes, &size, sizeof(RAWINPUTHEADER)) == (UINT)-1)
        return;

    AcquireSRWLockExclusive(&s_raw_lock);
    if (ri->header.dwType == RIM_TYPEMOUSE) {
        const RAWMOUSE *m = &ri->data.mouse;
        static const struct { USHORT dn, up; UINT vk; } buttons[] = {
            { RI_MOUSE_LEFT_BUTTON_DOWN,   RI_MOUSE_LEFT_BUTTON_UP,   VK_LBUTTON },
            { RI_MOUSE_RIGHT_BUTTON_DOWN,  RI_MOUSE_RIGHT_BUTTON_UP,  VK_RBUTTON },
            { RI_MOUSE_MIDDLE_BUTTON_DOWN, RI_MOUSE_MIDDLE_BUTTON_UP, VK_MBUTTON },
            { RI_MOUSE_BUTTON_4_DOWN,      RI_MOUSE_BUTTON_4_UP,      VK_XBUTTON1 },
            { RI_MOUSE_BUTTON_5_DOWN,      RI_MOUSE_BUTTON_5_UP,      VK_XBUTTON2 },
        };
        for (size_t i = 0; i < ARRAYSIZE(buttons); ++i) {
            if (m->usButtonFlags & buttons[i].dn) mkb_mark(buttons[i].vk, 1);
            if (m->usButtonFlags & buttons[i].up) mkb_mark(buttons[i].vk, 0);
        }
        if (s_capture) {
            if (!(m->usFlags & MOUSE_MOVE_ABSOLUTE)) {
                s_dx += m->lLastX;
                s_dy += m->lLastY;
            }
            if (m->usButtonFlags & RI_MOUSE_WHEEL) {
                s_wheel_remainder += (SHORT)m->usButtonData;
                s_wheel += s_wheel_remainder / WHEEL_DELTA;
                s_wheel_remainder %= WHEEL_DELTA;
            }
        }
    } else if (ri->header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD *k = &ri->data.keyboard;
        UINT vk = k->VKey;
        int down = !(k->Flags & RI_KEY_BREAK);
        if (vk > VK_XBUTTON2 && vk < 255) {
            int pressed;
            if (s_fix_lr && (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU)) {
                UINT left = vk == VK_SHIFT ? VK_LSHIFT : vk == VK_CONTROL ? VK_LCONTROL : VK_LMENU;
                UINT right = left + 1;
                UINT side = (vk == VK_SHIFT ? k->MakeCode == 0x36 : (k->Flags & RI_KEY_E0) != 0)
                    ? right : left;
                mkb_mark(side, down);
                down = ((s_physical[left >> 5] >> (left & 31)) |
                        (s_physical[right >> 5] >> (right & 31))) & 1u;
            }
            pressed = mkb_mark(vk, down);
            if (vk == VK_F9 && pressed && s_focused) s_active = !s_active;
        }
    }
    ReleaseSRWLockExclusive(&s_raw_lock);
}

static LRESULT CALLBACK mkb_wndproc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (m == WM_INPUT) {
        mkb_handle_raw((HRAWINPUT)l);
        return DefWindowProcA(h, m, w, l);
    }
    if (m == WM_CLOSE || m == WM_DESTROY)
        return 0;
    return DefWindowProcA(h, m, w, l);
}

static DWORD WINAPI mkb_thread(LPVOID unused)
{
    WNDCLASSA wc;
    HWND hwnd;
    RAWINPUTDEVICE rid[2];
    MSG msg;

    (void)unused;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc   = mkb_wndproc;
    wc.hInstance     = GetModuleHandleA(NULL);
    wc.lpszClassName = "XboxRecompMKB";
    RegisterClassA(&wc);
    /* Not visible: it exists to own the WM_INPUT delivery, nothing else. */
    hwnd = CreateWindowExA(0, "XboxRecompMKB", "mkb", WS_OVERLAPPED,
                           0, 0, 0, 0, NULL, NULL,
                           GetModuleHandleA(NULL), NULL);
    if (!hwnd) {
        fprintf(stderr, "  [MKB] window creation failed (%lu)\n",
                (unsigned long)GetLastError());
        return 0;
    }

    memset(rid, 0, sizeof rid);
    rid[0].usUsagePage = 0x01;  rid[0].usUsage = 0x02;  /* mouse     */
    rid[1].usUsagePage = 0x01;  rid[1].usUsage = 0x06;  /* keyboard  */
    rid[0].dwFlags = RIDEV_INPUTSINK;   /* deliver without focus */
    rid[1].dwFlags = RIDEV_INPUTSINK;
    rid[0].hwndTarget = hwnd;
    rid[1].hwndTarget = hwnd;
    if (!RegisterRawInputDevices(rid, 2, sizeof(RAWINPUTDEVICE))) {
        fprintf(stderr, "  [MKB] RegisterRawInputDevices failed (%lu)\n",
                (unsigned long)GetLastError());
        return 0;
    }

    InterlockedExchange(&s_thread_up, 1);
    fprintf(stderr, "  [MKB] mouse+keyboard captured (F9 releases; "
            "sens=%.2f dz=%.2f full=%ld)\n",
            s_cfg.sens, s_cfg.dz, s_cfg.full);
    fflush(stderr);

    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }
    InterlockedExchange(&s_thread_up, 0);
    return 0;
}

/* ---- poll side --------------------------------------------------------- */

static BOOL CALLBACK mkb_init(PINIT_ONCE once, PVOID param, PVOID *context)
{
    const char *v = getenv("RECOMP_MKB");
    (void)once; (void)param;
    if (v && *v && *v != '0') {
        HANDLE thread;
        mkb_load_config();
        for (int i = 0; i < MKK_COUNT; ++i)
            if (s_key[i] > 0 && s_key[i] <= VK_XBUTTON2)
                s_mouse_bound |= 1u << s_key[i];
        s_fix_lr = xbox_RecompFix("MKB_LR");
        thread = CreateThread(NULL, 0, mkb_thread, NULL, 0, NULL);
        /* Port 0 remains available through ordinary window messages if
         * Raw Input cannot start. The configured bindings still apply. */
        *context = (PVOID)(UINT_PTR)4;
        if (thread) CloseHandle(thread);
        else fprintf(stderr, "  [MKB] Raw Input thread unavailable (%lu); using window keys\n",
                     (unsigned long)GetLastError());
    }
    return TRUE;
}

int mkb_enabled(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    PVOID context = NULL;
    InitOnceExecuteOnce(&once, mkb_init, NULL, &context);
    return context != NULL;
}

int mkb_cursor_captured(void)
{
    /* WM_SETCURSOR y mkb_update_capture se ejecutan en el mismo hilo. */
    return s_capture;
}

void mkb_update_capture(HWND view, int focused)
{
    static RECT previous;
    RECT rect;
    POINT origin = {0, 0};
    int capture, changed;
    if (!focused && !s_capture) {
        /* F9 solo actúa en la vista del juego, incluso con captura desactivada. */
        AcquireSRWLockExclusive(&s_raw_lock);
        s_focused = 0;
        ReleaseSRWLockExclusive(&s_raw_lock);
        return;
    }
    if (!mkb_enabled()) return;
    capture = s_thread_up && focused && GetClientRect(view, &rect) && !IsRectEmpty(&rect) &&
              ClientToScreen(view, &origin);
    if (capture) OffsetRect(&rect, origin.x, origin.y);
    AcquireSRWLockExclusive(&s_raw_lock);
    s_focused = focused;
    capture = capture && s_active;
    changed = s_capture != capture;
    if (changed) {
        s_capture = capture;
        memset(s_down, 0, sizeof s_down);
        memset(s_pressed, 0, sizeof s_pressed);
        s_dx = s_dy = s_wheel = s_wheel_remainder = 0;
        s_hold_x = s_hold_y = 0;
    }
    ReleaseSRWLockExclusive(&s_raw_lock);
    if (capture) {
        if (changed || !EqualRect(&rect, &previous)) {
            ClipCursor(&rect);
            SetCursor(NULL);
            previous = rect;
        }
    } else if (changed) {
        ClipCursor(NULL);
        SetCursor(LoadCursorA(NULL, IDC_ARROW));
    }
}

/* Radial deadzone compensation: an input radius in [0..1] comes out as
 * [dz..1], so the smallest mouse correction still clears the title's
 * own deadzone, and the response stays linear above it. */
static void mkb_aim_vector(double ax, double ay, SHORT *out_x, SHORT *out_y)
{
    double r = sqrt(ax * ax + ay * ay);
    double radius, len, fx, fy;
    long v;

    if (r <= 0.0) { *out_x = 0; *out_y = 0; return; }
    radius = r > 1.0 ? 1.0 : r;
    len = s_cfg.dz + (1.0 - s_cfg.dz) * (s_cfg.acc == 1.0 ? radius : pow(radius, s_cfg.acc));
    len *= s_cfg.sens;
    if (len > 1.0) len = 1.0;
    fx = ax * len / r;
    fy = ay * len / r;
    v = (long)(fx * 32767.0);
    *out_x = (SHORT)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    v = (long)(fy * 32767.0);
    *out_y = (SHORT)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
}

#define MK_VK(k) ((keys[(k) >> 5] >> ((k) & 31)) & 1u)
#define MK_KEY(i) (s_key[(i)] && MK_VK(s_key[(i)]))

int mkb_merge(DWORD dwPort, XBOX_INPUT_STATE *pState)
{
    SHORT aim_x = 0, aim_y = 0, mov_x = 0, mov_y = 0;
    WORD b = 0;
    BYTE analog[8];
    LONG dx = 0, dy = 0, wheel = 0;
    int any = 0, i;
    ULONG keys[8], held = 0;

    if (!pState || dwPort != 0 || !mkb_enabled()) return 0;
    AcquireSRWLockExclusive(&s_raw_lock);
    if (s_capture) {
        dx = s_dx;
        dy = s_dy;
        wheel = s_wheel;
        s_dx = s_dy = s_wheel = 0;
        for (i = 0; i < 8; ++i) {
            keys[i] = s_down[i] | s_pressed[i];
            held |= keys[i];
            s_pressed[i] = 0;
        }
        if (dx || dy) {
            double ax = (double)dx / (double)s_cfg.full;
            double ay = (s_cfg.invert_y ? (double)dy : -(double)dy) / (double)s_cfg.full;
            mkb_aim_vector(ax, ay, &aim_x, &aim_y);
            s_hold_x = aim_x;
            s_hold_y = aim_y;
            if (s_cfg.hold_ms) s_hold_until = GetTickCount64() + (ULONGLONG)s_cfg.hold_ms;
        } else if (s_cfg.hold_ms && (s_hold_x || s_hold_y) && GetTickCount64() < s_hold_until) {
            aim_x = s_hold_x;
            aim_y = s_hold_y;
        } else {
            s_hold_x = s_hold_y = 0;
        }
        ReleaseSRWLockExclusive(&s_raw_lock);
    } else {
        const int use_window_keys = !s_thread_up && s_focused && s_active;
        ReleaseSRWLockExclusive(&s_raw_lock);
        if (!use_window_keys) return 0;
        memset(keys, 0, sizeof keys);
        for (i = 0; i < MKK_COUNT; ++i) {
            unsigned vk = s_key[i];
            if (vk && xbox_FramebufferKeyDown(vk)) {
                ULONG bit = 1u << (vk & 31);
                keys[vk >> 5] |= bit;
                held |= bit;
            }
        }
        if (xbox_FramebufferKeyDown(VK_MBUTTON)) keys[0] |= 1u << VK_MBUTTON;
        if (xbox_FramebufferKeyDown(VK_XBUTTON1)) keys[0] |= 1u << VK_XBUTTON1;
        if (xbox_FramebufferKeyDown(VK_XBUTTON2)) keys[0] |= 1u << VK_XBUTTON2;
        held |= keys[0];
    }
    if (!held && !wheel && !aim_x && !aim_y) return 0;

    memset(analog, 0, sizeof analog);

    /* ---- triggers (by default the left and right mouse buttons) ---- */
    if (MK_KEY(MKK_RT)) analog[XBOX_BUTTON_RTRIGGER] = 255;
    if (MK_KEY(MKK_LT)) analog[XBOX_BUTTON_LTRIGGER] = 255;

    /* ---- keyboard: WASD movement ---- */
    {
        int mx = 0, my = 0;
        if (MK_KEY(MKK_UP)) my += 1;
        if (MK_KEY(MKK_DOWN)) my -= 1;
        if (MK_KEY(MKK_LEFT)) mx -= 1;
        if (MK_KEY(MKK_RIGHT)) mx += 1;
        int alcance = mx && my ? 23170 : 32767;
        mov_x = (SHORT)(mx * alcance);
        mov_y = (SHORT)(my * alcance);
    }

    /* ---- keyboard: buttons (Black's layout) ---- */
    if (MK_KEY(MKK_A))    analog[XBOX_BUTTON_A]     = 255; /* use/jump */
    if (MK_KEY(MKK_X))    analog[XBOX_BUTTON_X]     = 255; /* reload    */
    if (MK_KEY(MKK_B))    analog[XBOX_BUTTON_B]     = 255; /* alt use   */
    if (MK_KEY(MKK_WHITE)) analog[XBOX_BUTTON_WHITE] = 255; /* grenade   */
    if (MK_KEY(MKK_BLACK)) analog[XBOX_BUTTON_BLACK] = 255; /* alt gren. */
    if (MK_VK(VK_XBUTTON1) && !(s_mouse_bound & (1u << VK_XBUTTON1))) analog[XBOX_BUTTON_WHITE] = 255; /* X1 */
    if (MK_VK(VK_XBUTTON2) && !(s_mouse_bound & (1u << VK_XBUTTON2))) analog[XBOX_BUTTON_BLACK] = 255; /* X2 */
    if (MK_KEY(MKK_START) || MK_KEY(MKK_START2)) b |= XBOX_GAMEPAD_START;
    if (MK_KEY(MKK_BACK))                       b |= XBOX_GAMEPAD_BACK;
    if (MK_KEY(MKK_LTHUMB))                     b |= XBOX_GAMEPAD_LEFT_THUMB;
    if (MK_KEY(MKK_RTHUMB))                     b |= XBOX_GAMEPAD_RIGHT_THUMB;
    if (MK_KEY(MKK_DUP))    b |= XBOX_GAMEPAD_DPAD_UP;
    if (MK_KEY(MKK_DDOWN))  b |= XBOX_GAMEPAD_DPAD_DOWN;
    if (MK_KEY(MKK_DLEFT))  b |= XBOX_GAMEPAD_DPAD_LEFT;
    if (MK_KEY(MKK_DRIGHT)) b |= XBOX_GAMEPAD_DPAD_RIGHT;

    /* ---- wheel / middle button: cycle weapon ---- */
    if (wheel || (MK_VK(VK_MBUTTON) && !(s_mouse_bound & (1u << VK_MBUTTON))) || MK_KEY(MKK_Y))
        analog[XBOX_BUTTON_Y] = 255;

    /* ---- merge on top of whatever the host pad produced ---- */
    if (b)        { pState->Gamepad.wButtons |= b; any = 1; }
    for (i = 0; i < 8; i++) {
        if (analog[i]) {
            if (analog[i] > pState->Gamepad.bAnalogButtons[i])
                pState->Gamepad.bAnalogButtons[i] = analog[i];
            any = 1;
        }
    }
    if (aim_x || aim_y) {
        if (s_cfg.swap_sticks) {
            pState->Gamepad.sThumbLX = aim_x;
            pState->Gamepad.sThumbLY = aim_y;
        } else {
            pState->Gamepad.sThumbRX = aim_x;
            pState->Gamepad.sThumbRY = aim_y;
        }
        any = 1;
    }
    if (mov_x || mov_y) {
        if (s_cfg.swap_sticks) {
            pState->Gamepad.sThumbRX = mov_x;
            pState->Gamepad.sThumbRY = mov_y;
        } else {
            pState->Gamepad.sThumbLX = mov_x;
            pState->Gamepad.sThumbLY = mov_y;
        }
        any = 1;
    }

    /* Edge detection: a title polling for changes ignores a state whose
     * packet number did not move. */
    if (any)
        pState->dwPacketNumber = (DWORD)InterlockedIncrement(&s_packet);
    return any;
}
