/* (Claude, 2026-12-28) The developers' debug menu, still inside the USA XBE.
 *
 * The game builds the whole menu at start-up (0xA6EF0, "DebugMenu.cpp": every
 * level, test objects, start positions, sound, render...) and still has the
 * client state that shows it (0xA), but the code that opened it and moved
 * through it is gone. With RECOMP_MENU_SECRETO=1 this file does that part:
 *
 *   both sticks pressed for half a second   open and close
 *   D-pad or left stick                     move
 *   A                                       choose
 *   B                                       back
 *
 * While it is open the game gets an idle pad and its own "timescale" is held
 * at a hundredth, so nothing happens to the player behind the menu. The buttons are read where the
 * title reads them (Xbe_XInputGetState, src/mando.c) and acted on at the start
 * of the next main-loop frame (sub_0021BFF0, src/tas.c), on the title's own
 * thread. Without the option nothing here touches the game. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp_types.h"
#include "menu_secreto.h"
#ifdef _WIN32
#include <windows.h>
#include "kernel.h"
#define now_ms() GetTickCount64()
#else
#include <time.h>
static uint64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}
#endif

void sub_000A0A20(void);                /* client: change state (ecx, [esp+4]; ret 4) */
void sub_00118070(void);                /* stop the music and voices (ecx) */
void sub_0009E3C0(void);                /* restart in a level (ecx, [esp+4] 1 = main menu, [esp+8] name; ret 8) */

#define ROOT_MENU      0x0049B980u
#define CURRENT_MENU   0x0049B984u
#define GAME           0x00481684u
#define GAME_CLIENT    0x4Cu
#define CLIENT_STATE   0xE4u
#define STATE_ID       0x20u
#define STATE_PLAY     4u              /* 8 is a scene, 0xB the main menu */
#define STATE_MENU     0xAu
#define MENU_PARENT    0x20u
#define MENU_FIRST     0x28u            /* children: begin, end */
#define MENU_LAST      0x2Cu
#define MENU_SELECTED  0x34u            /* -1 is the ".." line of a submenu */
#define VT_ACTIVATE    8u
#define TIMESCALE      0x004F2AB0u     /* value of the game's "timescale" variable */
#define SESSION        0x0049B960u
#define SESSION_SOUND  0xE8u
#define SOUND          0x0049B858u
#define SLOW           0.0101f         /* not one of the menu's own values */

enum { UP = 1, DOWN = 2, OK = 4, BACK = 8, TOGGLE = 16 };
enum { LINES = 20, HOLD_MS = 500, REPEAT_FIRST_MS = 400, REPEAT_MS = 90 };

static int s_on = -1;
static volatile long s_orders;          /* pad to frame */
static volatile int s_open, s_swallow;
static uint32_t s_before = STATE_PLAY;
static float s_speed;
static int s_slowed;

int menu_secreto_on(void)
{
    if (s_on < 0) {
        const char *v = getenv("RECOMP_MENU_SECRETO");
        s_on = v && v[0] == '1';
    }
    return s_on;
}

static void order(int what)
{
#ifdef _WIN32
    InterlockedOr(&s_orders, what);
#else
    __atomic_fetch_or(&s_orders, what, __ATOMIC_SEQ_CST);
#endif
}

static int take_orders(void)
{
#ifdef _WIN32
    return (int)InterlockedExchange(&s_orders, 0);
#else
    return (int)__atomic_exchange_n(&s_orders, 0, __ATOMIC_SEQ_CST);
#endif
}

