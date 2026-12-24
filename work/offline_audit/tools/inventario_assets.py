"""Inventario offline de los assets de Obi-Wan (Xbox, edicion USA).

Uso:  python -I inventario_assets.py <carpeta del juego> <carpeta de salida>

Solo lee la carpeta del juego. Escribe en la carpeta de salida:
  INVENTARIO_ASSETS.json            todo: archivos, bundles, texturas por nivel, problemas
  INVENTARIO_ASSETS.csv             una fila por archivo suelto y por miembro de bundle
  INVENTARIO_TEXTURAS_SNAPSHOT.csv  una fila por textura NV2A de los snapshot/*.tx

Formatos que se leen a fondo: DDS, TBM (MBCT), RIFF/WAV (PCM y Xbox ADPCM),
BUNDLE, snapshot .tx (cabeceras D3D8 de Xbox + datos), XBE, SWF, .bbox,
.refpos, __cache.res, listas de rutas (.list .missing .res .txt .man).
Los snapshot .mesh/.skl/.anim/... son imagenes de memoria con punteros sin
documentar: de ellos se sacan cabecera, etiquetas de objeto, nombres y una
busqueda heuristica de NaN/Inf, no vertices ni indices.
"""
import collections
import csv
import hashlib
import json
import math
import os
import re
import struct
import sys

ROOT = os.path.abspath(sys.argv[1])
OUT = os.path.abspath(sys.argv[2])

# Formatos de color NV2A que el renderer del port sabe leer (sample_texture /
# texc_conv / linear_twin en src/kernel/gpu_tt/kernel/nv2a_pb_exec.c y
# nv2a_sw3d.inc, d3d8_format_dxt_block_bytes en d3d/d3d8_swizzle.h).
RENDER_OK = {0x00, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x0C, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13,
             0x19, 0x1C, 0x1D, 0x1E, 0x1F, 0x24, 0x25, 0x2A, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x30,
             0x31, 0x3F, 0x40, 0x41}
NV2A_NAME = {0x00: 'L8', 0x01: 'AL8', 0x02: 'A1R5G5B5', 0x03: 'X1R5G5B5', 0x04: 'A4R4G4B4',
             0x05: 'R5G6B5', 0x06: 'A8R8G8B8', 0x07: 'X8R8G8B8', 0x0B: 'P8', 0x0C: 'DXT1',
             0x0E: 'DXT3', 0x0F: 'DXT5', 0x10: 'LIN_A1R5G5B5', 0x11: 'LIN_R5G6B5',
             0x12: 'LIN_A8R8G8B8', 0x13: 'LIN_L8', 0x19: 'A8', 0x1A: 'A8L8', 0x1C: 'LIN_X1R5G5B5',
             0x1D: 'LIN_A4R4G4B4', 0x1E: 'LIN_X8R8G8B8', 0x1F: 'LIN_A8', 0x20: 'LIN_A8L8',
             0x24: 'YUY2', 0x25: 'UYVY', 0x27: 'L6V5U5', 0x28: 'V8U8', 0x29: 'X8L8V8U8',
             0x2A: 'D24S8', 0x2B: 'F24S8', 0x2C: 'D16', 0x2D: 'F16', 0x3A: 'A8B8G8R8',
             0x3B: 'B8G8R8A8', 0x3C: 'R8G8B8A8', 0x3F: 'LIN_A8B8G8R8', 0x40: 'LIN_B8G8R8A8',
             0x41: 'LIN_R8G8B8A8'}
NV2A_BPP = {0x00: 1, 0x01: 1, 0x02: 2, 0x03: 2, 0x04: 2, 0x05: 2, 0x06: 4, 0x07: 4, 0x0B: 1,
            0x19: 1, 0x1A: 2, 0x27: 2, 0x28: 2, 0x29: 4, 0x2A: 4, 0x2B: 4, 0x2C: 2, 0x2D: 2,
            0x3A: 4, 0x3B: 4, 0x3C: 4}
NV2A_DXT = {0x0C: 8, 0x0E: 16, 0x0F: 16}
TEX_ALIGN = 128            # D3DTEXTURE_ALIGNMENT de Xbox

ASSET_EXT = ('tbm', 'dds', 'wav', 'mesh', 'geo', 'sur', 'anim', 'skl', 'script', 'dsc', 'gen',
             'spr', 'aud', 'st', 'tai', 'dlg', 'spl', 'bbox', 'swf', 'laf', 'lm', 'bsp', 'nodemap',
             'tzon', 'tlit', 'act', 'tan', 'rgn', 'phys', 'team', 'bndl', 'groups', 'refpos')

problems = []


def problem(sev, kind, path, detail):
    problems.append({'gravedad': sev, 'tipo': kind, 'ruta': path, 'detalle': detail})


def u32(b, o):
    return struct.unpack_from('<I', b, o)[0]


def rel(p):
    return os.path.relpath(p, ROOT).replace('\\', '/')


def norm_game(p):
    """d:\\data\\x\\y.wav -> data/x/y.wav (minusculas)"""
    p = p.replace('\\', '/').strip()
    if len(p) > 2 and p[1] == ':':
        p = p[2:]
    return p.lstrip('/').lower()


def align_of(n):
    if n == 0:
        return 4096
    a = 1
    while a < 4096 and n % (a * 2) == 0:
        a *= 2
    return a


def printable_ratio(b):
    if not b:
        return 1.0
    return sum(1 for c in b if 32 <= c < 127 or c in (9, 10, 13)) / len(b)


RX_STR = re.compile(rb'[\x20-\x7e]{4,}')
RX_TOK = re.compile(r'[A-Za-z0-9_\-\.]+')
RX_DPATH = re.compile(r'[dD]:\\[A-Za-z0-9_\\\-\.]+\.[A-Za-z0-9_]{1,8}')
RX_BARE = re.compile(r'(?<![\\/A-Za-z0-9_\-])([A-Za-z0-9_\-]+(?:\.[0-9]+)*\.(%s))(?![A-Za-z0-9_])' % '|'.join(ASSET_EXT + ('bmp', 'tga')), re.I)
RX_NANTXT = re.compile(r'(1\.#(?:INF|IND|QNAN|SNAN)|(?<![A-Za-z_])(?:nan|inf|infinity)(?![A-Za-z_]))', re.I)


