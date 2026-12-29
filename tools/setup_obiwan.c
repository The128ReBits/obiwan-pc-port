/* setup_obiwan.c -- "Instalar-Obi-Wan.exe": installer for normal users (Claude, 2026-11-26).
 *
 * The game's translated code can't be shared, so this installer builds it on the player's PC:
 *   1. unpacks the port's source and a small Python 3.12 + capstone (resource 300, payload.zip);
 *   2. checks the player's ISO is Star Wars: Obi-Wan (USA) (tools/instalar_obiwan.py --comprobar-iso);
 *   3. if missing, downloads Microsoft's Visual Studio 2022 Build Tools (C++) from Microsoft, checks
 *      it is signed by Microsoft and installs it (asks for administrator permission once);
 *   4. runs tools/instalar_obiwan.py (extract game files, translate code to C, compile);
 *   5. creates shortcuts and an entry in "Installed apps" (uninstall: /desinstalar).
 * Nothing of the game is inside this exe.
 *
 * Build: tools\build_setup_obiwan.cmd
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <wintrust.h>
#include <softpub.h>
#include <wincrypt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#include "obiwan_version.h"
#define APP_VERSION   OBIWAN_VERSION
#define APP_NAME      L"Star Wars Obi-Wan (PC)"
#define FOLDER_NAME   L"Star Wars Obi-Wan PC"
#define UNINST_KEY    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\ObiWanPCPort"
#define MARKER        L"obiwan_instalacion.txt"
#define UNINST_EXE    L"Desinstalar Obi-Wan.exe"
#define GAME_EXE      L"Obi-Wan.exe"   /* settings + game in one window (tools/build_obiwan_fusion.cmd) */
#define VS_URL        L"https://aka.ms/vs/17/release/vs_BuildTools.exe"
#define VS_LICENSE    L"https://visualstudio.microsoft.com/license-terms/"
#define YOUTUBE_URL   L"https://www.youtube.com/@The128ReBits"
#define RES_PAYLOAD   300
#define NEED_BYTES    (4ull << 30)

#define WM_APP_LOG    (WM_APP + 1)
#define WM_APP_STATUS (WM_APP + 2)
#define WM_APP_DONE   (WM_APP + 3)
#define WM_APP_ASK    (WM_APP + 4)

enum { ID_ISO = 100, ID_ISO_BTN, ID_DIR, ID_DIR_BTN, ID_DESKTOP, ID_STATUS, ID_PROGRESS, ID_LOG, ID_GO, ID_CLOSE,
       ID_MODDB, ID_YOUTUBE, ID_INSTAGRAM, ID_KOFI, ID_PATREON };

static const wchar_t *const k_author_urls[] = {
    L"https://www.moddb.com/members/the128rebits",
    YOUTUBE_URL,
    L"https://www.instagram.com/the128rebits",
    L"https://ko-fi.com/the128rebits",
    L"https://www.patreon.com/The128ReBits",
};

typedef enum { UI_ES, UI_EN, UI_FR, UI_DE, UI_IT } UiLanguage;
static UiLanguage g_lang = UI_EN;
static const wchar_t *const k_language_codes[] = { L"es", L"en", L"fr", L"de", L"it" };

static UiLanguage windows_ui_language(void)
{
    switch (PRIMARYLANGID(GetUserDefaultUILanguage())) {
    case LANG_SPANISH: return UI_ES;
    case LANG_FRENCH: return UI_FR;
    case LANG_GERMAN: return UI_DE;
    case LANG_ITALIAN: return UI_IT;
    default: return UI_EN;
    }
}

static const wchar_t *localized(const wchar_t *es, const wchar_t *en, const wchar_t *fr,
                                const wchar_t *de, const wchar_t *it)
{
    const wchar_t *const texts[] = { es, en, fr, de, it };
    return texts[g_lang];
}

#define T5(es, en, fr, de, it) localized(L##es, L##en, L##fr, L##de, L##it)

static HWND g_wnd, g_iso, g_dir, g_desktop, g_status, g_progress, g_log, g_go, g_close, g_isobtn, g_dirbtn;
static HFONT g_font, g_title_font, g_mono_font;
static int g_dpi = 96;
static wchar_t g_iso_path[1024], g_dir_path[1024];
static BOOL g_want_desktop = TRUE;
static volatile LONG g_busy;
static BOOL g_installed;
static HANDLE g_job, g_logfile = INVALID_HANDLE_VALUE;

static int S(int v) { return MulDiv(v, g_dpi, 96); }

/* ---------------------------------------------------------------- log / UI messages (worker -> UI) */

static void log_file_write(const wchar_t *s)
{
    if (g_logfile == INVALID_HANDLE_VALUE) return;
    char buf[8192];
    int n = WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, (int)sizeof buf - 2, NULL, NULL);
    if (n <= 0) return;
    n--; buf[n++] = '\r'; buf[n++] = '\n';
    DWORD w; WriteFile(g_logfile, buf, (DWORD)n, &w, NULL);
}

static void say(const wchar_t *fmt, ...)
{
    wchar_t buf[4096];
    va_list ap; va_start(ap, fmt);
    _vsnwprintf_s(buf, 4096, _TRUNCATE, fmt, ap);
    va_end(ap);
    log_file_write(buf);
    PostMessageW(g_wnd, WM_APP_LOG, 0, (LPARAM)_wcsdup(buf));
}

static void status(const wchar_t *s)
{
    log_file_write(s);
    PostMessageW(g_wnd, WM_APP_STATUS, 0, (LPARAM)_wcsdup(s));
}

/* Ask the user a yes/no question from the worker thread (runs MessageBox on the UI thread). */
typedef struct { const wchar_t *text; UINT flags; HANDLE ev; int answer; } ask_t;
static int ask(const wchar_t *text, UINT flags)
{
    ask_t a;
    a.text = text; a.flags = flags; a.answer = 0;
    a.ev = CreateEventW(NULL, TRUE, FALSE, NULL);
    PostMessageW(g_wnd, WM_APP_ASK, 0, (LPARAM)&a);
    WaitForSingleObject(a.ev, INFINITE);
    CloseHandle(a.ev);
    return a.answer;
}

/* ---------------------------------------------------------------- helpers */

