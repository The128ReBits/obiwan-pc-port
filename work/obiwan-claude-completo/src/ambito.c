#include "recomp_types.h"

/* (Claude, 2026-12-20) The "no image" hang: a few seconds after a level loads
 * the game thread could spin for good inside 0x99B70 (std::map lower_bound).
 *
 * 0xE31D0 (thiscall, ecx = scope, one stack argument = variable descriptor)
 * looks a variable up in the scope's map at +0x24 and, on a miss, calls
 * itself with the parent scope at +0x44. When the variable is in no scope the
 * root's parent, NULL, comes next. On the Xbox that read faults; here guest
 * page 0 reads as zeros, the tree walk in 0x99B70 never meets its sentinel
 * and the thread loops forever with the last frame on screen.
 *
 * The wrapper stops the climb at NULL and returns NULL, the value every
 * caller seen (e.g. 0x80350) already copes with: it goes through
 * dynamic_cast, whose NULL result only trips a debug assert (0x11730, empty
 * in this build). RECOMP_FIX_SCOPE_NULL=0 restores the old behaviour. */

#include <stdio.h>

extern int xbox_RecompFix(const char *name);
void obiwan_scope_orig(void);
void sub_000E31D0(void);

static int s_scope_fix = -1;
static unsigned s_scope_hits;

void sub_000E31D0(void)
{
    if (g_ecx < 0x00010000u) {
        if (s_scope_fix < 0) s_scope_fix = xbox_RecompFix("SCOPE_NULL") ? 1 : 0;
        if (s_scope_fix) {
            if (s_scope_hits++ < 8) {
                fprintf(stderr, "  [SCOPE] variable 0x%08X not in any scope "
                        "(scope 0x%08X), returning NULL\n",
                        MEM32(g_esp + 4u), g_ecx);
                fflush(stderr);
            }
            g_eax = 0;
            g_esp += 8;        /* ret 4: the return address and the argument */
            return;
        }
    }
    obiwan_scope_orig();
}
