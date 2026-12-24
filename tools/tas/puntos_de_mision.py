"""Start points for the missions of a recorded game (development tool).

A mission started directly needs the profile the player had when it began, not
the one the recording started with. For a game played from "new game" that is
a fresh profile whose highest level is the mission itself.

  python tools/tas/puntos_de_mision.py <recording>

<recording>\\puntos\\seg001 must be a real start point (kept by -Puntos): it is
the template. Points that already exist are left alone.
"""
import hashlib
import hmac
import os
import re
import shutil
import struct
import sys

# Place of each mission in LevelList.txt, minus one: what the profile keeps.
MAS_ALTO = {
    'L01_1': 1, 'L01_4': 4, 'L01_8': 5, 'L02_1': 9, 'L02_3': 10, 'L02_4': 11,
    'L03_2': 14, 'L03_4': 15, 'L03_6': 16, 'L03_7': 17, 'L03_8': 18,
    'L04_3': 19, 'L04_7': 20, 'L05_3': 22, 'L05_4': 23, 'L05_6': 24, 'L05_7': 25,
}
NOMBRE = 0x407          # level name in the launch page
CLAVE = bytes(16)       # the port's signature key is all zeros


def niveles(g):
    """segment -> level, from the logs kept with the recording"""
    d, seg = {}, None
    logs = os.path.join(g, 'logs')
    for f in sorted(os.listdir(logs), key=lambda n: os.path.getmtime(os.path.join(logs, n))):
        if not f.endswith('.log'):
            continue
        with open(os.path.join(logs, f), encoding='utf-8', errors='replace') as h:
            for l in h:
                m = l.startswith('[TAS] ') and re.search(r', segmento (\d+)(,|$)', l)
                if m:
                    seg = int(m[1])
                    continue
                m = seg is not None and seg not in d and re.search(r'levels\\.*\\(\w+)\.tan', l, re.I)
                if m:
                    d[seg] = m[1][0].upper() + m[1][1:].lower()
    return d


def perfil(datos, mas_alto):
    cuerpo, firma = datos[:-20], datos[-20:]
    if hmac.new(CLAVE, cuerpo, hashlib.sha1).digest() != firma:
        sys.exit('La firma del perfil de seg001 no cuadra')
    en = 8 + struct.unpack_from('<I', cuerpo, 4)[0]
    cuerpo = cuerpo[:en] + struct.pack('<I', mas_alto) + cuerpo[en + 4:]
    return cuerpo + hmac.new(CLAVE, cuerpo, hashlib.sha1).digest()


def main():
    g = sys.argv[1]
    base = os.path.join(g, 'puntos', 'seg001')
    pagina = bytes.fromhex(open(os.path.join(base, 'launch.txt')).read().strip())
    datos = open(os.path.join(base, 'partida', 'Cache', 'Savegame'), 'rb').read()
    for seg, nivel in sorted(niveles(g).items()):
        if nivel[:5] not in MAS_ALTO:
            continue
        d = os.path.join(g, 'puntos', 'seg%03d' % seg)
        if os.path.exists(os.path.join(d, 'launch.txt')):
            print('seg%03d %-6s ya estaba' % (seg, nivel))
            continue
        # The disk images are sparse and nobody writes them here: link them.
        shutil.copytree(os.path.join(base, 'partida'), os.path.join(d, 'partida'),
                        copy_function=lambda a, b: os.link(a, b) if a.endswith('.img') else shutil.copy2(a, b))
        with open(os.path.join(d, 'partida', 'Cache', 'Savegame'), 'wb') as h:
            h.write(perfil(datos, MAS_ALTO[nivel[:5]]))
        p = bytearray(pagina)
        p[NOMBRE:NOMBRE + 8] = nivel.encode().ljust(8, b'\0')
        with open(os.path.join(d, 'launch.txt'), 'w', newline='') as h:
            h.write(p.hex().upper())
        print('seg%03d %-6s mas alto %d' % (seg, nivel, MAS_ALTO[nivel[:5]]))


main()