static BOOL file_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL dir_exists(const wchar_t *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static BOOL dir_empty(const wchar_t *dir)
{
    wchar_t pat[1100];
    _snwprintf_s(pat, 1100, _TRUNCATE, L"%s\\*", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return TRUE;
    BOOL empty = TRUE;
    do {
        if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) { empty = FALSE; break; }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return empty;
}

/* Create dir and its parents. Returns 0 or the Windows error. */
static DWORD make_dirs(const wchar_t *dir)
{
    wchar_t p[1024];
    wcsncpy_s(p, 1024, dir, _TRUNCATE);
    for (wchar_t *s = p + 3; ; s++) {   /* p is "X:\..." */
        wchar_t c = *s;
        if (c != L'\\' && c != 0) continue;
        *s = 0;
        if (!dir_exists(p) && !CreateDirectoryW(p, NULL)) {
            DWORD e = GetLastError();
            if (e != ERROR_ALREADY_EXISTS || !dir_exists(p)) return e;
        }
        *s = c;
        if (!c) return 0;
    }
}

static BOOL is_ascii(const wchar_t *s)
{
    for (; *s; s++) if (*s > 0x7E) return FALSE;
    return TRUE;
}

/* Convert one line of child output: UTF-8 if valid, else the console code page. */
static void emit_line(const char *line, wchar_t *out, int cap)
{
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line, -1, out, cap);
    if (n <= 0) n = MultiByteToWideChar(CP_OEMCP, 0, line, -1, out, cap);
    if (n <= 0) out[0] = 0;
}

/* Returns TRUE for compatibility lines that should update the status only. */
static BOOL status_from_line(const wchar_t *w)
{
    wchar_t step[16], message[256];
    int elapsed, remaining;
    /* Ninja and the timer can share a line when the compiler fills the pipe. */
    const wchar_t *marker = wcsstr(w, L"INSTALL_PROGRESS ");
    if (marker && swscanf_s(marker, L"INSTALL_PROGRESS %15ls %d %d", step, (unsigned)ARRAYSIZE(step), &elapsed, &remaining) == 3) {
        const wchar_t *label = T5("Preparando el juego", "Preparing the game",
                                  "Préparation du jeu",
                                  "Spiel wird vorbereitet",
                                  "Preparazione del gioco");
        if (!wcscmp(step, L"parse")) label = T5("Leyendo el ejecutable de Xbox", "Reading the Xbox executable",
                                                "Lecture de l’exécutable Xbox",
                                                "Xbox-Programmdatei wird gelesen",
                                                "Lettura dell’eseguibile Xbox");
        else if (!wcscmp(step, L"disasm")) label = T5("Desensamblando el código de Xbox", "Disassembling Xbox code",
                                                      "Désassemblage du code Xbox",
                                                      "Xbox-Code wird disassembliert",
                                                      "Disassemblaggio del codice Xbox");
        else if (!wcscmp(step, L"identify")) label = T5("Identificando funciones", "Identifying functions",
                                                        "Identification des fonctions",
                                                        "Funktionen werden erkannt",
                                                        "Identificazione delle funzioni");
        else if (!wcscmp(step, L"abi")) label = T5("Analizando llamadas", "Analyzing calls",
                                                   "Analyse des appels",
                                                   "Funktionsaufrufe werden analysiert",
                                                   "Analisi delle chiamate");
        else if (!wcscmp(step, L"generate")) label = T5("Generando el código C", "Generating C code",
                                                        "Génération du code C",
                                                        "C-Code wird erzeugt",
                                                        "Generazione del codice C");
        else if (!wcscmp(step, L"compile")) label = T5("Compilando el juego", "Compiling the game",
                                                       "Compilation du jeu",
                                                       "Spiel wird kompiliert",
                                                       "Compilazione del gioco");
        if (remaining < 0)
            _snwprintf_s(message, ARRAYSIZE(message), _TRUNCATE,
                         T5("%ls… %d min %02d s transcurridos", "%ls… %d min %02d s elapsed",
                            "%ls… %d min %02d s écoulées",
                            "%ls… %d min %02d s vergangen",
                            "%ls… %d min %02d s trascorsi"),
                         label, elapsed / 60, elapsed % 60);
        else
            _snwprintf_s(message, ARRAYSIZE(message), _TRUNCATE,
                         T5("%ls… quedan unos %d min %02d s en este paso", "%ls… about %d min %02d s left in this step",
                            "%ls… encore environ %d min %02d s pour cette étape",
                            "%ls… noch etwa %d min %02d s für diesen Schritt",
                            "%ls… circa %d min %02d s al termine di questa fase"),
                         label, remaining / 60, remaining % 60);
        status(message);
    } else if (!wcsncmp(w, L"Extracting ", 11)) {
        status(T5("Copiando los archivos del juego desde tu ISO…", "Copying the game files from your ISO…",
                  "Copie des fichiers du jeu depuis votre ISO…",
                  "Spieldateien werden aus deiner ISO kopiert…",
                  "Copia dei file di gioco dalla tua ISO…"));
        return g_lang != UI_EN;
    } else if (!wcsncmp(w, L"Translating ", 12)) {
        status(T5("Traduciendo el código del juego a C (varios minutos)…", "Translating the game code to C (several minutes)…",
                  "Traduction du code du jeu en C (quelques minutes)…",
                  "Spielcode wird in C übersetzt (dauert einige Minuten)…",
                  "Traduzione del codice del gioco in C (alcuni minuti)…"));
        return g_lang != UI_EN;
    } else if (!wcsncmp(w, L"Game / Juego", 12)) {
        status(T5("Compilando el juego (puede tardar bastante)…", "Compiling the game (this can take a while)…",
                  "Compilation du jeu (cela peut prendre du temps)…",
                  "Spiel wird kompiliert (kann eine Weile dauern)…",
                  "Compilazione del gioco (potrebbe richiedere tempo)…"));
        return TRUE;
    } else if (!wcsncmp(w, L"Launcher / Lanzador", 19)) {
        status(T5("Compilando el lanzador…", "Compiling the launcher…",
                  "Compilation du lanceur…",
                  "Launcher wird kompiliert…",
                  "Compilazione dell’avviatore…"));
        return TRUE;
    } else if (!wcsncmp(w, L"Settings / Configurador", 23)) {
        status(T5("Compilando el configurador…", "Compiling the settings tool…",
                  "Compilation de l’outil de configuration…",
                  "Konfigurationsprogramm wird kompiliert…",
                  "Compilazione dello strumento di configurazione…"));
        return TRUE;
    }
    return FALSE;
}

/* Run a hidden child process, show its output in the log, return its exit code (or -1).
 * The child runs in a job: closing the installer stops it and everything it started.
 * Output is read until the main process ends (helpers such as mspdbsrv may keep the pipe open). */
static DWORD run(const wchar_t *cmdline, const wchar_t *cwd, wchar_t *capture, int capcap)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE };
    HANDLE rd, wr;
    if (capture && capcap) capture[0] = 0;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return (DWORD)-1;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    /* (Claude 0.5.1, issue #10) The child is created directly inside the job (PROC_THREAD_ATTRIBUTE_JOB_LIST)
       instead of CREATE_SUSPENDED + AssignProcessToJobObject + ResumeThread: same result, but antivirus
       heuristics read "create suspended, then resume" as process hollowing. */
    STARTUPINFOEXW si = { { sizeof si } };
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = nul; si.StartupInfo.hStdOutput = wr; si.StartupInfo.hStdError = wr;
    SIZE_T attr_size = 0;
    void *attr_mem = NULL;
    DWORD flags = CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT;
    if (g_job) {
        InitializeProcThreadAttributeList(NULL, 1, 0, &attr_size);
        attr_mem = malloc(attr_size);
        if (attr_mem && InitializeProcThreadAttributeList((LPPROC_THREAD_ATTRIBUTE_LIST)attr_mem, 1, 0, &attr_size)) {
            if (UpdateProcThreadAttribute((LPPROC_THREAD_ATTRIBUTE_LIST)attr_mem, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST,
                                          &g_job, sizeof g_job, NULL, NULL)) {
                si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)attr_mem;
                flags |= EXTENDED_STARTUPINFO_PRESENT;
            } else {
                DeleteProcThreadAttributeList((LPPROC_THREAD_ATTRIBUTE_LIST)attr_mem);
            }
        }
    }
    if (!(flags & EXTENDED_STARTUPINFO_PRESENT)) si.StartupInfo.cb = sizeof si.StartupInfo;
    PROCESS_INFORMATION pi;
    wchar_t *cl = _wcsdup(cmdline);
    BOOL ok = CreateProcessW(NULL, cl, NULL, NULL, TRUE, flags, NULL, cwd, &si.StartupInfo, &pi);
    if (!ok && (flags & EXTENDED_STARTUPINFO_PRESENT) && GetLastError() == ERROR_ACCESS_DENIED) {
        /* A parent job that forbids nesting (UI restrictions) rejects the job attribute: run the child
           without our job, as the old AssignProcessToJobObject code did when assignment failed. */
        si.StartupInfo.cb = sizeof si.StartupInfo;
        ok = CreateProcessW(NULL, cl, NULL, NULL, TRUE, flags & ~EXTENDED_STARTUPINFO_PRESENT, NULL, cwd,
                            &si.StartupInfo, &pi);
    }
    free(cl);
    if (si.lpAttributeList) DeleteProcThreadAttributeList(si.lpAttributeList);
    free(attr_mem);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) { CloseHandle(rd); return (DWORD)-1; }
    CloseHandle(pi.hThread);

    static char line[16384];
    static wchar_t wline[16384];
    size_t n = 0;
    for (;;) {
        BOOL done = WaitForSingleObject(pi.hProcess, 50) == WAIT_OBJECT_0;
        for (;;) {
            DWORD avail = 0, got = 0;
            char buf[4096];
            if (!PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL) || !avail) break;
            if (!ReadFile(rd, buf, avail < (DWORD)sizeof buf ? avail : (DWORD)sizeof buf, &got, NULL) || !got) break;
            for (DWORD i = 0; i < got; i++) {
                char c = buf[i];
                if (c == '\r') continue;
                if (c == '\n' || n == sizeof line - 1) {
                    line[n] = 0; n = 0;
                    emit_line(line, wline, 16384);
                    if (!status_from_line(wline)) say(L"%s", wline);
                    if (capture) wcsncat_s(capture, capcap, wline, _TRUNCATE), wcsncat_s(capture, capcap, L"\n", _TRUNCATE);
                    if (c == '\n') continue;
                }
                line[n++] = c;
            }
        }
        if (done) break;
    }
    if (n) {
        line[n] = 0;
        emit_line(line, wline, 16384);
        if (!status_from_line(wline)) say(L"%s", wline);
        if (capture) wcsncat_s(capture, capcap, wline, _TRUNCATE);
    }
    DWORD code = (DWORD)-1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    return code;
}

/* ---------------------------------------------------------------- Visual Studio Build Tools */

static void vswhere_path(wchar_t *out, int cap)
{
    wchar_t pf[MAX_PATH];
    if (!GetEnvironmentVariableW(L"ProgramFiles(x86)", pf, MAX_PATH)) wcscpy_s(pf, MAX_PATH, L"C:\\Program Files (x86)");
    _snwprintf_s(out, cap, _TRUNCATE, L"%s\\Microsoft Visual Studio\\Installer\\vswhere.exe", pf);
}

/* First line of vswhere output for the given arguments, or empty. */
static BOOL vswhere(const wchar_t *args, wchar_t *out, int cap)
{
    wchar_t exe[MAX_PATH], cmd[2048];
    static wchar_t cap_buf[8192];
    out[0] = 0;
    vswhere_path(exe, MAX_PATH);
    if (!file_exists(exe)) return FALSE;
    _snwprintf_s(cmd, 2048, _TRUNCATE, L"\"%s\" -nologo %s", exe, args);
    if (run(cmd, NULL, cap_buf, 8192) != 0) return FALSE;
    wchar_t *nl = wcschr(cap_buf, L'\n');
    if (nl) *nl = 0;
    wcsncpy_s(out, cap, cap_buf, _TRUNCATE);
    return out[0] != 0;
}

#define VS_COMPONENTS L"Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project"

static BOOL find_vs(wchar_t *out, int cap)
{
    return vswhere(L"-version [17.0,18.0) -products * -requires " VS_COMPONENTS L" -property installationPath", out, cap);
}

static BOOL signed_by_microsoft(const wchar_t *path)
{
    WINTRUST_FILE_INFO fi = { sizeof fi };
    fi.pcwszFilePath = path;
    WINTRUST_DATA wd = { sizeof wd };
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fi;
    wd.dwStateAction = WTD_STATEACTION_VERIFY;
    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    BOOL ok = FALSE;
    if (WinVerifyTrust(NULL, &action, &wd) == ERROR_SUCCESS) {
        CRYPT_PROVIDER_DATA *pd = WTHelperProvDataFromStateData(wd.hWVTStateData);
        CRYPT_PROVIDER_SGNR *sg = pd ? WTHelperGetProvSignerFromChain(pd, 0, FALSE, 0) : NULL;
        CRYPT_PROVIDER_CERT *pc = sg ? WTHelperGetProvCertFromChain(sg, 0) : NULL;
        if (pc && pc->pCert) {
            wchar_t name[256];
            CertGetNameStringW(pc->pCert, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, name, 256);
            ok = wcscmp(name, L"Microsoft Corporation") == 0;
        }
    }
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL, &action, &wd);
    return ok;
}

/* Opens the file so that nobody can change, rename or delete it while the handle is held, then checks the
   signature: what was checked is what gets run. INVALID_HANDLE_VALUE if it can't be locked or isn't Microsoft's. */
static HANDLE hold_if_microsoft(const wchar_t *path)
{
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return f;
    if (!signed_by_microsoft(path)) { CloseHandle(f); return INVALID_HANDLE_VALUE; }
    return f;
}

