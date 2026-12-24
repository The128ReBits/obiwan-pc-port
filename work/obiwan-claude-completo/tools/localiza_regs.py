#!/usr/bin/env python3
"""(2026-12-07) Guest registers in local variables (OBIWAN_LOCAL_REGS).

The generated C keeps eax..edi, esp and the x87 stack in thread-local globals
(RECOMP_TLS, recomp_types.h). Every guest memory access is volatile, and MSVC
cannot tell that a volatile store does not land on one of those globals, so
each translated instruction reloads and stores its registers through the TLS
block. A profile of a combat stretch spends most of the game thread in that
traffic, spread over thousands of functions (no handful of hot spots).

This pass writes a copy of a generated file in which every function where it
is safe works on locals instead:

  - eax..edi/esp (and their g_ names) become rl_eax..rl_esp, loaded on entry;
  - with --fp, the x87 stack becomes a local 8-slot ring (rl_fp, rl_top) and
    the control word / compare state rl_cw, rl_cmp, rl_cc;
  - before every call that can see the globals (direct, indirect, tail, any
    function or macro not known to be pure) and before every return, the
    locals are stored back (RL_FLUSH); after the call they are reloaded
    (RL_RELOAD).

The x87 ring is an exact rotation of g_fp_stack: physical top is
(rl_base + rl_top) & 7 and slot j of rl_fp is g_fp_stack[(rl_base + j) & 7],
so pushes past 8 and reads past the top wrap exactly as before.

Unless --no-static is given (RECOMP_FIX_STATIC_X87=0 at configure time), two
more rewrites follow (2026-12-22). The collision code of a crowded level is
x87 arithmetic, and with a stack index kept in a variable every value lives in
memory and every operation computes an address:

  - the stack top before each statement is the same on every path in nearly
    every function, so it is computed here and each slot becomes a plain local
    (rl_f0..rl_f7) that the compiler can keep in a machine register. Only the
    slots a function names are stored and reloaded around its calls. Where two
    paths meet with different tops the ring with rl_top is kept;
  - an x87 compare followed by fnstsw/test/jcc tests its two operands directly
    instead of building the status word and taking its bits apart. The status
    word is still produced (without branches) for whoever reads it later.

Unless --no-blocks is given (RECOMP_FIX_X87_BLOCKS=0 at configure time), the
runs of arithmetic in those functions then look at the precision once
(fp_blocks, 2026-12-22). The plain form tests the control word after every
operation and may call the 24-bit rounding there, so the compiler can hardly
keep a value in a register. The title runs with the control word at 0x37F, as
the kernel leaves it (counted in a crowded level: 61 of 61 million blocks), and
then nothing is rounded. So a run of statements without labels, jumps or calls
tests the control word once and works in doubles; with 24-bit precision a
separate function does the run in the plain form. The results are the same bits;
only the quiet bit of a signalling NaN that is copied may differ (/O2 folds the
float-double-float round trip of one form and not of the other).

Interrupt routines and DPCs run only at a kernel call (a call: flushed here),
on a device model's own thread, or on the APU frame thread; each saves and
restores the registers and runs on a worker stack (kernel_hal.c irq_run_line,
apu_core.c apu_deliver_irq). Nothing reads another thread's registers.

A function is left exactly as generated when anything is not understood: a
call inside an expression, a call through a pointer, an address taken of a
register, setjmp/longjmp, a preprocessor line other than the x87 helpers, ...
The reasons are counted in the --stats report.

Usage:
  localiza_regs.py --list FILES.txt --out DIR [--stats REPORT] [--fp]
                   [--fp-ratio N] [--skip a.c,b.c] [--only f1,f2]
                   [--exclude f1,f2] [--jobs N] [--no-static] [--no-blocks]
FILES.txt holds one source path per line. For each file where at least one
function changed, the copy is written to DIR (only when its contents differ,
so an unchanged copy keeps its timestamp) and "input|output" is printed.
"""
import argparse
import hashlib
import json
import os
import re
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

REGS = ("eax", "ecx", "edx", "ebx", "esi", "edi", "esp")
REGSET = set(REGS)
GREG = {"g_" + r: r for r in REGS}

TOK = re.compile(r"""
 (?P<com>/\*.*?\*/|//[^\n]*)
|(?P<pp>\#(?:\\\n|[^\n])*)
|(?P<str>"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')
|(?P<id>[A-Za-z_]\w*)
|(?P<num>(?:0[xX][0-9A-Fa-f]*\.?[0-9A-Fa-f]*(?:[pP][+-]?\d+)?
          |(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)[uUlLfF]*)
|(?P<ws>\s+)
|(?P<op><<=|>>=|\+\+|--|->|[-+*/%&|^!=<>]=|&&|\|\||<<|>>|.)
""", re.S | re.X)

FN = re.compile(r"^void (\w+)\(void\)\n\{\n(.*?)^\}[ \t]*$", re.S | re.M)

KEYWORDS = {"if", "while", "for", "switch", "return", "sizeof", "do", "else"}

# Macros and helpers that neither read nor write a guest register or the x87
# state on their own (what they touch is in their arguments).
PURE = {
    "MEM8", "MEM16", "MEM32", "MEM64", "SMEM8", "SMEM16", "SMEM32", "SMEM64",
    "MEMF", "MEMD", "XBOX_PTR", "PUSH32", "POP32",
    "LO8", "HI8", "LO16", "SET_LO8", "SET_HI8", "SET_LO16",
    "ZX8", "ZX16", "SX8", "SX16",
    "CMP_EQ", "CMP_NE", "CMP_L", "CMP_LE", "CMP_G", "CMP_GE",
    "CMP_B", "CMP_BE", "CMP_A", "CMP_AE", "TEST_Z", "TEST_NZ",
    "RECOMP_PARITY8", "RECOMP_DF_STEP", "RECOMP_FCMP", "RECOMP_FCMP_CC",
    "RECOMP_FP_PC", "BSWAP32", "BSWAP16", "RC_ROT", "ROL8",
    "recomp_fist", "recomp_frndint", "recomp_fscale", "recomp_fxam",
    "recomp_f80_load", "recomp_f80_store",
    "recomp_x87_sin", "recomp_x87_cos", "recomp_x87_sincos", "recomp_x87_tan",
    "fabs", "sqrt", "atan2", "isfinite", "log2", "expm1",
    "memcpy", "memset", "_mm_sfence",
    "RECOMP_ATOMIC_CAS32", "RECOMP_ATOMIC_ADD32",
    "obiwan_apu_rd32", "obiwan_apu_wr32",
}
FP_MACROS = {"fp_push", "fp_pop", "fp_top", "fp_st", "fp_st1"}
# Pure for the integer registers, but they write g_fp_cc themselves.
FP_SPECIAL = {"recomp_fp_trig_in_range", "recomp_fprem"}
FORBIDDEN = {"setjmp", "_setjmp", "longjmp", "recomp_setjmp_slot",
             "recomp_guest_longjmp", "__try", "__except", "__finally"}