/* `state` is the XINPUT_STATE the title just received for `handle`. */
void menu_secreto_pad(uint32_t handle, uint32_t state)
{
    static struct { uint32_t handle; int held, fired; uint64_t since, next; } pad[4];
    uint32_t buttons;
    int16_t y;
    int i, held = 0;
    uint64_t t;

    if (!menu_secreto_on() || g_eax != 0 || !state) return;
    for (i = 0; i < 4 && pad[i].handle && pad[i].handle != handle; i++) { }
    if (i == 4) { memset(pad, 0, sizeof pad); i = 0; }
    pad[i].handle = handle;
    t = now_ms();
    buttons = MEM16(state + 4);
    y = (int16_t)MEM16(state + 16);
    if ((buttons & 1u) || y > 16384) held |= UP;
    if ((buttons & 2u) || y < -16384) held |= DOWN;
    if (MEM8(state + 6) > 64) held |= OK;
    if (MEM8(state + 7) > 64) held |= BACK;

    if ((buttons & 0xC0u) == 0xC0u) {
        if (!pad[i].since) pad[i].since = t;
        if (!pad[i].fired && t - pad[i].since >= HOLD_MS) {
            pad[i].fired = 1;
            order(TOGGLE);
        }
    } else {
        pad[i].since = 0;
        pad[i].fired = 0;
    }
    if (s_open) {
        int fresh = held & ~pad[i].held;
        if (fresh) { order(fresh); pad[i].next = t + REPEAT_FIRST_MS; }
        else if ((held & (UP | DOWN)) && t >= pad[i].next) {
            order(held & (UP | DOWN));
            pad[i].next = t + REPEAT_MS;
        }
    }
    pad[i].held = held;

    /* Closed: the buttons stay hidden until they are let go. */
    if (!s_open && s_swallow && !held && !(buttons & 0xC0u)) s_swallow = 0;
    if (s_open || s_swallow) {
        MEM16(state + 4) = 0;
        for (i = 0; i < 8; i++) MEM8(state + 6 + i) = 0;
        for (i = 0; i < 4; i++) MEM16(state + 14 + i * 2) = 0;
    }
}

static int on_disc(const char *path)
{
#ifdef _WIN32
    xbox_host_char host[MAX_PATH];
    return xbox_translate_path(path, host, MAX_PATH) &&
           GetFileAttributesW(host) != INVALID_FILE_ATTRIBUTES;
#else
    (void)path;
    return 1;
#endif
}

static uint32_t client(void)
{
    uint32_t game = MEM32(GAME);
    return game ? MEM32(game + GAME_CLIENT) : 0;
}

static uint32_t client_state(uint32_t c)
{
    uint32_t s = c ? MEM32(c + CLIENT_STATE) : 0;
    return s ? MEM32(s + STATE_ID) : 0;
}

static void change_state(uint32_t c, uint32_t id)
{
    PUSH32(g_esp, id);
    PUSH32(g_esp, 0);                   /* return address, never used */
    g_ecx = c;
    sub_000A0A20();
}

/* The text of an entry: a std::string at +4 (buffer +4, size +0x14, room +0x18). */
static uint32_t text_at(uint32_t item)
{
    return MEM32(item + 4u + 0x18u) < 16u ? item + 4u + 4u : MEM32(item + 4u + 4u);
}

static void label(uint32_t item, char *out, unsigned room)
{
    uint32_t n = MEM32(item + 4u + 0x14u), p = text_at(item);
    unsigned i;
    for (i = 0; i < n && i + 1 < room; i++) out[i] = (char)MEM8(p + i);
    out[i] = 0;
}

/* Entries that lead nowhere: levels whose terrain is not on the disc (the
 * game stops on them) and tools that wanted the developers' computer. */
static int usable(const char *text)
{
    static const char *const no[] = { "updatesnapshots", "makestreambundle", "convertlog" };
    char path[96];
    unsigned i;
    for (i = 0; i < sizeof no / sizeof *no; i++)
        if (!strcmp(text, no[i])) return 0;
    if (strncmp(text, "vw ", 3)) return 1;
    snprintf(path, sizeof path, "D:\\snapshot\\__%s_ss.tzon", text + 3);
    return on_disc(path);
}

/* What the script order NextLevel ends in (0x179BC7). The menu's own "vw"
 * looks for the level's source file, <level>.tan, which only the developers
 * had, and refuses with a level already loaded. This way the player's
 * progress is left alone too. Does not come back: the game restarts. */
static void go_to_level(uint32_t name)
{
    uint32_t eax = 0;
    PUSH32(g_esp, 0);
    g_ecx = MEM32(SOUND);
    RECOMP_ICALL(MEM32(MEM32(g_ecx) + 0x10u));
    (void)eax;
    PUSH32(g_esp, 0);
    g_ecx = MEM32(MEM32(SESSION) + SESSION_SOUND);
    sub_00118070();
    PUSH32(g_esp, name);
    PUSH32(g_esp, 0);
    PUSH32(g_esp, 0);
    g_ecx = MEM32(SESSION);
    sub_0009E3C0();
}