static BOOL install_vs(wchar_t *vs, int cap)
{
    if (ask(T5("Falta el compilador de Microsoft (Visual Studio 2022 Build Tools, la parte de C++).\n\n"
              "El instalador lo descargará de Microsoft (varios GB) y lo instalará. Windows te pedirá permiso "
              "de administrador una vez. Puede tardar bastante.\n\n"
              "Al continuar aceptas la licencia de Microsoft:\n" VS_LICENSE "\n\n¿Continuar?",
              "Microsoft's compiler is missing (Visual Studio 2022 Build Tools, the C++ part).\n\n"
              "The installer will download it from Microsoft (several GB) and install it. Windows will ask for "
              "administrator permission once. It can take a while.\n\n"
              "By continuing you accept Microsoft's license:\n" VS_LICENSE "\n\nContinue?",
               "Le compilateur Microsoft (composant C++ de Visual Studio 2022 Build Tools) est " "introuvable.\n\nL’installateur le téléchargera depuis Microsoft (plusieurs Go), puis l’installera. " "Windows vous demandera une fois l’autorisation d’administrateur. Cela peut prendre du temps.\n\nEn " "continuant, vous acceptez la licence de Microsoft :\n" VS_LICENSE "\n\nContinuer ?",
               "Der Microsoft-Compiler fehlt (C++-Komponente der Visual Studio 2022 Build Tools).\n\nDas " "Installationsprogramm lädt ihn von Microsoft herunter (mehrere GB) und installiert ihn. Windows fragt " "einmal nach Administratorrechten. Das kann eine Weile dauern.\n\nWenn du fortfährst, akzeptierst du die " "Microsoft-Lizenz:\n" VS_LICENSE "\n\nFortfahren?",
               "Manca il compilatore Microsoft (componente C++ di Visual Studio 2022 Build Tools).\n\nIl programma lo " "scaricherà da Microsoft (diversi GB) e lo installerà. Windows ti chiederà una volta i permessi di " "amministratore. Potrebbe volerci del tempo.\n\nProseguendo accetti la licenza Microsoft:\n" VS_LICENSE "\n\nContinuare?"),
            MB_YESNO | MB_ICONQUESTION) != IDYES)
        return FALSE;

    status(T5("Descargando el instalador de Microsoft…", "Downloading Microsoft's installer…",
              "Téléchargement de l’installateur Microsoft…",
              "Microsoft-Installationsprogramm wird heruntergeladen…",
              "Download del programma di installazione Microsoft…"));
    wchar_t tmp[MAX_PATH], boot[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf_s(boot, MAX_PATH, _TRUNCATE, L"%svs_BuildTools_obiwan_%lu_%lu.exe", tmp, GetCurrentProcessId(), GetTickCount());
    DeleteFileW(boot);
    /* (Claude 0.5.1, issue #10) Downloaded with Windows' own curl.exe (Windows 10 1803+) instead of
       URLDownloadToFileW: an unsigned exe that imports a "download to file" API is a classic trojan
       downloader pattern for antivirus machine learning. The signature check below is unchanged. */
    wchar_t sysdir[MAX_PATH], dl[2048];
    GetSystemDirectoryW(sysdir, MAX_PATH);
    /* -q (must be first): ignore the user's .curlrc, which could change what ends up in the file.
       The time limits (the bootstrapper is a few MB) let a stalled connection reach the manual fallback. */
    _snwprintf_s(dl, 2048, _TRUNCATE, L"\"%s\\curl.exe\" -q -sS -f -L --retry 2 --connect-timeout 30 "
                 L"--speed-limit 1024 --speed-time 60 --max-time 900 -o \"%s\" \"%s\"", sysdir, boot, VS_URL);
    DWORD hr = run(dl, tmp, NULL, 0);
    if (hr != 0 || !file_exists(boot)) {
        DeleteFileW(boot);   /* a download cut halfway leaves a partial exe behind */
        say(T5("No se ha podido descargar %s (error 0x%08X). ¿Hay Internet?", "Could not download %s (error 0x%08X). Is there Internet?",
               "Impossible de télécharger %s (erreur 0x%08X). La connexion Internet fonctionne-t-elle ?",
               "%s konnte nicht heruntergeladen werden (Fehler 0x%08X). Besteht eine Internetverbindung?",
               "Impossibile scaricare %s (errore 0x%08X). La connessione Internet è attiva?"),
            VS_URL, (unsigned)hr);
        /* curl ignores Windows' proxy settings; the browser doesn't, so offer the manual route there.
           The browser gets the same version-pinned 2022 link: the generic Build Tools page offers a newer
           Visual Studio, which find_vs() does not accept. */
        say(T5("Instálalo a mano con la descarga que se abre en el navegador (Build Tools para Visual Studio 2022): ábrela, marca \"Desarrollo para el escritorio con C++\" y, cuando acabe, vuelve a abrir este instalador.",
               "Install it by hand with the download that opens in your browser (Build Tools for Visual Studio 2022): run it, tick \"Desktop development with C++\" and, when it finishes, run this installer again.",
               "Installez-le manuellement avec le téléchargement qui s'ouvre dans le navigateur (Build Tools pour Visual Studio 2022) : lancez-le, cochez « Développement Desktop en C++ » puis, une fois terminé, relancez cet installateur.",
               "Installieren Sie es manuell mit dem Download, der sich im Browser öffnet (Build Tools für Visual Studio 2022): starten, „Desktopentwicklung mit C++“ auswählen und danach dieses Installationsprogramm erneut starten.",
               "Installalo a mano con il download che si apre nel browser (Build Tools per Visual Studio 2022): avvialo, seleziona \"Sviluppo di applicazioni desktop con C++\" e, al termine, riapri questo programma di installazione."));
        ShellExecuteW(NULL, L"open", VS_URL, NULL, NULL, SW_SHOWNORMAL);
        return FALSE;
    }
    HANDLE held = hold_if_microsoft(boot);   /* kept open until Microsoft's installer has finished */
    if (held == INVALID_HANDLE_VALUE) {
        say(T5("El archivo descargado no tiene la firma de Microsoft; no lo ejecuto.",
              "The downloaded file is not signed by Microsoft; not running it.",
               "Le fichier téléchargé ne porte pas la signature de Microsoft. Il ne sera pas exécuté.",
               "Die heruntergeladene Datei trägt keine Microsoft-Signatur. Sie wird nicht ausgeführt.",
               "Il file scaricato è privo della firma Microsoft. Non verrà eseguito."));
        DeleteFileW(boot);
        return FALSE;
    }
    say(T5("Instalador de Microsoft descargado y con firma de Microsoft.", "Microsoft's installer downloaded and signed by Microsoft.",
           "Installateur Microsoft téléchargé, signature de Microsoft vérifiée.",
           "Microsoft-Installationsprogramm heruntergeladen und Microsoft-Signatur geprüft.",
           "Programma di installazione Microsoft scaricato, firma Microsoft verificata."));

    /* An existing Build Tools 2022 without the C++ parts is modified; otherwise install. */
    wchar_t existing[1024], params[2048];
    vswhere(L"-version [17.0,18.0) -products Microsoft.VisualStudio.Product.BuildTools -property installationPath", existing, 1024);
    if (existing[0])
        _snwprintf_s(params, 2048, _TRUNCATE, L"modify --installPath \"%s\" --add Microsoft.VisualStudio.Workload.VCTools "
                     L"--add Microsoft.VisualStudio.Component.VC.CMake.Project --includeRecommended --passive --wait --norestart", existing);
    else
        wcscpy_s(params, 2048, L"--add Microsoft.VisualStudio.Workload.VCTools --add Microsoft.VisualStudio.Component.VC.CMake.Project "
                               L"--includeRecommended --passive --wait --norestart");

    status(T5("Instalando el compilador de Microsoft (sale su propia ventana; puede tardar bastante)…",
             "Installing Microsoft's compiler (it shows its own window; this can take a while)…",
              "Installation du compilateur Microsoft (dans une autre fenêtre, cela peut prendre du temps)…",
              "Microsoft-Compiler wird in einem eigenen Fenster installiert (kann eine Weile dauern)…",
              "Installazione del compilatore Microsoft (in una finestra separata, potrebbe volerci del tempo)…"));
    SHELLEXECUTEINFOW se = { sizeof se };
    se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    se.lpVerb = L"runas";
    se.lpFile = boot;
    se.lpParameters = params;
    se.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&se) || !se.hProcess) {
        say(T5("No se ha podido iniciar el instalador de Microsoft (¿has dicho que no al permiso de administrador?).",
              "Could not start Microsoft's installer (did you decline the administrator prompt?).",
               "Impossible de lancer l’installateur Microsoft. Avez-vous refusé la demande d’autorisation " "d’administrateur ?",
               "Das Microsoft-Installationsprogramm konnte nicht gestartet werden. Hast du die Abfrage nach " "Administratorrechten abgelehnt?",
               "Impossibile avviare il programma di installazione Microsoft. Hai negato i permessi di amministratore?"));
        CloseHandle(held);
        DeleteFileW(boot);
        return FALSE;
    }
    if (g_job) AssignProcessToJobObject(g_job, se.hProcess);
    WaitForSingleObject(se.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(se.hProcess, &code);
    CloseHandle(se.hProcess);
    CloseHandle(held);
    DeleteFileW(boot);
    say(T5("El instalador de Microsoft ha terminado (código %lu).", "Microsoft's installer finished (code %lu).",
           "L’installateur Microsoft a terminé (code %lu).",
           "Das Microsoft-Installationsprogramm wurde beendet (Code %lu).",
           "Il programma di installazione Microsoft ha terminato (codice %lu)."), code);
    if (code == 3010)
        say(T5("Microsoft recomienda reiniciar el PC más tarde; sigo.", "Microsoft recommends restarting the PC later; continuing.",
               "Microsoft recommande de redémarrer le PC plus tard. L’installation continue.",
               "Microsoft empfiehlt, den PC später neu zu starten. Die Installation läuft weiter.",
               "Microsoft consiglia di riavviare il PC più tardi. L’installazione prosegue."));
    if (!find_vs(vs, cap)) {
        say(T5("Aun así no se encuentra el compilador de C++ de Visual Studio 2022.", "Visual Studio 2022's C++ compiler still not found.",
               "Le compilateur C++ de Visual Studio 2022 reste introuvable.",
               "Der C++-Compiler von Visual Studio 2022 wurde weiterhin nicht gefunden.",
               "Il compilatore C++ di Visual Studio 2022 risulta ancora mancante."));
        return FALSE;
    }
    return TRUE;
}

/* ---------------------------------------------------------------- payload, shortcuts, uninstall entry */

/* Borra del todo una carpeta temporal que creó esta misma instalación. */
static void remove_own_tree(const wchar_t *dir)
{
    wchar_t dbl[1026]; SHFILEOPSTRUCTW op;
    memset(dbl, 0, sizeof dbl);
    wcsncpy_s(dbl, 1024, dir, _TRUNCATE);
    memset(&op, 0, sizeof op);
    op.wFunc = FO_DELETE; op.pFrom = dbl;
    op.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&op);
}