# Argument positions a macro only reads (a register there is not written).
RO_ALL = {
    "MEM8", "MEM16", "MEM32", "MEM64", "SMEM8", "SMEM16", "SMEM32", "SMEM64",
    "MEMF", "MEMD", "XBOX_PTR", "LO8", "HI8", "LO16", "ZX8", "ZX16", "SX8",
    "SX16", "CMP_EQ", "CMP_NE", "CMP_L", "CMP_LE", "CMP_G", "CMP_GE", "CMP_B",
    "CMP_BE", "CMP_A", "CMP_AE", "TEST_Z", "TEST_NZ", "RECOMP_PARITY8",
    "RECOMP_DF_STEP", "RECOMP_FCMP", "RECOMP_FCMP_CC", "RECOMP_FP_PC",
    "fp_push", "fp_st", "fabs", "sqrt", "atan2", "isfinite", "log2", "expm1",
    "recomp_fist", "recomp_frndint", "recomp_fscale", "recomp_fxam",
    "recomp_x87_sin", "recomp_x87_cos", "recomp_x87_tan", "BSWAP32",
    "BSWAP16", "memcpy", "memset", "obiwan_apu_rd32", "obiwan_apu_wr32",
    "if", "while", "for", "switch", "return", "sizeof",
}
RO_FROM1 = {"PUSH32", "SET_LO8", "SET_HI8", "SET_LO16"}

ASSIGN = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="}

FP_DEFS = {
    "fp_push": "#define fp_push(v) do { double _fp_value = (v); \\\n"
               "        g_fp_top = (g_fp_top + 7u) & 7u; \\\n"
               "        g_fp_stack[g_fp_top] = _fp_value; } while (0)",
    "fp_pop": "#define fp_pop() (g_fp_top = (g_fp_top + 1u) & 7u)",
    "fp_top": "#define fp_top() g_fp_stack[g_fp_top]",
    "fp_st": "#define fp_st(i) g_fp_stack[(g_fp_top + (i)) & 7u]",
    "fp_st1": "#define fp_st1() fp_st(1)",
}
NEW_DEFS = {
    "fp_push": "#define fp_push(v) do { double _fp_value = (v); "
               "rl_top = (rl_top + 7) & 7; rl_fp[rl_top] = _fp_value; } while (0)",
    "fp_pop": "#define fp_pop() (rl_top = (rl_top + 1) & 7)",
    "fp_top": "#define fp_top() rl_fp[rl_top]",
    "fp_st": "#define fp_st(i) rl_fp[(rl_top + (i)) & 7]",
    "fp_st1": "#define fp_st1() fp_st(1)",
}


def norm(s):
    return re.sub(r"\s+|\\\n", "", s)


FP_DEFS_N = {k: norm(v) for k, v in FP_DEFS.items()}

FILE_HEADER = r"""
/* ---- localiza_regs.py (OBIWAN_LOCAL_REGS): guest registers in locals ---- */
#define RL_FP_PC(x) ((rl_cw & 0x300u) ? (double)(x) : recomp_fp_round24(x))
#define RL_GTOP ((rl_base + rl_top) & 7)
#define RL_EQ_UN(a, b) (!((a) < (b)) && !((a) > (b)))
#define RL_TRIG_IN_RANGE(v) rl_trig_in_range((v), &rl_cc)
#define RL_FP_LOAD() do { int _rl_t = g_fp_top & 7; \
    rl_base = (_rl_t - rl_top) & 7; \
    rl_fp[(rl_top + 0) & 7] = g_fp_stack[(_rl_t + 0) & 7]; \
    rl_fp[(rl_top + 1) & 7] = g_fp_stack[(_rl_t + 1) & 7]; \
    rl_fp[(rl_top + 2) & 7] = g_fp_stack[(_rl_t + 2) & 7]; \
    rl_fp[(rl_top + 3) & 7] = g_fp_stack[(_rl_t + 3) & 7]; \
    rl_fp[(rl_top + 4) & 7] = g_fp_stack[(_rl_t + 4) & 7]; \
    rl_fp[(rl_top + 5) & 7] = g_fp_stack[(_rl_t + 5) & 7]; \
    rl_fp[(rl_top + 6) & 7] = g_fp_stack[(_rl_t + 6) & 7]; \
    rl_fp[(rl_top + 7) & 7] = g_fp_stack[(_rl_t + 7) & 7]; } while (0)
#define RL_FP_STORE() do { int _rl_t = (rl_base + rl_top) & 7; \
    g_fp_top = _rl_t; \
    g_fp_stack[(_rl_t + 0) & 7] = rl_fp[(rl_top + 0) & 7]; \
    g_fp_stack[(_rl_t + 1) & 7] = rl_fp[(rl_top + 1) & 7]; \
    g_fp_stack[(_rl_t + 2) & 7] = rl_fp[(rl_top + 2) & 7]; \
    g_fp_stack[(_rl_t + 3) & 7] = rl_fp[(rl_top + 3) & 7]; \
    g_fp_stack[(_rl_t + 4) & 7] = rl_fp[(rl_top + 4) & 7]; \
    g_fp_stack[(_rl_t + 5) & 7] = rl_fp[(rl_top + 5) & 7]; \
    g_fp_stack[(_rl_t + 6) & 7] = rl_fp[(rl_top + 6) & 7]; \
    g_fp_stack[(_rl_t + 7) & 7] = rl_fp[(rl_top + 7) & 7]; } while (0)
/* Status bits C0/C2/C3 of an x87 compare: less 0x0100, equal 0x4000,
 * unordered 0x4500 (RECOMP_FCMP_CC of RECOMP_FCMP), without a branch. */
static __forceinline uint16_t rl_fcmp_cc(double a, double b)
{
    uint32_t lu = !(a >= b), gu = !(a <= b);
    return (uint16_t)((lu << 8) | ((lu ^ gu ^ 1u) << 14) | ((lu & gu) << 10));
}
static __inline int rl_trig_in_range(double value, uint16_t *cc)
{
    if (isfinite(value) && fabs(value) >= 9223372036854775808.0) {
        *cc |= 0x0400u;
        return 0;
    }
    *cc &= (uint16_t)~0x0400u;
    return 1;
}
/* Blocks (fp_blocks): the control word is above 24-bit precision, so nothing
 * is rounded. Same meaning as RL_FP_PC then. */
#define RL_FP_WIDE(x) ((double)(x))
#ifdef _MSC_VER
#define RL_NOINLINE __declspec(noinline)
#else
#define RL_NOINLINE __attribute__((noinline))
#endif
typedef struct {
    uint32_t rl_eax, rl_ecx, rl_edx, rl_ebx, rl_esi, rl_edi, rl_esp, ebp, _fa, _fb;
    int32_t _fas, _fbs;
    int rl_base;
    uint16_t rl_cw, rl_cc;
    double rl_ca, rl_cb, rl_f0, rl_f1, rl_f2, rl_f3, rl_f4, rl_f5, rl_f6, rl_f7;
} rl_fpblk;
/* ---- end localiza_regs.py ---- */

"""


