/* Differential test of localiza_regs.py: each function in its new x87 form
 * against the form it had before, from the same random guest state.
 *
 *   test_x87_static [runs per function] [only this function]
 *
 * Compared after each run: the 256 KB of guest memory, every guest register
 * (g_fp_cmp apart: nothing reads it), the x87 stack and status, the path
 * taken and the state seen by each call. Two NaNs are equal whatever their
 * payload: a load followed by a store quiets a signalling NaN in one form and
 * is a plain copy in the other. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "recomp_types.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SIZE 0x40000u

ptrdiff_t g_xbox_mem_offset;
int g_force_return;
uint32_t g_xbox_code_lo, g_xbox_code_hi;
RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi, g_ebp;
RECOMP_TLS uint32_t g_fs_base, g_seh_ebp, g_eflags, g_mxcsr;
RECOMP_TLS double g_fp_stack[8];
RECOMP_TLS int g_fp_top, g_df, g_fp_cmp;
RECOMP_TLS uint16_t g_fp_control_word, g_fp_cc;
RECOMP_TLS RecompXmm g_xmm0, g_xmm1, g_xmm2, g_xmm3, g_xmm4, g_xmm5, g_xmm6, g_xmm7;
volatile uint32_t g_icall_trace[ICALL_TRACE_SIZE], g_icall_trace_idx;
volatile uint64_t g_icall_count;
int32_t g_xbox_guest_cpu_preempt;
void xbox_GuestCpuPreempt(uint32_t va) { (void)va; }

uint32_t t_ticks, t_path;
static jmp_buf t_out;
static uint32_t t_log, t_calls;

static uint32_t rs;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }

static int no_nan, tame;       /* tame: hardly any value out of a float's range */
unsigned long long t_blocks, t_slow_blocks;
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float value(void)
{
    static const float few[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0.5f, 2.0f, 3.0f, 0.001f, 100.0f };
    uint32_t k = rnd() % 100;
    if (k < 40) return few[rnd() % 9];
    if (k < 97 || tame) return (float)((int)(rnd() % 200001) - 100000) * 0.00137f;
    if (k == 97) return 1e-42f;
    if (k == 98 || no_nan) return no_nan ? 1e10f : 3e38f;
    return rnd() & 1 ? NAN : INFINITY;
}
static uint32_t word(void)
{
    uint32_t k = rnd() % 100;
    if (tame) return k < 90 ? bits(value()) : k < 97 ? 0 : rnd() % 12;
    if (k < 55) return bits(value());
    if (k < 70) return rnd() % 12;
    if (k < 95) return 0x10000u + (rnd() & 0x3FFFFCu);
    k = rnd();
    /* no signalling NaNs: see the note at the top, and some functions then
     * take the copied float apart byte by byte */
    return (k & 0x7FFFFFFFu) > 0x7F800000u ? k | 0x00400000u : k;
}

static uint32_t mix(uint32_t h, uint32_t v) { return (h ^ v) * 16777619u; }
static uint32_t state(uint32_t h)
{
    int i;
    h = mix(h, g_eax); h = mix(h, g_ecx); h = mix(h, g_edx); h = mix(h, g_esp);
    h = mix(h, g_ebx); h = mix(h, g_esi); h = mix(h, g_edi); h = mix(h, g_ebp);
    h = mix(h, g_seh_ebp); h = mix(h, g_eflags); h = mix(h, (uint32_t)g_df);
    h = mix(h, g_fp_cc); h = mix(h, g_fp_control_word); h = mix(h, (uint32_t)g_fp_top & 7u);
    for (i = 0; i < 8; ++i) {
        uint64_t u = 0x7FF8000000000000ull;
        if (g_fp_stack[i] == g_fp_stack[i]) memcpy(&u, &g_fp_stack[i], 8);
        h = mix(h, (uint32_t)u); h = mix(h, (uint32_t)(u >> 32));
    }
    return h;
}

/* What a callee may do: use up its return address, leave rubbish in the
 * scratch registers, return a float on the x87 stack or take one from it. */
void t_call(uint32_t va)
{
    uint32_t h = va * 2654435761u;
    t_log = mix(mix(state(t_log), va), t_path);
    ++t_calls;
    if (++t_ticks > 3000u) longjmp(t_out, 1);
    g_esp += 4;
    g_eax = word(); g_ecx = word(); g_edx = word();
    g_fp_cc = (uint16_t)(rnd() & 0x4500u);
    MEM32(word()) = word();
    h >>= 29;
    if (h < 2) { g_fp_top = (g_fp_top + 7) & 7; g_fp_stack[g_fp_top] = value(); }
    else if (h == 2) g_fp_top = (g_fp_top + 1) & 7;
}
void t_tick_out(void) { longjmp(t_out, 1); }

#define T(n) void N_##n(void); void V_##n(void);
#include "lista.inc"
#undef T
#define T(n) { #n, N_##n, V_##n },
static const struct { const char *name; void (*f[2])(void); } list[] = {
#include "lista.inc"
};

typedef struct { uint32_t st, log, path, ticks, calls; int how; } Result;
static uint8_t *mem, start_mem[SIZE], end_mem[SIZE];

static int guarded(void (*f)(void))
{
    __try { f(); return 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return (int)GetExceptionCode(); }
}

