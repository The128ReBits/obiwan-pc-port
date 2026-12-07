"""Inventario de las ISO de Star Wars: Obi-Wan por edicion (solo lectura).

Para cada ISO: particion XDVDFS, lista de archivos con tamano, sector y SHA-256,
cabecera del default.xbe (title ID, region, version, secciones con su SHA-256) y
el tamano que tendria una xiso recortada (fin del ultimo archivo).

Las ISO solo se abren en modo lectura. Escribe un JSON por ISO en la carpeta de
salida; si el JSON ya existe y la ISO no ha cambiado (tamano y fecha), no la
vuelve a leer.

Uso: python -I ediciones_iso.py SALIDA ISO [ISO ...]
"""
import hashlib
import json
import os
import struct
import sys
import time
from pathlib import Path, PurePosixPath

SECTOR = 2048
PARTITIONS = (0, 0x18300000, 0x0FD90000, 0x02080000)


class Xdvdfs:
    def __init__(self, path):
        self.path = path
        self.size = path.stat().st_size
        self.f = path.open('rb')
        self.base = None
        for base in PARTITIONS:
            off = base + 32 * SECTOR
            if off + SECTOR > self.size:
                continue
            s = self.read(off, SECTOR)
            if s[:20] == b'MICROSOFT*XBOX*MEDIA' and s[0x7EC:0x800] == b'MICROSOFT*XBOX*MEDIA':
                self.base = base
                self.root = struct.unpack_from('<II', s, 20)
                break
        if self.base is None:
            raise ValueError('no es una imagen XDVDFS')

    def read(self, off, n):
        if off < 0 or n < 0 or off + n > self.size:
            raise ValueError('lectura fuera de la imagen')
        self.f.seek(off)
        d = self.f.read(n)
        if len(d) != n:
            raise ValueError('lectura incompleta')
        return d

    def directory(self, sector, size):
        if size == 0:
            return []
        t = self.read(self.base + sector * SECTOR, size)
        out, todo, seen = [], [0], set()
        while todo:
            off = todo.pop()
            if off in seen:
                raise ValueError('bucle de directorio')
            seen.add(off)
            left, right, first, length, attr, nl = struct.unpack_from('<HHIIBB', t, off)
            if left == 0xFFFF and right == 0xFFFF:
                continue
            name = t[off + 14:off + 14 + nl].decode('latin-1')
            out.append((name, first, length, bool(attr & 0x10)))
            for c in (left, right):
                if c:
                    todo.append(c * 4)
        return out

    def walk(self):
        stack = [(PurePosixPath(), *self.root)]
        while stack:
            prefix, sector, size = stack.pop()
            for name, first, length, is_dir in self.directory(sector, size):
                rel = prefix / name
                if is_dir:
                    stack.append((rel, first, length))
                else:
                    yield rel.as_posix(), first, length

    def data(self, first, length):
        off, left = self.base + first * SECTOR, length
        while left:
            d = self.read(off, min(left, 8 << 20))
            yield d
            off += len(d)
            left -= len(d)


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def parse_xbe(b):
    base = u32(b, 0x104)
    cert = u32(b, 0x118) - base
    nsec, secaddr = u32(b, 0x11C), u32(b, 0x120) - base
    ep = u32(b, 0x128)
    title = b[cert + 0x0C:cert + 0x0C + 80].decode('utf-16-le', 'replace').split('\x00')[0]
    secs = []
    for i in range(nsec):
        fl, va, vs, ra, rs, na = struct.unpack_from('<6I', b, secaddr + 56 * i)
        nm = b[na - base:na - base + 16].split(b'\x00')[0].decode('latin-1')
        secs.append({'nombre': nm, 'vaddr': '0x%08X' % va, 'vsize': vs, 'raw': ra, 'rawsize': rs,
                     'sha256': hashlib.sha256(b[ra:ra + rs]).hexdigest()})
    return {
        'titulo': title,
        'title_id': '%08X' % u32(b, cert + 8),
        'region': '0x%X' % u32(b, cert + 0xA0),
        'ratings': '0x%X' % u32(b, cert + 0xA4),
        'disco': u32(b, cert + 0xA8),
        'version': u32(b, cert + 0xAC),
        'entrada_xor_retail': '0x%08X' % (ep ^ 0xA8FC57AB),
        'secciones': secs,
    }


def inventariar(iso, out_dir):
    st = iso.stat()
    name = iso.stem.split('(')[-1].rstrip(')').strip().lower()
    dst = out_dir / ('%s.json' % name)
    if dst.exists():
        try:
            old = json.loads(dst.read_text(encoding='utf-8'))
            if old.get('iso_tam') == st.st_size and old.get('iso_mtime') == int(st.st_mtime) and old.get('completo'):
                print('%s: ya inventariada' % name, flush=True)
                return old
        except (OSError, ValueError):
            pass
    t0 = time.time()
    x = Xdvdfs(iso)
    files = {}
    end = 0
    xbe = None
    total = 0
    for path, first, length in sorted(x.walk(), key=lambda e: e[1]):
        h = hashlib.sha256()
        blob = bytearray() if path.lower() == 'default.xbe' else None
        for d in x.data(first, length):
            h.update(d)
            if blob is not None:
                blob += d
        files[path] = {'tam': length, 'sector': first, 'sha256': h.hexdigest()}
        if blob is not None:
            xbe = parse_xbe(bytes(blob))
            xbe['sha256'] = h.hexdigest()
            xbe['tam'] = length
        end = max(end, first * SECTOR + length)
        total += length
    x.f.close()
    st2 = iso.stat()
    rec = {
        'edicion': name,
        'iso': iso.name,
        'iso_tam': st.st_size,
        'iso_mtime': int(st.st_mtime),
        'particion': '0x%X' % x.base,
        'archivos': len(files),
        'bytes_archivos': total,
        'xiso_recortada_bytes': ((end + SECTOR - 1) // SECTOR) * SECTOR,
        'xbe': xbe,
        'files': files,
        'completo': st2.st_size == st.st_size and int(st2.st_mtime) == int(st.st_mtime),
        'segundos': round(time.time() - t0, 1),
    }
    tmp = dst.with_suffix('.partial')
    tmp.write_text(json.dumps(rec, indent=1, sort_keys=True), encoding='utf-8')
    tmp.replace(dst)
    print('%s: %d archivos, %.2f GB, xiso %.2f GB, xbe %s %s (%.0f s)' % (
        name, len(files), total / 1e9, rec['xiso_recortada_bytes'] / 1e9,
        xbe and xbe['title_id'], xbe and xbe['sha256'][:16], rec['segundos']), flush=True)
    return rec


def main():
    out_dir = Path(sys.argv[1])
    out_dir.mkdir(parents=True, exist_ok=True)
    for a in sys.argv[2:]:
        inventariar(Path(a), out_dir)


if __name__ == '__main__':
    main()
