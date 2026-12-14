"""Play with your own ISO / Jugar con tu ISO.

Builds the Obi-Wan PC port from your own copy of the game:
  1. reads default.xbe from your ISO and checks it is the supported edition;
  2. extracts the game files to private\\game\\usa (nothing is ever written to the ISO);
  3. translates the game's code to C (tools/generate_obiwan.py);
  4. compiles obiwan_recomp.exe, the launcher and the settings tool with MSVC 2022.

Usage: py -3 tools\\instalar_obiwan.py [--iso PATH] [--regenerar] [--comprobar-iso] [--idioma CODE]

Nothing here downloads the game or ships any part of it: everything is made on your PC
from the ISO you give it.
"""
from pathlib import Path, PurePosixPath
from importlib.metadata import version
import argparse, ctypes, hashlib, json, os, shutil, struct, subprocess, sys, time

ROOT = Path(__file__).resolve().parents[1]
TITLE = ROOT / 'work' / 'obiwan-claude-completo'
SDK = ROOT / 'work' / 'xboxrecomp-claude-completo9'
GAME = ROOT / 'private' / 'game' / 'usa'
GEN = TITLE / 'src' / 'recomp' / 'gen'
GEN_RECEIPT = TITLE / 'build' / 'obiwan-generation.json'
SECTOR = 2048
PARTITIONS = (0, 0x18300000, 0x0FD90000, 0x02080000)
NEED_GB = 4.0  # game files 2.1 GB + generated C + build
LANGUAGES = ('es', 'en', 'fr', 'de', 'it')
language_index = LANGUAGES.index('en')
installer_progress = False


def build_jobs():
    if os.environ.get('RECOMP_FIX_INSTALL_JOBS') == '0':
        return 4
    processors = os.cpu_count() or 1
    try:
        processors = min(processors, max(1, int(os.environ.get('NUMBER_OF_PROCESSORS', processors))))
    except ValueError:
        pass

    class MemoryStatus(ctypes.Structure):
        _fields_ = [('size', ctypes.c_uint32), ('load', ctypes.c_uint32)] + [
            (name, ctypes.c_uint64) for name in (
                'total_physical', 'available_physical', 'total_page_file',
                'available_page_file', 'total_virtual', 'available_virtual', 'extended_virtual')]

    memory = MemoryStatus(size=ctypes.sizeof(MemoryStatus))
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(memory)):
        return min(processors, 4)
    gib = 1024 ** 3
    memory_jobs = (min(memory.available_physical, memory.available_page_file) - 2 * gib) // gib
    return max(1, min(processors, memory_jobs))


def tr(es, en, fr, de, it):
    return (es, en, fr, de, it)[language_index]


def say(es, en, fr, de, it, *, progress=False):
    message = tr(es, en, fr, de, it)
    if progress and installer_progress and message != en:
        # setup_obiwan.c recognizes the original English line as a status signal.
        print(en, flush=True)
    print(message, flush=True)


def fail(es, en, fr, de, it):
    prefix = tr('ERROR:', 'ERROR:', 'ERREUR :', 'FEHLER:', 'ERRORE:')
    print(f'{prefix} {tr(es, en, fr, de, it)}', flush=True)
    sys.exit(1)


class Xdvdfs:
    """Read-only reader for an Xbox DVD image (XDVDFS), redump or xiso."""

    def __init__(self, path):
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
            raise ValueError(tr('imagen de Xbox no válida', 'not an Xbox game image',
                                'image Xbox invalide', 'kein Xbox-Spielabbild', 'immagine Xbox non valida'))

    def read(self, off, n):
        if off < 0 or n < 0 or off + n > self.size:
            raise ValueError(tr('lectura fuera de la imagen', 'read outside the image',
                                'lecture hors de l’image', 'Lesezugriff außerhalb des Abbilds',
                                'lettura al di fuori dell’immagine'))
        self.f.seek(off)
        d = self.f.read(n)
        if len(d) != n:
            raise ValueError(tr('lectura incompleta', 'short read', 'lecture incomplète',
                                'unvollständiger Lesevorgang', 'lettura incompleta'))
        return d

    def directory(self, sector, size):
        if size == 0:
            return []
        if size > 64 * 1024 * 1024:
            raise ValueError(tr('directorio demasiado grande', 'directory too large',
                                'dossier trop volumineux', 'Verzeichnis zu groß', 'directory troppo grande'))
        t = self.read(self.base + sector * SECTOR, size)
        out, todo, seen = [], [0], set()
        while todo:
            off = todo.pop()
            if off in seen:
                raise ValueError(directory_loop())
            seen.add(off)
            if off + 14 > len(t):
                raise ValueError(tr('entrada de directorio no válida', 'bad directory entry',
                                    'entrée de dossier invalide', 'ungültiger Verzeichniseintrag',
                                    'voce di directory non valida'))
            left, right, first, length, attr, nl = struct.unpack_from('<HHIIBB', t, off)
            if left == 0xFFFF and right == 0xFFFF:
                continue
            name = t[off + 14:off + 14 + nl].decode('latin-1')
            if not name or '/' in name or '\\' in name or ':' in name or name in ('.', '..'):
                raise ValueError(tr(f'nombre no permitido {name!r}', f'unsafe name {name!r}',
                                    f'nom non autorisé {name!r}', f'unzulässiger Name {name!r}',
                                    f'nome non consentito {name!r}'))
            out.append((name, first, length, bool(attr & 0x10)))
            for c in (left, right):
                if c:
                    todo.append(c * 4)
        return out

    def walk(self):
        stack = [(PurePosixPath(), *self.root)]
        tables = set()  # a real disc never reuses a directory table; a broken one could loop forever
        while stack:
            prefix, sector, size = stack.pop()
            if size:  # empty directories have no table (and may all point at the same sector)
                if sector in tables:
                    raise ValueError(directory_loop())
                tables.add(sector)
            for name, first, length, is_dir in self.directory(sector, size):
                rel = prefix / name
                if is_dir:
                    stack.append((rel, first, length))
                else:
                    yield rel.as_posix(), first, length

    def copy(self, first, length, out, h=None):
        off, left = self.base + first * SECTOR, length
        while left:
            d = self.read(off, min(left, 8 * 1024 * 1024))
            out.write(d)
            if h:
                h.update(d)
            off += len(d)
            left -= len(d)


