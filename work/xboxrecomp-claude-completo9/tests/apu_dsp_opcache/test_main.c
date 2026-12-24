/* The GP interpreter's decode cache (pram_opcache) against P memory that
 * changed under it (0.5.6).
 *
 * The interpreter caches the decode of each P word. A write through the
 * DSP's own path clears the entry, but the title writes P memory from its
 * own thread through the MMIO window while the frame thread runs the GP: the
 * frame thread could fetch the old word, the title thread write the new one
 * and clear the entry, and the frame thread then store the old word's decode
 * in the cleared entry. The GP ran the old instruction from then on, until
 * the next write to that word (a stress run of 200000 rewrites left 1203
 * such entries). Each entry now records the word it was decoded from and is
 * used only for that word.
 *
 * The race itself is timing dependent; this test makes its outcome directly:
 * it changes the P word behind the cache's back, as the lost clear did, and
 * checks that the GP runs the word now in memory. */
#include "dsp.h"
#include "interp/dsp_cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *recomp_lookup(unsigned long address) { (void)address; abort(); }
void *recomp_lookup_manual(unsigned long address) { (void)address; abort(); }

#define OP_NOP   0x000000u
#define OP_INC_A 0x000008u      /* inc a */

static int failures;

static void check(int ok, const char *what)
{
    printf("  %-66s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

static void scratch_rw(void *o, uint8_t *p, uint32_t a, size_t l, bool dir)
{
    (void)o; (void)a;
    if (!dir) memset(p, 0, l);
}

static void fifo_rw(void *o, uint8_t *p, unsigned i, size_t l, bool dir)
{
    (void)o; (void)i;
    if (!dir) memset(p, 0, l);
}

/* Run the instruction at P:$000 once; returns A0 afterwards. */
static uint32_t run_p0(DSPState *d, dsp_core_t *c)
{
    c->pc = 0;
    dsp_step(d);
    return c->registers[DSP_REG_A0];
}

int main(void)
{
    DSPState *d = dsp_init(NULL, scratch_rw, fifo_rw, true);
    dsp_core_t *c;
    uint32_t a;

    setvbuf(stdout, NULL, _IONBF, 0);
    printf("apu_dsp_opcache\n");
    if (!d) {
        printf("  dsp_init failed\n");
        return 1;
    }
    c = (dsp_core_t *)d->backend;
    dsp_start_frame(d);
    dsp_set_halt_requested(d, false);
    c->registers[DSP_REG_A0] = 0;
    c->registers[DSP_REG_A1] = 0;
    c->registers[DSP_REG_A2] = 0;

    dsp_write_memory(d, 'P', 0, OP_INC_A);
    a = run_p0(d, c);
    check(a == 1 && c->fault == 0, "inc a written through the DSP runs");
    check(c->pram_opcache[0] != NULL, "its decode is cached");

    /* The lost clear: P:$000 becomes nop, the entry keeps inc a's decode. */
    c->pram[0] = OP_NOP;
    a = run_p0(d, c);
    check(a == 1, "nop in P memory behind a stale entry: runs nop, A unchanged");

    /* And back: the entry now holds nop's decode, the word is inc a again. */
    c->pram[0] = OP_INC_A;
    a = run_p0(d, c);
    check(a == 2, "inc a in P memory behind nop's entry: runs inc a");

    /* The normal path still clears and re-decodes. */
    dsp_write_memory(d, 'P', 0, OP_NOP);
    a = run_p0(d, c);
    check(a == 2 && c->fault == 0, "nop written through the DSP runs");

    dsp_destroy(d);
    printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