class Bail(Exception):
    pass


def tokenize(s):
    return [(m.lastgroup, m.group()) for m in TOK.finditer(s)]


def merge_tops(a, b):
    if a is None:
        return b
    if b is None or a == b:
        return a
    raise Bail("cima x87 distinta segun el camino")


class StackWalk:
    """The x87 top (0..7, relative to the function's entry) before every
    token. None = code no path reaches. A call leaves it alone: whatever the
    callee pushed or popped moves rl_base instead."""

    def __init__(self, n, T, K, match):
        self.n, self.T, self.K, self.match = n, T, K, match
        self.labels = {}
        self.tops = [None] * n
        self.loops = []         # [break top, continue top or False]
        self.switches = []      # [entry top, has default]

    def run(self):
        for _ in range(64):
            before = dict(self.labels)
            j, s = 0, 0
            while j < self.n:
                j, s = self.stmt(j, s)
            if self.labels == before:
                return s
        raise Bail("cima x87 sin punto fijo")

    def mark(self, a, b, s, inner=True):
        for x in range(a, b):
            self.tops[x] = s
            if inner and self.T(x) in ("fp_push", "fp_pop"):
                raise Bail("push o pop dentro de una expresion")

    def cond(self, j, s):
        if self.T(j) != "(":
            raise Bail("condicion rara")
        e = self.match[j]
        self.mark(j, e + 1, s)
        return e + 1

    def stmt(self, j, s):
        T, K = self.T, self.K
        t = T(j)
        self.tops[j] = s
        if K(j) == "pp" or t == ";":
            return j + 1, s
        if t == "{":
            j += 1
            while T(j) != "}":
                if j >= self.n:
                    raise Bail("llaves desparejadas")
                j, s = self.stmt(j, s)
            self.tops[j] = s
            return j + 1, s
        if t == "if":
            j = self.cond(j + 1, s)
            j, a = self.stmt(j, s)
            if T(j) == "else":
                j, b = self.stmt(j + 1, s)
                return j, merge_tops(a, b)
            return j, merge_tops(a, s)
        if t in ("while", "for"):
            j = self.cond(j + 1, s)
            self.loops.append([s, s])
            j, a = self.stmt(j, s)
            merge_tops(a, s)
            return j, self.loops.pop()[0]
        if t == "do":
            self.loops.append([None, s])
            j, a = self.stmt(j + 1, s)
            if T(j) != "while":
                raise Bail("do raro")
            merge_tops(a, s)
            j = self.cond(j + 1, a)
            if T(j) != ";":
                raise Bail("do raro")
            return j + 1, merge_tops(a, self.loops.pop()[0])
        if t == "switch":
            j = self.cond(j + 1, s)
            self.loops.append([None, False])
            self.switches.append([s, False])
            j, a = self.stmt(j, None)
            out = merge_tops(a, self.loops.pop()[0])
            if not self.switches.pop()[1]:
                out = merge_tops(out, s)
            return j, out
        if t in ("case", "default"):
            if not self.switches:
                raise Bail("case suelto")
            while T(j) != ":":
                j += 1
                if j >= self.n:
                    raise Bail("case raro")
            if t == "default":
                self.switches[-1][1] = True
            return j + 1, merge_tops(s, self.switches[-1][0])
        if t in ("break", "continue"):
            if not self.loops:
                raise Bail(t + " suelto")
            if t == "break":
                self.loops[-1][0] = merge_tops(self.loops[-1][0], s)
            else:
                k = next((x for x in reversed(self.loops) if x[1] is not False), None)
                if k is None:
                    raise Bail("continue suelto")
                merge_tops(k[1], s)
            return j + 2, None
        if t == "goto":
            if K(j + 1) != "id" or T(j + 2) != ";":
                raise Bail("goto raro")
            self.labels[T(j + 1)] = merge_tops(self.labels.get(T(j + 1)), s)
            return j + 3, None
        if t == "return":
            return j + 2, None
        if t in ("else", "}", ")", "]", ":", ""):
            raise Bail("sentencia rara")
        if K(j) == "id" and T(j + 1) == ":":
            s = merge_tops(self.labels.get(t), s)
            self.labels[t] = s
            return j + 2, s
        # Declaration or expression.
        e = j
        while T(e) != ";":
            if e >= self.n or T(e) in ("{", "}") or K(e) == "pp":
                raise Bail("sentencia rara")
            e = self.match[e] + 1 if T(e) in ("(", "[") else e + 1
        if t in ("fp_push", "fp_pop"):
            if T(j + 1) != "(" or self.match[j + 1] != e - 1:
                raise Bail("push o pop dentro de una expresion")
            self.mark(j + 1, e, s)
            if s is not None:
                s = (s + (7 if t == "fp_push" else 1)) & 7
            self.tops[e] = s
            return e + 1, s
        self.mark(j, e + 1, s)
        return e + 1, s


# What `test ah, mask; jcc` after an x87 compare asks about its operands
# (rl_ca, rl_cb). Every form is right for an unordered compare too.
FP_COND = {
    (0x05, "P"): "!(rl_ca < rl_cb)", (0x05, "NP"): "(rl_ca < rl_cb)",
    (0x41, "Z"): "(rl_ca > rl_cb)", (0x41, "NZ"): "!(rl_ca > rl_cb)",
    (0x41, "P"): "!(rl_ca <= rl_cb)", (0x41, "NP"): "(rl_ca <= rl_cb)",
    (0x01, "Z"): "(rl_ca >= rl_cb)", (0x01, "NZ"): "!(rl_ca >= rl_cb)",
    (0x44, "P"): "!(rl_ca == rl_cb)", (0x44, "NP"): "(rl_ca == rl_cb)",
    (0x40, "Z"): "!RL_EQ_UN(rl_ca, rl_cb)", (0x40, "NZ"): "RL_EQ_UN(rl_ca, rl_cb)",
}
FNSTSW = norm("eax = (eax & 0xFFFF0000u) | (uint32_t)(uint16_t)(((g_fp_top & 7u) << 11) | g_fp_cc);")
TEST_AH = re.compile(r"_fa=\(uint32_t\)\(HI8\(eax\)\)&0xFFu;_fb=\(uint32_t\)\((0x[0-9A-Fa-f]+|\d+)\)&0xFFu;$")
FP_JCC = {
    "(TEST_Z(_fa,_fb))": "Z", "(TEST_NZ(_fa,_fb))": "NZ",
    "(RECOMP_PARITY8((_fa)&(_fb)))": "P", "((!RECOMP_PARITY8((_fa)&(_fb))))": "NP",
}