def directory_loop():
    return tr('bucle de directorios', 'directory loop', 'boucle de dossiers',
              'Schleife in der Verzeichnisstruktur', 'ciclo nelle directory')


def sha256_file(p):
    h = hashlib.sha256()
    with p.open('rb') as f:
        for d in iter(lambda: f.read(8 * 1024 * 1024), b''):
            h.update(d)
    return h.hexdigest()


def generation_key(xbe_hash, capstone_version):
    title_tools = TITLE / 'tools'
    inputs = [TITLE / 'target.json', TITLE / 'toolchain.json']
    inputs += [title_tools / name for name in (
        'generate_obiwan.py', 'generate_observed_entries.py',
        'ghidra_names.py', 'make_obiwan_entry_stub.py')]
    inputs += list((title_tools / 'seeds').glob('*.json'))
    inputs += list((title_tools / 'ghidra').glob('*.json'))
    inputs += [path for path in (SDK / 'tools').rglob('*.py')
               if not path.name.startswith('test_')]
    icalls = SDK / 'tools' / 'recomp' / 'output' / 'icall_sites.json'
    if icalls.is_file():
        inputs.append(icalls)
    key = {
        'schema': 1,
        'xbe_sha256': xbe_hash,
        'python': list(sys.version_info),
        'capstone': capstone_version,
        'inputs': {path.relative_to(ROOT).as_posix(): sha256_file(path)
                   for path in sorted(inputs)},
    }
    if os.environ.get('RECOMP_FIX_DISASM_BOUNDED') == '0':
        key['disasm_bounded'] = False
    return key


def generated_hashes():
    return {path.name: sha256_file(path) for path in sorted(GEN.iterdir())
            if path.suffix in ('.c', '.h') and path.is_file()}


def generation_is_current(key):
    try:
        receipt = json.loads(GEN_RECEIPT.read_text(encoding='utf-8'))
        return (receipt['key'] == key
                and 'recomp_observed_entries.c' in receipt['outputs']
                and receipt['outputs'] == generated_hashes())
    except (OSError, ValueError, TypeError, KeyError):
        return False


def save_generation_receipt(key):
    receipt = {'key': key, 'outputs': generated_hashes()}
    temp = GEN_RECEIPT.with_suffix('.partial')
    temp.write_text(json.dumps(receipt, indent=2) + '\n', encoding='utf-8')
    temp.replace(GEN_RECEIPT)


BUILD_STAMP = 'obiwan-sources.json'
# Top-level folders of the two source trees that the game's CMake build does not use: build outputs, the
# offline tests (they build into tests\*\.build) and documentation. Anywhere below, "build", "__pycache__"
# and folders starting with "." (.git, .build, .vs) are skipped as well.
STAMP_SKIP_DIRS = {'build', '__pycache__', 'tests', 'docs'}


