/*
 * Fixture for src/ambito.c, the wrapper of 0xE31D0 (script variable lookup
 * that climbs the scope chain), commit 26c2493.
 *
 * obiwan_scope_orig below is a MODEL of the generated function, written from
 * the analysis in ambito.c, not the generated code itself: look the variable
 * up in the scope's std::map (map object at scope+0x24, head node pointer
 * first; MSVC 32-bit node: left +0, parent +4, right +8, isnil +0xD, key
 * +0x10, value +0x14, a lower_bound walk like 0x99B70), and on a miss call
 * sub_000E31D0 again with the parent scope at +0x44. Calls go through the
 * wrapper, as the forced include (ambito_gen.h) makes them in the build.
 *
 * Cases: variable in the first scope; in a grandparent; in no scope with the
 * fix on (NULL, stack balanced, [SCOPE] line); in no scope with
 * RECOMP_FIX_SCOPE_NULL=0, where the model walks guest page 0 and never meets
 * a nil node: the old hang, shown by an iteration cap instead of a spin.
 */
#include "recomp_types.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint8_t scope_test_mem[SCOPE_TEST_MEM_SIZE];
uint32_t g_eax, g_ecx, g_esp;

void sub_000E31D0(void);   /* src/ambito.c */

static int s_fix = 1;
int xbox_RecompFix(const char *name)
{
    (void)name;
    return s_fix;
}

#define WALK_CAP 1000000u
static int s_hung;

/* lower_bound over the scope's map; returns the node or the head on a miss. */
static uint32_t model_lower_bound(uint32_t head, uint32_t key)
{
    uint32_t node = MEM32(head + 4u), result = head, steps = 0;
    while (!MEM8(node + 0xDu)) {
        if (++steps > WALK_CAP) { s_hung = 1; return head; }
        if (MEM32(node + 0x10u) < key) node = MEM32(node + 8u);
        else { result = node; node = MEM32(node); }
    }
    return result;
}

void obiwan_scope_orig(void)
{
    uint32_t scope = g_ecx, var = MEM32(g_esp + 4u);
    uint32_t head = MEM32(scope + 0x24u);
    uint32_t hit = model_lower_bound(head, var);
    if (s_hung) { g_eax = 0xDEADDEADu; g_esp += 8u; return; }
    if (hit != head && MEM32(hit + 0x10u) == var) {
        g_eax = MEM32(hit + 0x14u);
        g_esp += 8u;
        return;
    }
    /* Miss: push the argument and a return address, recurse on the parent. */
    g_esp -= 8u;
    MEM32(g_esp + 4u) = var;
    MEM32(g_esp) = 0x000E3200u;
    g_ecx = MEM32(scope + 0x44u);
    sub_000E31D0();
    g_esp += 8u;   /* ret 4 of this frame */
}

/* Scope with a one-entry map {key -> value} (key 0: empty map). */
static uint32_t s_next = 0x10000u;
static uint32_t alloc(uint32_t n) { uint32_t a = s_next; s_next += (n + 15u) & ~15u; return a; }
static uint32_t make_scope(uint32_t parent, uint32_t key, uint32_t value)
{
    uint32_t scope = alloc(0x60), head = alloc(0x20);
    MEM32(scope + 0x24u) = head;
    MEM32(scope + 0x44u) = parent;
    MEM8(head + 0xDu) = 1;               /* head is nil */
    if (key) {
        uint32_t node = alloc(0x20);
        MEM32(node) = head; MEM32(node + 8u) = head; MEM32(node + 4u) = head;
        MEM8(node + 0xDu) = 0;
        MEM32(node + 0x10u) = key; MEM32(node + 0x14u) = value;
        MEM32(head + 4u) = node;
    } else {
        MEM32(head + 4u) = head;
    }
    return scope;
}

static int failures;
static void check(int ok, const char *what)
{
    printf("  %-60s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

static uint32_t lookup(uint32_t scope, uint32_t var)
{
    uint32_t esp0 = 0x000F0000u;
    g_esp = esp0 - 8u;                   /* caller pushed var and the return */
    MEM32(g_esp + 4u) = var;
    MEM32(g_esp) = 0x00080350u;
    g_ecx = scope; g_eax = 0x11111111u; s_hung = 0;
    sub_000E31D0();
    check(g_esp == esp0, "  stack balanced after the call");
    return g_eax;
}

int main(int argc, char **argv)
{
    uint32_t root, mid, leaf;
    /* ambito.c reads RECOMP_FIX_SCOPE_NULL once per process, so the old
     * behaviour runs in a process of its own: test_scope_null off */
    int off = argc > 1 && strcmp(argv[1], "off") == 0;
    memset(scope_test_mem, 0, sizeof scope_test_mem);
    root = make_scope(0, 0x5000u, 0xAAAA0001u);
    mid  = make_scope(root, 0, 0);
    leaf = make_scope(mid, 0x7000u, 0xBBBB0002u);

    if (off) {
        printf("scope_null: variable in no scope, RECOMP_FIX_SCOPE_NULL=0\n");
        s_fix = 0;
        (void)lookup(leaf, 0x9000u);
        check(s_hung, "old behaviour walks page 0 without end (cap hit)");
    } else {
        printf("scope_null: variable in the first scope\n");
        check(lookup(leaf, 0x7000u) == 0xBBBB0002u && !s_hung, "found in leaf");
        printf("scope_null: variable two scopes up\n");
        check(lookup(leaf, 0x5000u) == 0xAAAA0001u && !s_hung, "found in root via parent search");
        printf("scope_null: variable in no scope, fix on\n");
        check(lookup(leaf, 0x9000u) == 0 && !s_hung, "NULL at the root's NULL parent, no hang");
        printf("scope_null: NULL scope passed directly, fix on\n");
        check(lookup(0, 0x9000u) == 0 && !s_hung, "NULL scope returns NULL");
    }

    printf("%s\n", failures ? "scope_null: FAILED" : "scope_null: all passed");
    return failures ? 1 : 0;
}
