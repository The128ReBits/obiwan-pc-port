"""Builds the manual-install zip, the alternative to Instalar-Obi-Wan.exe (Claude, 2026-12-08, issue #10).

Some antivirus machine-learning engines (Defender's Wacatac.B!ml) flag the unsigned installer exe as a
false positive. This zip has the same contents as the exe's payload (build/setup/payload.zip: the port's
source + a trimmed Python 3.12 with capstone + SDL2 source), unpacked, plus a plain-text
INSTALAR-MANUAL.bat that does what the exe does. No exe of ours is inside.

Run tools\\build_setup_obiwan.cmd first (it makes payload.zip), then:
    py -3.12 -I -B tools\\hacer_zip_manual.py
Output: build/setup/Obi-Wan-PC-<version>-instalacion-manual.zip and its SHA-256 line.
"""
from pathlib import Path
import hashlib, re, subprocess, sys, zipfile

ROOT = Path(__file__).resolve().parents[1]
PAYLOAD = ROOT / 'build' / 'setup' / 'payload.zip'
EXTRA = ROOT / 'tools' / 'zip_manual'
# Only these go to the zip's root (never whatever else a test left in tools/zip_manual).
EXTRA_FILES = ('INSTALAR-MANUAL.bat', 'LEEME - INSTALACION MANUAL.txt')
# The developer script (needs a Python of your own) would only confuse players next to INSTALAR-MANUAL.bat.
SKIP = {'Instalar Obi-Wan.cmd'}


def check_payload_current(src):
    """The payload must hold exactly the checkout's tracked files as they are now (not an older build's)."""
    tracked = [t for t in subprocess.run(['git', '-C', str(ROOT), 'ls-files', '-z'], check=True,
                                         capture_output=True).stdout.decode('utf-8').split('\0') if t]
    names = set(src.namelist())
    stale = [t for t in tracked if t in names and src.read(t) != (ROOT / t).read_bytes()]
    missing = [t for t in tracked if t not in names]
    # Everything else in the payload is the bundled Python and SDL2 (hacer_payload_setup.py), never a file
    # that was deleted from the repository after the payload was built.
    tracked_set = set(tracked)
    extra = sorted(n for n in names if not n.endswith('/') and n not in tracked_set
                   and not n.startswith(('python/', 'upstream/SDL2/')))
    if stale or missing or extra:
        sys.exit('payload.zip does not match this checkout (run tools\\build_setup_obiwan.cmd again): '
                 + ', '.join((stale + missing + extra)[:10]))


def main():
    version = re.search(r'#define OBIWAN_VERSION\s+L"([^"]+)"',
                        (ROOT / 'tools' / 'obiwan_version.h').read_text(encoding='utf-8')).group(1)
    if not PAYLOAD.is_file():
        sys.exit(f'missing {PAYLOAD}: run tools\\build_setup_obiwan.cmd first')
    top = f'Obi-Wan-PC-{version}'
    out = ROOT / 'build' / 'setup' / f'{top}-instalacion-manual.zip'
    tmp = out.with_suffix('.tmp')
    extra = [EXTRA / n for n in EXTRA_FILES]
    names = set()
    with zipfile.ZipFile(PAYLOAD) as src, zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        check_payload_current(src)
        for p in extra:
            z.write(p, f'{top}/{p.name}')
            names.add(p.name)
        for info in src.infolist():
            if info.is_dir() or info.filename in SKIP:
                continue
            if info.filename in names:
                sys.exit(f'{info.filename} is both in the payload and in tools/zip_manual')
            z.writestr(zipfile.ZipInfo(f'{top}/{info.filename}', info.date_time), src.read(info),
                       compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    with zipfile.ZipFile(tmp) as z:
        bad = z.testzip()
        if bad:
            sys.exit(f'corrupt entry {bad}')
        listed = z.namelist()
    exes = [n for n in listed if n.lower().endswith('.exe') and not n.startswith(f'{top}/python/')]
    if exes:
        sys.exit('unexpected exe files in the zip: ' + ', '.join(exes))
    tmp.replace(out)
    digest = hashlib.sha256(out.read_bytes()).hexdigest()
    (out.parent / f'{out.name}.sha256.txt').write_text(f'{digest}  {out.name}\n', encoding='ascii')
    print(f'{out}: {len(listed)} files, {out.stat().st_size / 1e6:.1f} MB\nSHA-256 {digest}')


if __name__ == '__main__':
    main()