static void run(void (*f)(void), uint32_t seed, Result *r)
{
    int i;
    rs = seed;
    g_eax = word(); g_ecx = word(); g_edx = word(); g_ebx = word(); g_esi = word(); g_edi = word();
    g_ebp = word(); g_seh_ebp = 0x10000u + (rnd() & 0x3FFFCu);
    g_esp = 0x10000u + (rnd() & 0x3FFFCu);
    g_df = 0; g_eflags = 2; g_mxcsr = 0x1F80;
    for (i = 0; i < 8; ++i) g_fp_stack[i] = value();
    g_fp_top = rnd() & 7;
    g_fp_cc = (uint16_t)(rnd() & 0x4500u);
    g_fp_control_word = (uint16_t)((rnd() & 1 ? 0x037Fu : rnd() & 1 ? 0x007Fu : 0x027Fu) | (rnd() % 4 ? 0 : (rnd() & 0xC00u)));
    g_fs_base = 0x20000;
    t_ticks = 0; t_path = 2166136261u; t_log = 2166136261u; t_calls = 0;
    memset(r, 0, sizeof *r);
    if (!setjmp(t_out)) { r->how = guarded(f); if (!r->how) r->st = state(2166136261u); }
    else r->how = 1;
    r->log = t_log; r->path = t_path; r->ticks = t_ticks; r->calls = t_calls;
}

static int same_mem(const uint8_t *a, const uint8_t *b)
{
    uint32_t i, k;
    if (!memcmp(a, b, SIZE)) return 1;
    for (i = 0; i < SIZE; ++i)
        if (a[i] != b[i]) {
            /* the float may be stored at any byte */
            for (k = i < 3 ? 0 : i - 3; k <= i && k + 4 <= SIZE; ++k) {
                uint32_t x, y;
                memcpy(&x, a + k, 4); memcpy(&y, b + k, 4);
                if ((x & 0x7FFFFFFFu) > 0x7F800000u && (y & 0x7FFFFFFFu) > 0x7F800000u) break;
            }
            if (k > i || k + 4 > SIZE) return 0;
        }
    return 1;
}

int main(int argc, char **argv)
{
    unsigned runs = argc > 1 ? (unsigned)atoi(argv[1]) : 100, n, k, bad = 0, i, j;
    unsigned long long whole = 0, cut = 0, faults = 0, all = 0, calls = 0;
    HANDLE sec = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, SIZE, NULL);
    uint8_t *base = VirtualAlloc(NULL, 0x100000000ull + 2 * SIZE, MEM_RESERVE, PAGE_NOACCESS);
    no_nan = getenv("T_NO_NAN") != NULL;
    setvbuf(stdout, NULL, _IONBF, 0);
    VirtualFree(base, 0, MEM_RELEASE);
    base = (uint8_t *)(((uintptr_t)base + 0xFFFF) & ~(uintptr_t)0xFFFF);
    for (i = 0; i <= 0x100000000ull / SIZE; ++i)
        if (!MapViewOfFileEx(sec, FILE_MAP_ALL_ACCESS, 0, 0, SIZE, base + (size_t)i * SIZE)) {
            printf("FAIL: cannot map the guest space (%lu)\n", GetLastError());
            return 2;
        }
    mem = base;
    g_xbox_mem_offset = (ptrdiff_t)base;
    for (n = 0; n < sizeof list / sizeof *list; ++n) {
        unsigned wrong = 0;
        if (argc > 2 && strcmp(argv[2], list[n].name)) continue;
        for (k = 0; k < runs; ++k) {
            Result a, b;
            tame = k >> 2 & 1;
            if (!(k & 3)) {
                rs = 0x9E3779B9u * (n * 1000u + k + 1u) | 1u;
                for (i = 0; i < SIZE / 4; ++i) ((uint32_t *)start_mem)[i] = word();
            }
            memcpy(mem, start_mem, SIZE);
            run(list[n].f[1], 0x85EBCA6Bu * (n * 4096u + k + 1u) | 1u, &b);
            memcpy(end_mem, mem, SIZE);
            memcpy(mem, start_mem, SIZE);
            run(list[n].f[0], 0x85EBCA6Bu * (n * 4096u + k + 1u) | 1u, &a);
            ++all; calls += b.calls;
            if (b.how == 0) ++whole; else if (b.how == 1) ++cut; else ++faults;
            if (memcmp(&a, &b, sizeof a) || !same_mem(mem, end_mem)) {
                if (!wrong++) {
                    printf("DIFF %s run %u: how %x/%x state %08x/%08x calls %u/%u %s path %s memory %s\n",
                           list[n].name, k, a.how, b.how, a.st, b.st, a.calls, b.calls,
                           a.log == b.log ? "same" : "DIFFERENT", a.path == b.path ? "same" : "DIFFERENT",
                           same_mem(mem, end_mem) ? "same" : "DIFFERENT");
                    for (i = 0, j = 0; i < SIZE && j < 6; i += 4)
                        if (*(uint32_t *)(mem + i) != *(uint32_t *)(end_mem + i) && ++j)
                            printf("     %05x: %08x / %08x\n", i, *(uint32_t *)(mem + i), *(uint32_t *)(end_mem + i));
                }
            }
        }
        if (wrong) { ++bad; printf("     %s: %u of %u runs\n", list[n].name, wrong, runs); }
    }
    printf("%u functions, %llu runs: %llu to the end, %llu cut in a loop, %llu faulted, %llu calls\n",
           (unsigned)(sizeof list / sizeof *list), all, whole, cut, faults, calls);
    printf("%llu blocks, %llu of them with 24-bit precision\n", t_blocks, t_slow_blocks);
    printf(bad ? "FAIL: %u functions differ\n" : "PASS\n", bad);
    return bad != 0;
}