def find_compares(n, T, K, match):
    """(compares, conditions): compares = [(j of g_fp_cmp, j of the comma, j
    of RECOMP_FCMP_CC)], conditions = [(first j, last j, text)]."""
    def text(a, b):
        return "".join(T(x) for x in range(a, b + 1))

    def end_of(j):
        while j < n and T(j) not in (";", "{", "}"):
            j = match[j] + 1 if T(j) in ("(", "[") else j + 1
        return j

    cmps, conds = [], []
    have = in_eax = False   # rl_ca/rl_cb hold the compare; eax its status
    mask = None             # ... and _fa/_fb the test of it
    j = 0
    while j < n:
        t = T(j)
        if t == "g_fp_cmp" and T(j + 1) == "=" and T(j + 2) == "RECOMP_FCMP" and T(j + 3) == "(":
            e = match[j + 3]
            comma = j + 4
            while comma < e and T(comma) != ",":
                comma = match[comma] + 1 if T(comma) in ("(", "[") else comma + 1
            if comma >= e or text(e + 1, e + 8) != ";g_fp_cc=RECOMP_FCMP_CC(g_fp_cmp);":
                raise Bail("comparacion x87 rara")
            cmps.append((j, comma, e + 4))
            have, in_eax, mask = True, False, None
            j = e + 9
            continue
        if t == "if":
            c = match[j + 1]
            kind = FP_JCC.get(text(j + 1, c))
            if mask is not None and (mask, kind) in FP_COND:
                conds.append((j + 2, c - 1, FP_COND[(mask, kind)]))
            if T(c + 1) == "goto":
                j = c + 4       # falls through with everything as it was
                continue
            have, in_eax, mask = False, False, None
            j = c + 1
            continue
        if t in ("{", "}", "else", "do", "while", "for", "switch", "case", "default") \
                or (K(j) == "id" and T(j + 1) == ":"):
            have, in_eax, mask = False, False, None
            j += 2 if T(j + 1) == ":" else 1
            continue
        e = end_of(j)
        if T(e) != ";":
            have, in_eax, mask = False, False, None
            j = max(e, j + 1)
            continue
        s = text(j, e)
        if s == FNSTSW:
            in_eax = have
            mask = None
        else:
            m = None
            if t == "_fa":
                e2 = end_of(e + 1)
                m = TEST_AH.match(text(j, e2)) if T(e2) == ";" else None
            if m:
                mask = int(m.group(1), 0) if in_eax else None
                j = e2 + 1
                continue
            for x in range(j, e):
                y = T(x)
                if y in ("_fa", "_fb"):
                    if T(x + 1) in ASSIGN:
                        mask = None
                elif y in ("eax", "g_eax"):
                    in_eax = False      # read or written: do not care
                elif y in ("g_fp_cmp", "g_fp_cc") and T(x + 1) in ASSIGN:
                    have = in_eax = False
                    mask = None
                elif K(x) == "id" and T(x + 1) == "(" and y not in PURE and y not in FP_MACROS:
                    have = in_eax = False
                    mask = None
        j = e + 1
    return cmps, conds


