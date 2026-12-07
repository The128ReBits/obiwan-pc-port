"""Compara el EXTRACCION.json que escribió el importador del configurador
(al importar una ISO reducida) con el inventario de la ISO original
(ediciones/<edicion>.json, de ediciones_iso.py).

Uso: python -I comparar_extraccion.py EXTRACCION.json INVENTARIO.json
Sale con 0 si coinciden ruta, tamaño y SHA-256 de todos los archivos.
"""
import json
import sys


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    ext = json.load(open(sys.argv[1], encoding='utf-8'))
    inv = json.load(open(sys.argv[2], encoding='utf-8'))
    a = {f['path']: (f['size'], f['sha256'].lower()) for f in ext['files']}
    b = {p: (v['tam'], v['sha256'].lower()) for p, v in inv['files'].items()}
    faltan = sorted(set(b) - set(a))
    sobran = sorted(set(a) - set(b))
    distintos = sorted(p for p in set(a) & set(b) if a[p] != b[p])
    print('%s: %d archivos importados, %d en la ISO original (%s); faltan %d, sobran %d, distintos %d' % (
        inv['edicion'], len(a), len(b), inv['iso'], len(faltan), len(sobran), len(distintos)))
    for p in (faltan + sobran + distintos)[:10]:
        print('  ', p)
    return 0 if not (faltan or sobran or distintos) and len(ext['files']) == len(a) else 1


if __name__ == '__main__':
    sys.exit(main())
