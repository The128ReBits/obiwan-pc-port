/*
 * Fixture for src/postura.c, the wrapper of 0x1D21F0 (actor animation table
 * index). obiwan_pose_orig below is a MODEL of the generated function: it
 * stores the argument in actor+0x2F4 and returns with "ret 4". The guest stack
 * is laid out as 0x29A6A0 leaves it: its own return address 0x54 bytes above
 * the setter's argument (three pushes, 0x38 of locals, four pushes).
 *
 * Run without arguments for the fix on, with "off" for
 * RECOMP_FIX_POSE_AFTER_HOLSTER=0.
 */
#include "recomp_types.h"
#include <stdio.h>
#include <string.h>

uint8_t pose_test_mem[POSE_TEST_MEM_SIZE];
uint32_t g_eax, g_ecx, g_esp;

void sub_001D21F0(void);   /* src/postura.c */

static int s_fix = 1, s_bad;
int xbox_RecompFix(const char *name)
{
    if (strcmp(name, "POSE_AFTER_HOLSTER")) { printf("wrong switch %s\n", name); s_bad++; }
    return s_fix;
}

void obiwan_pose_orig(void)
{
    MEM32(g_ecx + 0x2F4u) = MEM32(g_esp + 4u);
    g_esp += 8u;
}

#define ACTOR 0x1000u
#define STACK 0x80000u

static void check(const char *what, uint32_t ret, uint32_t outer,
                  uint32_t now, uint32_t asked, uint32_t want)
{
    memset(pose_test_mem, 0, sizeof pose_test_mem);
    g_ecx = ACTOR;
    g_esp = STACK;
    MEM32(ACTOR + 0x2F4u) = now;
    MEM32(STACK) = ret;
    MEM32(STACK + 4u) = asked;
    MEM32(STACK + 8u + 0x54u) = outer;
    sub_001D21F0();
    if (MEM32(ACTOR + 0x2F4u) != want || g_esp != STACK + 8u) {
        printf("FAIL %s: index %u (want %u), esp %+d (want +8)\n", what,
               MEM32(ACTOR + 0x2F4u), want, (int)(g_esp - STACK));
        s_bad++;
    } else {
        printf("ok   %s\n", what);
    }
}

int main(int argc, char **argv)
{
    const uint32_t script = 0x0016E7BEu, attach = 0x0029A94Bu, holster = 0x002961B0u;
    if (argc > 1 && !strcmp(argv[1], "off")) s_fix = 0;
    check("the script chooses a pose", script, 0, 0, 1, 1);
    check("the script goes back to 0", script, 0, 1, 0, 0);
    check("the script, with a stale holster address above", script, holster, 1, 0, 0);
    check("holster finished, pose never chosen", attach, holster, 0, 0, 0);
    check("holster finished after the script's order", attach, holster, 1, 0, s_fix ? 1 : 0);
    check("a weapon taken out still resets the pose", attach, 0x00297AAAu, 1, 0, 0);
    printf("%s (fix %s)\n", s_bad ? "FAILED" : "all passed", s_fix ? "on" : "off");
    return s_bad ? 1 : 0;
}
