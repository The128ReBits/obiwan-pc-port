import ast, struct, sys
src = open(sys.argv[1], encoding='utf-8').read()
tree = ast.parse(src)
fn = [n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name == 'float_scan'][0]
ns = {'struct': struct}
exec(compile(ast.Module(body=[fn], type_ignores=[]), 'float_scan', 'exec'), ns)
fs = ns['float_scan']
ok = True
def chk(name, b, want):
    global ok
    r = fs(b)
    good = r['en_contexto_float'] == want
    ok &= good
    print('%-40s en_contexto_float=%d want=%d %s' % (name, r['en_contexto_float'], want, 'OK' if good else 'FALLO'))
fl = lambda *x: struct.pack('<%df' % len(x), *x)
w = lambda *x: struct.pack('<%dI' % len(x), *x)
chk('-NaN entre floats', fl(1.5, -2.25, 3.0) + w(0xFFC00000) + fl(4.0, 0.5, 7.0), 1)
chk('-Inf entre floats', fl(1.5, -2.25, 3.0) + w(0xFF800000) + fl(4.0, 0.5, 7.0), 1)
chk('-Inf entre enteros y ceros (mesh)', w(0, 0, 0x10000, 0x10000, 0xFF800000, 0x1D2, 0, 0), 0)
chk('bitmap de fuente', w(0xFF000000, 0xFFFFFFFF, 0, 0xFF800000, 0xFFFFFFFF, 0, 0), 0)
chk('normal NORMPACKED3 (0,0,+1) entre floats', fl(1.0, 2.0) + w(0x7FC00000) + fl(0.5, 0.25), 0)
chk('vacio', b'', 0)
print('TODO OK' if ok else 'HAY FALLOS')
sys.exit(0 if ok else 1)
