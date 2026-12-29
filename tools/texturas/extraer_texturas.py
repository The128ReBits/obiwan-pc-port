"""Saca las texturas de TU copia del juego a PNG, para remasterizarlas.

    python extraer_texturas.py <carpeta del juego extraido> <carpeta de salida>

Lee snapshot/*.tx (niveles), los .dds sueltos (interfaz) y las imagenes de los
menus .swf. Cada imagen sale una sola vez, como nombre__HUELLA.png; HUELLA es la
que calcula el port al dibujarla (texc_hook, FNV-1a de los pixeles), asi que con
ella se puede volver a emparejar. INDICE.csv dice en que niveles sale cada una.
Las imagenes son del juego: uso privado, no se publican.
"""
import collections
import csv
import glob
import hashlib
import io
import os
import re
import struct
import sys
from concurrent.futures import ThreadPoolExecutor

import numpy as np
from PIL import Image

FMT = {0x0C: 'DXT1', 0x0E: 'DXT3', 0x0F: 'DXT5', 0x06: 'A8R8G8B8'}


def dxt(raw, w, h, fmt):
    """RGBA uint8, con los mismos redondeos que texc_dxt_block del port."""
    bb = 8 if fmt == 0x0C else 16
    bw, bh = max(1, w // 4), max(1, h // 4)
    a = np.frombuffer(raw, np.uint8, bw * bh * bb).reshape(-1, bb)
    n = len(a)
    alfa = np.full((n, 16), 255, np.uint32)
    if fmt == 0x0E:
        for i in range(16):
            alfa[:, i] = (a[:, i >> 1] >> (4 * (i & 1)) & 15) * 17
    elif fmt == 0x0F:
        a0, a1 = a[:, 0].astype(np.uint32), a[:, 1].astype(np.uint32)
        t = np.zeros((n, 8), np.uint32)
        t[:, 0], t[:, 1] = a0, a1
        m = a0 > a1
        for i in range(1, 7):
            seis = ((5 - i) * a0 + i * a1) // 5 if i < 5 else np.full(n, 0 if i == 5 else 255, np.uint32)
            t[:, i + 1] = np.where(m, ((7 - i) * a0 + i * a1) // 7, seis)
        bits = np.zeros(n, np.uint64)
        for i in range(6):
            bits |= a[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
        for i in range(16):
            alfa[:, i] = t[np.arange(n), (bits >> np.uint64(3 * i) & np.uint64(7)).astype(np.int64)]
    c = a[:, bb - 8:].astype(np.uint32)
    c0, c1 = c[:, 0] | c[:, 1] << 8, c[:, 2] | c[:, 3] << 8

    def rgb(v):
        return np.stack([(v >> 11 & 31) * 255 // 31, (v >> 5 & 63) * 255 // 63, (v & 31) * 255 // 31], 1)
    p = np.zeros((n, 4, 3), np.uint32)
    p[:, 0], p[:, 1] = rgb(c0), rgb(c1)
    cuatro = (c0 > c1) | (bb == 16)
    k = cuatro[:, None]
    p[:, 2] = np.where(k, (2 * p[:, 0] + p[:, 1]) // 3, (p[:, 0] + p[:, 1]) // 2)
    p[:, 3] = np.where(k, (p[:, 0] + 2 * p[:, 1]) // 3, 0)
    ix = c[:, 4] | c[:, 5] << 8 | c[:, 6] << 16 | c[:, 7] << 24
    sel = np.stack([ix >> (2 * i) & 3 for i in range(16)], 1)
    out = np.empty((n, 16, 4), np.uint8)
    out[..., :3] = p[np.arange(n)[:, None], sel]
    alfa[(~cuatro)[:, None] & (sel == 3)] = 0
    out[..., 3] = alfa
    im = out.reshape(bh, bw, 4, 4, 4).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, 4)
    return im[:h, :w]


def argb_swizzled(raw, w, h):
    x, y = np.arange(w, dtype=np.uint32), np.arange(h, dtype=np.uint32)
    dx, dy = np.zeros(w, np.uint32), np.zeros(h, np.uint32)
    o = 0
    for i in range(16):
        if 1 << i < w:
            dx |= (x >> i & 1) << o
            o += 1
        if 1 << i < h:
            dy |= (y >> i & 1) << o
            o += 1
    v = np.frombuffer(raw, np.uint8, w * h * 4).reshape(-1, 4)[dy[:, None] | dx[None, :]]
    return v[..., [2, 1, 0, 3]]


def decodifica(raw, w, h, fmt):
    return argb_swizzled(raw, w, h) if fmt == 6 else dxt(raw, w, h, fmt)


def bytes_nivel(w, h, fmt):
    if fmt == 6:
        return w * h * 4
    return max(1, w // 4) * max(1, h // 4) * (8 if fmt == 0x0C else 16)


def huellas(ims):
    """FNV-1a de muchas imagenes del mismo tamano a la vez."""
    h, w = ims[0].shape[:2]
    px = np.stack([im.reshape(-1, 4) for im in ims]).astype(np.uint32)
    v = (px[..., 3] << 24 | px[..., 0] << 16 | px[..., 1] << 8 | px[..., 2]).T.copy()
    r = np.full(len(ims), 2166136261, np.uint32)
    for fila in v:
        r ^= fila
        r *= np.uint32(16777619)
    return r ^ np.uint32(w << 16 | h)


def es_relieve(im):
    """Mapa normal por su color: el juego guarda algunos sin _bmp en el nombre."""
    a = im[..., :3].reshape(-1, 3).astype(np.float32)
    a = a[a.max(1) > 40]
    if len(a) < 16:
        return False
    v = a / 127.5 - 1
    unidad = (np.abs(np.sqrt((v ** 2).sum(1)) - 1) < .2) & (v[:, 2] > .3)
    r, g, z = a.mean(0)
    return bool(unidad.mean() > .8 and z - max(r, g) > 50)


def limpio(s):
    return re.sub(r'[^A-Za-z0-9_.-]+', '_', s) or 'sin_nombre'


def main(juego, salida):
    unicas = {}                            # clave -> dict
    fallos = []

    def anota(clave, nombre, sitio, datos):
        u = unicas.setdefault(clave, dict(datos, nombres=[], sitios=[]))
        if nombre not in u['nombres']:
            u['nombres'].append(nombre)
        if sitio not in u['sitios']:
            u['sitios'].append(sitio)

    entradas = 0
    for p in sorted(glob.glob(os.path.join(juego, 'snapshot', '*.tx')), key=str.lower):
        b = open(p, 'rb').read()
        nivel = re.sub(r'^__|_ss(_d)?\.tx$', '', os.path.basename(p)).upper()
        tb, off = struct.unpack_from('<2I', b)
        n = tb // 20
        q = off + 8 + tb + 8
        for k in range(n):
            _, data, _, f, _ = struct.unpack_from('<5I', b, off + 8 + 20 * k)
            ln, = struct.unpack_from('<I', b, q)
            nombre = b[q + 4:q + 4 + ln].decode('latin-1').rstrip('\0')
            q += 4 + ln
            entradas += 1
            fmt, w, h = f >> 8 & 255, 1 << (f >> 20 & 15), 1 << (f >> 24 & 15)
            if fmt not in FMT:
                fallos.append('%s: %s formato %02X' % (p, nombre, fmt))
                continue
            caras = 6 if f & 4 else 1
            cadena = sum(bytes_nivel(max(1, w >> i), max(1, h >> i), fmt) for i in range(max(1, f >> 16 & 15)))
            paso = (cadena + 127) // 128 * 128
            for c in range(caras):
                ini = 8 + data + c * paso
                raw = b[ini:ini + bytes_nivel(w, h, fmt)]
                if len(raw) != bytes_nivel(w, h, fmt):
                    fallos.append('%s: %s cortada' % (p, nombre))
                    continue
                clave = (hashlib.sha256(raw).digest(), w, h, fmt)
                anota(clave, nombre + ('_cara%d' % c if caras == 6 else ''), nivel,
                      {'raw': raw, 'w': w, 'h': h, 'fmt': fmt, 'grupo': 'niveles'})
    for p in sorted(glob.glob(os.path.join(juego, '**', '*.dds'), recursive=True), key=str.lower):
        b = open(p, 'rb').read()
        h, w = struct.unpack_from('<2I', b, 12)
        fmt = {b'DXT1': 0x0C, b'DXT3': 0x0E, b'DXT5': 0x0F}.get(b[84:88])
        entradas += 1
        rel = os.path.relpath(p, juego).replace('\\', '/')
        if not fmt or len(b) < 128 + bytes_nivel(w, h, fmt):
            fallos.append('%s: DDS %r' % (rel, b[84:88]))
            continue
        raw = b[128:128 + bytes_nivel(w, h, fmt)]
        anota((hashlib.sha256(raw).digest(), w, h, fmt), os.path.splitext(os.path.basename(p))[0], rel,
              {'raw': raw, 'w': w, 'h': h, 'fmt': fmt, 'grupo': 'interfaz'})

    lista = list(unicas.values())
    with ThreadPoolExecutor(6) as ex:
        for u, im in zip(lista, ex.map(lambda u: decodifica(u['raw'], u['w'], u['h'], u['fmt']), lista)):
            u['im'] = im
    por_tam = collections.defaultdict(list)
    for u in lista:
        por_tam[u['w'], u['h']].append(u)
    for g in por_tam.values():
        for u, r in zip(g, huellas([u['im'] for u in g])):
            u['huella'] = '%08X' % r

    if os.environ.get('TEXTURAS_VOLCADO'):  # para comprobar con el C del port
        with open(os.environ['TEXTURAS_VOLCADO'], 'wb') as f:
            for u in lista:
                f.write(struct.pack('<5I', u['w'], u['h'], u['fmt'], int(u['huella'], 16), len(u['raw'])) + u['raw'])

    for p in sorted(glob.glob(os.path.join(juego, '**', '*.swf'), recursive=True), key=str.lower):
        b = open(p, 'rb').read()
        rel = os.path.relpath(p, juego).replace('\\', '/')
        o = 8 + (5 + 4 * (b[8] >> 3) + 7) // 8 + 4
        tablas = b''
        while o + 2 <= len(b):
            t, = struct.unpack_from('<H', b, o)
            o += 2
            ln, t = t & 63, t >> 6
            if ln == 63:
                ln, = struct.unpack_from('<I', b, o)
                o += 4
            d = b[o:o + ln]
            o += ln
            if t == 0:
                break
            if t == 8:
                tablas = d
            elif t == 6:
                entradas += 1
                num, = struct.unpack_from('<H', d)
                jpg = d[2:]
                if tablas:                  # tablas sin su EOI + imagen sin su SOI
                    jpg = tablas[:-2] + jpg[2:]
                try:
                    im = np.array(Image.open(io.BytesIO(jpg)).convert('RGB'))
                except Exception as e:
                    fallos.append('%s: imagen %d: %s' % (rel, num, e))
                    continue
                s = hashlib.sha256(im.tobytes()).hexdigest()[:8].upper()
                nombre = os.path.splitext(os.path.basename(p))[0] + '_img%d' % num
                anota(s, nombre, rel, {'im': im, 'w': im.shape[1], 'h': im.shape[0], 'fmt': 'JPEG',
                                       'grupo': 'menus', 'huella': 'M' + s})

    trabajos, vistas = [], {}
    for u in unicas.values():
        if u['grupo'] == 'niveles':
            carpeta = 'comunes' if len(u['sitios']) > 1 else u['sitios'][0]
            n = u['nombres'][0].lower()
            if n.startswith('lightmap_'):   # luces horneadas: no son dibujos que remasterizar
                carpeta = 'luces/' + carpeta
            elif re.search(r'(bmp|bump)$', n) or es_relieve(u['im']):
                carpeta = 'relieves/' + carpeta
            else:
                carpeta = 'niveles/' + carpeta
        else:
            carpeta = u['grupo']
        u['png'] = '%s/%s__%s.png' % (carpeta, limpio(u['nombres'][0]), u['huella'])
        previa = vistas.get(u['huella'])
        if previa is not None:              # mismos pixeles con otra compresion
            previa['nombres'] += [x for x in u['nombres'] if x not in previa['nombres']]
            previa['sitios'] += [x for x in u['sitios'] if x not in previa['sitios']]
            continue
        vistas[u['huella']] = u
        trabajos.append(u)

    def guarda(u):
        im = u['im']
        if im.shape[2] == 4 and im[..., 3].min() == 255:
            im = im[..., :3]
        u['alfa'] = im.shape[2] == 4
        d = os.path.join(salida, u['png'])
        os.makedirs(os.path.dirname(d), exist_ok=True)
        Image.fromarray(im).save(d)
    with ThreadPoolExecutor(6) as ex:
        list(ex.map(guarda, trabajos))
    with open(os.path.join(salida, 'INDICE.csv'), 'w', newline='', encoding='utf-8-sig') as f:
        o = csv.writer(f, delimiter=';')
        o.writerow(['png', 'huella', 'ancho', 'alto', 'formato', 'transparencia', 'nombres', 'donde_sale'])
        for u in sorted(trabajos, key=lambda u: u['png'].lower()):
            o.writerow([u['png'], u['huella'], u['w'], u['h'], FMT.get(u['fmt'], u['fmt']),
                        'si' if u['alfa'] else 'no', ' '.join(u['nombres']), ' '.join(u['sitios'])])
    print('entradas leidas %d, PNG %d, fallos %d' % (entradas, len(trabajos), len(fallos)))
    print(collections.Counter(u['png'].split('/')[0] for u in trabajos),
          collections.Counter(max(u['w'], u['h']) for u in trabajos).most_common())
    print('\n'.join(fallos[:20]))
    return bool(fallos)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2]))