def build_sources_stamp(vs, *outputs):
    """What the CMake/Ninja build of the game depends on, as hashes.

    Unpacking a newer version over an install keeps the archive's file dates, which can be older than the
    objects Ninja already built, so Ninja would link the old objects into the new game. When this stamp
    changes, the build directory starts again from scratch."""
    own_outputs = {os.path.normcase(os.path.abspath(ROOT / o)) for o in outputs}  # relative = under ROOT
    h = hashlib.sha256()
    for top in (TITLE, SDK):
        for folder, dirs, files in os.walk(top):
            rel = Path(folder).relative_to(top)
            # src/recomp/gen is the generated C: its own hashes come from the generation receipt below.
            # The build and runtime folders may be inside a source tree (OBIWAN_BUILD_DIR=work\...\out).
            dirs[:] = sorted(d for d in dirs if not (rel == Path('.') and d in STAMP_SKIP_DIRS)
                             and d not in ('build', '__pycache__') and not d.startswith('.')
                             and (rel / d).as_posix() != 'src/recomp/gen'
                             and os.path.normcase(os.path.abspath(Path(folder) / d)) not in own_outputs)
            for name in sorted(files):
                path = Path(folder) / name
                h.update(path.relative_to(ROOT).as_posix().encode('utf-8') + b'\0')
                h.update(bytes.fromhex(sha256_file(path)))
    try:
        generated = json.loads(GEN_RECEIPT.read_text(encoding='utf-8')).get('outputs')
    except (OSError, ValueError, AttributeError):
        generated = None
    toolset = Path(vs) / 'VC' / 'Auxiliary' / 'Build' / 'Microsoft.VCToolsVersion.default.txt'
    try:
        toolset_version = toolset.read_text(encoding='utf-8', errors='replace').strip()
    except OSError:
        toolset_version = None
    return {
        'schema': 1,
        'sources': h.hexdigest(),
        'build_script': sha256_file(ROOT / 'tools' / 'build_claude_completo9.cmd'),
        'generated': hashlib.sha256(json.dumps(generated, sort_keys=True).encode('utf-8')).hexdigest(),
        'vs': str(vs),
        'msvc': toolset_version,
    }


DEFAULT_BUILD_DIR = 'obiwan-claude-completo9-utf8'


def prepare_build_dir(build_dir, stamp):
    """Removes the game's build directory if it was made from other sources, then records the stamp."""
    build_dir = Path(build_dir)
    stamp_file = build_dir / BUILD_STAMP
    try:
        if json.loads(stamp_file.read_text(encoding='utf-8')) == stamp:
            return
    except (OSError, ValueError):
        pass
    if build_dir.is_dir() and any(build_dir.iterdir()):
        # Only the installer's own folder, build\obiwan-claude-completo9-utf8, is ever deleted. Any other
        # OBIWAN_BUILD_DIR may hold other files (build\setup has the packages), so it stops here instead:
        # building in it could link the old objects.
        # The chained comparison also refuses a build\ that is itself a link to somewhere else.
        is_junction = getattr(os.path, 'isjunction', lambda p: False)  # Python 3.12+
        default = ROOT / 'build' / DEFAULT_BUILD_DIR
        if not (build_dir.resolve() == default.resolve() == ROOT.resolve() / 'build' / DEFAULT_BUILD_DIR
                and not build_dir.is_symlink() and not is_junction(build_dir)):
            fail(f'{build_dir} se compiló con otras fuentes y no se borra sola: bórrala o usa otra carpeta.',
                 f'{build_dir} was built from other sources and is not cleared automatically: delete it or use another folder.',
                 f'{build_dir} a été compilé avec d’autres sources et n’est pas vidé automatiquement : supprimez-le ou utilisez un autre dossier.',
                 f'{build_dir} wurde aus anderen Quellen kompiliert und wird nicht automatisch geleert: Lösche ihn oder verwende einen anderen Ordner.',
                 f'{build_dir} è stato compilato da altri sorgenti e non viene svuotato automaticamente: eliminalo o usa un’altra cartella.')
        say('Las fuentes han cambiado: se compila de nuevo desde cero.',
            'The sources have changed: building again from scratch.',
            'Les sources ont changé : nouvelle compilation complète.',
            'Die Quellen haben sich geändert: Es wird komplett neu kompiliert.',
            'I sorgenti sono cambiati: nuova compilazione completa.')
        reason = '?'
        for attempt in range(5):
            try:
                shutil.rmtree(build_dir)
            except FileNotFoundError:
                pass  # something inside vanished meanwhile: whether the folder is gone is checked below
            except OSError as e:
                reason = e.strerror or str(e)
            if not build_dir.exists():
                break
            if attempt == 4:
                fail(f'No se puede borrar {build_dir} ({reason}). Cierra Obi-Wan y vuelve a intentarlo.',
                     f'Cannot delete {build_dir} ({reason}). Close Obi-Wan and try again.',
                     f'Impossible de supprimer {build_dir} ({reason}). Fermez Obi-Wan et réessayez.',
                     f'{build_dir} kann nicht gelöscht werden ({reason}). Schließe Obi-Wan und versuche es erneut.',
                     f'Impossibile eliminare {build_dir} ({reason}). Chiudi Obi-Wan e riprova.')
            time.sleep(2)
    build_dir.mkdir(parents=True, exist_ok=True)
    # Written before building: objects of an interrupted build already come from these sources.
    temp = stamp_file.with_suffix('.partial')
    temp.write_text(json.dumps(stamp, indent=2) + '\n', encoding='utf-8')
    temp.replace(stamp_file)


