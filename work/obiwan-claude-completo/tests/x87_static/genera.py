#!/usr/bin/env python3
"""Write the C of the differential test of localiza_regs.py's x87 forms.

  genera.py <new copies> <old copies> <out dir> [parts]

Both directories hold localiza_regs.py output for the same generated files:
the new one with its defaults, the old one with --no-static. Every function
whose text differs goes into the test under two names, each with a tick after
its labels so that both sides can be cut at the same point of a long loop.
"""
import os
import re
import sys

SLOW = re.compile(r'^static (?:__declspec\(noinline\)|RL_NOINLINE) void (rl_slow_(\w+)_\d+)\(rl_fpblk \*rl_b\)\n\{\n.*?^\}\n',
                  re.M | re.S)
FUNC = re.compile(r'^void (\w+)\(void\)\n\{\n.*?^\}\n', re.M | re.S)
HEAD = re.compile(r'^/\* ---- localiza_regs\.py.*?^/\* ---- end localiza_regs\.py ---- \*/\n',
                  re.M | re.S)
# Which operand's NaN an operation passes on depends on the order the compiler
# gives the operands, so both sides round to the same one.
CANON = '''#undef RL_FP_PC
#undef RECOMP_FP_PC
#define RL_FP_PC(x) t_canon((rl_cw & 0x300u) ? (double)(x) : recomp_fp_round24(x))
#define RECOMP_FP_PC(x) t_canon((g_fp_control_word & 0x300u) ? (double)(x) : recomp_fp_round24(x))
#undef RL_FP_WIDE
#define RL_FP_WIDE(x) t_canon((double)(x))
'''
LEAVE_OUT = re.compile(r'recomp_setjmp|longjmp|_mm_|xbox_\w+\s*\(|RECOMP_UNIMPL|recomp_debug')


def prepare(text, name, side):
    text = text.replace('void %s(void)' % name, 'void %s_%s(void)' % (side, name), 1)
    text = re.sub(r'\bsub_([0-9A-F]{8})\(\);', r't_call(0x\1u);', text)
    text = text.replace('    if (rl_cw & 0x300u) {\n', '    if (!t_block(!(rl_cw & 0x300u))) {\n')
    n = [0]

    def tick(m):
        n[0] += 1
        return '%s T_TICK(%d);' % (m.group(0), n[0])
    return re.sub(r'^loc_\w+:\s*;', tick, text, flags=re.M)


def main():
    new, old, out = sys.argv[1:4]
    parts = int(sys.argv[4]) if len(sys.argv) > 4 else 8
    os.makedirs(out, exist_ok=True)
    head = {}
    todo = []
    left = []
    for f in sorted(os.listdir(new)):
        if not f.endswith('.c') or not os.path.exists(os.path.join(old, f)):
            continue
        texts = [open(os.path.join(d, f), encoding='utf-8', errors='replace').read()
                 for d in (new, old)]
        for side, t in zip('NV', texts):
            m = HEAD.search(t)
            if m:
                head.setdefault(side, m.group(0))
        slow = {}
        for m in SLOW.finditer(texts[0]):
            slow[m.group(2)] = slow.get(m.group(2), '') + m.group(0)
        a, b = ({m.group(1): m.group(0) for m in FUNC.finditer(t)} for t in texts)
        for name, body in a.items():
            if name in b and body != b[name]:
                if LEAVE_OUT.search(body):
                    left.append(name)
                else:
                    todo.append((name, body, b[name], slow.get(name, '')))
    names = [t[0] for t in todo]
    for side, k in (('N', 1), ('V', 2)):
        for p in range(parts):
            with open(os.path.join(out, 't_%s%d.c' % (side, p)), 'w', encoding='utf-8',
                      newline='\n') as o:
                o.write('#define RECOMP_GENERATED_CODE\n#include "recomp_types.h"\n'
                        '#include "prelude.h"\n' + head[side] + CANON)
                for t in todo[p::parts]:
                    if k == 1:
                        o.write(t[3])
                    o.write(prepare(t[k], t[0], side))
    with open(os.path.join(out, 'lista.inc'), 'w', encoding='ascii', newline='\n') as o:
        for n in names:
            o.write('T(%s)\n' % n)
    print('%d functions, %d left out: %s' % (len(names), len(left), ' '.join(left)))


if __name__ == '__main__':
    main()