def analyse(body, file_macros, use_fp, fp_ratio, static):
    """Return (new_body, mode, reason). mode '' = unchanged."""
    toks = tokenize(body)
    sig = [i for i, (k, _) in enumerate(toks) if k not in ("ws", "com")]
    n = len(sig)

    def T(j):
        return toks[sig[j]][1] if 0 <= j < n else ""

    def K(j):
        return toks[sig[j]][0] if 0 <= j < n else ""

    # Matching brackets (sig indices).
    match = {}
    st = []
    for j in range(n):
        t = T(j)
        if t in ("(", "["):
            st.append(j)
        elif t in (")", "]"):
            if not st:
                raise Bail("parentesis desparejados")
            o = st.pop()
            match[o] = j
            match[j] = o
    if st:
        raise Bail("parentesis desparejados")

    fp_defs = {}
    fp_ok = use_fp
    fp_why = ""
    for j in range(n):
        if K(j) != "pp":
            continue
        m = re.match(r"#\s*(\w+)\s*(\w*)", T(j))
        if not m:
            raise Bail("preprocesador raro")
        d, name = m.group(1), m.group(2)
        if d == "undef":
            continue
        if d == "define" and name in FP_DEFS:
            fp_defs[name] = j
            if norm(T(j)) != FP_DEFS_N[name]:
                fp_ok, fp_why = False, "macro x87 distinta"
            continue
        raise Bail("preprocesador: #" + d)

    for j in range(n):
        if K(j) != "id":
            continue
        t = T(j)
        if t in FORBIDDEN:
            raise Bail("prohibido: " + t)
        if t.startswith("rl_") or t.startswith("RL_") or t.startswith("_rl_"):
            raise Bail("nombre rl_ ya usado")
        if t in file_macros and T(j + 1) != "(":
            raise Bail("macro del fichero con registros")

    # Calls.
    calls = []          # (start j, semicolon j, kind)
    fp_special = set()
    fp_ops = 0
    for j in range(n):
        t = T(j)
        if t == ")" and T(j + 1) == "(" and T(j + 2) == ")":
            raise Bail("llamada por puntero")
        if K(j) != "id" or T(j + 1) != "(":
            continue
        if t in KEYWORDS or t in PURE or t.startswith(("XMM_", "MMX_")):
            continue
        if t in FP_MACROS:
            fp_ops += 1
            continue
        if t in FP_SPECIAL:
            fp_special.add(t)
            continue
        close = match.get(j + 1)
        if close is None or T(close + 1) != ";":
            raise Bail("llamada en expresion: " + (t if not t.startswith("sub_") else "sub_*"))
        kind = stmt_kind(j, T, K, match)
        if kind is None:
            raise Bail("llamada fuera de sentencia")
        calls.append((j, close + 1, kind))

    for j in range(n):
        if T(j) == "return" and T(j + 1) != ";":
            raise Bail("return con valor")

    # Registers: used / written.
    used, written = set(), set()
    frames = []
    for j in range(n):
        t = T(j)
        if t == "(":
            frames.append([T(j - 1) if K(j - 1) == "id" else None, 0])
            continue
        if t == ")":
            if frames:
                frames.pop()
            continue
        if t == ",":
            if frames:
                frames[-1][1] += 1
            continue
        if K(j) != "id":
            continue
        r = t if t in REGSET else GREG.get(t)
        if not r:
            continue
        used.add(r)
        if T(j - 1) == "&" and not (K(j - 2) in ("id", "num") or T(j - 2) in (")", "]")):
            raise Bail("direccion de un registro")
        w = T(j + 1) in ASSIGN or T(j + 1) in ("++", "--") or T(j - 1) in ("++", "--")
        if not w:
            for name, idx in frames:
                if name is None or name in RO_ALL:
                    continue
                if name in RO_FROM1 and idx >= 1:
                    continue
                w = True
                break
        if w:
            written.add(r)

    # x87 state.
    fp_names = {"g_fp_stack", "g_fp_top", "g_fp_cmp", "g_fp_cc",
                "g_fp_control_word", "RECOMP_FP_PC"}
    uses_fp = fp_ops > 0 or any(K(j) == "id" and T(j) in fp_names for j in range(n))
    fp_repl = {}        # sig j -> (end j, text)
    if uses_fp and fp_ok:
        try:
            if fp_ops and set(fp_defs) != set(FP_DEFS):
                raise Bail("faltan macros x87")
            if "recomp_fprem" in fp_special:
                raise Bail("fprem")
            skip = set()
            for j in range(n):
                if j in skip or K(j) != "id":
                    continue
                t = T(j)
                if t in ("g_fp_stack", "g_fp_top", "g_fp_cmp", "g_fp_cc", "g_fp_control_word"):
                    if T(j - 1) == "&" and not (K(j - 2) in ("id", "num") or T(j - 2) in (")", "]")):
                        raise Bail("direccion de estado x87")
                if t == "g_fp_stack":
                    if T(j + 1) != "[":
                        raise Bail("g_fp_stack suelto")
                    end = match[j + 1]
                    inner = [T(x) for x in range(j + 2, end)]
                    if inner == ["g_fp_top"]:
                        txt = "rl_fp[rl_top]"
                    elif (len(inner) == 7 and inner[0] == "(" and inner[1] == "g_fp_top"
                          and inner[2] == "+" and K(j + 5) == "num" and inner[4] == ")"
                          and inner[5] == "&" and inner[6] in ("7", "7u", "7U")):
                        txt = "rl_fp[(rl_top + (%s)) & 7]" % inner[3]
                    else:
                        raise Bail("indice x87 raro")
                    fp_repl[j] = (end, txt)
                    skip.update(range(j, end + 1))
                elif t == "g_fp_top":
                    if (T(j + 1) in ASSIGN or T(j + 1) in ("++", "--")
                            or T(j - 1) in ("++", "--")):
                        raise Bail("escribe g_fp_top")
                    fp_repl[j] = (j, "RL_GTOP")
        except Bail as e:
            fp_ok, fp_why = False, str(e)
    do_fp = bool(uses_fp and fp_ok and use_fp
                 and (not calls or fp_ops >= fp_ratio * len(calls)))

    if not used and not do_fp:
        return None, "", "sin registros"

    # Static x87 stack: every slot a local of its own.
    walk = None
    end_top = 0
    st_why = ""
    slots = {}          # sig j -> (end j, slot, is a push)
    if do_fp and static:
        try:
            walk = StackWalk(n, T, K, match)
            end_top = walk.run() or 0
            for j in range(n):
                t = T(j)
                if K(j) != "id" or t not in ("fp_push", "fp_top", "fp_st", "fp_st1", "g_fp_stack"):
                    continue
                top = walk.tops[j] or 0
                end = match[j + 1]
                if t == "fp_push":
                    slots[j] = (j, (top + 7) & 7, True)
                    continue
                k = 0
                if t == "fp_st1":
                    k = 1
                elif t == "fp_st":
                    if end != j + 3 or K(j + 2) != "num":
                        raise Bail("indice x87 raro")
                    k = int(T(j + 2).rstrip("uU"), 0)
                elif t == "g_fp_stack" and end != j + 3:
                    k = int(T(j + 5).rstrip("uU"), 0)
                if T(j - 1) == "&" and not (K(j - 2) in ("id", "num") or T(j - 2) in (")", "]")):
                    raise Bail("direccion de un hueco x87")
                slots[j] = (end, (top + k) & 7, False)
        except Bail as e:
            walk, slots, st_why = None, {}, str(e)
    cmps, conds = find_compares(n, T, K, match) if static else ([], [])

    # ---- emit ----
    before = {}
    after = {}
    repl = {}
    dele = set()

    def add(d, j, s):
        d[sig[j]] = d.get(sig[j], "") + s

    for j in range(n):
        if K(j) != "id":
            continue
        t = T(j)
        r = t if t in REGSET else GREG.get(t)
        if r:
            repl[sig[j]] = "rl_" + r
    def span(j, end, txt):
        repl[sig[j]] = txt
        for x in range(sig[j] + 1, sig[end] + 1):
            dele.add(x)

    if do_fp:
        for j, (end, txt) in fp_repl.items():
            if walk and T(j) == "g_fp_top":
                txt = "((rl_base + %d) & 7)" % (walk.tops[j] or 0)
            elif walk:
                continue
            span(j, end, txt)
        for j in range(n):
            if K(j) == "id":
                t = T(j)
                if t == "g_fp_cmp":
                    repl[sig[j]] = "rl_cmp"
                elif t == "g_fp_cc":
                    repl[sig[j]] = "rl_cc"
                elif t == "g_fp_control_word":
                    repl[sig[j]] = "rl_cw"
                elif t == "RECOMP_FP_PC":
                    repl[sig[j]] = "RL_FP_PC"
                elif t == "recomp_fp_trig_in_range":
                    repl[sig[j]] = "RL_TRIG_IN_RANGE"
        for name, j in fp_defs.items():
            repl[sig[j]] = "" if walk else NEW_DEFS[name]
    if walk:
        for j, (end, slot, push) in slots.items():
            span(j, end, "rl_f%d%s" % (slot, " =" if push else ""))
        for j in range(n):
            if K(j) == "id" and T(j) == "fp_pop":
                span(j, j + 2, "(void)0")
    cc = "rl_cc" if do_fp else "g_fp_cc"
    for j, comma, jc in cmps:
        repl[sig[j]] = "rl_ca"
        repl[sig[j + 2]] = ""
        repl[sig[comma]] = "); rl_cb = ("
        span(jc, jc + 3, "rl_fcmp_cc(rl_ca, rl_cb)")
        repl[sig[jc - 2]] = cc
    for a, b, txt in conds:
        span(a, b, txt)

    consumed = set()
    def top_at(j):
        return str(walk.tops[j] or 0) if walk else ""

    for j, js, kind in calls:
        add(before, j, "{ RL_FLUSH(%s); " % top_at(j))
        if kind == "block" and T(js + 1) == "return" and T(js + 2) == ";":
            consumed.add(js + 1)
            add(after, js + 2, " }")
        else:
            add(after, js, " RL_RELOAD(%s); }" % top_at(j))
    for j in range(n):
        if T(j) == "return" and j not in consumed:
            add(before, j, "{ RL_FLUSH(%s); " % top_at(j))
            add(after, j + 1, " }")

    out = []
    for i, (k, t) in enumerate(toks):
        if i in dele:
            continue
        out.append(before.get(i, ""))
        out.append(repl.get(i, t))
        out.append(after.get(i, ""))
    new_body = "".join(out)

    regs = [r for r in REGS if r in used]
    wr = [r for r in REGS if r in written]
    pro = ["    /* localiza_regs: %s */\n" % ("registros + x87" if do_fp else "registros")]
    for r in regs:
        pro.append("    uint32_t rl_%s = g_%s;\n" % (r, r))
    fl = ["g_%s = rl_%s;" % (r, r) for r in wr]
    rl = ["rl_%s = g_%s;" % (r, r) for r in regs]
    if cmps:
        pro.append("    double rl_ca = 0.0, rl_cb = 0.0;\n")
    if walk:
        names = sorted({slot for _, slot, _ in slots.values()})
        put = sorted({slot for j, (end, slot, push) in slots.items()
                      if push or T(end + 1) in ASSIGN})
        pro.append("    uint16_t rl_cw = g_fp_control_word, rl_cc = g_fp_cc;"
                   " int rl_base = g_fp_top & 7;\n")
        for k in names:
            pro.append("    double rl_f%d = g_fp_stack[(rl_base + %d) & 7];\n" % (k, k))
        fl += ["g_fp_control_word = rl_cw; g_fp_cc = rl_cc; g_fp_top = (rl_base + (t)) & 7;"]
        fl += ["g_fp_stack[(rl_base + %d) & 7] = rl_f%d;" % (k, k) for k in put]
        rl += ["rl_cw = g_fp_control_word; rl_cc = g_fp_cc; rl_base = (g_fp_top - (t)) & 7;"]
        rl += ["rl_f%d = g_fp_stack[(rl_base + %d) & 7];" % (k, k) for k in names]
    elif do_fp:
        pro.append("    uint16_t rl_cw = g_fp_control_word; int rl_cmp = g_fp_cmp;"
                   " uint16_t rl_cc = g_fp_cc;\n")
        pro.append("    double rl_fp[8]; int rl_top = 0, rl_base; RL_FP_LOAD();\n")
        fl += ["g_fp_control_word = rl_cw; g_fp_cmp = rl_cmp; g_fp_cc = rl_cc;",
               "RL_FP_STORE();"]
        rl += ["rl_cw = g_fp_control_word; rl_cmp = g_fp_cmp; rl_cc = g_fp_cc;",
               "RL_FP_LOAD();"]
    arg = "t" if walk else ""
    pro.append("#define RL_FLUSH(%s) do { %s } while (0)\n" % (arg, " ".join(fl)))
    pro.append("#define RL_RELOAD(%s) do { %s } while (0)\n" % (arg, " ".join(rl)))
    epi = "    RL_FLUSH(" + (str(end_top) if walk else "") + ");\n#undef RL_FLUSH\n#undef RL_RELOAD\n"
    mode = "S" if walk else "F" if do_fp else "R"
    if st_why:
        return "".join(pro) + new_body + epi, mode, "x87 con indice: " + st_why
    why = "" if do_fp or not uses_fp else ("x87 global: " + (fp_why or "muchas llamadas"))
    return "".join(pro) + new_body + epi, mode, why