def float_scan(b):
    """Cuenta palabras de 32 bits con patron de NaN/Inf. 'canonicos' son los
    que da la FPU (0x7FC00000, 0xFFC00000, +-Inf): casi nunca son enteros o
    punteros. 'otros_nan_pos' son NaN positivos no canonicos que no son texto."""
    n = len(b) // 4
    if n == 0:
        return {'canonicos': 0, 'en_contexto_float': 0, 'otros_nan_pos': 0, 'primer_offset': None}
    words = struct.unpack_from('<%dI' % n, b, 0)
    can = 0
    strict = 0
    first = None
    other = 0
    for i, w in enumerate(words):
        if w in (0x7FC00000, 0xFFC00000, 0x7F800000, 0xFF800000):
            can += 1
            # 0x7FC00000 y 0x7F800000 son tambien normales NORMPACKED3 de Xbox
            # (x 11 bits, y 11 bits, z 10 bits): (0, 0, 511) y (0, 0, 510), es
            # decir la normal (0,0,+1) de cualquier suelo plano. Comprobado en
            # snapshot/__L02_4_ss.mesh: registros de 24 bytes posicion + normal
            # + UV con z constante. No cuentan como NaN/Inf.
            if w in (0x7FC00000, 0x7F800000):
                continue
            # Solo cuenta si al menos 3 de las 4 palabras vecinas son floats
            # reales distintos de cero (1e-6 < |x| < 1e7): asi se descartan
            # bitmaps de fuentes, mascaras de bits entre enteros y ceros, y datos
            # empaquetados sin alinear a 4.
            ok = 0
            for j in (i - 2, i - 1, i + 1, i + 2):
                if 0 <= j < n:
                    v = words[j]
                    e = (v >> 23) & 0xFF
                    if 107 <= e <= 150:       # 2^-20 .. 2^23
                        ok += 1
            if ok >= 3:
                strict += 1
                if first is None:
                    first = 4 * i
        elif 0x7F800000 < w <= 0x7FFFFFFF:
            bb = w.to_bytes(4, 'little')
            if not all(32 <= c < 127 for c in bb):
                other += 1
    return {'canonicos': can, 'en_contexto_float': strict, 'otros_nan_pos': other, 'primer_offset': first}


# ---------------------------------------------------------------- formatos