static BOOL unpack_payload_to(const wchar_t *dir, const wchar_t *dest);
static BOOL unpack_payload(const wchar_t *dir) { return unpack_payload_to(dir, dir); }

/* dir: where the temporary zip goes; dest: where it is unpacked. */
static BOOL unpack_payload_to(const wchar_t *dir, const wchar_t *dest)
{
    HRSRC r = FindResourceW(NULL, MAKEINTRESOURCEW(RES_PAYLOAD), RT_RCDATA);
    HGLOBAL g = r ? LoadResource(NULL, r) : NULL;
    const void *p = g ? LockResource(g) : NULL;
    DWORD sz = r ? SizeofResource(NULL, r) : 0;
    if (!p || !sz) {
        say(T5("Faltan los archivos incluidos en el instalador.", "The bundled installer files are missing.",
               "Les fichiers intégrés à l’installateur sont absents.", "Die mitgelieferten Installationsdateien fehlen.",
               "Mancano i file inclusi nel programma di installazione."));
        return FALSE;
    }
    wchar_t zip[1024], sys[MAX_PATH], cmd[4096];
    _snwprintf_s(zip, 1024, _TRUNCATE, L"%s\\_instalador-%lu.zip", dir, GetCurrentProcessId());
    HANDLE f = CreateFileW(zip, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) { say(T5("No se puede escribir en %s", "Cannot write to %s",
                                            "Impossible d’écrire dans %s",
                                            "Schreiben nach %s nicht möglich",
                                            "Impossibile scrivere in %s"), dir); return FALSE; }
    DWORD w = 0;
    BOOL ok = WriteFile(f, p, sz, &w, NULL) && w == sz;
    CloseHandle(f);
    if (!ok) { DeleteFileW(zip); say(T5("No se puede escribir en %s", "Cannot write to %s",
                                        "Impossible d’écrire dans %s",
                                        "Schreiben nach %s nicht möglich",
                                        "Impossibile scrivere in %s"), dir); return FALSE; }
    GetSystemDirectoryW(sys, MAX_PATH);
    _snwprintf_s(cmd, 4096, _TRUNCATE, L"\"%s\\tar.exe\" -xf \"%s\" -C \"%s\"", sys, zip, dest);
    DWORD code = run(cmd, dir, NULL, 0);
    DeleteFileW(zip);
    if (code != 0) { say(T5("Falló la descompresión (tar.exe, código %ld).", "Unpacking failed (tar.exe, code %ld).",
                            "Échec de l’extraction (tar.exe, code %ld).",
                            "Entpacken fehlgeschlagen (tar.exe, Code %ld).",
                            "Estrazione non riuscita (tar.exe, codice %ld)."), (long)code); return FALSE; }
    return TRUE;
}

static BOOL make_link(const wchar_t *lnk, const wchar_t *target, const wchar_t *workdir, const wchar_t *args)
{
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    BOOL ok = FALSE;
    if (SUCCEEDED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&sl))) {
        IShellLinkW_SetPath(sl, target);
        IShellLinkW_SetWorkingDirectory(sl, workdir);
        if (args) IShellLinkW_SetArguments(sl, args);
        if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
            ok = SUCCEEDED(IPersistFile_Save(pf, lnk, TRUE));
            IPersistFile_Release(pf);
        }
        IShellLinkW_Release(sl);
    }
    return ok;
}

static void known_folder(REFKNOWNFOLDERID id, wchar_t *out, int cap)
{
    PWSTR p = NULL;
    out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, NULL, &p))) wcsncpy_s(out, cap, p, _TRUNCATE);
    CoTaskMemFree(p);
}

static void remove_own_link(const wchar_t *link, const wchar_t *dir)
{
    IShellLinkW *sl = NULL;
    IPersistFile *pf = NULL;
    if (FAILED(CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER,
                                &IID_IShellLinkW, (void **)&sl))) return;
    if (SUCCEEDED(IShellLinkW_QueryInterface(sl, &IID_IPersistFile, (void **)&pf))) {
        wchar_t target[1024];
        size_t n = wcslen(dir);
        if (SUCCEEDED(IPersistFile_Load(pf, link, STGM_READ)) &&
            SUCCEEDED(IShellLinkW_GetPath(sl, target, 1024, NULL, SLGP_RAWPATH)) &&
            !_wcsnicmp(dir, target, n) && target[n] == L'\\' &&
            !wcschr(target + n + 1, L'\\'))
            DeleteFileW(link);
        IPersistFile_Release(pf);
    }
    IShellLinkW_Release(sl);
}

static void make_shortcuts(const wchar_t *dir, BOOL desktop)
{
    wchar_t base[MAX_PATH], menu[1024], lnk[1024], exe[1024];
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    known_folder(&FOLDERID_Programs, base, MAX_PATH);
    if (!base[0]) {
        say(T5("Windows no encuentra la carpeta del menú Inicio.", "Windows could not locate the Start menu folder.",
               "Windows ne trouve pas le dossier du menu Démarrer.",
               "Windows konnte den Startmenüordner nicht finden.",
               "Windows non ha trovato la cartella del menu Start."));
        CoUninitialize();
        return;
    }
    _snwprintf_s(menu, 1024, _TRUNCATE, L"%s\\%s", base, APP_NAME);
    CreateDirectoryW(menu, NULL);
    /* One entry: Obi-Wan.exe opens the settings and the game in the same window.
       The separate shortcuts of earlier versions are removed when updating. */
    _snwprintf_s(exe, 1024, _TRUNCATE, L"%s\\" GAME_EXE, dir);
    _snwprintf_s(lnk, 1024, _TRUNCATE, L"%s\\Obi-Wan.lnk", menu);
    if (!make_link(lnk, exe, dir, NULL))
        say(T5("No se pudo crear el acceso del menú Inicio.", "Could not create the Start menu shortcut.",
               "Impossible de créer le raccourci du menu Démarrer.",
               "Die Startmenü-Verknüpfung konnte nicht erstellt werden.",
               "Impossibile creare il collegamento nel menu Start."));
    {
        const wchar_t *old[] = { L"Jugar Obi-Wan", L"Play Obi-Wan", L"Configurar Obi-Wan", L"Obi-Wan settings" };
        for (int i = 0; i < 4; i++) {
            _snwprintf_s(lnk, 1024, _TRUNCATE, L"%s\\%s.lnk", menu, old[i]);
            remove_own_link(lnk, dir);
        }
    }
    const wchar_t *old_uninstall[] = { L"Desinstalar Obi-Wan", L"Uninstall Obi-Wan" };
    for (int i = 0; i < ARRAYSIZE(old_uninstall); ++i) {
        _snwprintf_s(lnk, 1024, _TRUNCATE, L"%s\\%s.lnk", menu, old_uninstall[i]);
        remove_own_link(lnk, dir);
    }
    if (desktop) {
        known_folder(&FOLDERID_Desktop, base, MAX_PATH);
        _snwprintf_s(exe, 1024, _TRUNCATE, L"%s\\" GAME_EXE, dir);
        _snwprintf_s(lnk, 1024, _TRUNCATE, L"%s\\%s.lnk", base, APP_NAME);
        if (!base[0] || !make_link(lnk, exe, dir, NULL))
            say(T5("No se ha podido crear el acceso directo del escritorio (¿«Acceso controlado a carpetas» activado?). "
                  "Tienes el juego en el menú Inicio.",
                  "Could not create the desktop shortcut (is \"Controlled folder access\" on?). "
                  "The game is in the Start menu.",
                   "Impossible de créer le raccourci sur le Bureau. L’option « Accès contrôlé aux dossiers » est-elle activée " "? Le jeu est accessible depuis le menu Démarrer.",
                   "Die Desktop-Verknüpfung konnte nicht erstellt werden. Ist „Überwachter Ordnerzugriff“ aktiviert? Das " "Spiel ist im Startmenü verfügbar.",
                   "Impossibile creare il collegamento sul desktop. È attivo «Accesso controllato alle cartelle»? Trovi il " "gioco nel menu Start."));
    }
    CoUninitialize();
}

static void reg_str(HKEY k, const wchar_t *name, const wchar_t *v)
{
    RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
}

static void register_uninstall(const wchar_t *dir)
{
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, UNINST_KEY, 0, NULL, 0, KEY_WRITE, NULL, &k, NULL)) return;
    wchar_t v[2048];
    reg_str(k, L"DisplayName", APP_NAME);
    reg_str(k, L"DisplayVersion", APP_VERSION);
    reg_str(k, L"Publisher", L"The128ReBits");
    reg_str(k, L"URLInfoAbout", YOUTUBE_URL);
    reg_str(k, L"HelpLink", L"https://github.com/The128ReBits/obiwan-pc-port/issues");
    reg_str(k, L"InstallLocation", dir);
    _snwprintf_s(v, 2048, _TRUNCATE, L"\"%s\\" UNINST_EXE L"\" /desinstalar", dir);
    reg_str(k, L"UninstallString", v);
    _snwprintf_s(v, 2048, _TRUNCATE, L"%s\\" UNINST_EXE, dir);
    reg_str(k, L"DisplayIcon", v);
    DWORD one = 1, kb = 3700u * 1024u;
    RegSetValueExW(k, L"NoModify", 0, REG_DWORD, (const BYTE *)&one, sizeof one);
    RegSetValueExW(k, L"NoRepair", 0, REG_DWORD, (const BYTE *)&one, sizeof one);
    RegSetValueExW(k, L"EstimatedSize", 0, REG_DWORD, (const BYTE *)&kb, sizeof kb);
    RegCloseKey(k);
}

/* Written as soon as the folder is created (empty version: install not finished, so a retry or the
   uninstaller still recognise the folder) and again with APP_VERSION when the install has finished. */
static void write_marker(const wchar_t *dir, const wchar_t *version)
{
    wchar_t p[1024];
    _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\" MARKER, dir);
    HANDLE f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    char buf[512];
    int n = _snprintf_s(buf, sizeof buf, _TRUNCATE,
                        "Star Wars Obi-Wan PC port, installed by Instalar-Obi-Wan.exe\r\nversion=%ls\r\n"
                        "Uninstall keeps saved games, profiles and extracted files.\r\n", version);
    DWORD w; WriteFile(f, buf, (DWORD)n, &w, NULL);
    CloseHandle(f);
}

