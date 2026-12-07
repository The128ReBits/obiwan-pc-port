"""Extrae solo default.xbe de cada ISO (lectura) a SALIDA/<edicion>/default.xbe
para la prueba offline de identificacion de ediciones. No toca las ISO.
Uso: python -I extraer_xbe.py CARPETA_JSON CARPETA_ISO SALIDA ed1 [ed2 ...]
"""
import hashlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'tools'))
from ediciones_iso import Xdvdfs, SECTOR  # noqa: E402

NOMBRE = {'usa': 'USA', 'europe': 'Europe', 'spain': 'Spain', 'france': 'France', 'germany': 'Germany', 'italy': 'Italy'}


def main():
    jd, isod, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    for ed in sys.argv[4:]:
        j = json.loads((jd / ('%s.json' % ed)).read_text(encoding='utf-8'))
        ent = next(v for k, v in j['files'].items() if k.lower() == 'default.xbe')
        x = Xdvdfs(isod / ('Star Wars - Obi-Wan (%s).iso' % NOMBRE[ed]))
        b = x.read(x.base + ent['sector'] * SECTOR, ent['tam'])
        x.f.close()
        h = hashlib.sha256(b).hexdigest()
        if h != j['xbe']['sha256']:
            sys.exit('%s: SHA distinto del inventario' % ed)
        d = out / ed
        d.mkdir(parents=True, exist_ok=True)
        (d / 'default.xbe').write_bytes(b)
        print('%-8s %s %d' % (ed, h, len(b)))


if __name__ == '__main__':
    main()
