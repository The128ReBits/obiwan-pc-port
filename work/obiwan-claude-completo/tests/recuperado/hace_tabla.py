"""Writes tabla_prueba.h: the made-up script of the test and its edit table."""
import os
def h(b):
    v = 0xCBF29CE484222325
    for c in b: v = ((v ^ c) * 0x100000001B3) & (2**64 - 1)
    return v
L = ['title', '/*', 'scene one', '*/', 'keep', '  // spoken line', 'keep 2',
     'Say Droid hello', 'extra', 'end of talk', '// moved', 'after it', '//not here', 'last']
ctx = lambda n: '\n'.join(L[k] if 0 <= k < len(L) else '' for k in (n - 2, n - 1, n)).encode() + b'\n'
E = [(0, 'X', 2, 0), (0, 'X', 4, 0), (1, 'U', 6, 0), (2, 'S', 8, 0, 'Droid', 'DROID'), (3, 'C', 9, 0),
     (4, 'I', 11, 0, None, 'Wait'), (4, 'M', 11, 7), (5, 'A', 9, 12, None, 'added')]
q = lambda s: 'NULL' if s is None else '"%s"' % s
o = ['/* Made by hace_tabla.py. */', 'static const edit_t e_a[] = {']
for e in E:
    b, op, n, a = e[:4]; f, t = e[4:] if len(e) > 4 else (None, None)
    o.append("    { %d, '%s', %d, %d, 0x%016Xull, %s, %s }," % (b, op, n, a, h(ctx(n)), q(f), q(t)))
o += ['};', 'static const script_t s_scripts[] = { { "a", e_a, sizeof e_a / sizeof *e_a, 1u << 2 | 1u << 5 } };']
open(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tabla_prueba.h'), 'w', newline='\n').write('\n'.join(o) + '\n')
