"""Compara el ActionScript de los .swf de cada edición con los de la USA.

Lee las ISO (solo lectura) con ediciones_iso.Xdvdfs y el inventario JSON.
Para cada swf saca las cadenas de las acciones (DoAction, DoInitAction,
botones y clip actions, también dentro de sprites) y lista:
  - comandos FSCommand / getURL que la edición usa y la USA no;
  - si esos comandos aparecen en el default.xbe USA (el código los atiende).
Uso: python -I swf_acciones.py CARPETA_JSON CARPETA_ISO ed1 [ed2 ...]
"""
import json
import re
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ediciones_iso import Xdvdfs, SECTOR  # noqa: E402

NOMBRE = {'usa': 'USA', 'europe': 'Europe', 'spain': 'Spain', 'france': 'France', 'germany': 'Germany', 'italy': 'Italy'}


def tags(b, off):
    while off + 2 <= len(b):
        h = int.from_bytes(b[off:off + 2], 'little')
        t, ln = h >> 6, h & 63
        off += 2
        if ln == 63:
            ln = int.from_bytes(b[off:off + 4], 'little')
            off += 4
        yield t, b[off:off + ln]
        off += ln
        if t == 0:
            return


def acciones(b, off, out):
    """Bytes de acción de cada tag (aprox.: el cuerpo entero de los tags con acciones)."""
    for t, d in tags(b, off):
        if t == 39:            # DefineSprite: id, frames, tags
            acciones(d, 4, out)
        elif t in (12, 59, 34, 26, 7):
            out.append(d)


def cadenas_accion(datos):
    """Cadenas de ActionConstantPool (0x88), Push (0x96 tipo 0) y GetURL (0x83)."""
    res = []
    for d in datos:
        i = 0
        while i < len(d):
            op = d[i]
            if op < 0x80:
                i += 1
                continue
            if i + 3 > len(d):
                break
            ln = int.from_bytes(d[i + 1:i + 3], 'little')
            body = d[i + 3:i + 3 + ln]
            if op == 0x88 and len(body) >= 2:
                res += [s.decode('latin-1') for s in body[2:].split(b'\0') if s]
            elif op == 0x83:
                res += [s.decode('latin-1') for s in body.split(b'\0') if s]
            elif op == 0x96:
                j = 0
                while j < len(body):
                    ty = body[j]
                    j += 1
                    if ty == 0:
                        e = body.find(b'\0', j)
                        if e < 0:
                            break
                        res.append(body[j:e].decode('latin-1'))
                        j = e + 1
                    else:
                        j += {1: 4, 2: 0, 3: 0, 4: 1, 5: 1, 6: 8, 7: 4, 8: 1, 9: 2}.get(ty, 1 << 30)
            i += 3 + ln
    return res


def swf_cadenas(b):
    if b[:3] != b'FWS':
        return None
    nbits = b[8] >> 3
    off = 8 + (5 + 4 * nbits + 7) // 8 + 4
    datos = []
    acciones(b, off, datos)
    return cadenas_accion(datos)


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    jd, isod = Path(sys.argv[1]), Path(sys.argv[2])
    eds = sys.argv[3:]
    inv = {e: json.loads((jd / (e + '.json')).read_text(encoding='utf-8')) for e in ['usa'] + eds}
    usa_files = {k.lower(): v for k, v in inv['usa']['files'].items()}
    swfs = sorted(k for k in usa_files if k.endswith('.swf'))
    xu = Xdvdfs(isod / 'Star Wars - Obi-Wan (USA).iso')
    xbe = xu.read(xu.base + usa_files['default.xbe']['sector'] * SECTOR, usa_files['default.xbe']['tam'])
    base = {}
    for s in swfs:
        e = usa_files[s]
        base[s] = swf_cadenas(xu.read(xu.base + e['sector'] * SECTOR, e['tam']))
    xu.f.close()
    todos_usa = set(x for v in base.values() if v for x in v)
    print('swf en USA: %d; cadenas de acción distintas: %d' % (len(swfs), len(todos_usa)))
    cmd_usa = sorted(x for x in todos_usa if x.lower().startswith('fscommand:'))
    print('FSCommand en la USA (%d): %s' % (len(cmd_usa), ', '.join(c[10:] for c in cmd_usa)))
    for ed in eds:
        fl = {k.lower(): v for k, v in inv[ed]['files'].items()}
        x = Xdvdfs(isod / ('Star Wars - Obi-Wan (%s).iso' % NOMBRE[ed]))
        nuevas_cmd, cambios, ndist, niguales = Counter(), [], 0, 0
        for s in swfs:
            e = fl.get(s)
            if not e:
                cambios.append('%s: falta' % s)
                continue
            if e['sha256'] == usa_files[s]['sha256']:
                continue
            c = swf_cadenas(x.read(x.base + e['sector'] * SECTOR, e['tam']))
            if c is None:
                cambios.append('%s: no es FWS' % s)
                continue
            a, b = Counter(base[s]), Counter(c)
            ndist += 1
            if a == b:
                niguales += 1
            solo_ed = [k for k in (b - a) if k.lower().startswith(('fscommand:', 'http', 'lucasarts'))]
            for k in (b - a):
                if k.lower().startswith('fscommand:'):
                    nuevas_cmd[k] += 1
            ident = re.compile(r'^[A-Za-z_][A-Za-z0-9_.]*$')
            solo_id_ed = sorted(k for k in (b - a) if ident.match(k) and k not in todos_usa)
            solo_id_usa = sorted(k for k in (a - b) if ident.match(k) and k not in c)
            if solo_ed or solo_id_ed or solo_id_usa:
                cambios.append('%s: comandos nuevos %s; identificadores solo en %s %s; solo en usa %s' % (
                    s, solo_ed, ed, solo_id_ed[:12], solo_id_usa[:12]))
        x.f.close()
        print('\n== %s' % ed)
        print('swf distintos de la USA: %d; con las mismas cadenas de acción: %d; '
              'el resto solo cambia textos (ningún identificador nuevo ni perdido): %s' % (
                  ndist, niguales, 'sí' if not cambios else 'NO'))
        print('FSCommand que la USA no tiene: %s' % (dict(nuevas_cmd) or 'ninguno'))
        for k in nuevas_cmd:
            print('   %s en el XBE USA: %s' % (k, k[10:].encode('latin-1') in xbe))
        for c in cambios:
            print('  ' + c)


if __name__ == '__main__':
    main()
