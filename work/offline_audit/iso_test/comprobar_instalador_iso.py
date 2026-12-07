"""Comprueba que el lector de ISO del instalador (tools/instalar_obiwan.py,
el que usa setup_obiwan.c con --comprobar-iso) acepta las ISO reducidas.

No ejecuta el instalador: importa el módulo (su main() solo corre con
__name__ == '__main__') y llama a open_iso() y a Xdvdfs.copy(), que solo leen.
No escribe nada en disco.

Uso: python -I comprobar_instalador_iso.py CARPETA_REDUCIDAS CARPETA_ORIGINALES INVENTARIOS
Sale con 0 si todo sale como se espera.
"""
import hashlib
import importlib.util
import io
import json
import sys
import time
from contextlib import redirect_stdout
from pathlib import Path

REPO = Path(__file__).resolve().parents[3]
NOMBRES = {'usa': 'USA', 'europe': 'Europe', 'spain': 'Spain',
           'france': 'France', 'germany': 'Germany', 'italy': 'Italy'}
bien = mal = 0


def check(ok, texto):
    global bien, mal
    if ok:
        bien += 1
    else:
        mal += 1
        print('  MAL:', texto)


def cargar_instalador():
    spec = importlib.util.spec_from_file_location('instalar_obiwan', REPO / 'tools' / 'instalar_obiwan.py')
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.language_index = m.LANGUAGES.index('es')
    return m


def abrir(m, iso, target):
    """open_iso() como en --comprobar-iso. Devuelve (disc, files, salida) o (None, None, salida)."""
    buf = io.StringIO()
    try:
        with redirect_stdout(buf):
            disc, files = m.open_iso(iso, target)
        return disc, files, buf.getvalue().strip()
    except SystemExit:
        return None, None, buf.getvalue().strip()


class Nada:
    def write(self, d):
        pass


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    red, orig, invd = (Path(a) for a in sys.argv[1:4])
    m = cargar_instalador()
    target = json.loads((m.TITLE / 'target.json').read_text())
    print('target.json: %s, SHA-256 %s' % (target['executable'], target['sha256']))

    print('== 1. open_iso() (lo que hace --comprobar-iso) con las 12 ISO')
    for ed, n in NOMBRES.items():
        nombre = 'Star Wars - Obi-Wan (%s).iso' % n
        res = {}
        for tipo, carpeta in (('reducida', red), ('original', orig)):
            disc, files, salida = abrir(m, carpeta / nombre, target)
            if disc:
                res[tipo] = (disc.base, sorted((p, l) for p, _, l in files))
                print('  %-8s %s: aceptada, partición 0x%X, %d archivos' % (ed, tipo, disc.base, len(files)))
                disc.f.close()
            else:
                res[tipo] = None
                print('  %-8s %s: rechazada: %s' % (ed, tipo, salida.splitlines()[-1][:110]))
        if ed == 'usa':
            check(res['reducida'] and res['reducida'][0] == 0, 'usa reducida no aceptada en la partición 0')
            check(res['original'] and res['original'][0] == 0x18300000, 'usa original no aceptada')
            check(res['reducida'] and res['original'] and res['reducida'][1] == res['original'][1],
                  'usa: la lista de archivos (ruta, tamaño) de la reducida no es la de la original')
        else:
            # El instalador solo admite la USA: la reducida tiene que comportarse igual que la original.
            check(res['reducida'] is None and res['original'] is None,
                  '%s: la reducida y la original no se rechazan igual' % ed)

    print('== 2. leer con Xdvdfs.copy() cada archivo de la USA reducida y compararlo con el inventario')
    inv = json.loads((invd / 'usa.json').read_text(encoding='utf-8'))['files']
    disc, files, _ = abrir(m, red / 'Star Wars - Obi-Wan (USA).iso', target)
    t0 = time.monotonic()
    vistos = set()
    distintos = 0
    for i, (rel, first, length) in enumerate(files, 1):
        h = hashlib.sha256()
        disc.copy(first, length, Nada(), h)
        v = inv.get(rel)
        if v is None or v['tam'] != length or v['sha256'].lower() != h.hexdigest():
            distintos += 1
            if distintos <= 10:
                print('  distinto:', rel)
        vistos.add(rel)
        if i % 2000 == 0:
            print('    %d/%d' % (i, len(files)))
    disc.f.close()
    faltan = len(set(inv) - vistos)
    print('  %d archivos leídos, %d en el inventario; faltan %d, distintos %d (%.1f s)' % (
        len(files), len(inv), faltan, distintos, time.monotonic() - t0))
    check(len(files) == len(inv) and faltan == 0 and distintos == 0, 'usa: el contenido no coincide')

    print()
    print('RESULTADO: %d bien, %d mal' % (bien, mal))
    return 0 if mal == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
