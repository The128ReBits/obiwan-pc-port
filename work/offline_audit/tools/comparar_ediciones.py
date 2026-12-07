"""Compara los inventarios de ediciones_iso.py (solo lee los JSON).

Uso: python -I comparar_ediciones.py CARPETA_JSON [base=usa] [ref=spain]
Escribe CARPETA_JSON/comparacion.json y un resumen por la salida estandar.
"""
import collections
import json
import sys
from pathlib import Path

d = Path(sys.argv[1])
base_id = sys.argv[2] if len(sys.argv) > 2 else 'usa'
ref_id = sys.argv[3] if len(sys.argv) > 3 else 'spain'
eds = {}
for p in sorted(d.glob('*.json')):
    if p.name == 'comparacion.json':
        continue
    j = json.loads(p.read_text(encoding='utf-8'))
    eds[j['edicion']] = j


def lower_map(files):
    return {k.lower(): (k, v) for k, v in files.items()}


def grupo(path):
    parts = path.split('/')
    ext = parts[-1].rsplit('.', 1)[-1].lower() if '.' in parts[-1] else '(sin)'
    top = '/'.join(parts[:2]) if len(parts) > 2 else parts[0] if len(parts) > 1 else '(raiz)'
    return top, ext


base = lower_map(eds[base_id]['files'])
out = {}
print('ediciones:', ', '.join(eds))
print()
print('XBE:')
for k, e in eds.items():
    x = e['xbe']
    print('  %-8s %s tam=%d title=%s region=%s ratings=%s ver=%d entrada=%s sha=%s' % (
        k, x['titulo'], x['tam'], x['title_id'], x['region'], x['ratings'], x['version'], x['entrada_xor_retail'], x['sha256'][:16]))
print()
print('Secciones de codigo/datos del XBE iguales a las de %s / %s:' % (base_id, ref_id))
for k, e in eds.items():
    sb = {s['nombre']: s for s in eds[base_id]['xbe']['secciones']}
    sr = {s['nombre']: s for s in eds[ref_id]['xbe']['secciones']}
    same_b = [s['nombre'] for s in e['xbe']['secciones'] if s['nombre'] in sb and sb[s['nombre']]['sha256'] == s['sha256']]
    same_r = [s['nombre'] for s in e['xbe']['secciones'] if s['nombre'] in sr and sr[s['nombre']]['sha256'] == s['sha256']]
    diff_r = [s['nombre'] for s in e['xbe']['secciones'] if not (s['nombre'] in sr and sr[s['nombre']]['sha256'] == s['sha256'])]
    print('  %-8s %d secciones; iguales a %s: %d; iguales a %s: %d; distintas de %s: %s' % (
        k, len(e['xbe']['secciones']), base_id, len(same_b), ref_id, len(same_r), ref_id, ' '.join(diff_r[:20])))
print()
for k, e in eds.items():
    if k == base_id:
        continue
    cur = lower_map(e['files'])
    same, diff, only_e, only_b = [], [], [], []
    for lk, (path, v) in cur.items():
        if lk in base:
            if base[lk][1]['sha256'] == v['sha256']:
                same.append(path)
            else:
                diff.append(path)
        else:
            only_e.append(path)
    for lk, (path, v) in base.items():
        if lk not in cur:
            only_b.append(path)
    bytes_diff = sum(e['files'][p]['tam'] for p in diff) + sum(e['files'][p]['tam'] for p in only_e)
    groups = collections.Counter()
    gbytes = collections.Counter()
    for p in diff + only_e:
        g = grupo(p)
        groups[g] += 1
        gbytes[g] += e['files'][p]['tam']
    out[k] = {'iguales': len(same), 'distintos': sorted(diff), 'solo_en_edicion': sorted(only_e),
              'solo_en_base': sorted(only_b), 'bytes_propios': bytes_diff}
    print('%s frente a %s: %d iguales, %d distintos, %d solo en %s, %d solo en %s; bytes propios %.0f MB' % (
        k, base_id, len(same), len(diff), len(only_e), k, len(only_b), base_id, bytes_diff / 1e6))
    for (top, ext), n in sorted(groups.items(), key=lambda t: -gbytes[t[0]])[:14]:
        print('    %-36s .%-6s %5d archivos %8.1f MB' % (top, ext, n, gbytes[(top, ext)] / 1e6))
    if only_e:
        print('    solo en %s (primeros): %s' % (k, ', '.join(sorted(only_e)[:12])))
    if only_b:
        print('    solo en %s (primeros): %s' % (base_id, ', '.join(sorted(only_b)[:12])))
    print()

# PAL entre si: cuanto comparten FR/DE/IT/ES
pal = [k for k in eds if k not in (base_id,)]
print('Archivos iguales entre pares (por ruta y SHA):')
for i, a in enumerate(pal):
    for b2 in pal[i + 1:]:
        fa, fb = lower_map(eds[a]['files']), lower_map(eds[b2]['files'])
        n = sum(1 for lk, (p, v) in fa.items() if lk in fb and fb[lk][1]['sha256'] == v['sha256'])
        print('  %-8s %-8s %d iguales de %d / %d' % (a, b2, n, len(fa), len(fb)))

# Almacenamiento con deduplicacion por contenido
allblobs = {}
for k, e in eds.items():
    for p, v in e['files'].items():
        allblobs[v['sha256']] = v['tam']
tot_iso = sum(e['iso_tam'] for e in eds.values())
tot_files = sum(e['bytes_archivos'] for e in eds.values())
print()
print('Espacio: ISO %.2f GB; datos de las %d ediciones %.2f GB; contenido unico (dedupe por SHA) %.2f GB' % (
    tot_iso / 1e9, len(eds), tot_files / 1e9, sum(allblobs.values()) / 1e9))
(d / 'comparacion.json').write_text(json.dumps(out, indent=1, ensure_ascii=False), encoding='utf-8')
