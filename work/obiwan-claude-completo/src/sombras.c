#include "recomp_types.h"
#include "guest_ram.h"

/* (Claude, Jin'ha 5 h) RECOMP_SHADOW_TRACE=1: which characters cast a shadow,
 * and why the others do not. Off by default; with the variable unset the
 * wrapper only reads a cached flag.
 *
 * What the title does (sub_00227150, read in recomp_0087.c): it walks the
 * object list at MEM32(0x491DFC) (next at +8), keeps objects whose +0x54 has
 * the CastShadows bit 0x400000 and whose virtual +0x10 (model) is non-zero,
 * keeps the max(r_maxshadows, 1) nearest to the camera, and calls 0x62AB0
 * (thiscall, ecx = caster) once per kept caster to draw it.
 *
 * Here: the wrapper of 0x62AB0 counts the casters drawn, and once a flip the
 * engine calls obiwan_ShadowTraceFlip, which walks the same list (read only;
 * the virtual call is not made) and prints a [SHADOWS] line when the counts
 * change or every 120 flips: r_maxshadows, objects, objects with the flag,
 * casters drawn, and the first drawn and flagged-but-not-drawn objects with
 * their vtable and position.
 *
 * Blob shadows: the wrapper of 0x233350 (the builder that projects
 * blobshadow.tbm under one object, passed as the first stack argument)
 * counts calls and distinct owners per flip, so the line also tells whether
 * NPCs get the cheap blob shadow instead of a projected one. The list walk stops at 1 << 20 nodes
 * (the title only stops at next == 0; levels have more than 4096 nodes). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void obiwan_caster_orig(void);
void sub_00062AB0(void);
void obiwan_ShadowTraceFlip(void);
void obiwan_blob_orig(void);
void sub_00233350(void);

#define SHADOW_LIST_HEAD 0x00491DFCu
#define SHADOW_MAXCVAR   0x004F1D64u
#define SHADOW_KEEP      8
#define SHADOW_WALK_MAX  (1u << 20)
#define BLOB_KEEP        64

static int s_trace = -1;
static unsigned s_drawn;
static uint32_t s_drawn_obj[SHADOW_KEEP];
static unsigned s_blob_calls, s_blob_objs;
static uint32_t s_blob_obj[BLOB_KEEP];

static int shadow_trace_on(void)
{
    if (s_trace < 0) {
        const char *e = getenv("RECOMP_SHADOW_TRACE");
        s_trace = e && e[0] == '1';
        if (s_trace) fprintf(stderr, "[SHADOWS] trace on (RECOMP_SHADOW_TRACE)\n");
    }
    return s_trace;
}

static int guest_ptr(uint32_t p)
{
    return p >= 0x00010000u && p < GUEST_RAM_END - 0x100u;
}

void sub_00062AB0(void)
{
    if (shadow_trace_on()) {
        if (s_drawn < SHADOW_KEEP) s_drawn_obj[s_drawn] = g_ecx;
        s_drawn++;
    }
    obiwan_caster_orig();
}

void sub_00233350(void)
{
    if (shadow_trace_on()) {
        uint32_t obj = MEM32(g_esp + 4u); /* the owner; ecx is the blob object */
        unsigned i;
        s_blob_calls++;
        for (i = 0; i < s_blob_objs && i < BLOB_KEEP; i++)
            if (s_blob_obj[i] == obj) break;
        if (i == s_blob_objs || i == BLOB_KEEP) {
            if (s_blob_objs < BLOB_KEEP) s_blob_obj[s_blob_objs] = obj;
            s_blob_objs++;
        }
    }
    obiwan_blob_orig();
}

static int was_drawn(uint32_t obj, unsigned drawn)
{
    unsigned i, n = drawn < SHADOW_KEEP ? drawn : SHADOW_KEEP;
    for (i = 0; i < n; i++)
        if (s_drawn_obj[i] == obj) return 1;
    return 0;
}

/* Position as the selection reads it: the object's virtual base (the +4 of
 * the table at +0xC), then +0x6C..+0x74. The title may refresh it first
 * (sub_000BCF90); this is the last value written. */
static void obj_pos(uint32_t obj, float xyz[3])
{
    uint32_t vb = MEM32(obj + 0xCu), p;
    xyz[0] = xyz[1] = xyz[2] = 0.0f;
    if (!guest_ptr(vb)) return;
    p = obj + 0xCu + MEM32(vb + 4u);
    if (!guest_ptr(p)) return;
    memcpy(&xyz[0], (const void *)&MEM32(p + 0x6Cu), 4);
    memcpy(&xyz[1], (const void *)&MEM32(p + 0x70u), 4);
    memcpy(&xyz[2], (const void *)&MEM32(p + 0x74u), 4);
}

void obiwan_ShadowTraceFlip(void)
{
    static unsigned flips, lines, last_total, last_flag, last_drawn, last_blob;
    unsigned total = 0, flagged = 0, drawn = s_drawn, shown = 0;
    unsigned blob_calls = s_blob_calls, blob_objs = s_blob_objs;
    uint32_t node, maxs;
    char miss[512];
    size_t used = 0;
    if (!shadow_trace_on()) return;
    s_drawn = 0;
    s_blob_calls = s_blob_objs = 0;
    flips++;
    node = MEM32(SHADOW_LIST_HEAD);
    miss[0] = 0;
    while (guest_ptr(node) && total < SHADOW_WALK_MAX) {
        uint32_t next = MEM32(node + 8u);
        total++;
        if (MEM32(node + 0x54u) & 0x400000u) {
            flagged++;
            if (!was_drawn(node, drawn) && shown < 6 && used < sizeof miss - 96) {
                float xyz[3];
                obj_pos(node, xyz);
                used += (size_t)snprintf(miss + used, sizeof miss - used, " %08X(vt %08X @%.0f,%.0f,%.0f)",
                                         node, MEM32(node), xyz[0], xyz[1], xyz[2]);
                shown++;
            }
        }
        node = next;
    }
    if (lines >= 400) return;
    if (total == last_total && flagged == last_flag && drawn == last_drawn && blob_objs == last_blob &&
        flips % 120u) return;
    last_total = total; last_flag = flagged; last_drawn = drawn; last_blob = blob_objs;
    maxs = MEM32(SHADOW_MAXCVAR);
    {
        char got[160];
        size_t g = 0;
        unsigned i, n = drawn < SHADOW_KEEP ? drawn : SHADOW_KEEP;
        got[0] = 0;
        for (i = 0; i < n && g < sizeof got - 12; i++)
            g += (size_t)snprintf(got + g, sizeof got - g, " %08X", s_drawn_obj[i]);
        fprintf(stderr, "[SHADOWS] flip %u r_maxshadows %u objects %u castshadows %u drawn %u | drawn:%s | flagged, not drawn:%s\n",
                flips, maxs, total, flagged, drawn, got, miss[0] ? miss : " none");
    }
    lines++;
}
