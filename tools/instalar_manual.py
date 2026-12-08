"""Runs tools/instalar_obiwan.py for INSTALAR-MANUAL.bat (Claude, 2026-12-08, issue #10).

instalar_obiwan.py starts the build scripts with CREATE_NO_WINDOW and hands them its own stdout. When that
stdout is the console of a double-clicked .bat, the compiler's output is lost (the hidden console the child
gets is not the visible one); through a pipe it arrives. So this wrapper reads it through a pipe, shows it
and also keeps it in instalacion.log, which is what to attach to a GitHub issue if something fails.
The periodic "INSTALL_PROGRESS <stage> <elapsed> <left>" lines become a short "still working" line.

    python\\python.exe -X utf8 -B tools\\instalar_manual.py <idioma> <iso>
Exit code: the one of instalar_obiwan.py.
"""
import subprocess
import sys
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
LOG = ROOT / 'instalacion.log'
STAGE_TEXT = {'disasm': 'disassembling', 'generate': 'translating to C', 'compile': 'compiling'}


def kill_build_with_me():
    """Puts this process in a kill-on-close job, so the build steps it starts (hidden: CREATE_NO_WINDOW,
    they get no close event from this console) end with it when the window is closed or the build is
    cancelled, instead of carrying on unseen. Same idea as the job Instalar-Obi-Wan.exe uses."""
    import ctypes
    from ctypes import wintypes
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.CreateJobObjectW.restype = wintypes.HANDLE
    k32.CreateJobObjectW.argtypes = (ctypes.c_void_p, wintypes.LPCWSTR)
    k32.SetInformationJobObject.argtypes = (wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD)
    k32.GetCurrentProcess.restype = wintypes.HANDLE
    k32.AssignProcessToJobObject.argtypes = (wintypes.HANDLE, wintypes.HANDLE)

    class BASIC(ctypes.Structure):
        _fields_ = [('PerProcessUserTimeLimit', ctypes.c_int64), ('PerJobUserTimeLimit', ctypes.c_int64),
                    ('LimitFlags', wintypes.DWORD), ('MinimumWorkingSetSize', ctypes.c_size_t),
                    ('MaximumWorkingSetSize', ctypes.c_size_t), ('ActiveProcessLimit', wintypes.DWORD),
                    ('Affinity', ctypes.c_size_t), ('PriorityClass', wintypes.DWORD),
                    ('SchedulingClass', wintypes.DWORD)]

    class EXTENDED(ctypes.Structure):
        _fields_ = [('BasicLimitInformation', BASIC), ('IoInfo', ctypes.c_uint64 * 6),
                    ('ProcessMemoryLimit', ctypes.c_size_t), ('JobMemoryLimit', ctypes.c_size_t),
                    ('PeakProcessMemoryUsed', ctypes.c_size_t), ('PeakJobMemoryUsed', ctypes.c_size_t)]

    job = k32.CreateJobObjectW(None, None)
    if not job:
        return None
    info = EXTENDED()
    info.BasicLimitInformation.LimitFlags = 0x2000  # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
    # 9 = JobObjectExtendedLimitInformation. If anything fails the build just runs without the job.
    if k32.SetInformationJobObject(job, 9, ctypes.byref(info), ctypes.sizeof(info)) and \
            k32.AssignProcessToJobObject(job, k32.GetCurrentProcess()):
        return job  # never closed by hand: Windows closes it, and ends the build, when this process ends
    return None


def main():
    if len(sys.argv) != 3:
        sys.exit('usage: instalar_manual.py <idioma> <iso>')
    idioma, iso = sys.argv[1:]
    cmd = [sys.executable, '-X', 'utf8', '-B', str(ROOT / 'tools' / 'instalar_obiwan.py'),
           '--idioma', idioma, '--iso', iso]
    kill_build_with_me()
    out = sys.stdout.buffer
    enc = sys.stdout.encoding or 'utf-8'
    try:
        log = open(LOG, 'wb')
    except OSError as e:
        # A read-only or locked instalacion.log must not stop the install: the console still shows it all.
        log = None
        print(f' [AVISO / WARNING] No se puede escribir / Cannot write {LOG} ({e.strerror}):'
              ' solo consola / console only.', flush=True)
    try:
        p = subprocess.Popen(cmd, cwd=ROOT, stdin=subprocess.DEVNULL,
                             stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

        def relay():
            # Keep reading the pipe even if the log or the console fails (disk full, console closed, the log
            # closed after the timeout below): a pipe nobody reads would block the build on its next write.
            to_log, to_console = log is not None, True
            for raw in p.stdout:
                if to_log:
                    try:
                        log.write(raw)
                        log.flush()
                    except (ValueError, OSError):
                        to_log = False
                if not to_console:
                    continue
                line = raw.decode('utf-8', 'replace').rstrip('\r\n')
                if line.startswith('INSTALL_PROGRESS '):
                    parts = line.split()
                    if len(parts) >= 3 and parts[2].isdigit():
                        mins, secs = divmod(int(parts[2]), 60)
                        line = f'   ... {STAGE_TEXT.get(parts[1], parts[1])}: {mins}:{secs:02d}'
                try:
                    out.write((line + '\r\n').encode(enc, 'replace'))
                    out.flush()
                except (ValueError, OSError):
                    to_console = False

        # A helper the build leaves running (mspdbsrv, a compiler server) can inherit the pipe and keep it
        # open after instalar_obiwan.py has exited, so wait for the direct child, not for the pipe's end.
        reader = threading.Thread(target=relay, daemon=True)
        reader.start()
        code = p.wait()
        reader.join(5)
    finally:
        if log is not None:
            log.close()
    if code and log is not None:
        print(f'\n Log: {LOG}')
    elif code:
        # The instalacion.log in the folder (if any) is from an earlier run: the text above is this one.
        print(f'\n [AVISO / WARNING] {LOG.name} NO es de esta instalacion: copia el texto de esta ventana.'
              f'\n                   {LOG.name} is NOT from this install: copy the text of this window instead.')
    return code


if __name__ == '__main__':
    sys.exit(main())
