#include "recomp_types.h"

/* (Claude, 2026-12-28) Issue #25: in the council cutscene after ESCAPE!
 * (cut_jc3) Mace Windu can stand up and sit down again between his shots.
 *
 * 0x1D21F0 (thiscall, ecx = actor, one stack argument) sets the animation
 * table index, actor+0x2F4: which idle the actor falls back to when no
 * scripted animation plays (in the council, 0 stands and 1 sits). The script
 * says "UnEquipWeapon MaceWindu" and, some frames later, "SetAnimTableIndex
 * MaceWindu 1". Unequipping is not immediate: when the holster animation has
 * faded out, 0x2960E0 attaches the empty hands (0x29A6A0), and attaching any
 * equipment puts the index back to the actor type's default. If that happens
 * after the script's order, the order is lost and the actor stands up in
 * every gap between two animations. The margin is a few frames.
 *
 * So the reset that comes from the end of a holster keeps an index the script
 * has set. Taking out a weapon still resets it, as before.
 * RECOMP_FIX_POSE_AFTER_HOLSTER=0 restores the old behaviour. */

#include <stdio.h>

extern int xbox_RecompFix(const char *name);
void obiwan_pose_orig(void);
void sub_001D21F0(void);

#define ACTOR_POSE        0x2F4u
#define RET_ATTACH        0x0029A94Bu  /* in 0x29A6A0, after its reset */
#define RET_HOLSTER_DONE  0x002961B0u  /* in 0x2960E0, after calling 0x29A6A0 */
#define ATTACH_FRAME      0x5Cu        /* from our esp to 0x29A6A0's return address */

static int s_pose_fix = -1;
static unsigned s_pose_hits;

void sub_001D21F0(void)
{
    if (MEM32(g_esp) == RET_ATTACH &&
        MEM32(g_esp + ATTACH_FRAME) == RET_HOLSTER_DONE &&
        MEM32(g_ecx + ACTOR_POSE) != 0 &&
        MEM32(g_ecx + ACTOR_POSE) != MEM32(g_esp + 4u)) {
        if (s_pose_fix < 0) s_pose_fix = xbox_RecompFix("POSE_AFTER_HOLSTER") ? 1 : 0;
        if (s_pose_hits++ < 8) {
            fprintf(stderr, "  [POSE] actor 0x%08X: weapon put away after the "
                    "script chose pose %u, %s\n", g_ecx,
                    MEM32(g_ecx + ACTOR_POSE), s_pose_fix ? "kept" : "lost");
            fflush(stderr);
        }
        if (s_pose_fix) {
            g_esp += 8;        /* ret 4: the return address and the argument */
            return;
        }
    }
    obiwan_pose_orig();
}