# ---- blocks of x87 arithmetic ----
BLK_TYPE = {"rl_" + r: "uint32_t" for r in REGS}
BLK_TYPE.update({"ebp": "uint32_t", "_fa": "uint32_t", "_fb": "uint32_t",
                 "_fas": "int32_t", "_fbs": "int32_t", "rl_base": "int",
                 "rl_cw": "uint16_t", "rl_cc": "uint16_t",
                 "rl_ca": "double", "rl_cb": "double"})
BLK_TYPE.update({"rl_f%d" % k: "double" for k in range(8)})
BLK_INT = {v for v, ty in BLK_TYPE.items() if ty != "double"} - {"rl_cw", "rl_base"}
BLK_PURE = {"MEM8", "MEM16", "MEM32", "SMEM8", "SMEM16", "SMEM32", "SMEM64", "MEMF", "MEMD",
            "LO8", "HI8", "LO16", "ZX8", "ZX16", "SX8", "SX16", "void",
            "uint8_t", "uint16_t", "uint32_t", "int8_t", "int16_t", "int32_t", "double"}
BLK_ID = re.compile(r"(?<![\w.])[A-Za-z_]\w*")
BLK_STORE = {"MEM8", "MEM16", "MEM32", "SMEM32", "MEMF", "MEMD"}
BLK_OP = re.compile(r"(rl_f\d) = RL_FP_PC\((.*)\)$")
BLK_SQRT = re.compile(r"sqrt\((rl_f\d)\)$")
BLK_SWAP = re.compile(r"\{ double _t = (rl_f\d); (rl_f\d) = (rl_f\d); (rl_f\d) = _t; \}$")
BLK_DUP = re.compile(r"\{ double _t = (rl_f\d); (rl_f\d) =\(_t\); \}$")
BLK_CMP = re.compile(r"(rl_c[ab]) = \((.*)\)$")
BLK_MIN = 3


def close_paren(s, i):
    d = 0
    for j in range(i, len(s)):
        d += {"(": 1, ")": -1}.get(s[j], 0)
        if d == 0:
            return j
    raise Bail("parentesis")


def blk_ids(s):
    return [x for x in BLK_ID.findall(s)]