/* ---------------------------------------------------------------- the install itself (worker thread) */

static BOOL do_install(void)
{
    const wchar_t *dir = g_dir_path;
    wchar_t py[1024], cmd[4096], vs[1024];

    status(T5("Preparando la carpeta…", "Preparing the folder…",
              "Préparation du dossier…",
              "Ordner wird vorbereitet…",
              "Preparazione della cartella…"));
    DWORD r = make_dirs(dir);
    if (r) {
        say(T5("Windows no deja crear la carpeta %s (error %lu). Si tienes activado «Acceso controlado a carpetas», "
              "Documentos, Escritorio, Imágenes… están protegidas: elige otra carpeta (la que sale por defecto vale).",
              "Windows does not allow creating the folder %s (error %lu). If \"Controlled folder access\" is on, "
              "Documents, Desktop, Pictures… are protected: pick another folder (the default one works).",
               "Windows ne permet pas de créer le dossier %s (erreur %lu). Si « Accès contrôlé aux dossiers » est activé, " "Documents, Bureau et Images sont protégés. Choisissez un autre dossier, par exemple celui proposé par " "défaut.",
               "Windows kann den Ordner %s nicht erstellen (Fehler %lu). Bei aktiviertem „Überwachtem Ordnerzugriff“ sind " "Dokumente, Desktop und Bilder geschützt. Wähle einen anderen Ordner, zum Beispiel den vorgeschlagenen.",
               "Windows non consente di creare la cartella %s (errore %lu). Se «Accesso controllato alle cartelle» è " "attivo, Documenti, Desktop e Immagini sono protetti. Scegli un’altra cartella, ad esempio quella " "predefinita."), dir, r);
        return FALSE;
    }
    wchar_t mk[1024];
    _snwprintf_s(mk, 1024, _TRUNCATE, L"%s\\" MARKER, dir);
    if (!file_exists(mk)) write_marker(dir, L"");
    wchar_t logp[1024];
    _snwprintf_s(logp, 1024, _TRUNCATE, L"%s\\instalacion.log", dir);
    g_logfile = CreateFileW(logp, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    say(L"Instalar-Obi-Wan " APP_VERSION L" -> %s", dir);
    say(T5("Registro de la instalación: %s (si algo falla, adjúntalo en la issue).",
          "Install log: %s (if something fails, attach it to the issue).",
           "Journal d’installation : %s (en cas de problème, joignez-le au ticket).",
           "Installationsprotokoll: %s (hänge es bei Problemen an den Fehlerbericht an).",
           "Registro di installazione: %s (in caso di problemi, allegalo alla segnalazione)."), logp);

    ULARGE_INTEGER freeb;
    if (GetDiskFreeSpaceExW(dir, &freeb, NULL, NULL) && freeb.QuadPart < NEED_BYTES) {
        say(T5("No hay espacio: hacen falta unos 4 GB libres en esa unidad y hay %.1f GB.",
              "Not enough space: about 4 GB free are needed on that drive and there are %.1f GB.",
               "Espace insuffisant : il faut environ 4 Go libres sur ce lecteur et il reste %.1f Go.",
               "Zu wenig Speicherplatz: Auf diesem Laufwerk werden etwa 4 GB benötigt. Frei sind %.1f GB.",
               "Spazio insufficiente: servono circa 4 GB liberi sull’unità e ne sono disponibili %.1f GB."),
            freeb.QuadPart / 1073741824.0);
        return FALSE;
    }

    /* 2026-12-13: la ISO se comprueba ANTES de tocar la carpeta: los archivos
     * del instalador se descomprimen primero en una carpeta de prueba
     * (_comprobando-PID) y la ISO se mira con ese Python. Antes se
     * descomprimía encima de la instalación y, si la ISO no valía, una
     * actualización quedaba a medias (archivos nuevos con el juego viejo). */
    wchar_t stage[1024];
    _snwprintf_s(stage, 1024, _TRUNCATE, L"%s\\_comprobando-%lu", dir, GetCurrentProcessId());
    status(T5("Comprobando tu ISO…", "Checking your ISO…",
              "Vérification de votre ISO…",
              "Deine ISO wird geprüft…",
              "Verifica della tua ISO…"));
    if (make_dirs(stage) || !unpack_payload_to(dir, stage)) { remove_own_tree(stage); return FALSE; }
    _snwprintf_s(py, 1024, _TRUNCATE, L"%s\\python\\python.exe", stage);
    if (!file_exists(py)) {
        remove_own_tree(stage);
        say(T5("Falta %s después de descomprimir.", "%s is missing after unpacking.",
               "%s est absent après l’extraction.", "%s fehlt nach dem Entpacken.",
               "%s manca dopo l’estrazione."), L"python\\python.exe");
        return FALSE;
    }
    _snwprintf_s(cmd, 4096, _TRUNCATE, L"\"%s\" -X utf8 -B tools\\instalar_obiwan.py --idioma %s --comprobar-iso --iso \"%s\"",
                 py, k_language_codes[g_lang], g_iso_path);
    DWORD iso_rc = run(cmd, stage, NULL, 0);
    remove_own_tree(stage);
    if (iso_rc == 0) {
        status(T5("Copiando los archivos del instalador…", "Copying the installer files…",
                  "Copie des fichiers d’installation…",
                  "Installationsdateien werden kopiert…",
                  "Copia dei file di installazione…"));
        if (!unpack_payload(dir)) return FALSE;
        _snwprintf_s(py, 1024, _TRUNCATE, L"%s\\python\\python.exe", dir);
        if (!file_exists(py)) {
            say(T5("Falta %s después de descomprimir.", "%s is missing after unpacking.",
                   "%s est absent après l’extraction.", "%s fehlt nach dem Entpacken.",
                   "%s manca dopo l’estrazione."), L"python\\python.exe");
            return FALSE;
        }
    }
    if (iso_rc != 0) {
        say(T5("Esa ISO no sirve. De momento solo funciona Star Wars: Obi-Wan (USA).",
              "That ISO can't be used. For now only Star Wars: Obi-Wan (USA) works.",
               "Cette ISO est incompatible. Pour l’instant, seule l’édition américaine de Star Wars: Obi-Wan fonctionne.",
               "Diese ISO ist inkompatibel. Derzeit funktioniert nur Star Wars: Obi-Wan (USA).",
               "Questa ISO è incompatibile. Per ora funziona solo Star Wars: Obi-Wan (USA)."));
        return FALSE;
    }

    status(T5("Buscando el compilador de Microsoft…", "Looking for Microsoft's compiler…",
              "Recherche du compilateur Microsoft…",
              "Microsoft-Compiler wird gesucht…",
              "Ricerca del compilatore Microsoft…"));
    if (find_vs(vs, 1024))
        say(L"Visual Studio: %s", vs);
    else if (!install_vs(vs, 1024))
        return FALSE;

    /* The worker verifies whether its existing generated sources match the inputs. */
    _snwprintf_s(cmd, 4096, _TRUNCATE, L"\"%s\" -X utf8 -B tools\\instalar_obiwan.py --idioma %s --progreso-instalador --iso \"%s\"",
                 py, k_language_codes[g_lang], g_iso_path);
    status(T5("Preparando el juego (esto tarda: copia, traduce y compila)…", "Preparing the game (this takes a while: copy, translate, compile)…",
              "Préparation du jeu (copie, traduction et compilation)…",
              "Spiel wird vorbereitet (Kopieren, Übersetzen und Kompilieren)…",
              "Preparazione del gioco (copia, traduzione e compilazione)…"));
    DWORD code = run(cmd, dir, NULL, 0);
    if (code != 0) {
        say(T5("Ha fallado la preparación del juego (código %ld). Si abres una issue en GitHub, adjunta %s",
              "Preparing the game failed (code %ld). If you open an issue on GitHub, attach %s",
               "La préparation du jeu a échoué (code %ld). Si vous ouvrez un ticket sur GitHub, joignez %s",
               "Die Spielvorbereitung ist fehlgeschlagen (Code %ld). Hänge bei einem GitHub-Issue %s an.",
               "Preparazione del gioco non riuscita (codice %ld). Se apri una segnalazione su GitHub, allega %s."), (long)code, logp);
        return FALSE;
    }
    wchar_t game[1024];
    _snwprintf_s(game, 1024, _TRUNCATE, L"%s\\" GAME_EXE, dir);
    if (!file_exists(game)) {
        say(T5("Falta %s.", "%s is missing.", "%s est absent.", "%s fehlt.", "%s manca."), GAME_EXE);
        return FALSE;
    }

    status(T5("Creando accesos directos…", "Creating shortcuts…",
              "Création des raccourcis…",
              "Verknüpfungen werden erstellt…",
              "Creazione dei collegamenti…"));
    wchar_t self[1024], un[1024];
    GetModuleFileNameW(NULL, self, 1024);
    _snwprintf_s(un, 1024, _TRUNCATE, L"%s\\" UNINST_EXE, dir);
    if (_wcsicmp(self, un) != 0 && !CopyFileW(self, un, FALSE)) {
        say(T5("No se pudo actualizar el desinstalador (error %lu).",
              "Could not update the uninstaller (error %lu).",
               "Impossible de mettre à jour le programme de désinstallation (erreur %lu).",
               "Das Deinstallationsprogramm konnte nicht aktualisiert werden (Fehler %lu).",
               "Impossibile aggiornare il programma di disinstallazione (errore %lu)."), GetLastError());
        return FALSE;
    }
    write_marker(dir, APP_VERSION);
    make_shortcuts(dir, g_want_desktop);
    register_uninstall(dir);
    return TRUE;
}

static DWORD WINAPI worker(LPVOID unused)
{
    (void)unused;
    BOOL ok = do_install();
    if (g_logfile != INVALID_HANDLE_VALUE) { CloseHandle(g_logfile); g_logfile = INVALID_HANDLE_VALUE; }
    PostMessageW(g_wnd, WM_APP_DONE, ok, 0);
    return 0;
}

/* ---------------------------------------------------------------- uninstall (/desinstalar) */

static int uninstall(void)
{
    wchar_t self[1024], dir[1024], marker[1024], base[MAX_PATH], p[1024];
    GetModuleFileNameW(NULL, self, 1024);
    wcscpy_s(dir, 1024, self);
    wchar_t *slash = wcsrchr(dir, L'\\');
    if (slash) *slash = 0;
    _snwprintf_s(marker, 1024, _TRUNCATE, L"%s\\" MARKER, dir);
    if (!file_exists(marker)) {
        MessageBoxW(NULL, T5("Esta carpeta no parece una instalación de Obi-Wan.",
                            "This folder does not look like an Obi-Wan install.",
                             "Ce dossier ne semble pas contenir une installation d’Obi-Wan.",
                             "Dieser Ordner scheint keine Obi-Wan-Installation zu enthalten.",
                             "Questa cartella non sembra contenere un’installazione di Obi-Wan."), APP_NAME, MB_ICONERROR);
        return 1;
    }
    wchar_t q[2048];
    _snwprintf_s(q, 2048, _TRUNCATE,
                 T5("Se retirará el juego de «Aplicaciones instaladas» y se quitarán sus accesos directos de\n%s\n\n"
                   "La carpeta conservará partidas, ajustes, perfiles y datos extraídos de tu ISO.\n\n¿Desinstalar?",
                   "This removes the game from Installed apps and removes its shortcuts for\n%s\n\n"
                   "The folder will retain saves, settings, profiles and files extracted from your ISO.\n\nUninstall?",
                    "Le jeu sera retiré des « Applications installées » et ses raccourcis seront supprimés pour\n%s\n\nLe " "dossier conservera les sauvegardes, les paramètres, les profils et les fichiers extraits de votre " "ISO.\n\nDésinstaller ?",
                    "Das Spiel wird aus „Installierte Apps“ entfernt. Seine Verknüpfungen für folgenden Ordner werden " "gelöscht:\n%s\n\nSpielstände, Einstellungen, Profile und aus deiner ISO extrahierte Dateien bleiben im " "Ordner.\n\nDeinstallieren?",
                    "Il gioco verrà rimosso da «App installate» e verranno rimossi i collegamenti a\n%s\n\nNella cartella " "resteranno salvataggi, impostazioni, profili e file estratti dalla tua ISO.\n\nDisinstallare?"),
                 dir);
    if (MessageBoxW(NULL, q, APP_NAME, MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return 0;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    known_folder(&FOLDERID_Desktop, base, MAX_PATH);
    _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\%s.lnk", base, APP_NAME);
    if (base[0]) remove_own_link(p, dir);
    known_folder(&FOLDERID_Programs, base, MAX_PATH);
    const wchar_t *links[] = { L"Obi-Wan", L"Jugar Obi-Wan", L"Play Obi-Wan", L"Configurar Obi-Wan", L"Obi-Wan settings",
                               L"Desinstalar Obi-Wan", L"Uninstall Obi-Wan" };
    for (int i = 0; base[0] && i < ARRAYSIZE(links); i++) {
        _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\%s\\%s.lnk", base, APP_NAME, links[i]);
        remove_own_link(p, dir);
    }
    {
        /* (Claude 0.3.0) The Start menu folder goes once its links are gone.
           RemoveDirectoryW only removes an empty folder, so anything else
           kept in it stays. RECOMP_FIX_SETUP_MENU_DIR=0 leaves it. */
        wchar_t opt[8];
        DWORD on = GetEnvironmentVariableW(L"RECOMP_FIX_SETUP_MENU_DIR", opt, ARRAYSIZE(opt));
        if (base[0] && (on != 1 || opt[0] != L'0')) {
            _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\%s", base, APP_NAME);
            RemoveDirectoryW(p);
        }
    }
    CoUninitialize();
    DWORD bytes = sizeof p;
    if (!RegGetValueW(HKEY_CURRENT_USER, UNINST_KEY, L"InstallLocation", RRF_RT_REG_SZ, NULL, p, &bytes) &&
        !_wcsicmp(p, dir)) RegDeleteKeyW(HKEY_CURRENT_USER, UNINST_KEY);

    wchar_t preserve[8];
    DWORD option = GetEnvironmentVariableW(L"RECOMP_FIX_SETUP_PRESERVE", preserve, ARRAYSIZE(preserve));
    if (option != 1 || preserve[0] != L'0') {
        const wchar_t *programs[] = {
            GAME_EXE, L"Configurar Obi-Wan.exe", L"Jugar Obi-Wan.exe"
        };
        BOOL failed = FALSE;
        for (int i = 0; i < ARRAYSIZE(programs); ++i) {
            _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\%s", dir, programs[i]);
            if (file_exists(p) && !DeleteFileW(p)) failed = TRUE;
        }
        _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\build", dir);
        DWORD build = GetFileAttributesW(p);
        if (build != INVALID_FILE_ATTRIBUTES && (build & FILE_ATTRIBUTE_DIRECTORY) &&
            !(build & FILE_ATTRIBUTE_REPARSE_POINT)) {
            _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\build\\obiwan-claude-completo-9", dir);
            DWORD runtime = GetFileAttributesW(p);
            if (runtime != INVALID_FILE_ATTRIBUTES && (runtime & FILE_ATTRIBUTE_DIRECTORY) &&
                !(runtime & FILE_ATTRIBUTE_REPARSE_POINT)) {
                _snwprintf_s(p, 1024, _TRUNCATE, L"%s\\build\\obiwan-claude-completo-9\\obiwan_recomp.exe", dir);
                if (file_exists(p) && !DeleteFileW(p)) failed = TRUE;
            }
        }
        if (failed) {
            MessageBoxW(NULL, T5("Quedan ejecutables en uso. Cierra Obi-Wan y vuelve a desinstalar.",
                                "Some executables are still in use. Close Obi-Wan and uninstall again.",
                                 "Des exécutables sont encore ouverts. Fermez Obi-Wan et relancez la désinstallation.",
                                 "Einige Programmdateien sind noch in Verwendung. Schließe Obi-Wan und starte die Deinstallation erneut.",
                                 "Alcuni eseguibili sono ancora in uso. Chiudi Obi-Wan e riprova a disinstallare."),
                        APP_NAME, MB_ICONWARNING);
            return 1;
        }
    }
    MessageBoxW(NULL, T5("Obi-Wan se ha desinstalado.", "Obi-Wan has been uninstalled.",
                         "Obi-Wan a été désinstallé.",
                         "Obi-Wan wurde deinstalliert.",
                         "Obi-Wan è stato disinstallato."), APP_NAME, MB_ICONINFORMATION);

    return 0;
}

/* ---------------------------------------------------------------- window */

static void append_log(const wchar_t *s)
{
    int len = GetWindowTextLengthW(g_log);
    if (len > 3000000) { SetWindowTextW(g_log, L""); len = 0; }
    SendMessageW(g_log, EM_SETSEL, len, len);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)s);
    len = GetWindowTextLengthW(g_log);
    SendMessageW(g_log, EM_SETSEL, len, len);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, (LPARAM)L"\r\n");
}

