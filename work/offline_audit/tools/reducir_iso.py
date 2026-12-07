"""Reconstruye cada ISO de Star Wars: Obi-Wan como xiso compacta.

La ISO original (copia completa del DVD, 7,8 GB) tiene una partición de vídeo
delante y la del juego rellena de datos aleatorios. Esta herramienta escribe
una imagen XDVDFS nueva con solo la partición del juego:

  - sectores 0-31 a cero; descriptor de volumen (sector 32) original, con el
    sector de la raíz actualizado;
  - las tablas de directorio originales byte a byte (mismo árbol, mismos
    nombres y atributos); solo cambia el primer sector de cada entrada;
  - los archivos, seguidos y en su orden original, cada uno desde un sector.
    Los archivos y directorios vacíos pasan a apuntar al sector 0.

La original solo se lee. La nueva se escribe como .partial y solo se renombra
si, leída otra vez desde el disco con el mismo lector, tiene los mismos
archivos (ruta, tamaño y SHA-256) que el inventario de la original
(ediciones_iso.py).

Uso: python -I reducir_iso.py CARPETA_JSON CARPETA_SALIDA ISO [ISO ...]
"""
import hashlib
import json
import struct
import sys
import time
from pathlib import Path, PurePosixPath

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ediciones_iso import Xdvdfs, SECTOR  # noqa: E402

ZERO = bytes(SECTOR)


def sectores(n):
    return (n + SECTOR - 1) // SECTOR


def tablas(x):
    """Tablas de directorio desde la raíz (en anchura): (sector, tam, bytes, entradas).

    entradas: (offset en la tabla, ruta, primer sector, tamaño, es_dir)."""
    out, pend, vistas = [], [(PurePosixPath(), x.root[0], x.root[1])], set()
    while pend:
        pre, sec, tam = pend.pop(0)
        if (sec, tam) in vistas:
            raise ValueError('tabla de directorio repetida en el sector %d' % sec)
        vistas.add((sec, tam))
        t = x.read(x.base + sec * SECTOR, tam)
        ents, todo, seen = [], [0], set()
        while todo:
            off = todo.pop()
            if off in seen or off + 14 > tam:
                raise ValueError('nodo de directorio no válido')
            seen.add(off)
            left, right, first, length, attr, nl = struct.unpack_from('<HHIIBB', t, off)
            if left == 0xFFFF and right == 0xFFFF:
                continue
            ruta = pre / t[off + 14:off + 14 + nl].decode('latin-1')
            es_dir = bool(attr & 0x10)
            ents.append((off, ruta, first, length, es_dir))
            if es_dir and length:
                pend.append((ruta, first, length))
            for c in (left, right):
                if c:
                    todo.append(c * 4)
        out.append((sec, tam, t, ents))
    return out


class Escritor:
    """Escritura secuencial con SHA-256 de la imagen completa."""

    def __init__(self, path):
        self.f = path.open('xb')
        self.h = hashlib.sha256()
        self.pos = 0

    def write(self, b):
        self.f.write(b)
        self.h.update(b)
        self.pos += len(b)

    def rellenar(self, hasta, byte=0):
        if hasta < self.pos:
            raise ValueError('escritura fuera de orden')
        pad = (bytes([byte]) * SECTOR) if byte else ZERO
        while self.pos < hasta:
            self.write(pad[:min(SECTOR, hasta - self.pos)])

    def cerrar(self):
        self.f.flush()
        self.f.close()