def pick_iso():
    try:
        import tkinter, tkinter.filedialog
        root = tkinter.Tk()
        root.withdraw()
        p = tkinter.filedialog.askopenfilename(
            title=tr('Elige tu ISO de Star Wars: Obi-Wan (USA)', 'Pick your Star Wars: Obi-Wan (USA) ISO',
                     'Choisissez votre ISO de Star Wars: Obi-Wan (USA)', 'Wähle deine ISO von Star Wars: Obi-Wan (USA)',
                     'Scegli la tua ISO di Star Wars: Obi-Wan (USA)'),
            filetypes=[(tr('ISO de Xbox', 'Xbox ISO', 'ISO Xbox', 'Xbox-ISO', 'ISO Xbox'), '*.iso'),
                       (tr('Todos los archivos', 'All files', 'Tous les fichiers', 'Alle Dateien', 'Tutti i file'), '*.*')])
        root.destroy()
        if p:
            return Path(p)
    except Exception:
        pass
    p = input(tr('Ruta de tu ISO: ', 'Path to your ISO: ', 'Chemin de votre ISO : ',
                 'Pfad zu deiner ISO: ', 'Percorso della tua ISO: ')).strip().strip('"')
    return Path(p) if p else None


def find_vs():
    vswhere = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / \
        'Microsoft Visual Studio' / 'Installer' / 'vswhere.exe'
    if vswhere.exists():
        r = subprocess.run([str(vswhere), '-version', '[17.0,18.0)', '-products', '*', '-requires',
                            'Microsoft.VisualStudio.Component.VC.Tools.x86.x64',
                            'Microsoft.VisualStudio.Component.VC.CMake.Project',
                            '-property', 'installationPath'], capture_output=True, text=True)
        for line in r.stdout.splitlines():
            if line.strip() and (Path(line.strip()) / 'VC/Auxiliary/Build/vcvars64.bat').exists():
                return line.strip()
    return None


def open_iso(iso, target):
    """Open the ISO and check its default.xbe is the supported edition. Returns (disc, files)."""
    if not iso or not iso.is_file():
        fail('No has elegido ninguna ISO.', 'No ISO given.', 'Aucune ISO sélectionnée.',
             'Keine ISO ausgewählt.', 'Nessuna ISO selezionata.')
    try:
        disc = Xdvdfs(iso)
        files = list(disc.walk())
    except (ValueError, OSError) as e:
        fail(f'{iso.name} no es una imagen de Xbox ({e}).', f'{iso.name} is not an Xbox game image ({e}).',
             f'{iso.name} n’est pas une image Xbox ({e}).', f'{iso.name} ist kein Xbox-Spielabbild ({e}).',
             f'{iso.name} non è un’immagine Xbox ({e}).')
    entry = [f for f in files if f[0].casefold() == target['executable']]
    if not entry:
        fail('Esa ISO no tiene default.xbe.', 'default.xbe is not in that ISO.',
             'Cette ISO ne contient pas default.xbe.', 'In dieser ISO fehlt default.xbe.',
             'Questa ISO non contiene default.xbe.')
    h = hashlib.sha256()

    class Sink:
        def write(self, d):
            pass
    disc.copy(entry[0][1], entry[0][2], Sink(), h)
    expected_hash = target['sha256']
    if h.hexdigest() != expected_hash:
        fail('Esta ISO no es la edición compatible. De momento solo funciona Star Wars: Obi-Wan (USA) '
             f'(SHA-256 de default.xbe: {expected_hash}).',
             'This ISO is not the supported edition. For now only Star Wars: Obi-Wan (USA) works '
             f'(default.xbe SHA-256 {expected_hash}).',
             'Cette ISO est incompatible. Pour l’instant, seule l’édition américaine de Star Wars: Obi-Wan fonctionne '
             f'(SHA-256 de default.xbe : {expected_hash}).',
             'Diese ISO ist inkompatibel. Derzeit funktioniert nur Star Wars: Obi-Wan (USA) '
             f'(SHA-256 von default.xbe: {expected_hash}).',
             'Questa ISO è incompatibile. Per ora funziona solo Star Wars: Obi-Wan (USA) '
             f'(SHA-256 di default.xbe: {expected_hash}).')
    return disc, files


def run_cmd(script, env, what, stage=None, estimate=0, *, progress_label=None):
    if progress_label and installer_progress:
        print(f'{progress_label}: running tools\\{script} ...', flush=True)
    say(f'{what}: ejecutando tools\\{script} ...',
        f'{what}: running tools\\{script} ...',
        f'{what} : exécution de tools\\{script} ...',
        f'{what}: tools\\{script} wird ausgeführt ...',
        f'{what}: esecuzione di tools\\{script} ...')
    # Relative path + cwd: cmd.exe would expand a literal %...% in an absolute path.
    start = time.monotonic()
    # CMake and Ninja must agree with MSVC on the encoding of /showIncludes.
    # The private console keeps the parent's code page unchanged.
    command = f'chcp 65001 >nul && tools\\{script}'
    with subprocess.Popen(['cmd', '/d', '/c', command], cwd=ROOT, env=env,
                          stdout=sys.stdout, stderr=sys.stderr,
                          creationflags=subprocess.CREATE_NO_WINDOW) as process:
        if stage and env.get('RECOMP_FIX_INSTALL_PROGRESS') != '0':
            while True:
                elapsed = int(time.monotonic() - start)
                print(f'INSTALL_PROGRESS {stage} {elapsed} {estimate - elapsed if elapsed < estimate else -1}',
                      flush=True)
                try:
                    process.wait(timeout=10)
                    break
                except subprocess.TimeoutExpired:
                    pass
        else:
            process.wait()
    if process.returncode:
        fail(f'Ha fallado: {what} (tools\\{script}, código {process.returncode}).',
             f'{what} failed (tools\\{script}, code {process.returncode}).',
             f'Échec : {what} (tools\\{script}, code {process.returncode}).',
             f'{what} fehlgeschlagen (tools\\{script}, Code {process.returncode}).',
             f'Errore: {what} (tools\\{script}, codice {process.returncode}).')