static void set_enabled(BOOL on)
{
    EnableWindow(g_iso, on); EnableWindow(g_isobtn, on);
    EnableWindow(g_dir, on); EnableWindow(g_dirbtn, on);
    EnableWindow(g_desktop, on); EnableWindow(g_go, on);
}

static void pick_iso(HWND h)
{
    wchar_t file[1024] = { 0 };
    GetWindowTextW(g_iso, file, 1024);
    OPENFILENAMEW of = { sizeof of };
    of.hwndOwner = h;
    of.lpstrFilter = T5("ISO de Xbox (*.iso)\0*.iso\0Todos los archivos\0*.*\0",
                        "Xbox ISO (*.iso)\0*.iso\0All files\0*.*\0",
                        "ISO Xbox (*.iso)\0*.iso\0Tous les fichiers\0*.*\0",
                        "Xbox-ISO (*.iso)\0*.iso\0Alle Dateien\0*.*\0",
                        "ISO Xbox (*.iso)\0*.iso\0Tutti i file\0*.*\0");
    of.lpstrFile = file;
    of.nMaxFile = 1024;
    of.lpstrTitle = T5("Elige tu ISO de Star Wars: Obi-Wan (USA)", "Pick your Star Wars: Obi-Wan (USA) ISO",
                       "Choisissez votre ISO de Star Wars: Obi-Wan (USA)",
                       "Wähle deine ISO von Star Wars: Obi-Wan (USA)",
                       "Scegli la tua ISO di Star Wars: Obi-Wan (USA)");
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of)) SetWindowTextW(g_iso, file);
}

static void pick_dir(HWND h)
{
    IFileOpenDialog *d = NULL;
    if (FAILED(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&d))) return;
    DWORD opt = 0;
    IFileOpenDialog_GetOptions(d, &opt);
    IFileOpenDialog_SetOptions(d, opt | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    IFileOpenDialog_SetTitle(d, T5("¿Dónde lo instalo?", "Where should it be installed?",
                                   "Où installer le jeu ?",
                                   "Wo soll das Spiel installiert werden?",
                                   "Dove vuoi installare il gioco?"));
    if (SUCCEEDED(IFileOpenDialog_Show(d, h))) {
        IShellItem *it = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(d, &it))) {
            PWSTR p = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(it, SIGDN_FILESYSPATH, &p))) {
                wchar_t out[1024];
                size_t n = wcslen(p);
                const wchar_t *sep = (n && p[n - 1] == L'\\') ? L"" : L"\\";
                const wchar_t *last = wcsrchr(p, L'\\');
                if (last && !_wcsicmp(last + 1, FOLDER_NAME)) wcsncpy_s(out, 1024, p, _TRUNCATE);
                else _snwprintf_s(out, 1024, _TRUNCATE, L"%s%s%s", p, sep, FOLDER_NAME);
                SetWindowTextW(g_dir, out);
                CoTaskMemFree(p);
            }
            IShellItem_Release(it);
        }
    }
    IFileOpenDialog_Release(d);
}