static void activate(uint32_t item)
{
    uint32_t eax = 0;                   /* RECOMP_ICALL's return value */
    char text[64];
    label(item, text, sizeof text);
    fprintf(stderr, "[MENU] %s%s\n", text, usable(text) ? "" : ": not on this disc");
    fflush(stderr);
    if (!usable(text)) return;
    if (!strncmp(text, "vw ", 3)) {
        go_to_level(text_at(item) + 3u);
        return;
    }
    PUSH32(g_esp, 0);
    g_ecx = item;
    RECOMP_ICALL(MEM32(MEM32(item) + VT_ACTIVATE));
    (void)eax;
}

static void slow_down(int open)
{
    if (open && !s_slowed) {
        s_speed = MEMF(TIMESCALE);
        MEMF(TIMESCALE) = SLOW;
        s_slowed = 1;
    } else if (!open && s_slowed) {
        if (MEMF(TIMESCALE) == SLOW) MEMF(TIMESCALE) = s_speed;     /* else: chosen in the menu */
        s_slowed = 0;
    }
}

static void obey(int orders)
{
    uint32_t c = client(), menu = MEM32(CURRENT_MENU), root = MEM32(ROOT_MENU);
    int count, at, top;

    if (!c || !menu || !root) return;
    if (orders & TOGGLE) {
        uint32_t id = client_state(c);
        if (id == STATE_MENU) change_state(c, s_before);
        else if (id == STATE_PLAY) { s_before = id; change_state(c, STATE_MENU); }
        fprintf(stderr, "[MENU] state %u -> %u\n", id, client_state(c));
        fflush(stderr);
        return;
    }
    if (!s_open) return;
    count = (int)(MEM32(menu + MENU_LAST) - MEM32(menu + MENU_FIRST)) / 4;
    top = menu == root ? 0 : -1;
    at = (int)MEM32(menu + MENU_SELECTED);
    if (orders & UP) at = at <= top ? count - 1 : at - 1;
    if (orders & DOWN) at = at >= count - 1 ? top : at + 1;
    MEM32(menu + MENU_SELECTED) = (uint32_t)at;
    if ((orders & BACK) || ((orders & OK) && at < 0)) {
        if (menu == root) change_state(c, s_before);
        else if (MEM32(menu + MENU_PARENT)) MEM32(CURRENT_MENU) = MEM32(menu + MENU_PARENT);
    } else if ((orders & OK) && at < count) {
        activate(MEM32(MEM32(menu + MENU_FIRST) + (uint32_t)at * 4u));
    }
}

/* Around one main-loop frame. The menu draws all its entries, and the longest
 * lists do not fit on the screen: for that frame the list is cut to the part
 * around the selected entry. */
void menu_secreto_frame(void (*frame)(void))
{
    uint32_t eax = g_eax, ecx = g_ecx, edx = g_edx, esp = g_esp;
    uint32_t menu = 0, first = 0, last = 0, selected = 0;
    int orders = take_orders();

    if (orders) obey(orders);
    s_open = client_state(client()) == STATE_MENU;
    slow_down(s_open);
    if (s_open) {
        s_swallow = 1;
        menu = MEM32(CURRENT_MENU);
        first = MEM32(menu + MENU_FIRST);
        last = MEM32(menu + MENU_LAST);
        selected = MEM32(menu + MENU_SELECTED);
        if ((int)(last - first) / 4 > LINES) {
            int count = (int)(last - first) / 4, from = (int)selected - LINES / 2;
            if (from > count - LINES) from = count - LINES;
            if (from < 0) from = 0;
            MEM32(menu + MENU_FIRST) = first + (uint32_t)from * 4u;
            MEM32(menu + MENU_LAST) = first + (uint32_t)(from + LINES) * 4u;
            MEM32(menu + MENU_SELECTED) = (int)selected < 0 ? selected : selected - (uint32_t)from;
        } else {
            menu = 0;
        }
    }
    g_eax = eax; g_ecx = ecx; g_edx = edx; g_esp = esp;
    frame();
    if (menu) {
        MEM32(menu + MENU_FIRST) = first;
        MEM32(menu + MENU_LAST) = last;
        MEM32(menu + MENU_SELECTED) = selected;
    }
}