def reducir(iso, inv, out_dir):
    t0 = time.time()
    st = iso.stat()
    if st.st_size != inv['iso_tam'] or int(st.st_mtime) != inv['iso_mtime']:
        raise ValueError('%s cambió desde el inventario' % iso.name)
    x = Xdvdfs(iso)
    tabs = tablas(x)

    # Disposición nueva: tablas de directorio y luego archivos (orden original).
    cur = 33
    nuevo_dir = {}
    for sec, tam, _, _ in tabs:
        nuevo_dir[(sec, tam)] = cur
        cur += sectores(tam)
    extensiones = sorted({(first, length) for _, _, _, ents in tabs
                          for _, _, first, length, es_dir in ents if not es_dir and length})
    nuevo_arch = {}
    for first, length in extensiones:
        nuevo_arch[(first, length)] = cur
        cur += sectores(length)
    total = cur * SECTOR

    rutas = {}
    for _, _, _, ents in tabs:
        for _, ruta, first, length, es_dir in ents:
            if not es_dir:
                rutas.setdefault((first, length), []).append(ruta.as_posix())
    esperado = inv['files']
    if sorted(p for v in rutas.values() for p in v) != sorted(esperado):
        raise ValueError('la lista de archivos no coincide con el inventario')

    dst = out_dir / iso.name
    tmp = out_dir / (iso.name + '.partial')
    if dst.exists() or tmp.exists():
        raise ValueError('ya existe %s o su .partial' % dst.name)
    w = Escritor(tmp)
    try:
        w.write(ZERO * 32)
        vd = bytearray(x.read(x.base + 32 * SECTOR, SECTOR))
        struct.pack_into('<I', vd, 20, nuevo_dir[x.root])
        w.write(bytes(vd))
        for sec, tam, t, ents in tabs:
            b = bytearray(t)
            for off, _, first, length, es_dir in ents:
                if es_dir:
                    nf = nuevo_dir[(first, length)] if length else 0
                else:
                    nf = nuevo_arch[(first, length)] if length else 0
                struct.pack_into('<I', b, off + 4, nf)
            w.rellenar(nuevo_dir[(sec, tam)] * SECTOR)
            w.write(bytes(b))
            w.rellenar(sectores(w.pos) * SECTOR, 0xFF)
        for first, length in extensiones:
            w.rellenar(nuevo_arch[(first, length)] * SECTOR)
            h = hashlib.sha256()
            for d in x.data(first, length):
                h.update(d)
                w.write(d)
            for p in rutas[(first, length)]:
                if h.hexdigest() != esperado[p]['sha256'] or length != esperado[p]['tam']:
                    raise ValueError('%s: lo leído de la ISO no coincide con el inventario' % p)
        w.rellenar(total)
        w.cerrar()
    except BaseException:
        w.f.close()
        tmp.unlink(missing_ok=True)
        x.f.close()
        raise
    x.f.close()
    sha_imagen = w.h.hexdigest()

    # Verificación: leer la imagen nueva desde cero con el mismo lector.
    y = Xdvdfs(tmp)
    try:
        if y.base != 0 or y.size != total:
            raise ValueError('imagen nueva: partición 0x%X, %d bytes' % (y.base, y.size))
        vistos = {}
        for p, first, length in y.walk():
            h = hashlib.sha256()
            for d in y.data(first, length):
                h.update(d)
            vistos[p] = {'tam': length, 'sha256': h.hexdigest()}
    finally:
        y.f.close()
    malos = [p for p in esperado if vistos.get(p) != {'tam': esperado[p]['tam'], 'sha256': esperado[p]['sha256']}]
    sobran = sorted(set(vistos) - set(esperado))
    if malos or sobran:
        tmp.unlink()
        raise ValueError('verificación: %d distintos o ausentes, %d de más (%s)' % (len(malos), len(sobran), (malos + sobran)[:5]))
    st2 = iso.stat()
    if st2.st_size != st.st_size or int(st2.st_mtime) != int(st.st_mtime):
        tmp.unlink()
        raise ValueError('%s cambió durante la reducción' % iso.name)
    tmp.replace(dst)
    rec = {
        'edicion': inv['edicion'],
        'original': iso.name,
        'original_bytes': st.st_size,
        'reducida': str(dst.name),
        'reducida_bytes': total,
        'reducida_sha256': sha_imagen,
        'archivos': len(vistos),
        'directorios': len(tabs),
        'xbe_sha256': next(v['sha256'] for p, v in vistos.items() if p.lower() == 'default.xbe'),
        'verificada': 'los %d archivos coinciden en ruta, tamaño y SHA-256 con el inventario de la original' % len(vistos),
        'segundos': round(time.time() - t0, 1),
    }
    (out_dir / (inv['edicion'] + '.json')).write_text(json.dumps(rec, indent=1, ensure_ascii=False), encoding='utf-8')
    print('%-8s %.2f GB -> %.2f GB (%d archivos, %d directorios, verificada) sha256 %s  %.0f s' % (
        inv['edicion'], st.st_size / 2**30, total / 2**30, len(vistos), len(tabs), sha_imagen, rec['segundos']),
        flush=True)
    return rec


def main():
    sys.stdout.reconfigure(encoding='utf-8')
    jd, out_dir = Path(sys.argv[1]), Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    fallos = 0
    for a in sys.argv[3:]:
        iso = Path(a)
        ed = iso.stem.split('(')[-1].rstrip(')').strip().lower()
        try:
            inv = json.loads((jd / (ed + '.json')).read_text(encoding='utf-8'))
            reducir(iso, inv, out_dir)
        except Exception as e:  # noqa: BLE001 - se informa y sigue con la siguiente
            fallos += 1
            print('%-8s ERROR: %s' % (ed, e), flush=True)
    print('fallos: %d' % fallos, flush=True)
    return 1 if fallos else 0


if __name__ == '__main__':
    sys.exit(main())