class InstallHelpFormatter(argparse.HelpFormatter):
    def add_usage(self, usage, actions, groups, prefix=None):
        prefix = tr('uso: ', 'usage: ', 'utilisation : ', 'Aufruf: ', 'uso: ')
        super().add_usage(usage, actions, groups, prefix)


def parse_args():
    global language_index
    default_language = os.environ.get('OBIWAN_IDIOMA', 'en').lower()
    if default_language not in LANGUAGES:
        default_language = 'en'

    locale_args = argparse.ArgumentParser(add_help=False, allow_abbrev=False)
    locale_args.add_argument('--idioma', choices=LANGUAGES, default=default_language)
    locale, _ = locale_args.parse_known_args()
    language_index = LANGUAGES.index(locale.idioma)
    ap = argparse.ArgumentParser(add_help=False, allow_abbrev=False, formatter_class=InstallHelpFormatter, description=tr(
        'Comprueba tu ISO de Xbox, extrae los archivos del juego, traduce el código a C y compila el port con MSVC 2022.',
        'Check your Xbox ISO, extract the game files, translate the code to C and build the port with MSVC 2022.',
        'Vérifiez votre ISO Xbox, extrayez les fichiers du jeu, traduisez le code en C et compilez avec MSVC 2022.',
        'Prüfe deine Xbox-ISO, extrahiere die Spieldateien, übersetze den Code in C und kompiliere mit MSVC 2022.',
        'Verifica la tua ISO Xbox, estrai i file di gioco, traduci il codice in C e compila con MSVC 2022.'))
    options = ap.add_argument_group(tr('opciones', 'options', 'options', 'Optionen', 'opzioni'))
    options.add_argument('-h', '--help', action='help', help=tr(
        'mostrar esta ayuda y salir', 'show this help message and exit',
        'afficher cette aide et quitter', 'diese Hilfe anzeigen und beenden', 'mostra questa guida ed esci'))
    options.add_argument('--idioma', choices=LANGUAGES, default=default_language, help=tr(
        'idioma de los mensajes (por defecto, OBIWAN_IDIOMA o inglés)',
        'message language (default: OBIWAN_IDIOMA or English)',
        'langue des messages (par défaut : OBIWAN_IDIOMA ou anglais)',
        'Sprache der Meldungen (Standard: OBIWAN_IDIOMA oder Englisch)',
        'lingua dei messaggi (predefinita: OBIWAN_IDIOMA o inglese)'))
    options.add_argument('--iso', type=Path, metavar='PATH', help=tr(
        'tu ISO de Star Wars: Obi-Wan (USA)', 'your Star Wars: Obi-Wan (USA) ISO',
        'votre ISO de Star Wars: Obi-Wan (USA)', 'deine ISO von Star Wars: Obi-Wan (USA)',
        'la tua ISO di Star Wars: Obi-Wan (USA)'))
    options.add_argument('--regenerar', action='store_true', help=tr(
        'volver a traducir el código del juego', 'translate the game code again even if it exists',
        'traduire à nouveau le code du jeu', 'den Spielcode erneut übersetzen',
        'traduci di nuovo il codice del gioco'))
    options.add_argument('--sin-compilar', action='store_true', help=tr(
        'solo extraer y traducir, sin compilar', 'only extract and translate, do not compile',
        'extraire et traduire sans compiler', 'nur extrahieren und übersetzen, ohne zu kompilieren',
        'estrai e traduci senza compilare'))
    options.add_argument('--comprobar-iso', action='store_true', help=tr(
        'solo comprobar si --iso es la edición compatible', 'only check that --iso is the supported edition',
        'vérifier uniquement si --iso correspond à l’édition compatible', 'nur prüfen, ob --iso zur unterstützten Edition gehört',
        'verifica solo che --iso sia l’edizione compatibile'))
    ap.add_argument('--progreso-instalador', action='store_true', help=argparse.SUPPRESS)
    return ap.parse_args()


