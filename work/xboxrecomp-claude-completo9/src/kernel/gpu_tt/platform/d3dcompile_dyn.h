/* d3dcompile_dyn.h -- the HLSL compiler (D3DCompile), loaded at run time.
 * Include after <d3dcompiler.h>. */
#ifndef XBOXRECOMP_D3DCOMPILE_DYN_H
#define XBOXRECOMP_D3DCOMPILE_DYN_H
#include <stdio.h>
#include <string.h>
#include <wchar.h>
/* The HLSL compiler, loaded at run time. d3dcompiler_47 is part of Windows
 * 8.1 and later; Windows 7 has it only with KB4019990 or beside a program
 * that ships it, but most have the DirectX redistributable's 43. A static
 * import of 47 stopped the game from starting on a Windows 7 without it;
 * now the newest one present is used, and with none the software renderer
 * draws instead (and says why). */
typedef HRESULT (WINAPI *PFN_tt_D3DCompile)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *,
                                            LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);
static PFN_tt_D3DCompile s_d3dcompile;
typedef HRESULT (WINAPI *PFN_tt_D3DCreateBlob)(SIZE_T, ID3DBlob **);
static PFN_tt_D3DCreateBlob s_d3dcreateblob;
static const char *s_d3dcompiler_name = "";
#ifdef _MSC_VER
#define TT_SHADER_TLS __declspec(thread)
#else
#define TT_SHADER_TLS __thread
#endif
/* The render thread reports its own elapsed time. The background compiler
 * can complete while the renderer takes and clears a frame's counters. */
static TT_SHADER_TLS long long s_stall_shader_ticks, s_stall_compile_ticks;
static TT_SHADER_TLS unsigned s_stall_shader_misses;
#undef TT_SHADER_TLS

/* (Claude, 0.5.0) RECOMP_DIAG=1: the per-second diagnosis (nv2a_gpu_tt.c),
 * off by default. It needs the stall counters below, so it turns them on. */
static int tt_diag_on(void)
{
    static volatile LONG enabled = -1;
    LONG mode = enabled;
    if (mode < 0) {
        const char *value = getenv("RECOMP_DIAG");
        mode = value && value[0] == '1';
        InterlockedCompareExchange(&enabled, mode, -1);
    }
    return mode;
}

static int tt_stall_trace_on(void)
{
    static volatile LONG enabled = -1;
    LONG mode = enabled;
    if (mode < 0) {
        const char *value = getenv("RECOMP_FIX_GPU_STALL_TRACE");
        mode = (value && value[0] == '1') || tt_diag_on();
        InterlockedCompareExchange(&enabled, mode, -1);
    }
    return mode;
}

static long long tt_stall_clock(void)
{
    LARGE_INTEGER tick = {0};
    if (tt_stall_trace_on()) QueryPerformanceCounter(&tick);
    return tick.QuadPart;
}

static BOOL CALLBACK d3dcompiler_initialize(PINIT_ONCE once, PVOID param, PVOID *context)
{
    static const char *const dlls[] = { "d3dcompiler_47.dll", "d3dcompiler_46.dll", "d3dcompiler_45.dll",
                                        "d3dcompiler_44.dll", "d3dcompiler_43.dll" };
    int i;
    (void)once; (void)param; (void)context;
    for (i = 0; i < 5 && !s_d3dcompile; i++) {
        HMODULE m = LoadLibraryA(dlls[i]);
        if (m) {
            s_d3dcompile = (PFN_tt_D3DCompile)(void *)GetProcAddress(m, "D3DCompile");
            s_d3dcreateblob = (PFN_tt_D3DCreateBlob)(void *)GetProcAddress(m, "D3DCreateBlob");
        }
        if (s_d3dcompile) { s_d3dcompiler_name = dlls[i]; fprintf(stderr, "  [D3D11] shader compiler: %s\n", dlls[i]); }
    }
    if (!s_d3dcompile)
        fprintf(stderr, "  [D3D11] no HLSL compiler (d3dcompiler_47.dll or _43.dll); using the software renderer. "
                        "Installing the DirectX End-User Runtime gives one.\n");
    return TRUE;
}

static int d3dcompiler_load(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    return InitOnceExecuteOnce(&once, d3dcompiler_initialize, NULL, NULL) && s_d3dcompile != NULL;
}