def parse_dds(b, rec, path):
    if len(b) < 128 or u32(b, 4) != 124:
        problem('error', 'corrupto', path, 'cabecera DDS invalida')
        return
    h, w, pitch, depth, mips = struct.unpack_from('<5I', b, 12)
    pf_flags, fourcc, bits = struct.unpack_from('<I4sI', b, 80)
    caps2 = u32(b, 112)
    mips = max(1, mips)
    rec.update(ancho=w, alto=h, mips=mips)
    if pf_flags & 4:
        comp = fourcc.decode('latin-1')
        bb = {'DXT1': 8, 'DXT2': 16, 'DXT3': 16, 'DXT4': 16, 'DXT5': 16}.get(comp)
    else:
        comp = 'sin comprimir %d bpp' % bits
        bb = None
    rec['compresion'] = comp
    faces = 6 if caps2 & 0x200 else 1
    exp = 0
    for i in range(mips):
        ww, hh = max(1, w >> i), max(1, h >> i)
        if bb:
            exp += max(1, (ww + 3) // 4) * max(1, (hh + 3) // 4) * bb
        elif bits:
            exp += ww * hh * bits // 8
    exp *= faces
    rec['extra'] = {'caras': faces, 'bytes_esperados': exp + 128}
    if w == 0 or h == 0:
        problem('error', 'dimensiones', path, 'DDS de %dx%d' % (w, h))
    if mips > int(math.log2(max(w, h, 1))) + 1:
        problem('error', 'mips', path, '%d mips para %dx%d' % (mips, w, h))
    if exp and len(b) - 128 < exp:
        problem('error', 'truncado', path, 'DDS: %d bytes de datos, hacen falta %d' % (len(b) - 128, exp))
    elif exp and len(b) - 128 > exp:
        problem('info', 'bytes_sobrantes', path, 'DDS: %d bytes tras la cadena de mips' % (len(b) - 128 - exp))
    if (w & (w - 1)) or (h & (h - 1)):
        problem('info', 'no_potencia_2', path, 'DDS de %dx%d' % (w, h))


def parse_tbm(b, rec, path):
    if len(b) < 40:
        problem('error', 'corrupto', path, 'TBM de %d bytes' % len(b))
        return
    # campo 9 = 1: datos comprimidos, sigue un u32 con su tamano (cabecera de 44);
    # campo 9 = 0: datos sin comprimir justo tras una cabecera de 40 bytes.
    _, ver, z, fmt, w, h, pitch, total, mips, packed = struct.unpack_from('<4s9I', b, 0)
    if packed:
        if len(b) < 44:
            problem('error', 'corrupto', path, 'TBM comprimido de %d bytes' % len(b))
            return
        dsize, hdr = u32(b, 40), 44
    else:
        dsize, hdr = total, 40
    bpp = {6: 3, 7: 4}.get(fmt)
    rec.update(ancho=w, alto=h, mips=mips,
               compresion='TBM fmt %d (%s), %s' %
               (fmt, {6: 'RGB 24 bits', 7: 'ARGB 32 bits'}.get(fmt, '?'),
                'compresion propia %d -> %d bytes' % (dsize, total) if packed else 'sin comprimir, %d bytes' % total))
    rec['extra'] = {'version': ver, 'pitch': pitch, 'bytes_descomprimidos': total, 'comprimido': packed}
    if bpp is None:
        problem('error', 'formato_desconocido', path, 'TBM formato %d' % fmt)
        return
    if pitch != w * bpp:
        problem('error', 'pitch', path, 'pitch %d, esperado %d' % (pitch, w * bpp))
    exp = sum(max(1, w >> i) * max(1, h >> i) * bpp for i in range(mips))
    if exp != total:
        problem('error', 'tamano_mips', path, 'total %d, la cadena de %d mips da %d' % (total, mips, exp))
    if mips > int(math.log2(max(w, h, 1))) + 1:
        problem('error', 'mips', path, '%d mips para %dx%d' % (mips, w, h))
    if packed > 1:
        problem('aviso', 'cabecera_tbm', path, 'TBM: campo de compresion = %d' % packed)
    if dsize != len(b) - hdr:
        problem('error', 'truncado', path, 'TBM dice %d bytes de datos, hay %d' % (dsize, len(b) - hdr))
    if (w & (w - 1)) or (h & (h - 1)):
        problem('info', 'no_potencia_2', path, 'TBM de %dx%d' % (w, h))


def parse_riff(b, rec, path):
    if len(b) < 12 or b[8:12] != b'WAVE':
        problem('error', 'corrupto', path, 'RIFF sin WAVE')
        return
    riff = u32(b, 4)
    o = 12
    fmt = None
    data = None
    fact = None
    while o + 8 <= len(b):
        cid, cs = b[o:o + 4], u32(b, o + 4)
        if cid == b'fmt ' and cs >= 16:
            fmt = struct.unpack_from('<HHIIHH', b, o + 8)
        elif cid == b'data':
            data = (o + 8, cs)
        elif cid == b'fact' and cs >= 4:
            fact = u32(b, o + 8)
        o += 8 + cs + (cs & 1)
    if riff + 8 != len(b):
        problem('aviso' if riff + 8 < len(b) else 'error', 'tamano_riff', path,
                'RIFF dice %d bytes, el archivo tiene %d' % (riff + 8, len(b)))
    if not fmt or not data:
        problem('error', 'corrupto', path, 'WAV sin %s' % ('fmt' if not fmt else 'data'))
        return
    tag, ch, rate, avg, balign, bits = fmt
    codec = {1: 'PCM', 0x69: 'Xbox ADPCM'}.get(tag, 'tag 0x%X' % tag)
    rec['compresion'] = '%s %d ch %d Hz %d bits' % (codec, ch, rate, bits)
    dsz = data[1]
    if data[0] + dsz > len(b):
        problem('error', 'truncado', path, 'data de %d bytes, quedan %d' % (dsz, len(b) - data[0]))
        dsz = len(b) - data[0]
    if tag == 1:
        dur = dsz / max(1, ch * bits // 8) / max(1, rate)
        if balign != ch * bits // 8 or avg != rate * balign:
            problem('aviso', 'cabecera_wav', path, 'PCM: blockalign %d avg %d' % (balign, avg))
    elif tag == 0x69:
        dur = dsz / max(1, balign) * 64 / max(1, rate)
        if balign != 36 * ch or bits != 4:
            problem('error', 'cabecera_wav', path, 'ADPCM: blockalign %d bits %d ch %d' % (balign, bits, ch))
        if dsz % max(1, balign):
            problem('aviso', 'bloque_parcial', path, 'ADPCM: %d bytes no son bloques enteros de %d' % (dsz, balign))
    else:
        dur = None
        problem('aviso', 'codec', path, 'WAV con codec %s' % codec)
    if not 1 <= ch <= 6 or not 4000 <= rate <= 96000:
        problem('error', 'cabecera_wav', path, '%d canales a %d Hz' % (ch, rate))
    rec['extra'] = {'canales': ch, 'hz': rate, 'bits': bits, 'bytes_audio': dsz,
                    'duracion_s': round(dur, 3) if dur is not None else None, 'muestras_fact': fact}


def nv2a_tex_bytes(cf, w, h, mips, cube):
    t = 0
    for i in range(mips):
        ww, hh = max(1, w >> i), max(1, h >> i)
        if cf in NV2A_DXT:
            t += max(1, (ww + 3) // 4) * max(1, (hh + 3) // 4) * NV2A_DXT[cf]
        elif cf in NV2A_BPP:
            t += ww * hh * NV2A_BPP[cf]
        else:
            return None
    if cube:
        return ((t + TEX_ALIGN - 1) // TEX_ALIGN * TEX_ALIGN) * 6, t * 6
    return t, t


tex_rows = []
tex_by_hash = collections.defaultdict(set)


def parse_tx(b, rec, path):
    if len(b) < 16:
        problem('error', 'corrupto', path, 'tx de %d bytes' % len(b))
        return
    tbytes, off = u32(b, 0), u32(b, 4)
    if off + 8 > len(b) or tbytes % 20 or off + 8 + tbytes + 8 > len(b):
        problem('error', 'corrupto', path, 'tx: tabla en 0x%X con %d bytes fuera del archivo' % (off, tbytes))
        return
    # Los datos van de 8 a off+8 (offsets relativos al byte 8) y la tabla de
    # cabeceras D3D empieza en off+8. Los 8 bytes de off a off+8 son todavia
    # datos: el ultimo bloque del ultimo mip de la ultima textura.
    n = tbytes // 20
    ents = [struct.unpack_from('<5I', b, off + 8 + 20 * k) for k in range(n)]
    p = off + 8 + tbytes
    unk, nn = u32(b, p), u32(b, p + 4)
    p += 8
    names = []
    for _ in range(nn):
        if p + 4 > len(b):
            break
        ln = u32(b, p)
        names.append(b[p + 4:p + 4 + ln].decode('latin-1'))
        p += 4 + ln
    if nn != n or len(names) != n:
        problem('error', 'tabla_nombres', path, '%d texturas, %d nombres' % (n, len(names)))
    if p != len(b):
        problem('aviso', 'bytes_sobrantes', path, '%d bytes tras la tabla de nombres' % (len(b) - p))
    data_end = off                   # en offsets relativos al byte 8
    order = sorted(range(n), key=lambda k: ents[k][1])
    nxt = {}
    for a, c in zip(order, order[1:]):
        nxt[a] = ents[c][1]
    if order:
        nxt[order[-1]] = data_end
    fmts = collections.Counter()
    bad_fmt = collections.Counter()
    total = 0
    for k, (common, data, lock, fmt, size) in enumerate(ents):
        name = names[k] if k < len(names) else ''
        cf = (fmt >> 8) & 0xFF
        cube = (fmt >> 2) & 1
        dim = (fmt >> 4) & 0xF
        mips = (fmt >> 16) & 0xF
        w, h = 1 << ((fmt >> 20) & 0xF), 1 << ((fmt >> 24) & 0xF)
        fmts[NV2A_NAME.get(cf, '0x%02X' % cf) + (' cubo' if cube else '')] += 1
        row = {'tx': path, 'indice': k, 'nombre': name, 'formato': NV2A_NAME.get(cf, '0x%02X' % cf),
               'codigo': '0x%02X' % cf, 'cubo': cube, 'ancho': w, 'alto': h, 'mips': mips,
               'offset': data, 'bytes': None, 'hueco': None, 'sha256_16': '', 'problemas': ''}
        why = []
        if (common >> 16) != 4 or lock or size:
            why.append('cabecera D3D8 rara %08X/%08X/%08X' % (common, lock, size))
        if dim != 2:
            why.append('dimensionalidad %d' % dim)
        if cf not in RENDER_OK:
            bad_fmt[cf] += 1
            why.append('formato no soportado por el renderer')
        if mips == 0 or mips > max((fmt >> 20) & 0xF, (fmt >> 24) & 0xF) + 1:
            why.append('%d mips' % mips)
        if data % TEX_ALIGN:
            why.append('datos sin alinear a %d' % TEX_ALIGN)
        sz = nv2a_tex_bytes(cf, w, h, mips, cube)
        room = nxt.get(k, data_end) - data
        if sz is None:
            why.append('tamano desconocido')
        else:
            need_a, need_p = sz
            row['bytes'] = need_a
            if room < need_p:
                why.append('se solapa: necesita %d bytes, hay %d' % (need_p, room))
            row['hueco'] = room - need_a
            if data + 8 + min(need_p, max(room, 0)) <= len(b):
                hsh = hashlib.sha256(b[data + 8:data + 8 + min(need_a, max(room, 0))]).hexdigest()
                row['sha256_16'] = hsh[:16]
                tex_by_hash[hsh[:16]].add(name.lower())
            total += need_a
        if data >= data_end:
            why.append('datos fuera de la zona de datos')
        if why:
            row['problemas'] = '; '.join(why)
            problem('error' if 'solapa' in row['problemas'] or 'no soportado' in row['problemas'] or 'fuera' in row['problemas'] else 'aviso',
                    'textura_snapshot', path, '%s (#%d): %s' % (name, k, row['problemas']))
        tex_rows.append(row)
    dup_names = [x for x, c in collections.Counter(nm.lower() for nm in names).items() if c > 1]
    if dup_names:
        problem('aviso', 'nombre_repetido', path, '%d nombres de textura repetidos: %s' % (len(dup_names), ', '.join(dup_names[:8])))
    rec.update(compresion=', '.join('%s x%d' % kv for kv in fmts.most_common()))
    rec['materiales'] = n
    rec['extra'] = {'texturas': n, 'campo_desconocido': unk,
                    'bytes_datos': data_end, 'bytes_por_mips': total,
                    'formatos_no_soportados': {('0x%02X' % k): v for k, v in bad_fmt.items()}}
    rec['_names'] = [nm.lower() for nm in names]


def parse_xbe(b, rec, path):
    base = u32(b, 0x104)
    hdr_size, img_size = u32(b, 0x108), u32(b, 0x10C)
    cert = u32(b, 0x118) - base
    nsec, secaddr = u32(b, 0x11C), u32(b, 0x120) - base
    ep = u32(b, 0x128)
    ep_r, ep_d = ep ^ 0xA8FC57AB, ep ^ 0x94859D4B
    nlib, libaddr = u32(b, 0x164), u32(b, 0x168) - base
    title_id = u32(b, cert + 8)
    title = b[cert + 0x0C:cert + 0x0C + 80].decode('utf-16-le', 'replace').split('\x00')[0]
    region, ver = u32(b, cert + 0xA0), u32(b, cert + 0xAC)
    secs = []
    for i in range(nsec):
        fl, va, vs, ra, rs, na = struct.unpack_from('<6I', b, secaddr + 56 * i)
        nm = b[na - base:na - base + 16].split(b'\x00')[0].decode('latin-1')
        secs.append({'nombre': nm, 'vaddr': '0x%08X' % va, 'vsize': vs, 'raw': ra, 'rawsize': rs, 'flags': '0x%X' % fl})
        if ra + rs > len(b):
            problem('error', 'xbe_seccion', path, 'seccion %s pasa del final del archivo' % nm)
        if rs > vs:
            problem('aviso', 'xbe_seccion', path, 'seccion %s: raw %d > virtual %d' % (nm, rs, vs))
    vs_sorted = sorted((int(s['vaddr'], 16), s['vsize'], s['nombre']) for s in secs)
    for (a, s, n1), (c, _, n2) in zip(vs_sorted, vs_sorted[1:]):
        if a + s > c:
            problem('error', 'xbe_seccion', path, 'secciones %s y %s se solapan' % (n1, n2))
    libs = []
    for i in range(nlib):
        nm, ma, mi, bu, fl = struct.unpack_from('<8sHHHH', b, libaddr + 16 * i)
        libs.append('%s %d.%d.%d' % (nm.split(b'\x00')[0].decode('latin-1'), ma, mi, bu))
    entry = ep_r if any(int(s['vaddr'], 16) <= ep_r < int(s['vaddr'], 16) + s['vsize'] for s in secs) else ep_d
    rec['compresion'] = 'XBE'
    rec['extra'] = {'base': '0x%08X' % base, 'titulo': title, 'title_id': '0x%08X' % title_id,
                    'region': '0x%X' % region, 'version': ver, 'entrada': '0x%08X' % entry,
                    'tam_imagen': img_size, 'tam_cabeceras': hdr_size, 'secciones': secs, 'librerias': libs}


def parse_swf(b, rec, path):
    ver, ln = b[3], u32(b, 4)
    rec['compresion'] = 'SWF %s v%d' % ('sin comprimir' if b[:3] == b'FWS' else 'zlib', ver)
    rec['extra'] = {'version': ver, 'longitud_declarada': ln}
    if b[:3] == b'FWS' and ln != len(b):
        problem('error' if ln > len(b) else 'aviso', 'truncado' if ln > len(b) else 'bytes_sobrantes', path,
                'SWF dice %d bytes, tiene %d' % (ln, len(b)))


def parse_bbox(t, rec, path):
    nb = 0
    for line in t.splitlines():
        if line.startswith(('BBox:', 'BSphere:')):
            try:
                v = [float(x) for x in line.split()[1:]]
            except ValueError:
                problem('error', 'numero_invalido', path, line.strip()[:80])
                continue
            if any(not math.isfinite(x) for x in v):
                problem('error', 'nan_inf', path, line.strip()[:80])
                continue
            if any(abs(x) > 1e5 for x in v):
                problem('aviso', 'limites_extremos', path, line.strip()[:80])
            if line.startswith('BBox:') and len(v) == 6:
                nb += 1
                if v[0] > v[3] or v[1] > v[4] or v[2] > v[5]:
                    problem('error', 'limites_imposibles', path, 'min > max: %s' % line.strip()[:80])
                last = v
            elif line.startswith('BSphere:') and len(v) == 4 and v[3] < 0:
                problem('error', 'limites_imposibles', path, 'radio negativo: %s' % line.strip()[:80])
    rec['extra'] = {'cajas': nb}


def parse_refpos(t, rec, path):
    n = 0
    for line in t.splitlines():
        parts = line.split()
        if len(parts) >= 9 and parts[0] == 'REFPOS':
            n += 1
            try:
                v = [float(x) for x in parts[3:9]]
            except ValueError:
                problem('error', 'numero_invalido', path, line.strip()[:80])
                continue
            if any(not math.isfinite(x) for x in v):
                problem('error', 'nan_inf', path, line.strip()[:80])
            elif any(abs(x) > 1e5 for x in v[:3]):
                problem('aviso', 'limites_extremos', path, line.strip()[:80])
    rec['extra'] = {'posiciones': n}


def parse_cache_res(b, rec, path):
    """__cache.res: dirs con una tabla hash de nombres de archivo."""
    out = []
    try:
        nd = u32(b, 0)
        p = 4
        for _ in range(nd):
            ln = u32(b, p)
            d = b[p + 4:p + 4 + ln].decode('latin-1')
            p += 4 + ln
            nbk = u32(b, p)
            p += 4
            for _ in range(nbk):
                _idx, cnt = u32(b, p), u32(b, p + 4)
                p += 8
                for _ in range(cnt):
                    ln = u32(b, p)
                    out.append(d + b[p + 4:p + 4 + ln].decode('latin-1'))
                    p += 4 + ln
        if p != len(b):
            problem('aviso', 'bytes_sobrantes', path, '__cache.res: %d bytes sin leer' % (len(b) - p))
    except struct.error:
        problem('error', 'corrupto', path, '__cache.res no se pudo leer entero (%d entradas leidas)' % len(out))
    rec['extra'] = {'entradas': len(out)}
    return out


def parse_bundle(b, path):
    """BUNDLE\\n (USA/EUR) o 'BUNDLE <n>   \\n' (ISO espanola), luego
    ruta\\n + u32 tamano + datos.  Devuelve (miembros, recuento, miembro_cortado)."""
    members = []
    if not b.startswith(b'BUNDLE'):
        problem('error', 'corrupto', path, 'bundle sin cabecera')
        return members, None, None
    e0 = b.find(b'\n')
    head = b[6:e0].strip()
    count = int(head) if head.isdigit() else None
    p = e0 + 1
    cut = None
    while p < len(b):
        e = b.find(b'\n', p)
        if e < 0 or e - p > 512:
            problem('error', 'corrupto', path, 'bundle: entrada ilegible en 0x%X' % p)
            break
        name = b[p:e].decode('latin-1')
        sz = u32(b, e + 1)
        if e + 5 + sz > len(b):
            cut = (name, e + 5, sz, len(b) - e - 5)
            break
        members.append((name, e + 5, sz))
        p = e + 5 + sz
    if count is not None and count != len(members):
        problem('error', 'truncado', path, 'bundle: la cabecera dice %d miembros, hay %d' % (count, len(members)))
    return members, count, cut


def detect(name, b, ext):
    if b[:4] == b'RIFF':
        return 'wav'
    if b[:4] == b'DDS ':
        return 'dds'
    if b[:4] == b'MBCT':
        return 'tbm'
    if b[:7] == b'BUNDLE\n':
        return 'bndl'
    if b[:4] == b'XBEH':
        return 'xbe'
    if b[:3] in (b'FWS', b'CWS'):
        return 'swf'
    if b[:4] == b'HSMT':
        return 'mesh-hsmt'
    if b[:2] == b'LM':
        return 'lightmap-lm'
    if b[:2] == b'NM':
        return 'nodemap-nm'
    if b[:4] == b'2OZT':
        return 'tzon-ztz'
    if name.endswith('_ss.tx') or name.endswith('_ss_d.tx'):
        return 'snapshot-tx'
    if name == '__cache.res':
        return 'cache-res'
    if printable_ratio(b[:4096]) > 0.97:
        return 'texto'
    if '/snapshot/' in '/' + name and '_ss' in name:
        return 'snapshot-bin'
    return 'binario'


TAGS = {'mesh': b'HSEM', 'anim': b'MINA', 'swng': b'GNWS', 'tzon': b'NOZT', 'rdsc': b'CSDR', 'rgn': b'NGRT'}


# ---------------------------------------------------------------- recorrido

expected = {}
try:
    ej = json.load(open(os.path.join(ROOT, 'EXTRACCION.json'), encoding='utf-8'))
    for f in ej.get('files', []):
        # Older extraction manifests contain the byte count but no digest.
        # Keep the inventory useful with those manifests and verify the hash
        # when a newer manifest provides one.
        expected[f['path'].replace('\\', '/').lower()] = (f.get('size'), f.get('sha256'))
    iso_name = ej.get('iso_name')
except (OSError, ValueError):
    iso_name = None

records = []
loose = {}
text_of = {}
strings_of = {}
bundle_members = {}
cache_entries = []
bundle_cuts = []
level_names = set()
missing_lists = []

for dp, dn, fn in os.walk(ROOT):
    dn.sort()
    for f in sorted(fn):
        full = os.path.join(dp, f)
        r = rel(full)
        b = open(full, 'rb').read()
        sha = hashlib.sha256(b).hexdigest()
        ext = f.rsplit('.', 1)[-1].lower() if '.' in f else ''
        kind = detect(r.lower(), b, ext)
        rec = {'ruta': r, 'tamano': len(b), 'sha256': sha, 'formato': kind, 'extension': ext,
               'endian': 'texto' if kind == 'texto' else 'little', 'alineacion': align_of(len(b)),
               'ancho': None, 'alto': None, 'mips': None, 'compresion': None, 'vertices': None,
               'indices': None, 'materiales': None, 'huesos': None, 'animaciones': None,
               'referencias': 0, 'referencias_rotas': 0}
        exp = expected.get(r.lower())
        if expected and r != 'EXTRACCION.json':
            if exp is None:
                problem('aviso', 'no_en_extraccion', r, 'el archivo no esta en EXTRACCION.json')
            elif exp[0] != len(b) or (exp[1] is not None and exp[1].lower() != sha):
                problem('error', 'corrupto', r, 'no coincide con la ISO (EXTRACCION.json): %d bytes %s, esperado %d %s'
                        % (len(b), sha[:12], exp[0], (exp[1] or 'sin hash')[:12]))
        try:
            if kind == 'dds':
                parse_dds(b, rec, r)
            elif kind == 'tbm':
                parse_tbm(b, rec, r)
            elif kind == 'wav':
                parse_riff(b, rec, r)
            elif kind == 'xbe':
                parse_xbe(b, rec, r)
                strings_of[r] = [m.group(0).decode('latin-1') for m in RX_STR.finditer(b)]
            elif kind == 'swf':
                parse_swf(b, rec, r)
            elif kind == 'snapshot-tx':
                parse_tx(b, rec, r)
            elif kind == 'cache-res':
                cache_entries = parse_cache_res(b, rec, r)
            elif kind == 'bndl':
                ms, bcount, bcut = parse_bundle(b, r)
                if bcut:
                    bundle_cuts.append((r, bcut, b[bcut[1]:]))
                lst = []
                for name, o, sz in ms:
                    mb = b[o:o + sz]
                    mrec = {'ruta': r + '::' + name, 'tamano': sz, 'sha256': hashlib.sha256(mb).hexdigest(),
                            'formato': None, 'extension': name.rsplit('.', 1)[-1].lower(), 'endian': 'little',
                            'alineacion': align_of(o), 'ancho': None, 'alto': None, 'mips': None,
                            'compresion': None, 'vertices': None, 'indices': None, 'materiales': None,
                            'huesos': None, 'animaciones': None, 'referencias': 0, 'referencias_rotas': 0}
                    mk = detect(name.lower(), mb, mrec['extension'])
                    mrec['formato'] = mk
                    if mk == 'wav':
                        parse_riff(mb, mrec, mrec['ruta'])
                    elif mk == 'tbm':
                        parse_tbm(mb, mrec, mrec['ruta'])
                    elif mk == 'dds':
                        parse_dds(mb, mrec, mrec['ruta'])
                    lst.append(mrec)
                bundle_members[r] = lst
                rec['extra'] = {'miembros': len(ms), 'cabecera_con_recuento': bcount,
                                'miembro_cortado': ({'ruta': bcut[0], 'pide': bcut[2], 'hay': bcut[3]} if bcut else None)}
                rec['compresion'] = 'BUNDLE (%d miembros)' % len(ms)
            elif kind == 'texto':
                t = b.decode('latin-1')
                text_of[r] = t
                if ext == 'bbox':
                    parse_bbox(t, rec, r)
                elif ext in ('refpos', 'refposb'):
                    parse_refpos(t, rec, r)
                for m in RX_NANTXT.finditer(t):
                    ctx = t[max(0, m.start() - 30):m.end() + 10].replace('\r', ' ').replace('\n', ' ')
                    if re.search(r'[0-9#]', m.group(0)) or re.search(r'[-+]?\d+\.?\d*\s*$', t[max(0, m.start() - 12):m.start()]):
                        problem('error', 'nan_inf', r, ctx.strip())
                if r.lower() == 'data/levels/levellist.txt':
                    for line in t.splitlines():
                        for x in line.split(','):
                            if x.strip():
                                level_names.add(x.strip().lower())
                if ext == 'missing':
                    missing_lists.append(r)
            else:
                strings_of[r] = [m.group(0).decode('latin-1') for m in RX_STR.finditer(b)]
                if kind in ('snapshot-bin', 'binario', 'mesh-hsmt', 'lightmap-lm', 'nodemap-nm', 'tzon-ztz') and ext not in ('wav', 'scc', 'lnk', 'bin', 'id'):
                    fs = float_scan(b)
                    rec['extra'] = {'cabecera_u32': [u32(b, 4 * i) for i in range(min(4, len(b) // 4))],
                                    'nan_inf': fs, 'cadenas': len(strings_of[r])}
                    if fs['en_contexto_float']:
                        problem('aviso', 'posible_nan_inf', r, '%d palabras NaN/Inf rodeadas de floats plausibles '
                                '(la primera en 0x%X; %d con el patron en total)'
                                % (fs['en_contexto_float'], fs['primer_offset'], fs['canonicos']))
                    sx = r.lower().split('_ss', 1)[-1].split('.', 1)[-1] if '_ss' in r.lower() else ext
                    tag = TAGS.get(sx)
                    if tag:
                        cnt = b.count(tag)
                        if sx == 'mesh':
                            rec['vertices'] = None
                            rec['extra']['objetos_mesh'] = cnt
                        elif sx == 'anim':
                            rec['animaciones'] = cnt
                        rec['extra']['objetos_' + tag[::-1].decode()] = cnt
                    if sx == 'skl':
                        rec['huesos'] = None
                        rec['extra']['esqueletos_cabecera'] = u32(b, 0)
        except (struct.error, IndexError, UnicodeDecodeError) as ex:
            problem('error', 'corrupto', r, 'el analizador fallo: %s' % ex)
        records.append(rec)
        loose[r.lower()] = rec

for k in expected:
    if k not in loose:
        problem('error', 'falta_archivo', k, 'esta en EXTRACCION.json pero no en la carpeta')

# Miembro final cortado: se compara lo que hay con el archivo suelto del mismo nombre.
for r, (name, o, sz, have), part in bundle_cuts:
    lr = loose.get(norm_game(name))
    if lr is None:
        how = 'no hay archivo suelto con ese nombre'
    else:
        lb = open(os.path.join(ROOT, lr['ruta']), 'rb').read()
        how = 'el archivo suelto %s mide %d y empieza por los mismos %d bytes: %s' % (
            lr['ruta'], len(lb), have, 'si' if lb[:have] == part else 'NO')
    problem('error', 'truncado', r, 'bundle: el ultimo miembro %s pide %d bytes y solo quedan %d (%s). '
            'Comprobado en la ISO: igual en USA y EUR; la ISO espanola trae el bundle completo.'
            % (name, sz, have, how))

# ---------------------------------------------------------------- referencias

member_paths = {}
for bnd, lst in bundle_members.items():
    for m in lst:
        member_paths.setdefault(norm_game(m['ruta'].split('::', 1)[1]), []).append(m)

all_basenames = collections.defaultdict(list)
for k in loose:
    all_basenames[k.rsplit('/', 1)[-1]].append(k)
for k in member_paths:
    all_basenames[k.rsplit('/', 1)[-1]].append('bundle:' + k)
tx_names = set()
for r in records:
    tx_names.update(r.get('_names', []))


def resolve(p):
    q = norm_game(p)
    return q in loose or q in member_paths


# tokens que nombran archivos, con su origen, para buscar huerfanos
tok_src = collections.defaultdict(set)


def add_tokens(src, text):
    for t in RX_TOK.findall(text):
        tl = t.lower().strip('.')
        if len(tl) >= 3:
            s = tok_src[tl]
            if len(s) < 3:
                s.add(src)
            if '.' in tl:
                stem = tl.split('.', 1)[0]
                s2 = tok_src[stem]
                if len(s2) < 3:
                    s2.add(src)


refs_total = 0
refs_broken = collections.Counter()
broken_examples = collections.defaultdict(list)
broken_all = []                   # (archivo, nombre) para clasificar despues
missing_now_present = 0
missing_still = 0
# Archivos de texto que no son datos del juego: informes del extractor, logs y
# cabeceras de desarrollo, y los .man (se comprueban aparte contra su snapshot).
NO_REF_SCAN = ('.log', '.h', '.man', '.scc', '.lnk')
for r, t in text_of.items():
    add_tokens(r, t.replace('\\', ' ').replace('/', ' '))
    rec = loose[r.lower()]
    if r == 'EXTRACCION.json' or r.lower().endswith(NO_REF_SCAN):
        continue
    is_missing_list = r.lower().endswith('.missing')
    for m in RX_DPATH.finditer(t):
        p = m.group(0)
        if '%' in p:
            continue
        refs_total += 1
        rec['referencias'] += 1
        ok = resolve(p)
        if is_missing_list:
            if ok:
                missing_now_present += 1
            else:
                missing_still += 1
            continue
        if not ok:
            broken_all.append((r, p.lower()))
    for m in RX_BARE.finditer(t):
        nm = m.group(1).lower()
        rec['referencias'] += 1
        if nm in all_basenames:
            continue
        stem, e = nm.rsplit('.', 1)
        if e in ('bmp', 'tga', 'tbm', 'dds') and (stem + '_bmp' in tx_names or stem in tx_names or stem + '_tga' in tx_names
                                                  or stem + '.tbm' in all_basenames or stem + '.dds' in all_basenames):
            continue
        broken_all.append((r, nm))
for r, ss in strings_of.items():
    add_tokens(r, ' '.join(ss).replace('\\', ' ').replace('/', ' '))
for bnd, lst in bundle_members.items():
    for m in lst:
        add_tokens(bnd, m['ruta'].split('::', 1)[1].replace('\\', ' '))
for c in cache_entries:
    add_tokens('__cache.res', c.replace('\\', ' '))
for r in records:
    for nm in r.get('_names', []):
        add_tokens(r['ruta'], nm)

# Lo que el juego ya trae "horneado": nombres dentro de snapshots, del XBE, de
# las tablas de los .tx, de los .man, de __cache.res y de los bundles. Un nombre
# que no existe como archivo pero aparece ahi lo resolvio el constructor de
# snapshots (geo, sur, aud, dlg, dsc...): no es un archivo que falte.
baked = set()
for r, ss in strings_of.items():
    for s in ss:
        for t in RX_TOK.findall(s.replace('\\', ' ').replace('/', ' ')):
            baked.add(t.lower().strip('.'))
for r in records:
    for nm in r.get('_names', []):
        baked.add(nm)
for r, t in text_of.items():
    if r.lower().endswith('.man'):
        for x in RX_TOK.findall(t.replace('\\', ' ').replace('/', ' ')):
            baked.add(x.lower().strip('.'))
for c in cache_entries:
    baked.add(c.replace('\\', '/').rsplit('/', 1)[-1].lower())
for k in member_paths:
    baked.add(k.rsplit('/', 1)[-1])
baked_stems = {x.split('.', 1)[0] for x in baked}

def squash(x):
    """nombre sin guiones, subrayados ni espacios, para sugerir erratas"""
    return re.sub(r'[-_ ]', '', x.lower())


squash_index = {}
for x in list(all_basenames) + sorted(baked):
    if '.' in x:
        squash_index.setdefault(squash(x), x)

broken_baked = collections.Counter()
broken_baked_ext = collections.Counter()
broken_real_ext = collections.Counter()
seen_pairs = set()
for r, nm in broken_all:
    if (r, nm) in seen_pairs:
        continue
    seen_pairs.add((r, nm))
    base = nm.replace('\\', '/').rsplit('/', 1)[-1]
    ext = base.rsplit('.', 1)[-1]
    if base in baked or base.split('.', 1)[0] in baked_stems:
        broken_baked[r] += 1
        broken_baked_ext[ext] += 1
        continue
    broken_real_ext[ext] += 1
    rec = loose[r.lower()]
    rec['referencias_rotas'] += 1
    refs_broken[r] += 1
    sim = squash_index.get(squash(base))
    if len(broken_examples[r]) < 5:
        broken_examples[r].append(nm + (' (parecido: %s)' % sim if sim and sim != base else ''))

for r, n in refs_broken.items():
    problem('aviso', 'referencia_rota', r, '%d referencias que no estan ni como archivo ni dentro de ningun '
            'snapshot/XBE/bundle, p. ej. %s' % (n, ', '.join(broken_examples[r])))
if broken_baked:
    problem('info', 'referencia_horneada', '(varios)', '%d referencias en %d archivos de texto no existen como archivo '
            'pero su nombre esta dentro de un snapshot, el XBE, un .man o __cache.res (por extension: %s)'
            % (sum(broken_baked.values()), len(broken_baked),
               ', '.join('%s %d' % kv for kv in broken_baked_ext.most_common())))

cache_missing = [c for c in cache_entries if not resolve(c)]
if cache_missing:
    problem('aviso', 'referencia_rota', '__cache.res', '%d de %d entradas sin archivo, p. ej. %s'
            % (len(cache_missing), len(cache_entries), ', '.join(cache_missing[:5])))

# .man: listas de nombres que el snapshot builder metio en el .tx/.anim/... de su nivel
man_report = []
for r in records:
    rl = r['ruta'].lower()
    if not rl.endswith('.man'):
        continue
    base = r['ruta'].split('.', 2)
    target = (base[0] + '.' + base[1]).lower()
    names = [x.strip().lower() for x in text_of.get(r['ruta'], '').splitlines() if x.strip()]
    tr = loose.get(target)
    if tr is None:
        problem('error', 'referencia_rota', r['ruta'], 'su archivo %s no existe' % target)
        continue
    if target.endswith('.wav'):
        # Informe del constructor de audio: lineas "Resident: <bytes> d:\...\x.wav";
        # '*' = nunca sono. Se comprueba que cada ruta exista suelta o en un bundle.
        paths = [m.group(0) for m in RX_DPATH.finditer(text_of.get(r['ruta'], ''))]
        names = paths
        miss = [x for x in paths if not resolve(x)]
    elif target.endswith('.tx'):
        have = set(tr.get('_names', []))
        miss = [x for x in names if x not in have]
    else:
        blob = open(os.path.join(ROOT, tr['ruta']), 'rb').read().lower()
        miss = [x for x in names if x.encode('latin-1') not in blob]
    man_report.append({'man': r['ruta'], 'destino': tr['ruta'], 'nombres': len(names), 'sin_encontrar': len(miss),
                       'ejemplos': miss[:5]})
    if miss:
        problem('aviso', 'manifiesto', r['ruta'], '%d de %d nombres no estan en %s: %s'
                % (len(miss), len(names), tr['ruta'], ', '.join(miss[:5])))

# niveles: los de LevelList y los que tienen snapshot
snap_raw = set()
for r in records:
    m = re.match(r'snapshot/__(.+?)_ss', r['ruta'], re.I)
    if m:
        snap_raw.add(m.group(1).lower())
# __<nivel><variante>_ss.*: la variante es un entero (0, 1 o uno grande con
# signo, p. ej. l01_4a-2147483612). Se agrupa bajo el nombre mas largo conocido.
known = snap_raw | level_names
snap_variants = collections.defaultdict(list)
for s in sorted(snap_raw):
    base = s
    for k in range(len(s) - 1, 0, -1):
        if s[:k] in known and re.fullmatch(r'-?\d+', s[k:]):
            base = s[:k]
            break
    if base != s:
        snap_variants[base].append(s)
snap_levels = {s for s in snap_raw if not any(s in v for v in snap_variants.values())}
for lv in sorted(snap_levels):
    if lv not in level_names and lv not in tok_src and not lv.startswith(('cut_', 'demo', 'ui', 'tr')):
        problem('info', 'nivel_sin_lista', 'snapshot/__%s_*' % lv, 'nivel con snapshot que no esta en LevelList.txt')
all_levels = level_names | snap_raw

# huerfanos
orphans = []
orphan_notes = {}
raw_blob = None
for r in records:
    rl = r['ruta'].lower()
    if not rl.startswith('data/'):
        continue
    bn = rl.rsplit('/', 1)[-1]
    stem = bn.split('.', 1)[0]
    srcs = (tok_src.get(bn, set()) | tok_src.get(stem, set())) - {r['ruta']}
    if srcs:
        continue
    if ' ' in bn or "'" in bn:
        # Nombres con espacios o apostrofes no salen como un solo token: se buscan
        # tal cual (sin y con extension) en todo el texto y las cadenas.
        if raw_blob is None:
            raw_blob = '\n'.join(list(text_of.values()) + [' '.join(s) for s in strings_of.values()]
                                 + cache_entries).lower()
        if bn in raw_blob or bn.rsplit('.', 1)[0] in raw_blob:
            continue
        sq = bn.replace(' ', '').replace("'", '')
        who = sorted(tok_src.get(sq, set()) | tok_src.get(sq.rsplit('.', 1)[0], set()))
        orphan_notes[r['ruta']] = ('el nombre lleva espacios o apostrofes y no aparece escrito asi en ningun sitio'
                                   + ('; %s (sin espacios) si aparece en %s' % (sq, ', '.join(who[:3])) if who else ''))
    if rl.startswith('data/levels/'):
        st = stem.lower()
        if any(st == lv or st.startswith(lv + '_') for lv in all_levels):
            continue
        parent = rl.split('/')[-2]
        if parent in all_levels or any(parent == lv for lv in all_levels):
            continue
    if norm_game(r['ruta']) in member_paths:
        continue
    orphans.append(r['ruta'])
junk = [r['ruta'] for r in records if r['extension'] in ('scc', 'lnk', 'log', 'h')]
for j in junk:
    problem('info', 'resto_de_desarrollo', j, 'archivo de desarrollo en el disco (no lo carga el juego)')

# duplicados
by_sha = collections.defaultdict(list)
for r in records:
    if r['tamano']:
        by_sha[r['sha256']].append(r['ruta'])
dups = [{'sha256': s, 'tamano': loose[v[0].lower()]['tamano'], 'rutas': v} for s, v in by_sha.items() if len(v) > 1]
dups.sort(key=lambda d: -d['tamano'] * (len(d['rutas']) - 1))
dup_bytes = sum(d['tamano'] * (len(d['rutas']) - 1) for d in dups)

bundle_vs_loose = collections.Counter()
bundle_rows = []
for bnd, lst in bundle_members.items():
    for m in lst:
        q = norm_game(m['ruta'].split('::', 1)[1])
        lr = loose.get(q)
        st = 'ausente' if lr is None else ('identico' if lr['sha256'] == m['sha256'] else 'distinto')
        m['suelto'] = st
        bundle_vs_loose[(bnd, st)] += 1
        if st == 'distinto':
            # Mismo sonido con otro codec (p. ej. ADPCM en el bundle, PCM suelto)
            # y la misma duracion: variante de empaquetado, no corrupcion.
            da = (m.get('extra') or {}).get('duracion_s')
            db = (lr.get('extra') or {}).get('duracion_s')
            same_len = da and db and abs(da - db) <= 0.02 * max(da, db)
            problem('info' if same_len else 'aviso', 'bundle_distinto', m['ruta'],
                    'el archivo suelto %s tiene otro contenido: bundle %s %s s, suelto %s %s s%s'
                    % (q, m.get('compresion'), da, lr.get('compresion'), db,
                       ' (mismo audio con otro codec)' if same_len else ''))
        bundle_rows.append(m)
    names = [m['ruta'] for m in lst]
    by_name = collections.defaultdict(set)
    for m in lst:
        by_name[m['ruta'].lower()].add(m['sha256'])
    rep = [x for x, s in by_name.items() if sum(1 for n in names if n.lower() == x) > 1]
    if rep:
        differ = [x for x in rep if len(by_name[x]) > 1]
        problem('aviso' if differ else 'info', 'bundle_repetido', bnd,
                '%d miembros aparecen dos veces (%d con contenido distinto; el juego usara uno de ellos): %s'
                % (len(rep), len(differ), ', '.join((differ or rep)[:4])))

# texturas compartidas entre niveles
tex_hash_levels = collections.defaultdict(set)
for row in tex_rows:
    if row['sha256_16']:
        tex_hash_levels[row['sha256_16']].add(row['tx'])
tex_unique = len(tex_hash_levels)
tex_bytes_all = sum(row['bytes'] or 0 for row in tex_rows)
seen = set()
tex_bytes_unique = 0
for row in tex_rows:
    if row['sha256_16'] and row['sha256_16'] not in seen:
        seen.add(row['sha256_16'])
        tex_bytes_unique += row['bytes'] or 0
same_name_diff = collections.defaultdict(set)
for row in tex_rows:
    if row['sha256_16']:
        same_name_diff[row['nombre'].lower()].add(row['sha256_16'])
variants = {k: len(v) for k, v in same_name_diff.items() if len(v) > 1}

# ---------------------------------------------------------------- salida

os.makedirs(OUT, exist_ok=True)
sev_count = collections.Counter(p['gravedad'] for p in problems)
kind_count = collections.Counter((p['gravedad'], p['tipo']) for p in problems)
fmt_count = collections.Counter(r['formato'] for r in records)
tex_fmt = collections.Counter(row['formato'] + (' cubo' if row['cubo'] else '') for row in tex_rows)
summary = {
    'carpeta': ROOT, 'iso': iso_name, 'archivos': len(records), 'bytes': sum(r['tamano'] for r in records),
    'formatos': dict(fmt_count.most_common()),
    'integridad': {'en_extraccion': len(expected), 'distintos': sum(1 for p in problems if p['tipo'] == 'corrupto' and 'ISO' in p['detalle']),
                   'faltan': sum(1 for p in problems if p['tipo'] == 'falta_archivo')},
    'bundles': {b: {'miembros': len(l), 'identicos_al_suelto': bundle_vs_loose[(b, 'identico')],
                    'distintos': bundle_vs_loose[(b, 'distinto')], 'sin_suelto': bundle_vs_loose[(b, 'ausente')]}
                for b, l in bundle_members.items()},
    'texturas_snapshot': {'entradas': len(tex_rows), 'unicas_por_contenido': tex_unique,
                          'bytes_total': tex_bytes_all, 'bytes_unicos': tex_bytes_unique,
                          'formatos': dict(tex_fmt.most_common()),
                          'formatos_no_soportados_por_renderer': sum(1 for row in tex_rows if int(row['codigo'], 16) not in RENDER_OK),
                          'nombres_con_varias_versiones': len(variants)},
    'referencias': {'rutas_d_en_texto': refs_total, 'archivos_con_referencias_rotas': len(refs_broken),
                    'referencias_sin_resolver': sum(refs_broken.values()),
                    'sin_resolver_por_extension': dict(broken_real_ext.most_common()),
                    'referencias_horneadas_en_snapshot': sum(broken_baked.values()),
                    'horneadas_por_extension': dict(broken_baked_ext.most_common()),
                    'cache_res_entradas': len(cache_entries), 'cache_res_sin_archivo': len(cache_missing),
                    'missing_listados_presentes_ahora': missing_now_present, 'missing_listados_siguen_faltando': missing_still},
    'duplicados': {'grupos': len(dups), 'bytes_repetidos': dup_bytes},
    'huerfanos_posibles': len(orphans), 'restos_de_desarrollo': len(junk),
    'problemas': dict(sev_count), 'problemas_por_tipo': {'%s/%s' % k: v for k, v in sorted(kind_count.items())},
    'niveles_levellist': sorted(level_names), 'niveles_snapshot': sorted(snap_levels),
    'variantes_snapshot': {k: v for k, v in sorted(snap_variants.items())},
    'limites': ['Los snapshot .mesh/.skl/.anim/.geo/... son imagenes de memoria del motor (punteros sin '
                'reubicar, formato sin documentar): no se sacan vertices, indices, UV, normales ni pesos; '
                'solo cabecera, recuento de objetos por etiqueta, nombres y NaN/Inf heuristico.',
                'TBM: se valida la cabecera; el descompresor propio del juego no esta reimplementado.',
                'Huerfanos: un archivo cuyo nombre no aparece en ningun texto, cadena del XBE, '
                'snapshot, bundle ni __cache.res. El juego puede construir nombres en tiempo de '
                'ejecucion: es una lista de candidatos, no una prueba.'],
}
for r in records:
    r.pop('_names', None)
doc = {'resumen': summary, 'archivos': records, 'miembros_de_bundles': bundle_rows,
       'texturas_snapshot_por_archivo': [{'tx': r['ruta'], **(r.get('extra') or {})} for r in records if r['formato'] == 'snapshot-tx'],
       'manifiestos': man_report, 'duplicados': dups, 'huerfanos_posibles': orphans,
       'notas_huerfanos': orphan_notes,
       'texturas_con_varias_versiones': dict(sorted(variants.items())[:500]),
       'problemas': problems}
with open(os.path.join(OUT, 'INVENTARIO_ASSETS.json'), 'w', encoding='utf-8') as fh:
    json.dump(doc, fh, ensure_ascii=False, indent=1)

cols = ['ruta', 'tamano', 'sha256', 'formato', 'extension', 'ancho', 'alto', 'mips', 'compresion', 'endian',
        'alineacion', 'vertices', 'indices', 'materiales', 'huesos', 'animaciones', 'referencias',
        'referencias_rotas', 'problemas']
pcount = collections.defaultdict(list)
for p in problems:
    pcount[p['ruta']].append('%s:%s' % (p['gravedad'], p['tipo']))
with open(os.path.join(OUT, 'INVENTARIO_ASSETS.csv'), 'w', encoding='utf-8', newline='') as fh:
    w = csv.writer(fh)
    w.writerow(cols)
    for r in records + bundle_rows:
        r = dict(r)
        r['problemas'] = ' | '.join(sorted(set(pcount.get(r['ruta'], []))))
        w.writerow([r.get(c) if r.get(c) is not None else '' for c in cols])
tcols = ['tx', 'indice', 'nombre', 'formato', 'codigo', 'cubo', 'ancho', 'alto', 'mips', 'offset', 'bytes',
         'hueco', 'sha256_16', 'problemas']
with open(os.path.join(OUT, 'INVENTARIO_TEXTURAS_SNAPSHOT.csv'), 'w', encoding='utf-8', newline='') as fh:
    w = csv.writer(fh)
    w.writerow(tcols)
    for row in tex_rows:
        w.writerow([row[c] if row[c] is not None else '' for c in tcols])

print(json.dumps(summary, ensure_ascii=False, indent=1))