def extraction_complete(game):
    """True when every file EXTRACCION.json lists is there at its size.

    2026-12-13: the XBE hash and the manifest alone let a reinstall skip
    extraction over a folder with files deleted or cut short (an antivirus,
    a full disk, a hand clean-up); the build then failed far from the cause.
    """
    try:
        listed = json.loads((game / 'EXTRACCION.json').read_text(encoding='utf-8'))['files']
        for item in listed:
            if (game.joinpath(*item['path'].split('/'))).stat().st_size != item['size']:
                return False
        return bool(listed)
    except (OSError, ValueError, KeyError, TypeError):
        return False

def main():
    global installer_progress
    args = parse_args()
    installer_progress = args.progreso_instalador
    target = json.loads((TITLE / 'target.json').read_text())
    if args.comprobar_iso:
        disc, _ = open_iso(args.iso, target)
        disc.f.close()
        say('ISO correcta: Star Wars: Obi-Wan (USA).', 'ISO OK: Star Wars: Obi-Wan (USA).',
            'ISO valide : Star Wars: Obi-Wan (USA).', 'ISO bestätigt: Star Wars: Obi-Wan (USA).',
            'ISO valida: Star Wars: Obi-Wan (USA).')
        return

    # 1. tools
    if os.name != 'nt':
        fail('Solo Windows.', 'Windows only.', 'Windows uniquement.', 'Nur unter Windows.', 'Solo Windows.')
    if str(ROOT).count('%') > 1:
        # Ninja links through "cmd.exe /C" with absolute paths, and cmd.exe replaces a %NAME% pair that
        # names a variable (C:\Juegos\%TEMP%\...) even inside quotes. One "%" on its own is left alone.
        # Instalar-Obi-Wan.exe and INSTALAR-MANUAL.bat make the same check earlier.
        fail(f'La carpeta de instalación tiene más de un signo de porcentaje (%): {ROOT}. Usa otra carpeta.',
             f'The install folder has more than one percent sign (%): {ROOT}. Use another folder.',
             f'Le dossier d’installation contient plus d’un signe pourcentage (%) : {ROOT}. Utilisez un autre dossier.',
             f'Der Installationsordner enthält mehr als ein Prozentzeichen (%): {ROOT}. Verwende einen anderen Ordner.',
             f'La cartella di installazione contiene più di un segno di percentuale (%): {ROOT}. Usa un’altra cartella.')
    if sys.version_info < (3, 10):
        fail('Hace falta Python 3.10 o más nuevo.', 'Python 3.10 or newer is needed.',
             'Python 3.10 ou ultérieur est requis.', 'Python 3.10 oder neuer wird benötigt.',
             'Serve Python 3.10 o successivo.')
    try:
        import capstone  # Verify that its native library can be loaded.
    except ImportError:
        say('Falta el paquete de Python «capstone». Instálalo con:',
            'The Python package "capstone" is missing. Install it with:',
            'Le paquet Python « capstone » est absent. Installez-le avec :',
            'Das Python-Paket „capstone“ fehlt. Installiere es mit:',
            'Manca il pacchetto Python «capstone». Installalo con:')
        print(f'    "{sys.executable}" -m pip install capstone==5.0.9', flush=True)
        sys.exit(1)
    vs = find_vs()
    if not vs:
        fail('No se encuentra Visual Studio 2022 (o sus Build Tools) con «Desarrollo para el escritorio con C++».',
             'Visual Studio 2022 (or its Build Tools) with "Desktop development with C++" was not found.',
             'Visual Studio 2022 (ou ses Build Tools) avec « Développement Desktop en C++ » est introuvable.',
             'Visual Studio 2022 (oder die Build Tools) mit „Desktopentwicklung mit C++“ wurde nicht gefunden.',
             'Visual Studio 2022 (o i Build Tools) con «Sviluppo di applicazioni desktop con C++» non è stato trovato.')
    say(f'Visual Studio: {vs}', f'Visual Studio: {vs}', f'Visual Studio : {vs}',
        f'Visual Studio: {vs}', f'Visual Studio: {vs}')

    # 2. game files
    xbe = GAME / target['executable']
    if xbe.exists() and sha256_file(xbe) == target['sha256'] and extraction_complete(GAME):
        say(f'Los archivos del juego ya están en {GAME}', f'Game files already extracted in {GAME}',
            f'Les fichiers du jeu sont déjà extraits dans {GAME}', f'Die Spieldateien liegen bereits in {GAME}',
            f'I file del gioco sono già estratti in {GAME}')
    else:
        iso = args.iso or pick_iso()
        disc, files = open_iso(iso, target)
        total = sum(f[2] for f in files)
        free = shutil.disk_usage(ROOT).free
        if free < total + (NEED_GB - 2.1) * 1e9:
            fail(f'No hay espacio: hacen falta {NEED_GB:.0f} GB y hay {free / 1e9:.1f} GB libres.',
                 f'Not enough disk space: {NEED_GB:.0f} GB needed, {free / 1e9:.1f} GB free.',
                 f'Espace insuffisant : {NEED_GB:.0f} Go requis, {free / 1e9:.1f} Go libres.',
                 f'Zu wenig Speicherplatz: {NEED_GB:.0f} GB benötigt, {free / 1e9:.1f} GB frei.',
                 f'Spazio insufficiente: servono {NEED_GB:.0f} GB e sono liberi {free / 1e9:.1f} GB.')
        say(f'Extrayendo {len(files)} archivos ({total / 1e9:.1f} GB) en {GAME} ...',
            f'Extracting {len(files)} files ({total / 1e9:.1f} GB) to {GAME} ...',
            f'Extraction de {len(files)} fichiers ({total / 1e9:.1f} Go) dans {GAME} ...',
            f'Entpacke {len(files)} Dateien ({total / 1e9:.1f} GB) nach {GAME} ...',
            f'Estrazione di {len(files)} file ({total / 1e9:.1f} GB) in {GAME} ...', progress=True)
        done = []
        for i, (rel, first, length) in enumerate(files, 1):
            dest = GAME.joinpath(*rel.split('/'))
            dest.parent.mkdir(parents=True, exist_ok=True)
            tmp = dest.with_name(dest.name + '.partial')
            with tmp.open('wb') as out:
                disc.copy(first, length, out)
            tmp.replace(dest)
            done.append({'path': rel, 'size': length})
            if i % 200 == 0:
                print(f'  {i}/{len(files)}', flush=True)
        disc.f.close()
        (GAME / 'EXTRACCION.json').write_text(json.dumps(
            {'iso_name': iso.name, 'files': done,
             'note': 'Extracted from your own copy. Do not share or upload it.'}, indent=1) + '\n')

    # 3. game code -> C
    jobs = build_jobs()
    env = dict(os.environ, XBOXRECOMP_DIR=str(SDK), VS=vs, PYTHONDONTWRITEBYTECODE='1',
               PYTHONUNBUFFERED='1',
               OBIWAN_BUILD_JOBS=str(jobs), OBIWAN_BUILD_PYTHON=sys.executable)
    # A previous build configured with the OEM code page may have saved an
    # unreadable Ninja include prefix and missing header dependencies.
    if not env.get('OBIWAN_BUILD_DIR'):  # unset or empty, like "if not defined" in the .cmd
        env['OBIWAN_BUILD_DIR'] = str(ROOT / 'build' / DEFAULT_BUILD_DIR)
    # The build scripts run from ROOT: a relative override means the same folder for them and for
    # prepare_build_dir() below whatever folder this script was started from. The runtime folder is
    # made absolute too, so CMake (which would read it from the build folder) and the stamp agree.
    env['OBIWAN_BUILD_DIR'] = os.path.abspath(ROOT / env['OBIWAN_BUILD_DIR'])
    # 2026-12-13: Play (lanzador and Obi-Wan.exe) only looks for the game in
    # build\obiwan-claude-completo-9. An OBIWAN_RUNTIME_DIR left over in the
    # environment sent the new exe elsewhere: a fresh install had nothing to
    # launch and an upgrade kept running the old exe. The installer ignores it.
    if env.get('OBIWAN_RUNTIME_DIR'):
        runtime = os.path.abspath(ROOT / env['OBIWAN_RUNTIME_DIR'])
        default_runtime = os.path.abspath(ROOT / 'build' / 'obiwan-claude-completo-9')
        if os.path.normcase(runtime) != os.path.normcase(default_runtime):
            say(f'Se ignora OBIWAN_RUNTIME_DIR={runtime}: el juego se compila en {default_runtime}.',
                f'Ignoring OBIWAN_RUNTIME_DIR={runtime}: the game is built in {default_runtime}.',
                f'OBIWAN_RUNTIME_DIR={runtime} est ignoré : le jeu est compilé dans {default_runtime}.',
                f'OBIWAN_RUNTIME_DIR={runtime} wird ignoriert: Das Spiel wird in {default_runtime} kompiliert.',
                f'OBIWAN_RUNTIME_DIR={runtime} viene ignorato: il gioco viene compilato in {default_runtime}.')
        env.pop('OBIWAN_RUNTIME_DIR')
    installer = Path(os.environ.get('ProgramFiles(x86)', r'C:\Program Files (x86)')) / \
        'Microsoft Visual Studio' / 'Installer'
    if installer.is_dir():  # vcvars64.bat calls vswhere.exe from PATH
        env['PATH'] = str(installer) + os.pathsep + env.get('PATH', '')
    key = generation_key(target['sha256'], version('capstone'))
    if args.regenerar or not generation_is_current(key):
        GEN_RECEIPT.unlink(missing_ok=True)
        if GEN.exists():
            shutil.rmtree(GEN)
        say('Traduciendo el código del juego a C (varios minutos) ...',
            'Translating the game code to C (several minutes) ...',
            'Traduction du code du jeu en C (quelques minutes) ...',
            'Spielcode wird in C übersetzt (dauert einige Minuten) ...',
            'Traduzione del codice del gioco in C (alcuni minuti) ...', progress=True)
        r = subprocess.run([sys.executable, '-B', str(TITLE / 'tools' / 'generate_obiwan.py'),
                            '--game-dir', str(GAME)], cwd=TITLE, env=env)
        if r.returncode:
            logs = r'work\obiwan-claude-completo\build\obiwan-analysis\*.log'
            fail(f'Ha fallado la generación de código (consulta {logs}).',
                 f'Code generation failed (see {logs}).',
                 f'Échec de la génération du code (consultez {logs}).',
                 f'Die Codegenerierung ist fehlgeschlagen (siehe {logs}).',
                 f'Generazione del codice non riuscita (consulta {logs}).')
        save_generation_receipt(key)
    else:
        say('El código del juego ya está traducido (usa --regenerar para repetirlo).',
            'Game code already translated (use --regenerar to redo it).',
            'Le code du jeu est déjà traduit (utilisez --regenerar pour recommencer).',
            'Der Spielcode ist bereits übersetzt (mit --regenerar erneut übersetzen).',
            'Il codice del gioco è già tradotto (usa --regenerar per ripetere l’operazione).')

    if args.sin_compilar:
        say('Parado antes de compilar (--sin-compilar).', 'Stopped before compiling (--sin-compilar).',
            'Arrêt avant la compilation (--sin-compilar).', 'Vor der Kompilierung beendet (--sin-compilar).',
            'Operazione conclusa prima della compilazione (--sin-compilar).')
        return
    # 4. build
    sdl = ROOT / 'upstream' / 'SDL2' / 'CMakeLists.txt'
    sdl_install = ROOT / 'build' / 'sdl2-win'
    sdl_ready = all((sdl_install / path).is_file() for path in (
        'cmake/SDL2Config.cmake', 'cmake/SDL2staticTargets.cmake',
        'cmake/SDL2staticTargets-release.cmake', 'include/SDL2/SDL.h', 'lib/SDL2-static.lib'))
    if sdl.exists() and not sdl_ready:
        run_cmd('build_sdl2.cmd', env, tr('SDL2 (mandos genéricos)', 'SDL2 (generic gamepads)',
                                        'SDL2 (manettes génériques)', 'SDL2 (generische Controller)',
                                        'SDL2 (controller generici)'))
    elif not sdl.exists():
        say('No hay SDL2 en upstream\\SDL2: solo funcionarán los mandos XInput (tipo Xbox).',
            'SDL2 not found in upstream\\SDL2: only XInput (Xbox-style) gamepads will work.',
            'SDL2 est absent de upstream\\SDL2 : seules les manettes XInput (type Xbox) fonctionneront.',
            'SDL2 fehlt in upstream\\SDL2. Es funktionieren nur XInput-Controller (Xbox-Stil).',
            'SDL2 non è presente in upstream\\SDL2. Funzioneranno solo i controller XInput (tipo Xbox).')
    say(f'Compilaciones en paralelo con MSVC: {jobs}', f'MSVC build jobs: {jobs}',
        f'Tâches de compilation MSVC en parallèle : {jobs}', f'Parallele MSVC-Kompiliervorgänge: {jobs}',
        f'Processi di compilazione MSVC in parallelo: {jobs}')
    prepare_build_dir(env['OBIWAN_BUILD_DIR'],
                      build_sources_stamp(vs, env['OBIWAN_BUILD_DIR'], *filter(None, [env.get('OBIWAN_RUNTIME_DIR')])))
    run_cmd('build_claude_completo9.cmd', env, tr('Juego', 'Game', 'Jeu', 'Spiel', 'Gioco'),
            'compile', 900 if jobs <= 4 else 700, progress_label='Game / Juego')
    run_cmd('build_lanzador_obiwan_completo9.cmd', env, tr('Lanzador', 'Launcher', 'Lanceur', 'Launcher', 'Avviatore'),
            progress_label='Launcher / Lanzador')
    run_cmd('build_configurador_obiwan.cmd', env,
            tr('Configurador', 'Settings', 'Outil de configuration', 'Konfigurationsprogramm', 'Strumento di configurazione'),
            progress_label='Settings / Configurador')
    run_cmd('build_obiwan_fusion.cmd', env, tr('Obi-Wan (ajustes y juego en una ventana)',
            'Obi-Wan (settings and game in one window)', 'Obi-Wan (paramètres et jeu dans une seule fenêtre)',
            'Obi-Wan (Einstellungen und Spiel in einem Fenster)', 'Obi-Wan (impostazioni e gioco in una finestra)'))
    say('\nListo. Abre «Obi-Wan.exe» para ver los ajustes y jugar en la misma ventana.',
        '\nDone. Start "Obi-Wan.exe": settings and game in one window.',
        '\nTerminé. Ouvrez « Obi-Wan.exe » pour accéder aux paramètres et au jeu dans la même fenêtre.',
        '\nFertig. Öffne „Obi-Wan.exe“, um Einstellungen und Spiel im selben Fenster zu nutzen.',
        '\nFatto. Apri «Obi-Wan.exe» per accedere alle impostazioni e giocare nella stessa finestra.')


if __name__ == '__main__':
    main()