class Block:
    """A run of statements with no label, jump or call between them. Written
    twice: here with no rounding, for a control word above 24-bit precision,
    and as it was (RL_FP_PC after every operation) in a function of its own."""

    def __init__(self):
        self.lines = []
        self.first, self.written = {}, set()
        self.ops = 0
        self.keep = None            # state right after the last x87 operation

    def read(self, s):
        for v in blk_ids(s):
            if v in BLK_TYPE:
                self.first.setdefault(v, "r")

    def write(self, v):
        self.first.setdefault(v, "w")
        self.written.add(v)

    def move(self, dst, src):
        self.read(src)
        self.write(dst)
        return True

    def pure(self, s, more=()):
        return all(x in BLK_PURE or x in BLK_INT or x in ("rl_cw", "rl_base") or x in more
                   for x in blk_ids(s)) and not re.search(r"(?<![=!<>])=(?!=)|\+\+|--", s)

    def stmt(self, s):
        """Notes what one statement reads and writes; False if it is not one
        of the known forms."""
        slots = {"rl_f%d" % k for k in range(8)}
        if s in ("(void)0", ""):
            return True
        m = BLK_OP.match(s)
        if m:
            if not BLK_SQRT.match(m.group(2)) and not self.pure(m.group(2), slots):
                return False
            self.ops += 1
            return self.move(m.group(1), m.group(2))
        m = re.match(r"(rl_f\d) ?= ?(.*)$", s)
        if m:
            v = m.group(2)
            if not self.pure(re.sub(r"\bfabs\(", "(", v), slots):
                return False
            return self.move(m.group(1), v)
        m = BLK_CMP.match(s)
        if m:
            return self.pure(m.group(2), slots) and self.move(m.group(1), m.group(2))
        if s == "rl_cc = rl_fcmp_cc(rl_ca, rl_cb)":
            return self.move("rl_cc", "rl_ca rl_cb")
        m = re.match(r"(S?MEM\w+)\(", s)
        if m and m.group(1) in BLK_STORE:
            e = close_paren(s, m.end() - 1)
            addr, rest = s[m.end():e], s[e + 1:]
            if not rest.startswith(" = "):
                return False
            v = rest[3:]
            if not self.pure(addr) or not self.pure(re.sub(r"^\(float\)", "", v), slots):
                return False
            self.read(v + " " + addr)
            return True
        m = re.match(r"PUSH32\(rl_esp, (.*)\)$", s)
        if m:
            return self.pure(m.group(1)) and self.move("rl_esp", m.group(1) + " rl_esp")
        m = re.match(r"POP32\(rl_esp, (\w+)\)$", s)
        if m and m.group(1) in BLK_INT and m.group(1) != "rl_esp":
            self.move("rl_esp", "rl_esp")
            self.write(m.group(1))
            return True
        m = re.match(r"SET_(?:LO8|HI8|LO16)\((\w+), (.*)\)$", s)
        if m and m.group(1) in BLK_INT and self.pure(m.group(2)):
            return self.move(m.group(1), m.group(1) + " " + m.group(2))
        m = re.match(r"(\w+)(\+\+|--)$", s)
        if m and m.group(1) in BLK_INT:
            return self.move(m.group(1), m.group(1))
        m = re.match(r"(\w+) = (.*)$", s)
        if m and m.group(1) in BLK_INT and self.pure(m.group(2)):
            return self.move(m.group(1), m.group(2))
        return False

    def line(self, raw):
        s = re.sub(r"/\*.*?\*/", "", raw).strip()
        snap = dict(self.first), set(self.written), self.ops
        ok = True
        m = BLK_SWAP.match(s)
        d = BLK_DUP.match(s)
        if m and m.group(1) == m.group(2) and m.group(3) == m.group(4):
            self.read(m.group(1) + " " + m.group(3))
            self.write(m.group(1))
            self.write(m.group(3))
        elif d:
            self.move(d.group(2), d.group(1))
        elif "{" in s or "}" in s or ":" in s or "?" in s:
            ok = False
        elif s:
            ok = s.endswith(";") and all(self.stmt(one.strip()) for one in s[:-1].split(";"))
        if not ok:
            self.first, self.written, self.ops = snap
            return False
        self.lines.append(raw)
        if self.ops != snap[2] or "rl_f" in s:
            self.keep = len(self.lines), dict(self.first), set(self.written), self.ops
        return True

    def emit(self, fname):
        """(text of the block, text of its 24-bit function, lines used), up to
        the last x87 statement."""
        cut, first, written, ops = self.keep
        used = sorted(first)
        o = ["    if (rl_cw & 0x300u) {"]
        o += [x.replace("RL_FP_PC(", "RL_FP_WIDE(") for x in self.lines[:cut]]
        o += ["    } else {", "        rl_fpblk rl_b;"]
        for v in used:
            if first[v] == "r":
                o.append("        rl_b.%s = %s;" % (v, v))
        if first.get("rl_cw") != "r":
            o.append("        rl_b.rl_cw = rl_cw;")
        o.append("        %s(&rl_b);" % fname)
        for v in sorted(written):
            o.append("        %s = rl_b.%s;" % (v, v))
        o.append("    }")
        s = ["static RL_NOINLINE void %s(rl_fpblk *rl_b)" % fname, "{"]
        for v in sorted(set(used) | {"rl_cw"}):
            s.append("    %s %s%s;" % (BLK_TYPE[v], v, " = rl_b->" + v if first.get(v, "r") == "r" else ""))
        s += self.lines[:cut]
        for v in sorted(written):
            s.append("    rl_b->%s = %s;" % (v, v))
        s += ["}", ""]
        return o, s, cut


def fp_blocks(name, body):
    """Rewrites the x87 blocks of a function in its static form. Returns the
    body, the 24-bit functions and how many blocks there are."""
    src = body.split("\n")
    start = next(i for i, l in enumerate(src) if l.startswith("#define RL_RELOAD")) + 1
    out, slow, count = src[:start], [], 0
    i = start
    while i < len(src):
        b = Block()
        j = i
        while j < len(src) and "rl_f" in src[i] and b.line(src[j]):
            j += 1
        if b.keep and b.ops >= BLK_MIN:
            o, s, cut = b.emit("rl_slow_%s_%d" % (name, count))
            out += o
            slow += s
            count += 1
            i += cut
        else:
            j = max(i + 1, i + (b.keep[0] if b.keep else 0))
            out += src[i:j]
            i = j
    return "\n".join(out), "\n".join(slow), count



def stmt_kind(j, T, K, match):
    """'block' when the call starts a statement in a block, 'sub' when it is
    the whole body of if/else/while/for/do, None otherwise."""
    p = T(j - 1)
    if p in (";", "{", "}") or j == 0:
        return "block"
    if p in ("else", "do"):
        return "sub"
    if p == ")":
        o = match.get(j - 1)
        if o is not None and T(o - 1) in ("if", "while", "for"):
            return "sub"
        return None
    if p == ":":
        q = j - 2
        if T(q) == "default":
            return "block"
        if K(q) == "id" and T(q - 1) in (";", "{", "}"):
            return "block"          # label
        if K(q) in ("num", "id") and T(q - 1) == "case":
            return "block"
        return None
    return None


