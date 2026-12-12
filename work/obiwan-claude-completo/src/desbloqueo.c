/* Every level unlocked (2026-11-29). Off by default since 0.4.1 (issue #2:
 * it was a testing aid and shipped on in 0.4.0); RECOMP_DESBLOQUEAR_TODO=1
 * turns it on.
 *
 * What the game keeps (read in the generated code):
 *  - The profile block is MEM32(0x49B960). It holds 7 player slots of 0x130
 *    bytes from +0xA9C; +0x12EC is the active slot.
 *  - Slot+0x3C is the highest level reached (0..26, the 27 lines of
 *    data/levels/LevelList.txt). SetCurrentLevel (0x96200) only ever raises
 *    it.
 *  - RunFrontEndFlow (0xB7830), from 0xB7FC2 on, reads it to build the
 *    mission menu: misUnlock = highest + 1 missions can be chosen, and
 *    bonus01..05 turn to "yes" once highest passes SA_01, SA_02, SA_03,
 *    L05_7... So highest = 26 opens every mission and every bonus. The score
 *    flags per level (+0x1330) are not touched: those are what the player
 *    earned.
 *
 * Where it is done:
 *  - After LoadProfileSavegame (0xB1D90, thiscall: ecx = profile block,
 *    [esp+4] = the slot or +0x12F0 to fill) loads a slot.
 *  - At the start of RunFrontEndFlow, for the active slot, so a profile made
 *    in this session is opened too.
 * The game writes the raised value into the save the next time it saves.
 *
 * The console command w_unlockall (debug command 0x11) is not this: it runs
 * the list at 0x4F057C (0x11540) and only opens the current level's doors.
 *
 * The generated functions keep their bodies; src/desbloqueo_gen.h, forced
 * into their generated file, compiles the two definitions as
 * obiwan_lps_orig and obiwan_rfe_orig. */
#include <stdio.h>
#include <stdlib.h>
#include "recomp_types.h"

void obiwan_lps_orig(void);
void obiwan_rfe_orig(void);
void LoadProfileSavegame(void);
void RunFrontEndFlow(void);

#define PROFILE_PTR  0x0049B960u
#define SLOTS        0xA9Cu
#define SLOT_SIZE    0x130u
#define NSLOTS       7u
#define ACTIVE_SLOT  0x12ECu
#define SLOT_HIGHEST 0x3Cu
#define LAST_LEVEL   26

static int des_on = -1;

static void des_init(void)
{
    const char *v;
    if (des_on >= 0) return;
    v = getenv("RECOMP_DESBLOQUEAR_TODO");
    des_on = v && v[0] == '1';
}

/* Raise the highest level of one slot of the profile block prof. */
static void des_subir(uint32_t prof, uint32_t slot, const char *donde)
{
    int32_t h;
    if (prof < 0x10000u || slot < prof + SLOTS || slot >= prof + SLOTS + NSLOTS * SLOT_SIZE ||
        (slot - prof - SLOTS) % SLOT_SIZE)
        return;
    if (!MEM8(slot)) return;            /* empty slot (CommitActivePlayerProfile's test) */
    h = (int32_t)MEM32(slot + SLOT_HIGHEST);
    if (h >= LAST_LEVEL) return;
    MEM32(slot + SLOT_HIGHEST) = LAST_LEVEL;
    fprintf(stderr, "[DESBLOQUEO] %s: slot %u, nivel mas alto %d -> %d\n", donde,
            (unsigned)((slot - prof - SLOTS) / SLOT_SIZE), (int)h, LAST_LEVEL);
}

void LoadProfileSavegame(void)
{
    uint32_t prof = g_ecx, slot = MEM32(g_esp + 4);
    obiwan_lps_orig();
    des_init();
    if (des_on) des_subir(prof, slot, "partida cargada");
}

/* Claude completo-9 (2026-12-07), issue #9 (the LucasArts logo in
 * widescreen). xbox_frontend_hint tells the presenter that a frame belongs to
 * the front end (shown at 4:3, as on the Xbox) and panoramica.c to keep the
 * authored camera; RunFrontEndFlow below raises it. On a first boot
 * RunTitleMainLoop (0x25730) calls LoadOptionalStartupBundle (0x20BB80,
 * d:\startup.bndl; data/scripts/Startup.script plays LECLogo_domestic.swf)
 * before StartFrontEnd (0xA32E0) reaches RunFrontEndFlow, so the logo could
 * be drawn with the hint still at -1: wide, with the 3D camera opened (Leo's
 * pictures of 0.4.5). A first boot has no launch data and shows only the
 * logo and the front end, so it counts as front end from the start. A
 * relaunched process (RECOMP_LAUNCH_PAGE, every level change) is left alone:
 * that is where the game is played. RECOMP_FIX_BOOT_MENU=0: as in 0.5.0.
 * Called by main() before the title starts. */
void obiwan_frontend_boot(void)
{
#ifdef _WIN32
    extern volatile int xbox_frontend_hint;
    extern volatile int xbox_boot_logo;
    extern int xbox_RecompFix(const char *name);
    const char *kept = getenv("RECOMP_LAUNCH_PAGE");
    if (kept && *kept) return;
    /* (Claude completo-9, 2026-12-12, issue #9) the logo plays from here
     * until the title opens its next Flash movie (kernel_bridge.c clears
     * it): the presenter gives it plain black sides. */
    xbox_boot_logo = 1;
    if (!xbox_RecompFix("BOOT_MENU")) return;
    xbox_frontend_hint = 1;
#endif
}

void RunFrontEndFlow(void)
{
#ifdef _WIN32
    extern volatile int xbox_frontend_hint;
#endif
    des_init();
    if (des_on) {
        uint32_t prof = MEM32(PROFILE_PTR);
        if (prof >= 0x10000u) {
            uint32_t idx = MEM32(prof + ACTIVE_SLOT);
            if (idx < NSLOTS) des_subir(prof, prof + SLOTS + idx * SLOT_SIZE, "menu");
        }
    }
#ifdef _WIN32
    xbox_frontend_hint = 1;
#endif
    obiwan_rfe_orig();
#ifdef _WIN32
    xbox_frontend_hint = 0;
#endif
}