/* (1.8) The compiled shaders are kept on disk (shadercache\ beside the game):
 * the game's vertex programs and combiners are turned into HLSL as they are
 * first met, and compiling one took a few milliseconds to tens of them -- a
 * stutter each time something new came on screen. Met again, in this run or
 * the next, the compiled code is read back instead. Keyed by everything that
 * goes into the compile (the source, the entry point, the target, the flags,
 * the macros and the compiler); RECOMP_SHADER_CACHE=0 turns it off. */
static unsigned long long tt_sc_mix(unsigned long long h, const void *p, size_t n)
{
    const unsigned char *b = (const unsigned char *)p;
    size_t i;
    for (i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ull; }
    return h;
}
static int tt_sc_writable_dir(const wchar_t *dir)
{
    DWORD attr;
    HANDLE access;
    if (!CreateDirectoryW(dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    attr = GetFileAttributesW(dir);
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY))
        return 0;
    access = CreateFileW(dir, FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (access == INVALID_HANDLE_VALUE) return 0;
    CloseHandle(access);
    return 1;
}

static wchar_t s_shader_cache_dir[MAX_PATH + 16];
static int s_shader_cache_ready;

static BOOL CALLBACK tt_sc_initialize(PINIT_ONCE once, PVOID param, PVOID *context)
{
    const char *e = getenv("RECOMP_SHADER_CACHE");
    const char *fix = getenv("RECOMP_FIX_SHADER_CACHE_PATH");
    int fallback = !fix || fix[0] != '0';
    wchar_t *dir = s_shader_cache_dir, *sl;
    DWORD n;
    (void)once; (void)param; (void)context;
    if (e && e[0] == '0') return TRUE;
    if ((n = GetModuleFileNameW(NULL, dir, MAX_PATH)) > 0 && n < MAX_PATH) {
        sl = wcsrchr(dir, L'\\');
        if (sl) {
            wcscpy(sl + 1, L"shadercache");
            if (fallback) s_shader_cache_ready = tt_sc_writable_dir(dir);
            else {
                CreateDirectoryW(dir, NULL);
                s_shader_cache_ready = GetFileAttributesW(dir) != INVALID_FILE_ATTRIBUTES;
            }
        }
    }
    if (!s_shader_cache_ready && fallback) {
        const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
        if (local && *local && wcslen(local) + 32 < ARRAYSIZE(s_shader_cache_dir)) {
            wcscpy(dir, local);
            wcscat(dir, L"\\ObiWanRecomp-dev");
            CreateDirectoryW(dir, NULL);
            wcscat(dir, L"\\shadercache");
            s_shader_cache_ready = tt_sc_writable_dir(dir);
        }
    }
    e = getenv("RECOMP_SHADER_CACHE_LOG");
    if (e && e[0] == '1') {
        if (s_shader_cache_ready) fprintf(stderr, "  [SHADERCACHE] directory %ls\n", dir);
        else fprintf(stderr, "  [SHADERCACHE] no writable cache directory\n");
    }
    return TRUE;
}

static int tt_sc_path(unsigned long long key, wchar_t *out, size_t cap)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    if (!InitOnceExecuteOnce(&once, tt_sc_initialize, NULL, NULL) || !s_shader_cache_ready) return 0;
    _snwprintf(out, cap, L"%ls\\%016llx.dxbc", s_shader_cache_dir, key);
    out[cap - 1] = 0;
    return 1;
}
static HRESULT tt_D3DCompile(LPCVOID src, SIZE_T n, LPCSTR name, const D3D_SHADER_MACRO *defs, ID3DInclude *inc,
                             LPCSTR entry, LPCSTR target, UINT f1, UINT f2, ID3DBlob **code, ID3DBlob **err)
{
    unsigned long long key = 14695981039346656037ull;
    wchar_t path[MAX_PATH + 64];
    static volatile LONG log_mode = -1;
    LONG log_cache = log_mode;
    LARGE_INTEGER start = {0};
    int cached;
    HRESULT hr;
    long long shader_start = tt_stall_clock();
    if (!d3dcompiler_load()) { if (code) *code = NULL; if (err) *err = NULL; return E_NOTIMPL; }
    if (log_cache < 0) {
        const char *setting = getenv("RECOMP_SHADER_CACHE_LOG");
        log_cache = setting && setting[0] == '1';
        InterlockedCompareExchange(&log_mode, log_cache, -1);
    }
    if (log_cache) QueryPerformanceCounter(&start);
    key = tt_sc_mix(key, defs && defs->Name ? "tt-sc2" : "tt-sc1", 6);
    key = tt_sc_mix(key, s_d3dcompiler_name, strlen(s_d3dcompiler_name));
    key = tt_sc_mix(key, src, n);
    key = tt_sc_mix(key, entry ? entry : "", entry ? strlen(entry) + 1 : 1);
    key = tt_sc_mix(key, target ? target : "", target ? strlen(target) + 1 : 1);
    key = tt_sc_mix(key, &f1, sizeof f1);
    key = tt_sc_mix(key, &f2, sizeof f2);
    /* Keep the original macro list for the compiler. Use a new key for
     * these shaders because old entries were compiled without their macros. */
    for (const D3D_SHADER_MACRO *macro = defs; macro && macro->Name; ++macro) {
        const char *value = macro->Definition;
        key = tt_sc_mix(key, macro->Name, strlen(macro->Name) + 1);
        key = tt_sc_mix(key, value ? "V" : "N", 1);
        if (value) key = tt_sc_mix(key, value, strlen(value) + 1);
    }
    if ((f1 & D3DCOMPILE_DEBUG) && name) key = tt_sc_mix(key, name, strlen(name) + 1);
    cached = !inc && code && s_d3dcreateblob && tt_sc_path(key, path, sizeof path / sizeof path[0]);
    if (cached) {   /* compiled before? */
        HANDLE fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            DWORD sz = GetFileSize(fh, NULL), got = 0;
            ID3DBlob *b = NULL;
            if (sz > 32 && sz < (64u << 20) && SUCCEEDED(s_d3dcreateblob(sz, &b))) {
                unsigned char *bytes = b->lpVtbl->GetBufferPointer(b);
                if (ReadFile(fh, bytes, sz, &got, NULL) && got == sz &&
                    !memcmp(bytes, "DXBC", 4)) {
                    DWORD declared_size;
                    memcpy(&declared_size, bytes + 24, sizeof declared_size); /* DXBC container size */
                    if (declared_size == sz) {
                        CloseHandle(fh);
                        *code = b;
                        if (err) *err = NULL;
                        if (log_cache) fprintf(stderr, "  [SHADERCACHE] hit %s %s\n", name ? name : "", entry ? entry : "");
                        if (shader_start) s_stall_shader_ticks += tt_stall_clock() - shader_start;
                        return S_OK;
                    }
                }
                b->lpVtbl->Release(b);
            }
            CloseHandle(fh);
        }
    }
    long long compile_start = tt_stall_clock();
    hr = s_d3dcompile(src, n, name, defs, inc, entry, target, f1, f2, code, err);
    if (compile_start) {
        s_stall_compile_ticks += tt_stall_clock() - compile_start;
        ++s_stall_shader_misses;
    }
    if (log_cache) {
        LARGE_INTEGER end, frequency;
        QueryPerformanceCounter(&end);
        QueryPerformanceFrequency(&frequency);
        fprintf(stderr, "  [SHADERCACHE] compile %s %s %.3f ms (0x%08lx)\n",
                name ? name : "", entry ? entry : "", 1000.0 * (end.QuadPart - start.QuadPart) / frequency.QuadPart,
                (unsigned long)hr);
    }
    if (cached && SUCCEEDED(hr) && *code) {   /* kept for next time (written aside, then put in place) */
        wchar_t tmp[MAX_PATH + 80];
        HANDLE fh;
        DWORD put = 0, sz = (DWORD)(*code)->lpVtbl->GetBufferSize(*code);
        _snwprintf(tmp, sizeof tmp / sizeof tmp[0], L"%ls.%lu.%lu.tmp", path,
                   (unsigned long)GetCurrentProcessId(), (unsigned long)GetCurrentThreadId());
        tmp[sizeof tmp / sizeof tmp[0] - 1] = 0;
        fh = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (fh != INVALID_HANDLE_VALUE) {
            BOOL ok = WriteFile(fh, (*code)->lpVtbl->GetBufferPointer(*code), sz, &put, NULL) && put == sz;
            CloseHandle(fh);
            if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
                if (log_cache) fprintf(stderr, "  [SHADERCACHE] could not publish %ls\n", path);
                DeleteFileW(tmp);
            }
        } else if (log_cache) fprintf(stderr, "  [SHADERCACHE] could not write %ls\n", tmp);
    }
    if (shader_start) s_stall_shader_ticks += tt_stall_clock() - shader_start;
    return hr;
}
#define D3DCompile tt_D3DCompile
#endif