def file_level_macros(text, fn_spans):
    """#define names outside functions whose body names a register."""
    out = set()
    regs = re.compile(r"\b(e[abcd]x|e[sd]i|esp|g_e\w\w|g_fp_\w+)\b")
    for m in re.finditer(r"^[ \t]*#[ \t]*define[ \t]+(\w+)((?:\\\n|[^\n])*)", text, re.M):
        if any(a <= m.start() < b for a, b in fn_spans):
            continue
        if regs.search(m.group(2)):
            out.add(m.group(1))
    return out


def process(args):
    path, outdir, use_fp, fp_ratio, only, exclude, static, blocks = args
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        text = f.read()
    spans = [(m.start(), m.end()) for m in FN.finditer(text)]
    fmac = file_level_macros(text, spans)
    stats = Counter()
    reasons = Counter()
    funcs = []
    pieces = []
    pos = 0
    changed = 0
    first_fn = None
    for m in FN.finditer(text):
        name, body = m.group(1), m.group(2)
        stats["funciones"] += 1
        new = None
        if (only and name not in only) or name in exclude:
            mode, why = "", "fuera de la lista"
        else:
            try:
                new, mode, why = analyse(body, fmac, use_fp, fp_ratio, static)
            except Bail as e:
                mode, why = "", str(e)
        if new is None:
            stats["sin cambiar"] += 1
            reasons[why] += 1
        else:
            stats[mode] += 1
            if why:
                reasons[why] += 1
            changed += 1
            if first_fn is None:
                first_fn = m.start()
            slow = ""
            if mode == "S" and blocks:
                new, slow, count = fp_blocks(name, new)
                stats["bloques"] += count
            pieces.append(text[pos:m.start()])
            if slow:
                pieces.append(slow + "\n")
            pieces.append(text[m.start():m.start(2)])
            pieces.append(new)
            pos = m.end(2)
        funcs.append((name, mode, why))
    if not changed:
        return path, None, stats, reasons, funcs
    pieces.append(text[pos:])
    out_text = "".join(pieces)
    # The helpers go right before the first function (after the includes).
    k = first_fn
    out_text = (out_text[:k] + FILE_HEADER + out_text[k:]) if k is not None else out_text
    out_text = ("/* Copia de %s con los registros del invitado en locales "
                "(tools/localiza_regs.py). No editar. */\n" % os.path.basename(path)) + out_text
    dst = os.path.join(outdir, os.path.basename(path))
    old = None
    if os.path.exists(dst):
        with open(dst, encoding="utf-8", errors="surrogateescape") as f:
            old = f.read()
    if old != out_text:
        tmp = dst + ".tmp"
        with open(tmp, "w", encoding="utf-8", errors="surrogateescape", newline="\n") as f:
            f.write(out_text)
        os.replace(tmp, dst)
    return path, dst, stats, reasons, funcs


def file_digest(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def cached_copies(receipt, key, files, outdir, stats):
    try:
        saved = json.loads(receipt.read_text(encoding="utf-8"))
        if saved["key"] != key:
            return None
        copies = saved["copies"]
        if not isinstance(copies, dict):
            return None
        pairs = [(path, os.path.join(outdir, os.path.basename(path)))
                 for path in files if path in copies]
        if len(pairs) != len(copies) or any(file_digest(dst) != copies[path]
                                            for path, dst in pairs):
            return None
        if stats and file_digest(stats) != saved["stats"]:
            return None
        return pairs
    except (OSError, ValueError, TypeError, KeyError):
        return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--stats")
    ap.add_argument("--fp", action="store_true")
    ap.add_argument("--fp-ratio", type=float, default=4.0)
    ap.add_argument("--skip", default="")
    ap.add_argument("--only", default="")
    ap.add_argument("--exclude", default="")
    ap.add_argument("--no-static", action="store_true")
    ap.add_argument("--no-blocks", action="store_true")
    ap.add_argument("--cache", action="store_true")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 4)
    a = ap.parse_args()
    sys.stdout.reconfigure(newline="\n")
    with open(a.list, encoding="utf-8") as f:
        files = [l.strip() for l in f if l.strip()]
    skip = {s.strip() for s in re.split(r"[;,]", a.skip) if s.strip()}
    only = {s.strip() for s in re.split(r"[;,]", a.only) if s.strip()}
    exclude = {s.strip() for s in re.split(r"[;,]", a.exclude) if s.strip()}
    files = [p for p in files if os.path.basename(p) not in skip
             and not os.path.basename(p).startswith("recomp_entry_")]
    os.makedirs(a.out, exist_ok=True)
    if a.cache:
        receipt = Path(a.out) / "localiza_regs.json"
        # A copied installation may preserve old mtimes. Check bytes on both
        # sides before reusing the translated files and their diagnostics.
        key = {
            "script": file_digest(__file__),
            "python": list(sys.version_info),
            "options": [a.fp, a.fp_ratio, a.no_static, a.no_blocks, sorted(only), sorted(exclude), a.stats],
            "inputs": [[path, file_digest(path)] for path in files],
        }
        pairs = cached_copies(receipt, key, files, a.out, a.stats)
        if pairs is not None:
            for path, dst in pairs:
                print("%s|%s" % (path, dst))
            print("localiza_regs: %d cached copies" % len(pairs), file=sys.stderr)
            return 0
    jobs = [(p, a.out, a.fp, a.fp_ratio, only, exclude, not a.no_static,
             not a.no_blocks) for p in files]
    total, reasons = Counter(), Counter()
    rows = []
    with ProcessPoolExecutor(max_workers=max(1, a.jobs)) as ex:
        for path, dst, stats, why, funcs in ex.map(process, jobs, chunksize=1):
            total.update(stats)
            reasons.update(why)
            rows.append((path, dst, funcs))
            if dst:
                print("%s|%s" % (path, dst))
    if a.stats:
        with open(a.stats, "w", encoding="utf-8", newline="\n") as f:
            f.write("ficheros %d, reescritos %d\n" % (len(rows), sum(1 for r in rows if r[1])))
            for k in ("funciones", "R", "F", "S", "bloques", "sin cambiar"):
                f.write("  %-12s %d\n" % (k, total[k]))
            f.write("motivos:\n")
            for k, v in reasons.most_common():
                f.write("  %7d  %s\n" % (v, k))
            f.write("funciones:\n")
            for path, dst, funcs in rows:
                for name, mode, why in funcs:
                    f.write("%s %s %s %s\n" % (os.path.basename(path), name, mode or "-", why))
    if a.cache:
        saved = {"key": key,
                 "copies": {path: file_digest(dst) for path, dst, _ in rows if dst},
                 "stats": file_digest(a.stats) if a.stats else None}
        temp = receipt.with_suffix(".partial")
        temp.write_text(json.dumps(saved), encoding="utf-8")
        temp.replace(receipt)
    return 0


if __name__ == "__main__":
    sys.exit(main())
