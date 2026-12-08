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
                   [--exclude f1,f2] [--jobs N]
FILES.txt holds one source path per line. For each file where at least one
function changed, the copy is written to DIR (only when its contents differ,
so an unchanged copy keeps its timestamp) and "input|output" is printed.
"""
import argparse
import os
import re
import sys
from collections import Counter
from concurrent.futures import ProcessPoolExecutor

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
static __inline int rl_trig_in_range(double value, uint16_t *cc)
{
    if (isfinite(value) && fabs(value) >= 9223372036854775808.0) {
        *cc |= 0x0400u;
        return 0;
    }
    *cc &= (uint16_t)~0x0400u;
    return 1;
}
/* ---- end localiza_regs.py ---- */

"""


class Bail(Exception):
    pass


def tokenize(s):
    return [(m.lastgroup, m.group()) for m in TOK.finditer(s)]


def analyse(body, file_macros, use_fp, fp_ratio):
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
    if do_fp:
        for j, (end, txt) in fp_repl.items():
            repl[sig[j]] = txt
            for x in range(sig[j] + 1, sig[end] + 1):
                dele.add(x)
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
            repl[sig[j]] = NEW_DEFS[name]

    consumed = set()
    for j, js, kind in calls:
        add(before, j, "{ RL_FLUSH(); ")
        if kind == "block" and T(js + 1) == "return" and T(js + 2) == ";":
            consumed.add(js + 1)
            add(after, js + 2, " }")
        else:
            add(after, js, " RL_RELOAD(); }")
    for j in range(n):
        if T(j) == "return" and j not in consumed:
            add(before, j, "{ RL_FLUSH(); ")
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
    if do_fp:
        pro.append("    uint16_t rl_cw = g_fp_control_word; int rl_cmp = g_fp_cmp;"
                   " uint16_t rl_cc = g_fp_cc;\n")
        pro.append("    double rl_fp[8]; int rl_top = 0, rl_base; RL_FP_LOAD();\n")
        fl += ["g_fp_control_word = rl_cw; g_fp_cmp = rl_cmp; g_fp_cc = rl_cc;",
               "RL_FP_STORE();"]
        rl += ["rl_cw = g_fp_control_word; rl_cmp = g_fp_cmp; rl_cc = g_fp_cc;",
               "RL_FP_LOAD();"]
    pro.append("#define RL_FLUSH() do { %s } while (0)\n" % " ".join(fl))
    pro.append("#define RL_RELOAD() do { %s } while (0)\n" % " ".join(rl))
    epi = "    RL_FLUSH();\n#undef RL_FLUSH\n#undef RL_RELOAD\n"
    mode = "F" if do_fp else "R"
    why = "" if do_fp or not uses_fp else ("x87 global: " + (fp_why or "muchas llamadas"))
    return "".join(pro) + new_body + epi, mode, why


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
    path, outdir, use_fp, fp_ratio, only, exclude = args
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
                new, mode, why = analyse(body, fmac, use_fp, fp_ratio)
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
            pieces.append(text[pos:m.start(2)])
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
    jobs = [(p, a.out, a.fp, a.fp_ratio, only, exclude) for p in files]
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
            for k in ("funciones", "R", "F", "sin cambiar"):
                f.write("  %-12s %d\n" % (k, total[k]))
            f.write("motivos:\n")
            for k, v in reasons.most_common():
                f.write("  %7d  %s\n" % (v, k))
            f.write("funciones:\n")
            for path, dst, funcs in rows:
                for name, mode, why in funcs:
                    f.write("%s %s %s %s\n" % (os.path.basename(path), name, mode or "-", why))
    return 0


if __name__ == "__main__":
    sys.exit(main())
