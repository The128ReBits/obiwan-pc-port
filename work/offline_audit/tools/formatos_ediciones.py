"""Compara el formato (no el contenido) de los archivos localizados de cada edicion
con el del mismo archivo en la edicion base, leyendo las ISO en solo lectura.

Para cada archivo que difiere de la base calcula una firma de formato:
  wav/WAV   RIFF: formato, canales, frecuencia, bits, alineacion de bloque
  swf       firma (FWS/CWS) y version
  bndl      linea de cabecera y numero de entradas
  dlg       4 primeros bytes y numero de lineas/registros aproximado
  script    primera palabra
  dds       ancho, alto, FourCC
  tbm       4 primeros bytes
  xbe       (se omite: es el ejecutable PAL, no se usa)
y lista las diferencias de firma frente a la base. Tambien busca textos con
bytes fuera de ASCII (acentos) en .dlg/.script/.swf para ver la codificacion.

Uso: python -I formatos_ediciones.py CARPETA_JSON CARPETA_ISO base ed1 [ed2 ...]
"""
import collections
import json
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ediciones_iso import Xdvdfs, SECTOR  # noqa: E402

ISO_NAME = {'usa': 'USA', 'europe': 'Europe', 'spain': 'Spain', 'france': 'France', 'germany': 'Germany', 'italy': 'Italy'}


def leer(x, ent, n=None):
    n = ent['tam'] if n is None else min(n, ent['tam'])
    return x.read(x.base + ent['sector'] * SECTOR, n)


def firma(x, path, ent):
    ext = path.rsplit('.', 1)[-1].lower() if '.' in path else ''
    if ext == 'wav':
        b = leer(x, ent, 4096)
        if b[:4] != b'RIFF' or b[8:12] != b'WAVE':
            return ('wav', 'no-riff', b[:4].hex())
        pos = 12
        while pos + 8 <= len(b):
            cid, sz = b[pos:pos + 4], struct.unpack_from('<I', b, pos + 4)[0]
            if cid == b'fmt ':
                tag, ch, rate, _, align, bits = struct.unpack_from('<HHIIHH', b, pos + 8)
                return ('wav', tag, ch, rate, bits, align)
            pos += 8 + sz + (sz & 1)
        return ('wav', 'sin-fmt')
    if ext == 'swf':
        b = leer(x, ent, 8)
        return ('swf', b[:3].decode('latin-1'), b[3])
    if ext == 'bndl':
        b = leer(x, ent)
        m = re.match(rb'BUNDLE(?: ([0-9]+) *)?\n', b[:32])
        if not m:
            return ('bndl', 'cabecera?', b[:16])
        pos, n = m.end(), 0
        trunc = False
        while pos < len(b):
            end = b.find(b'\n', pos, pos + 4096)
            if end < 0 or end + 5 > len(b):
                trunc = True
                break
            size = struct.unpack_from('<I', b, end + 1)[0]
            pos = end + 5 + size
            if pos > len(b):
                trunc = True
                break
            n += 1
        return ('bndl', 'BUNDLE n' if m.group(1) else 'BUNDLE', n if False else 'ok' if not trunc else 'truncado')
    if ext == 'dds':
        b = leer(x, ent, 128)
        if b[:4] != b'DDS ':
            return ('dds', b[:4].hex())
        h, w = struct.unpack_from('<II', b, 12)
        return ('dds', w, h, b[84:88])
    if ext in ('dlg', 'script', 'tbm', 'txt', 'scc'):
        b = leer(x, ent, 64)
        return (ext, b[:4].hex() if ext in ('dlg', 'tbm') else b.split(None, 1)[0][:24] if b.strip() else b'')
    return (ext,)


def main():
    jd, isod, base_id = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
    eds = sys.argv[4:]
    base = json.loads((jd / ('%s.json' % base_id)).read_text(encoding='utf-8'))
    bx = Xdvdfs(isod / ('Star Wars - Obi-Wan (%s).iso' % ISO_NAME[base_id]))
    bfiles = {k.lower(): (k, v) for k, v in base['files'].items()}
    for ed in eds:
        j = json.loads((jd / ('%s.json' % ed)).read_text(encoding='utf-8'))
        x = Xdvdfs(isod / ('Star Wars - Obi-Wan (%s).iso' % ISO_NAME[ed]))
        cnt = collections.Counter()
        diffs = []
        fmt_ed = collections.Counter()
        no_ascii = collections.Counter()
        for path, ent in sorted(j['files'].items()):
            lk = path.lower()
            if lk == 'default.xbe':
                continue
            if lk in bfiles and bfiles[lk][1]['sha256'] == ent['sha256']:
                continue
            f_e = firma(x, path, ent)
            fmt_ed[f_e[:2] if f_e[0] != 'wav' else f_e] += 1
            ext = f_e[0]
            if ext in ('dlg', 'script', 'swf') and ent['tam'] < (4 << 20):
                b = leer(x, ent)
                if any(c >= 0x80 for c in b[:200000]) and ext != 'swf':
                    no_ascii[ext] += 1
            if lk not in bfiles:
                cnt['nuevo'] += 1
                continue
            f_b = firma(bx, bfiles[lk][0], bfiles[lk][1])
            if f_b == f_e:
                cnt['mismo formato'] += 1
            else:
                cnt['formato distinto'] += 1
                diffs.append((path, f_b, f_e))
        print('== %s frente a %s: %s' % (ed, base_id, dict(cnt)))
        for p, fb, fe in diffs[:40]:
            print('   %-60s base=%s %s=%s' % (p, fb, ed, fe))
        if len(diffs) > 40:
            print('   ... %d mas' % (len(diffs) - 40))
        print('   firmas en %s (archivos distintos de la base): %s' % (
            ed, ', '.join('%s x%d' % (k, v) for k, v in sorted(fmt_ed.items(), key=lambda t: -t[1])[:14])))
        print('   con bytes >= 0x80 (acentos / codificacion): %s' % dict(no_ascii))
        x.f.close()


if __name__ == '__main__':
    main()