static void start_install(HWND h)
{
    GetWindowTextW(g_iso, g_iso_path, 1024);
    GetWindowTextW(g_dir, g_dir_path, 1024);
    size_t n = wcslen(g_dir_path);
    while (n && (g_dir_path[n - 1] == L'\\' || g_dir_path[n - 1] == L' ')) g_dir_path[--n] = 0;
    g_want_desktop = SendMessageW(g_desktop, BM_GETCHECK, 0, 0) == BST_CHECKED;
    if (!file_exists(g_iso_path)) {
        MessageBoxW(h, T5("Elige primero tu ISO de Star Wars: Obi-Wan (USA).", "First pick your Star Wars: Obi-Wan (USA) ISO.",
                          "Choisissez d’abord votre ISO de Star Wars: Obi-Wan (USA).",
                          "Wähle zuerst deine ISO von Star Wars: Obi-Wan (USA).",
                          "Scegli prima la tua ISO di Star Wars: Obi-Wan (USA)."),
                    APP_NAME, MB_ICONWARNING);
        return;
    }
    if (n < 4 || g_dir_path[1] != L':') {
        MessageBoxW(h, T5("Elige una carpeta de instalación completa (por ejemplo C:\\Juegos\\" FOLDER_NAME L").",
                         "Pick a full install folder (for example C:\\Games\\" FOLDER_NAME L").",
                          "Choisissez un chemin d’installation complet (par exemple C:\\Jeux\\" FOLDER_NAME ").",
                          "Wähle einen vollständigen Installationspfad (zum Beispiel C:\\Spiele\\" FOLDER_NAME ").",
                          "Scegli un percorso di installazione completo (ad esempio C:\\Giochi\\" FOLDER_NAME ")."), APP_NAME, MB_ICONWARNING);
        return;
    }
    /* (Claude 0.5.1) One "%" in the folder is fine, so folders made by INSTALAR-MANUAL.bat such as
       "...\100%\..." can be updated (refusing every "%" blocked that). Two are not: Ninja links through
       "cmd.exe /C" with absolute paths, and cmd.exe replaces a %NAME% pair that names a variable
       (C:\Juegos\%TEMP%\...) even inside quotes. instalar_obiwan.py makes the same check. */
    {
        int percents = 0;
        for (const wchar_t *p = g_dir_path; *p; p++) percents += *p == L'%';
        if (percents > 1) {
            MessageBoxW(h, T5("La carpeta de instalación no puede llevar más de un signo %.",
                              "The install folder cannot contain more than one percent sign (%).",
                              "Le dossier d’installation ne peut pas contenir plus d’un signe de pourcentage (%).",
                              "Der Installationsordner darf nicht mehr als ein Prozentzeichen (%) enthalten.",
                              "La cartella di installazione non può contenere più di un segno di percentuale (%)."),
                        APP_NAME, MB_ICONWARNING);
            return;
        }
    }
    /* Avoid overwriting files in unrelated folders. */
    wchar_t mk[1100];
    _snwprintf_s(mk, 1100, _TRUNCATE, L"%s\\" MARKER, g_dir_path);
    if (dir_exists(g_dir_path) && !dir_empty(g_dir_path) && !file_exists(mk)) {
        wchar_t m[2400];
        _snwprintf_s(m, 2400, _TRUNCATE,
                     T5("La carpeta\n%s\nya contiene archivos ajenos a la instalación. "
                       "Elige una carpeta nueva, vacía o con una instalación anterior, por ejemplo\n%s\\" FOLDER_NAME,
                       "The folder\n%s\nalready contains unrelated files. "
                       "Choose a new, empty or previously installed folder, for example\n%s\\" FOLDER_NAME,
                        "Le dossier\n%s\ncontient déjà des fichiers étrangers à cette installation. Choisissez un dossier neuf, " "vide ou contenant une installation précédente, par exemple\n%s\\" FOLDER_NAME,
                        "Der Ordner\n%s\nenthält bereits fremde Dateien. Wähle einen neuen oder leeren Ordner oder einen Ordner " "mit einer früheren Installation, zum Beispiel\n%s\\" FOLDER_NAME,
                        "La cartella\n%s\ncontiene già file estranei all’installazione. Scegli una cartella nuova, vuota o con " "un’installazione precedente, ad esempio\n%s\\" FOLDER_NAME),
                     g_dir_path, g_dir_path);
        MessageBoxW(h, m, APP_NAME, MB_ICONWARNING);
        return;
    }
    if (!is_ascii(g_dir_path) &&
        MessageBoxW(h, T5("La carpeta tiene tildes, eñes u otros caracteres especiales y la compilación podría fallar. "
                         "Mejor algo como C:\\Juegos\\" FOLDER_NAME L". ¿Seguir de todas formas?",
                         "The folder has accents or other special characters and compiling might fail. "
                         "Better something like C:\\Games\\" FOLDER_NAME L". Continue anyway?",
                          "Le chemin contient des accents ou d’autres caractères spéciaux. La compilation pourrait échouer. Préférez " "un chemin comme C:\\Jeux\\" FOLDER_NAME ". Continuer quand même ?",
                          "Der Pfad enthält Akzente oder andere Sonderzeichen. Die Kompilierung könnte fehlschlagen. Verwende " "möglichst einen Pfad wie C:\\Spiele\\" FOLDER_NAME ". Trotzdem fortfahren?",
                          "Il percorso contiene accenti o altri caratteri speciali. La compilazione potrebbe non riuscire. Usa un " "percorso come C:\\Giochi\\" FOLDER_NAME ". Continuare comunque?"),
                    APP_NAME, MB_YESNO | MB_ICONWARNING) != IDYES)
        return;
    set_enabled(FALSE);
    SetWindowTextW(g_log, L"");
    SendMessageW(g_progress, PBM_SETMARQUEE, TRUE, 30);
    InterlockedExchange(&g_busy, 1);
    HANDLE t = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    if (t) CloseHandle(t);
}

static HWND add(const wchar_t *cls, const wchar_t *text, DWORD style, int x, int y, int w, int h, int id, HFONT font)
{
    HWND c = CreateWindowExW(!wcscmp(cls, L"EDIT") ? WS_EX_CLIENTEDGE : 0, cls, text, WS_CHILD | WS_VISIBLE | style,
                             S(x), S(y), S(w), S(h), g_wnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)font, TRUE);
    return c;
}

static void default_dir(wchar_t *out, int cap)
{
    wchar_t base[MAX_PATH];
    known_folder(&FOLDERID_UserProgramFiles, base, MAX_PATH);
    if (base[0] && is_ascii(base)) _snwprintf_s(out, cap, _TRUNCATE, L"%s\\%s", base, FOLDER_NAME);
    else _snwprintf_s(out, cap, _TRUNCATE, L"C:\\%s\\%s", T5("Juegos", "Games",
                                                             "Jeux",
                                                             "Spiele",
                                                             "Giochi"), FOLDER_NAME);
}

static void create_controls(void)
{
    add(L"STATIC", APP_NAME, 0, 16, 12, 590, 30, 0, g_title_font);
    add(L"STATIC", T5("Prepara el juego a partir de tu propia ISO de Star Wars: Obi-Wan (USA). Este instalador no incluye "
                     "el juego: lo copia de tu ISO y lo compila en tu PC. Si falta el compilador de Microsoft lo descarga "
                     "(hace falta Internet). Necesitas unos 4 GB libres y tarda un rato.",
                     "Prepares the game from your own Star Wars: Obi-Wan (USA) ISO. This installer does not include the "
                     "game: it copies it from your ISO and compiles it on your PC. If Microsoft's compiler is missing it "
                     "downloads it (Internet needed). You need about 4 GB free and it takes a while.",
                      "Prépare le jeu à partir de votre ISO de Star Wars: Obi-Wan (USA). Le jeu est copié depuis votre ISO et " "compilé sur votre PC. Si le compilateur Microsoft manque, il sera téléchargé (Internet requis). Prévoyez " "environ 4 Go libres et un peu de temps.",
                      "Richtet das Spiel aus deiner ISO von Star Wars: Obi-Wan (USA) ein. Es wird aus der ISO kopiert und auf " "deinem PC kompiliert. Fehlt der Microsoft-Compiler, wird er heruntergeladen (Internet nötig). Du brauchst " "etwa 4 GB freien Speicher und etwas Zeit.",
                      "Prepara il gioco a partire dalla tua ISO di Star Wars: Obi-Wan (USA). Il gioco viene copiato dalla ISO e " "compilato sul PC. Se manca il compilatore Microsoft, verrà scaricato (serve Internet). Occorrono circa 4 " "GB liberi e un po’ di tempo."),
        0, 16, 46, 590, 66, 0, g_font);
    add(L"STATIC", T5("Tu ISO de Star Wars: Obi-Wan (USA):", "Your Star Wars: Obi-Wan (USA) ISO:",
                      "Votre ISO de Star Wars: Obi-Wan (USA) :",
                      "Deine ISO von Star Wars: Obi-Wan (USA):",
                      "La tua ISO di Star Wars: Obi-Wan (USA):"), 0, 16, 120, 590, 18, 0, g_font);
    g_iso = add(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, 16, 140, 480, 26, ID_ISO, g_font);
    g_isobtn = add(L"BUTTON", T5("Buscar…", "Browse…",
                                 "Parcourir…",
                                 "Durchsuchen…",
                                 "Sfoglia…"), BS_PUSHBUTTON | WS_TABSTOP, 504, 139, 102, 28, ID_ISO_BTN, g_font);
    add(L"STATIC", T5("Carpeta de instalación:", "Install folder:",
                      "Dossier d’installation :",
                      "Installationsordner:",
                      "Cartella di installazione:"), 0, 16, 176, 590, 18, 0, g_font);
    wchar_t d[1024];
    default_dir(d, 1024);
    g_dir = add(L"EDIT", d, ES_AUTOHSCROLL | WS_TABSTOP, 16, 196, 480, 26, ID_DIR, g_font);
    g_dirbtn = add(L"BUTTON", T5("Cambiar…", "Change…",
                                 "Modifier…",
                                 "Ändern…",
                                 "Cambia…"), BS_PUSHBUTTON | WS_TABSTOP, 504, 195, 102, 28, ID_DIR_BTN, g_font);
    g_desktop = add(L"BUTTON", T5("Crear acceso directo en el escritorio", "Create a desktop shortcut",
                                  "Créer un raccourci sur le Bureau",
                                  "Desktop-Verknüpfung erstellen",
                                  "Crea collegamento sul desktop"),
                    BS_AUTOCHECKBOX | WS_TABSTOP, 16, 232, 590, 22, ID_DESKTOP, g_font);
    SendMessageW(g_desktop, BM_SETCHECK, BST_CHECKED, 0);
    g_status = add(L"STATIC", T5("Elige tu ISO y pulsa Instalar.", "Pick your ISO and press Install.",
                                 "Choisissez votre ISO et cliquez sur Installer.",
                                 "Wähle deine ISO und klicke auf Installieren.",
                                 "Scegli la tua ISO e premi Installa."), SS_ENDELLIPSIS,
                   16, 264, 590, 20, ID_STATUS, g_font);
    g_progress = add(PROGRESS_CLASSW, L"", PBS_MARQUEE, 16, 288, 590, 14, ID_PROGRESS, g_font);
    g_log = add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_HSCROLL | ES_AUTOHSCROLL,
                16, 310, 590, 200, ID_LOG, g_mono_font);
    SendMessageW(g_log, EM_SETLIMITTEXT, 0, 0);
    add(L"STATIC", T5("Hecho por The128ReBits", "Made by The128ReBits",
                      "Réalisé par The128ReBits", "Erstellt von The128ReBits", "Realizzato da The128ReBits"),
        0, 16, 512, 362, 18, 0, g_font);
    const wchar_t *const author_links[] = {
        T5("ModDB", "ModDB", "ModDB", "ModDB", "ModDB"),
        T5("YouTube", "YouTube", "YouTube", "YouTube", "YouTube"),
        T5("Instagram", "Instagram", "Instagram", "Instagram", "Instagram"),
        T5("Ko-fi", "Ko-fi", "Ko-fi", "Ko-fi", "Ko-fi"),
        T5("Patreon", "Patreon", "Patreon", "Patreon", "Patreon"),
    };
    for (int i = 0; i < (int)_countof(author_links); i++)
        add(L"BUTTON", author_links[i], BS_PUSHBUTTON | WS_TABSTOP,
            16 + i * 74, 532, 70, 22, ID_MODDB + i, g_font);
    g_go = add(L"BUTTON", T5("Instalar", "Install",
                             "Installer",
                             "Installieren",
                             "Installa"), BS_DEFPUSHBUTTON | WS_TABSTOP, 396, 522, 102, 30, ID_GO, g_font);
    g_close = add(L"BUTTON", T5("Cerrar", "Close",
                                "Fermer",
                                "Schließen",
                                "Chiudi"), BS_PUSHBUTTON | WS_TABSTOP, 504, 522, 102, 30, ID_CLOSE, g_font);
}

static LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CREATE:
        g_wnd = h;
        create_controls();
        return 0;
    case WM_CTLCOLORSTATIC:
        if ((HWND)lp != g_log) {
            SetBkMode((HDC)wp, TRANSPARENT);
            return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
        }
        break;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_ISO_BTN: pick_iso(h); return 0;
        case ID_DIR_BTN: pick_dir(h); return 0;
        case ID_GO:
            if (g_installed) {
                wchar_t exe[1024];
                _snwprintf_s(exe, 1024, _TRUNCATE, L"%s\\" GAME_EXE, g_dir_path);
                ShellExecuteW(h, L"open", exe, NULL, g_dir_path, SW_SHOWNORMAL);
                DestroyWindow(h);
            } else if (!g_busy) start_install(h);
            return 0;
        case ID_MODDB: case ID_YOUTUBE: case ID_INSTAGRAM: case ID_KOFI: case ID_PATREON:
            if (HIWORD(wp) == BN_CLICKED)
                ShellExecuteW(h, L"open", k_author_urls[LOWORD(wp) - ID_MODDB], NULL, NULL, SW_SHOWNORMAL);
            return 0;
        case ID_CLOSE: SendMessageW(h, WM_CLOSE, 0, 0); return 0;
        }
        break;
    case WM_APP_LOG:
        append_log((wchar_t *)lp);
        free((void *)lp);
        return 0;
    case WM_APP_STATUS:
        SetWindowTextW(g_status, (wchar_t *)lp);
        free((void *)lp);
        return 0;
    case WM_APP_ASK: {
        ask_t *a = (ask_t *)lp;
        a->answer = MessageBoxW(h, a->text, APP_NAME, a->flags);
        SetEvent(a->ev);
        return 0;
    }
    case WM_APP_DONE:
        InterlockedExchange(&g_busy, 0);
        SendMessageW(g_progress, PBM_SETMARQUEE, FALSE, 0);
        if (wp) {
            g_installed = TRUE;
            SetWindowLongPtrW(g_progress, GWL_STYLE, GetWindowLongPtrW(g_progress, GWL_STYLE) & ~PBS_MARQUEE);
            SendMessageW(g_progress, PBM_SETRANGE32, 0, 100);
            SendMessageW(g_progress, PBM_SETPOS, 100, 0);
            SetWindowTextW(g_status, T5("¡Listo! Ya puedes jugar.", "Done! You can play now.",
                                        "C’est prêt ! Vous pouvez jouer.",
                                        "Fertig! Du kannst jetzt spielen.",
                                        "Pronto! Ora puoi giocare."));
            SetWindowTextW(g_go, T5("Jugar", "Play",
                                    "Jouer",
                                    "Spielen",
                                    "Gioca"));
            EnableWindow(g_go, TRUE);
            MessageBoxW(h, T5("Instalación terminada. Abre el juego con el acceso directo «" APP_NAME L"» o con el botón Jugar.",
                             "Installation finished. Start the game with the \"" APP_NAME L"\" shortcut or the Play button.",
                              "Installation terminée. Lancez le jeu avec le raccourci « " APP_NAME " » ou le bouton Jouer.",
                              "Installation abgeschlossen. Starte das Spiel über die Verknüpfung „" APP_NAME "“ oder die Schaltfläche Spielen.",
                              "Installazione completata. Avvia il gioco con il collegamento «" APP_NAME "» o con il pulsante Gioca."),
                        APP_NAME, MB_ICONINFORMATION);
        } else {
            SetWindowTextW(g_status, T5("No se ha podido terminar. Mira el registro de abajo.", "Could not finish. See the log below.",
                                        "Impossible de terminer. Consultez le journal ci-dessous.",
                                        "Die Installation konnte nicht abgeschlossen werden. Siehe Protokoll unten.",
                                        "Impossibile completare l’installazione. Consulta il registro qui sotto."));
            set_enabled(TRUE);
            SetWindowTextW(g_go, T5("Reintentar", "Retry",
                                    "Réessayer",
                                    "Erneut versuchen",
                                    "Riprova"));
        }
        return 0;
    case WM_CLOSE:
        if (g_busy && MessageBoxW(h, T5("La instalación no ha terminado. ¿Cancelarla y cerrar?",
                                       "The installation has not finished. Cancel it and close?",
                                        "L’installation est encore en cours. L’annuler et fermer ?",
                                        "Die Installation läuft noch. Abbrechen und schließen?",
                                        "L’installazione è ancora in corso. Annullarla e chiudere?"),
                                  APP_NAME, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
            return 0;
        if (g_job) TerminateJobObject(g_job, 1);
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmdline, int show)
{
    (void)prev;
    g_lang = windows_ui_language();
    if (wcsstr(cmdline, L"/desinstalar")) return uninstall();
    /* Test hooks. /comprobar-firma <file>: exit 0 if signed by Microsoft (checked with the file locked, as
       install_vs does). /comprobar-firma-y-abrir <file>: the same, then runs it (no admin) while still locked
       and exits with its exit code (2 if it could not be started). */
    BOOL open_too = wcsstr(cmdline, L"/comprobar-firma-y-abrir ") != NULL;
    const wchar_t *tag = open_too ? L"/comprobar-firma-y-abrir " : L"/comprobar-firma ";
    if (wcsstr(cmdline, tag)) {
        wchar_t f[1024];
        wcsncpy_s(f, 1024, wcsstr(cmdline, tag) + wcslen(tag), _TRUNCATE);
        wchar_t *p = f;
        if (*p == L'"') p++;
        size_t n = wcslen(p);
        if (n && p[n - 1] == L'"') p[n - 1] = 0;
        HANDLE held = hold_if_microsoft(p);
        if (held == INVALID_HANDLE_VALUE) return 1;
        DWORD code = 0;
        if (open_too) {
            SHELLEXECUTEINFOW se = { sizeof se };
            se.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
            se.lpFile = p;
            se.nShow = SW_HIDE;
            code = 2;
            if (ShellExecuteExW(&se) && se.hProcess) {
                WaitForSingleObject(se.hProcess, INFINITE);
                GetExitCodeProcess(se.hProcess, &code);
                CloseHandle(se.hProcess);
            }
        }
        CloseHandle(held);
        return (int)code;
    }

    SetEnvironmentVariableW(L"PYTHONHOME", NULL);
    SetEnvironmentVariableW(L"PYTHONPATH", NULL);
    SetEnvironmentVariableW(L"PYTHONIOENCODING", L"utf-8");
    SetEnvironmentVariableW(L"PYTHONNOUSERSITE", L"1");

    g_job = CreateJobObjectW(NULL, NULL);
    if (g_job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li = { 0 };
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(g_job, JobObjectExtendedLimitInformation, &li, sizeof li);
    }
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    HDC dc = GetDC(NULL);
    g_dpi = GetDeviceCaps(dc, LOGPIXELSY);
    ReleaseDC(NULL, dc);
    NONCLIENTMETRICSW ncm = { sizeof ncm };
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);
    LOGFONTW lf = ncm.lfMessageFont;
    lf.lfHeight = -S(20);
    lf.lfWeight = FW_SEMIBOLD;
    g_title_font = CreateFontIndirectW(&lf);
    lf = ncm.lfMessageFont;
    wcscpy_s(lf.lfFaceName, LF_FACESIZE, L"Consolas");
    g_mono_font = CreateFontIndirectW(&lf);

    WNDCLASSEXW wc = { sizeof wc };
    wc.lpfnWndProc = wndproc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = L"ObiWanSetup";
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    RegisterClassExW(&wc);
    RECT r = { 0 };
    r.right = S(622); r.bottom = S(566);
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, style, FALSE);
    wchar_t title[128];
    _snwprintf_s(title, 128, _TRUNCATE, L"%s - %s %s", T5("Instalar", "Install",
                                                          "Installer",
                                                          "Installieren",
                                                          "Installa"), APP_NAME, APP_VERSION);
    HWND h = CreateWindowExW(0, wc.lpszClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT,
                             r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    ShowWindow(h, show);
    UpdateWindow(h);
    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(h, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (g_job) CloseHandle(g_job);
    CoUninitialize();
    return 0;
}
