/*
 * Direct3D 11 renderer for the pushbuffer executor, from The Two Towers
 * Recompiled (github.com/Gumpolas/TooTawersRecomp, commit 81d11ad, MIT;
 * "The Two Towers Recompiled contributors", on xboxrecomp 0.12.0 by sp00nz,
 * MIT). The files are kept as they are in gpu_tt/ with their licences; this
 * unit compiles them as one module beside our v0.16 executor.
 *
 * Split of work (hybrid):
 *   - nv2a_pb_exec.c (v0.16) keeps everything that synchronises the title
 *     with the GPU: the semaphore, the KickOff latch (subch 5 0x0310), the
 *     NOP swap interval, the flip methods, the flip hold and frame counters.
 *   - Every other method is handed to tt_pb_exec_method(), which draws with
 *     Direct3D 11 (vertex programs and combiners on the GPU).
 *   - At FLIP_STALL v0.16 calls nv2a_gpu_tt_present() instead of copying the
 *     guest framebuffer to the window.
 *
 * RECOMP_RENDERER=software (or a machine without D3D 11_0) leaves the v0.16
 * software path exactly as before.
 */
#if defined(_WIN32)

#ifdef _MSC_VER
/* The Two Towers builds with clang/MinGW; these are its only GNU spellings. */
#define __attribute__(x)
#define typeof __typeof__
#pragma warning(disable : 4013 4018 4024 4047 4057 4100 4101 4113 4127 4133 4189 4204 4244 4245 4267 4305 4389 4456 4457 4459 4701 4703 4706)
#endif

/* Our executor owns these two names; theirs become tt_*. */
#define nv2a_pb_exec_method tt_pb_exec_method
#define nv2a_pb_exec_report tt_pb_exec_report

#include "gpu_tt/kernel/nv2a_pb_exec.c"

/* (Claude, Jin'ha 5 h) Game-side shadow trace (src/sombras.c in obiwan-claude-completo).
 * A game without it still links: MSVC takes the empty stub. */
void obiwan_ShadowTraceFlip(void);
void nv2a_ShadowTraceFlip_none(void) {}
#ifdef _MSC_VER
#pragma comment(linker, "/alternatename:obiwan_ShadowTraceFlip=nv2a_ShadowTraceFlip_none")
#endif

#undef nv2a_pb_exec_method
#undef nv2a_pb_exec_report

/* Claude completo-4: RECOMP_CAPTURA_FRAME=1 (or =<folder>), off by default.
 * Turns on the frame inspector that is already here (F12 in the game window,
 * see fb_present.c; F9 still works but also toggles MKB's mouse capture:
 * the next frame's draws as [FDRAW]/[FSTAGE] lines in the log, every texture
 * stage's registers, and the finished picture as inspect-<pid>-<frame>.bmp)
 * by giving it a folder: RECOMP_GPU_INSPECT_DIR, read by fb_present.c at the
 * key press and by nv2a_d3d11.inc when it writes the picture. With =1 the
 * folder is %LOCALAPPDATA%\ObiWanRecomp-dev\capturas. An explicit
 * RECOMP_GPU_INSPECT_DIR wins. */
static void captura_frame_setup(void)
{
    const wchar_t *v = _wgetenv(L"RECOMP_CAPTURA_FRAME");
    wchar_t dir[600];
    if (!v || !v[0] || !wcscmp(v, L"0") || _wgetenv(L"RECOMP_GPU_INSPECT_DIR")) return;
    if (!wcscmp(v, L"1")) {
        const wchar_t *la = _wgetenv(L"LOCALAPPDATA");
        if (!la) return;
        _snwprintf(dir, 600, L"%ls\\ObiWanRecomp-dev", la); dir[599] = 0;
        CreateDirectoryW(dir, NULL);
        _snwprintf(dir, 600, L"%ls\\ObiWanRecomp-dev\\capturas", la);
    } else _snwprintf(dir, 600, L"%ls", v);
    dir[599] = 0;
    CreateDirectoryW(dir, NULL);
    if (_wputenv_s(L"RECOMP_GPU_INSPECT_DIR", dir) == 0)
        fprintf(stderr, "  [CAPTURA] frame capture ready: F12 in the game window captures the next frame "
                        "(draw list in this log, picture in %s)\n",
                wcscmp(v, L"1") ? "the RECOMP_CAPTURA_FRAME folder" : "%LOCALAPPDATA%\\ObiWanRecomp-dev\\capturas");
}

/* 1: the Direct3D 11 renderer draws. Decided once, at the first method. */
int nv2a_gpu_tt_active(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_RENDERER");
        on = (e && !_stricmp(e, "software")) ? 0 : gpu_on();
        fprintf(stderr, "  [GPU-TT] renderer: %s\n",
                on ? "Direct3D 11 (The Two Towers Recompiled)" : "software (v0.16)");
        fflush(stderr);
        if (on) captura_frame_setup();
    }
    return on;
}

/* A method this executor keeps (a flip, the semaphore, ...): what TT would
 * do before it -- send the draws it has gathered. */
void nv2a_gpu_tt_note(uint32_t subch, uint32_t method, uint32_t param)
{
    if (pb_note_change1(subch, method, param)) {
        PTF_WHY(PTF_NOTE);
        gpu_mb_flush();
    }
}

extern int xbox_FramebufferTakeGpuInspect(void);
extern void xbox_TitleClockHold(int on);   /* kernel_hal.c, RECOMP_FIX_CAPTURA_PAUSA */
extern int xbox_RecompFix(const char *name);

/* (Claude completo-9) pushbuffer segments the title kicked off (xbox_memory_layout.c) */
volatile long g_pb_segments;

extern long xbox_GpuWaitCount(void);

static void gpu_stall_frame(unsigned frame)
{
    if (!tt_stall_trace_on()) return;
    extern volatile long long g_perf_rt_ticks;
    extern long long g_perf_rt_begin;
    static LARGE_INTEGER frequency;
    static long long previous, previous_walk, previous_present;
    static long previous_wait;
    if (!frequency.QuadPart) QueryPerformanceFrequency(&frequency);
    long long now = tt_stall_clock();
    long long walk = g_perf_rt_ticks + (g_perf_rt_begin ? now - g_perf_rt_begin : 0);
    long long present = g_perf_present_ticks;
    long wait = xbox_GpuWaitCount();
    double ms = 1000.0 / frequency.QuadPart;
    if (previous && (now - previous) * ms >= 100.0)
        fprintf(stderr, "  [GPUSTALL] frame %u %.2f ms walk_inclusive %.2f shader_total %.2f compile %.2f (%u calls) map %.2f vertex_wait %.2f present_and_cap %.2f title_gpu_waits %ld\n",
                frame, (now - previous) * ms, (walk - previous_walk) * ms,
                s_stall_shader_ticks * ms, s_stall_compile_ticks * ms, s_stall_shader_misses,
                g_stall_map_ticks * ms, g_stall_vertex_wait_ticks * ms,
                (present - previous_present) * ms, wait - previous_wait);
    previous = now;
    previous_walk = walk;
    previous_present = present;
    previous_wait = wait;
    g_stall_map_ticks = g_stall_vertex_wait_ticks = s_stall_shader_ticks = s_stall_compile_ticks = 0;
    s_stall_shader_misses = 0;
}

static void gpu_report_timing(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        const char *e = getenv("RECOMP_GPU_TIMING");
        enabled = e && e[0] == '1';
    }
    if (!enabled) return;
    extern volatile long long g_perf_rt_ticks;
    static LARGE_INTEGER first, hz;
    static long long walks, present;
    static unsigned frames, draws, native_draws;
    static long segs;
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    if (!first.QuadPart) {
        QueryPerformanceFrequency(&hz);
        first = now;
        walks = g_perf_rt_ticks;
        present = g_perf_present_ticks;
        draws = s_3d.batches;
        native_draws = g_hwvp_stat_hw;
        segs = g_pb_segments;
        return;
    }
    ++frames;
    if (now.QuadPart - first.QuadPart < hz.QuadPart) return;
    double ms_per_tick = 1000.0 / (double)hz.QuadPart;
    static uint32_t packed_draws;
    fprintf(stderr, "  [PORTPERF] pid %lu ms %.1f frames %u batch %u hwvp %u walk_ms %.2f present_ms %.2f segs %ld cmp_draws %u\n",
            (unsigned long)GetCurrentProcessId(), (now.QuadPart - first.QuadPart) * ms_per_tick, frames,
            s_3d.batches - draws, g_hwvp_stat_hw - native_draws, (g_perf_rt_ticks - walks) * ms_per_tick,
            (g_perf_present_ticks - present) * ms_per_tick, g_pb_segments - segs, g_hwvp_stat_packed - packed_draws);
    packed_draws = g_hwvp_stat_packed;
    {   /* (Claude completo-7) RECOMP_PERFRT=1: the render thread's draw phases. Their
         * [PERFRT] line lives in NV097_FLIP_STALL, which this title never sends, so the
         * counters were gathered and never shown. ms per second, rdtsc calibrated against
         * the performance counter over the same second. */
        static unsigned long long tsc0;
        static unsigned joined, sent;
        unsigned long long tsc = __rdtsc();
        if (g_pt_on > 0 && tsc0) {
            double f = (now.QuadPart - first.QuadPart) * ms_per_tick / (double)(tsc - tsc0);
            fprintf(stderr, "  [PORTPERF-RT] ms/s: setup %.1f targets %.1f index_map %.1f fetch %.1f transform %.1f raw %.1f vpconst %.1f stages %.1f (tex %.1f) submit %.1f batch %.1f flush %.1f consts %.1f inline %.1f index_packets %.1f; raw draws %u old draws %u; merged %u submissions %u\n",
                    g_pt[PT_SETUP] * f, g_pt[PT_TARGETS] * f, g_pt[PT_WALK] * f, g_pt[PT_FETCH] * f, g_pt[PT_TRANSFORM] * f, g_pt[PT_RAW] * f,
                    g_pt[PT_VPC] * f, g_pt[PT_STAGES] * f, g_pt[PT_TEX] * f, g_pt[PT_SUBMIT] * f, g_pt[PT_BATCH] * f,
                    g_pt[PT_FLUSH] * f, g_pt[PT_CONSTS] * f, g_pt[PT_INLINE] * f, g_pt[PT_INDICES] * f,
                    g_pt_raw_n, g_pt_old_n, g_mb_joined >= joined ? g_mb_joined - joined : g_mb_joined,
                    g_mb_sent >= sent ? g_mb_sent - sent : g_mb_sent);
            memset(g_pt, 0, sizeof g_pt); g_pt_raw_n = g_pt_old_n = 0;
            pt_why_report(stderr);
            {   extern void nv2a_pk_report(FILE *f, double ms_per_tick);   /* nv2a_pb_scan.c */
                nv2a_pk_report(stderr, f); }
        }
        joined = g_mb_joined;
        sent = g_mb_sent;
        tsc0 = tsc;
    }
    first = now;
    frames = 0;
    walks = g_perf_rt_ticks;
    present = g_perf_present_ticks;
    draws = s_3d.batches;
    native_draws = g_hwvp_stat_hw;
    segs = g_pb_segments;
}

/* ---------------------------------------------------------------------
 * Claude completo-4: RECOMP_FRAMETIME=1 (a measure, off by default).
 *
 * One CSV row per presented frame, a [FRAMETIME] summary every 10 s and,
 * at the first frame, what the window and the monitor are. The relaunched
 * process inherits the environment (kernel_bridge.c, CreateProcessW with a
 * NULL environment), so it measures too; each process writes its own file,
 * named by its pid.
 *
 * Columns: frame, t_ms (since the first frame), dt_ms (since the last
 * present returned), vblanks (60 Hz guest vblanks in that time), walk_ms
 * (pushbuffer walking, g_perf_rt_ticks), present_ms (frame_limit + Present),
 * gate_ms (dispatch gate held; -1 unless RECOMP_GATE_STATS=1), gpu_waits
 * (title waits on the GPU), input_ms (the first pad change the game read
 * since the last frame, to this present returning: a lower bound of input
 * latency -- the display's scan-out is not in it; -1 with no change), and
 * the title's last swap NOP (interval 1..3, immediate 0/1).
 * RECOMP_FRAMETIME_DIR=<folder> chooses where; otherwise
 * %LOCALAPPDATA%\ObiWanRecomp-dev\logs.
 * --------------------------------------------------------------------- */
#include <dwmapi.h>
extern uint32_t xbox_VblankCount(void);
extern long long xbox_GateHeldTotalNs(void);
extern volatile LONG64 g_input_change_qpc;
extern volatile uint32_t g_nv2a_last_swap;

static int ft_on(void)
{
    static int on = -1;
    if (on < 0) {
        const char *e = getenv("RECOMP_FRAMETIME");
        on = e && e[0] && strcmp(e, "0") != 0;
    }
    return on;
}

#define FT_WIN 16384
static FILE *ft_csv;
static double ft_ms;                       /* ms per QPC tick */
static LARGE_INTEGER ft_first, ft_prev, ft_win_t;
static uint32_t ft_vbl_prev, ft_win_vbl;
static long long ft_walk_prev, ft_pres_prev, ft_gate_prev;
static long ft_wait_prev;
static unsigned ft_n;
static float ft_win_dt[FT_WIN];
static unsigned ft_win_n, ft_win_over33, ft_win_over50;
static double ft_win_walk, ft_win_pres, ft_win_gate, ft_in_sum;
static float ft_in_max;
static unsigned ft_in_n, ft_win_wait;

static void ft_say(const char *line)
{
    fprintf(stderr, "  [FRAMETIME] %s\n", line);
    if (ft_csv) fprintf(ft_csv, "# %s\n", line);
}

static void ft_open(void)
{
    wchar_t dir[600], path[700];
    const wchar_t *d = _wgetenv(L"RECOMP_FRAMETIME_DIR");
    SYSTEMTIME st;
    if (d && d[0]) {
        _snwprintf(dir, 600, L"%ls", d);
    } else {
        const wchar_t *la = _wgetenv(L"LOCALAPPDATA");
        if (!la) return;
        _snwprintf(dir, 600, L"%ls\\ObiWanRecomp-dev", la);
        CreateDirectoryW(dir, NULL);
        _snwprintf(dir, 600, L"%ls\\ObiWanRecomp-dev\\logs", la);
    }
    dir[599] = 0;
    CreateDirectoryW(dir, NULL);
    GetLocalTime(&st);
    _snwprintf(path, 700, L"%ls\\frametime-%lu-%04u%02u%02u-%02u%02u%02u.csv", dir,
               (unsigned long)GetCurrentProcessId(), st.wYear, st.wMonth, st.wDay,
               st.wHour, st.wMinute, st.wSecond);
    path[699] = 0;
    ft_csv = _wfopen(path, L"w");
    fprintf(stderr, "  [FRAMETIME] CSV %s: frametime-%lu-%04u%02u%02u-%02u%02u%02u.csv in %s\n",
            ft_csv ? "opened" : "could not be opened", (unsigned long)GetCurrentProcessId(),
            st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
            (d && d[0]) ? "RECOMP_FRAMETIME_DIR" : "%LOCALAPPDATA%\\ObiWanRecomp-dev\\logs");
}

/* What the picture goes out to: monitor, refresh, window or full screen,
 * the swap chain, and what DXGI and DWM say about timing. */
static void ft_display(void)
{
    char l[512];
    HWND h = g_sc_hwnd;
    HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW mi;
    DEVMODEW dm;
    RECT wr = { 0 }, cr = { 0 };
    memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
    GetMonitorInfoW(mon, (MONITORINFO *)&mi);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
        snprintf(l, sizeof l, "monitor %ls: %lux%lu at %lu Hz (EnumDisplaySettings), %lu bits, primary %s",
                 mi.szDevice, dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, dm.dmBitsPerPel,
                 (mi.dwFlags & MONITORINFOF_PRIMARY) ? "yes" : "no");
        ft_say(l);
    }
    GetWindowRect(h, &wr); GetClientRect(h, &cr);
    {
        LONG style = GetWindowLongW(h, GWL_STYLE);
        int covers = wr.left <= mi.rcMonitor.left && wr.top <= mi.rcMonitor.top
                     && wr.right >= mi.rcMonitor.right && wr.bottom >= mi.rcMonitor.bottom;
        BOOL fs = FALSE;
        if (g_sc) IDXGISwapChain_GetFullscreenState(g_sc, &fs, NULL);
        snprintf(l, sizeof l, "window: %s; client area %ldx%ld; window %ld,%ld-%ld,%ld; monitor %ld,%ld-%ld,%ld",
                 fs ? "exclusive full screen (DXGI)"
                    : (covers && !(style & WS_CAPTION)) ? "borderless window covering the monitor" : "window",
                 cr.right - cr.left, cr.bottom - cr.top, wr.left, wr.top, wr.right, wr.bottom,
                 mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right, mi.rcMonitor.bottom);
        ft_say(l);
    }
    {
        typedef HRESULT (WINAPI *PFN_DGCTI)(HWND, DWM_TIMING_INFO *);
        HMODULE dm_dll = LoadLibraryW(L"dwmapi.dll");
        PFN_DGCTI f = dm_dll ? (PFN_DGCTI)(void *)GetProcAddress(dm_dll, "DwmGetCompositionTimingInfo") : NULL;
        DWM_TIMING_INFO ti;
        memset(&ti, 0, sizeof ti); ti.cbSize = sizeof ti;
        if (f && SUCCEEDED(f(NULL, &ti)) && ti.rateRefresh.uiDenominator) {
            LARGE_INTEGER fq; QueryPerformanceFrequency(&fq);
            snprintf(l, sizeof l, "DWM composition: %.3f Hz, period %.3f ms",
                     (double)ti.rateRefresh.uiNumerator / ti.rateRefresh.uiDenominator,
                     ti.qpcRefreshPeriod * 1000.0 / (double)fq.QuadPart);
        } else snprintf(l, sizeof l, "DWM composition: not available");
        ft_say(l);
    }
    if (g_sc) {
        IDXGIOutput *o = NULL;
        DXGI_SWAP_CHAIN_DESC sd;
        if (SUCCEEDED(IDXGISwapChain_GetContainingOutput(g_sc, &o)) && o) {
            DXGI_OUTPUT_DESC od;
            if (SUCCEEDED(IDXGIOutput_GetDesc(o, &od))) {
                snprintf(l, sizeof l, "DXGI output %ls: desktop %ld,%ld-%ld,%ld, rotation %d",
                         od.DeviceName, od.DesktopCoordinates.left, od.DesktopCoordinates.top,
                         od.DesktopCoordinates.right, od.DesktopCoordinates.bottom, (int)od.Rotation);
                ft_say(l);
            }
            IDXGIOutput_Release(o);
        }
        if (SUCCEEDED(IDXGISwapChain_GetDesc(g_sc, &sd))) {
            snprintf(l, sizeof l, "swap chain: %ux%u, %u buffers, effect %d (3 = flip sequential, 4 = flip discard), flags 0x%X%s",
                     sd.BufferDesc.Width, sd.BufferDesc.Height, sd.BufferCount, (int)sd.SwapEffect, sd.Flags,
                     (sd.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) ? " (tearing allowed)" : "");
            ft_say(l);
        }
    }
    {
        const char *fc = getenv("RECOMP_FRAME_CAP");
        snprintf(l, sizeof l, "present: sync interval %d (RECOMP_VSYNC%s), tearing %s, frame limit %d Hz (title) / RECOMP_FRAME_CAP %s, renderer %s",
                 g_vsync_on > 0 ? 1 : 0, g_vsync_on > 0 ? "=1" : " off", g_tear ? "allowed" : "off",
                 xbox_frame_cap_hz, fc ? fc : "unset", s_d3d11_vulkan ? "D3D11 on Vulkan (DXVK)" : "D3D11");
        ft_say(l);
    }
    ft_say("G-Sync/FreeSync: Windows gives a program no way to ask whether variable refresh is on; "
           "the dt_ms column shows it (with VRR on and vsync off, frames follow dt_ms without tearing)");
    if (ft_csv)
        fprintf(ft_csv, "frame,t_ms,dt_ms,vblanks,walk_ms,present_ms,gate_ms,gpu_waits,input_ms,swap_interval,swap_immediate\n");
}

static int ft_cmp(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

static float ft_pct(const float *s, unsigned n, double p)
{
    unsigned k = (unsigned)(p * n + 0.999999);   /* nearest rank */
    if (k < 1) k = 1;
    if (k > n) k = n;
    return s[k - 1];
}

static void ft_summary(LARGE_INTEGER now)
{
    static float sorted[FT_WIN];
    double secs = (now.QuadPart - ft_win_t.QuadPart) * ft_ms / 1000.0;
    uint32_t vbl = xbox_VblankCount();
    char l[640], gs[32], is[96];
    if (!ft_win_n || secs <= 0) return;
    memcpy(sorted, ft_win_dt, ft_win_n * sizeof sorted[0]);
    qsort(sorted, ft_win_n, sizeof sorted[0], ft_cmp);
    if (ft_win_gate < 0) snprintf(gs, sizeof gs, "n/a");
    else snprintf(gs, sizeof gs, "%.0f", ft_win_gate / secs);
    if (ft_in_n) snprintf(is, sizeof is, "mean %.1f ms max %.1f ms (%u changes)", ft_in_sum / ft_in_n, ft_in_max, ft_in_n);
    else snprintf(is, sizeof is, "no pad change");
    snprintf(l, sizeof l,
             "pid %lu %.1f s: %u frames (%.1f/s), frame ms p50 %.2f p90 %.2f p99 %.2f p99.9 %.2f max %.2f, "
             "over 33 ms %u, over 50 ms %u; vblanks %.2f/s (game clock vs real: %.1f%%); "
             "per second walk %.0f ms present %.0f ms gate %s ms gpu waits %u; input to present %s",
             (unsigned long)GetCurrentProcessId(), secs, ft_win_n, ft_win_n / secs,
             ft_pct(sorted, ft_win_n, 0.50), ft_pct(sorted, ft_win_n, 0.90), ft_pct(sorted, ft_win_n, 0.99),
             ft_pct(sorted, ft_win_n, 0.999), sorted[ft_win_n - 1], ft_win_over33, ft_win_over50,
             (vbl - ft_win_vbl) / secs, (vbl - ft_win_vbl) / secs / 60.0 * 100.0,
             ft_win_walk / secs, ft_win_pres / secs, gs, ft_win_wait, is);
    ft_say(l);
    if (ft_csv) fflush(ft_csv);
    fflush(stderr);
    ft_win_t = now; ft_win_vbl = vbl;
    ft_win_n = ft_win_over33 = ft_win_over50 = ft_win_wait = ft_in_n = 0;
    ft_win_walk = ft_win_pres = ft_in_sum = 0; ft_in_max = 0;
    ft_win_gate = xbox_GateHeldTotalNs() < 0 ? -1 : 0;
}

static void ft_frame(void)
{
    extern volatile long long g_perf_rt_ticks;
    LARGE_INTEGER now;
    uint32_t vbl = xbox_VblankCount(), sw = g_nv2a_last_swap;
    long long walk = g_perf_rt_ticks, pres = g_perf_present_ticks, gate = xbox_GateHeldTotalNs();
    long waits = xbox_GpuWaitCount();
    LONG64 chg = InterlockedExchange64(&g_input_change_qpc, 0);
    QueryPerformanceCounter(&now);
    if (!ft_first.QuadPart) {
        LARGE_INTEGER f; QueryPerformanceFrequency(&f);
        ft_ms = 1000.0 / (double)f.QuadPart;
        ft_first = ft_prev = ft_win_t = now;
        ft_vbl_prev = ft_win_vbl = vbl;
        ft_walk_prev = walk; ft_pres_prev = pres; ft_gate_prev = gate; ft_wait_prev = waits;
        ft_win_gate = gate < 0 ? -1 : 0;
        ft_open();
        ft_display();
        return;
    }
    {
        double dt = (now.QuadPart - ft_prev.QuadPart) * ft_ms;
        double wk = (walk - ft_walk_prev) * ft_ms, pr = (pres - ft_pres_prev) * ft_ms;
        double gt = gate < 0 ? -1.0 : (gate - ft_gate_prev) / 1e6;
        double in = chg ? (now.QuadPart - chg) * ft_ms : -1.0;
        long nw = waits - ft_wait_prev;
        ++ft_n;
        if (ft_csv)
            fprintf(ft_csv, "%u,%.3f,%.3f,%u,%.3f,%.3f,%.3f,%ld,%.3f,%u,%u\n", ft_n,
                    (now.QuadPart - ft_first.QuadPart) * ft_ms, dt, vbl - ft_vbl_prev, wk, pr, gt, nw, in,
                    sw ? (sw >> 5) & 7u : 0u, sw ? (sw >> 8) & 1u : 0u);
        if (ft_win_n < FT_WIN) ft_win_dt[ft_win_n++] = (float)dt;
        if (dt > 33.4) ft_win_over33++;
        if (dt > 50.0) ft_win_over50++;
        ft_win_walk += wk; ft_win_pres += pr; ft_win_wait += (unsigned)nw;
        if (gt >= 0 && ft_win_gate >= 0) ft_win_gate += gt;
        if (in >= 0) { ft_in_sum += in; ft_in_n++; if (in > ft_in_max) ft_in_max = (float)in; }
        if (ft_csv && (ft_n & 127) == 0) fflush(ft_csv);
    }
    ft_prev = now; ft_vbl_prev = vbl;
    ft_walk_prev = walk; ft_pres_prev = pres; ft_gate_prev = gate; ft_wait_prev = waits;
    if ((now.QuadPart - ft_win_t.QuadPart) * ft_ms >= 10000.0) ft_summary(now);
}

/* ---------------------------------------------------------------------
 * (Claude, 0.5.0) RECOMP_DIAG=1 (a measure, off by default; the launcher's
 * "Jugar y medir" turns it on through RECOMP_MEDIR).
 *
 * Says, once a second, what is holding the frame rate. FRAMETIME and PORTPERF
 * measure the render thread; what they cannot see is the rest: how busy the
 * graphics card really is, the title's own threads, and where the frame waits.
 * Here:
 *   - the render thread adds each presented frame to a one-second window
 *     (frame time, walk, frame limiter, Present, Map waits, vertex waits,
 *     shader compiles);
 *   - two GPU timestamps per frame (after Present, before the next Present)
 *     and how many frames the GPU still has not finished, read without making
 *     the driver flush;
 *   - a thread of its own, once a second, reads every thread's CPU time
 *     (GetThreadTimes), the process's and the machine's, and the video memory
 *     in use, names the threads (xbox_DiagNameSelf, else the module they
 *     started in), and writes one [DIAG] line with the verdict
 *     (src/kernel/diag_veredicto.h). [DIAG-CFG] and [DIAG-ENV], once, say what
 *     the frame is being drawn with.
 * The launcher turns the lines into a report when the session ends
 * (tools/obiwan_informe.h). Off: diag_frame and the two GPU hooks return at
 * once, and no thread is started.
 * --------------------------------------------------------------------- */
#include <tlhelp32.h>
#include "diag_veredicto.h"

#define DG_MAXF 4096
typedef struct DgWin {
    unsigned frames, n, over33, over50, gpu_n, cola_n;
    double walk, cap, pres, map, vwait, comp, gpu, cola, max;
    float dt[DG_MAXF];
} DgWin;
static DgWin dg_acc;   /* this second so far, under dg_lock */
static SRWLOCK dg_lock = SRWLOCK_INIT;
static int dg_hz;           /* the monitor's refresh, from [DIAG-CFG] */
static int dg_one_core;     /* the title's threads share one core */

#define DG_NAMES 96
static struct { volatile DWORD tid; char name[24]; } dg_names[DG_NAMES];
static volatile LONG dg_names_n, dg_title_n;

void xbox_DiagNameSelf(const char *name)
{
    LONG i;
    char b[24];
    if (!tt_diag_on()) return;
    if (!name) { snprintf(b, sizeof b, "juego-%ld", InterlockedIncrement(&dg_title_n)); name = b; }
    i = InterlockedIncrement(&dg_names_n) - 1;
    if (i >= DG_NAMES) return;
    snprintf(dg_names[i].name, sizeof dg_names[i].name, "%s", name);
    MemoryBarrier();
    dg_names[i].tid = GetCurrentThreadId();
    /* (Claude, 0.5.6) Also the Windows thread name, which [IO-SLOW]
     * (kernel_file.c) reads back without linking to this file, and which
     * the crash report and debuggers show. Only with RECOMP_DIAG on. */
    {
        typedef HRESULT (WINAPI *PFN_STD)(HANDLE, PCWSTR);
        static PFN_STD std_fn;
        static volatile LONG std_loaded;
        WCHAR w[24];
        if (!std_loaded) {
            std_fn = (PFN_STD)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription");
            MemoryBarrier();
            InterlockedExchange(&std_loaded, 1);
        }
        if (std_fn && MultiByteToWideChar(CP_UTF8, 0, dg_names[i].name, -1, w, 24) > 0)
            std_fn(GetCurrentThread(), w);
    }
}

/* GPU timestamps: a small ring, so the GPU may be a few frames behind. */
#define DG_Q 8
static ID3D11Query *dg_qd[DG_Q], *dg_q0[DG_Q], *dg_q1[DG_Q];
static ID3D11Device *dg_qdev;
static unsigned dg_qhead, dg_qtail;
static int dg_qopen, dg_qbroken;

static void dg_q_release(void)
{
    int i;
    for (i = 0; i < DG_Q; i++) {
        if (dg_qd[i]) ID3D11Query_Release(dg_qd[i]);
        if (dg_q0[i]) ID3D11Query_Release(dg_q0[i]);
        if (dg_q1[i]) ID3D11Query_Release(dg_q1[i]);
        dg_qd[i] = dg_q0[i] = dg_q1[i] = NULL;
    }
    dg_qhead = dg_qtail = 0;
    dg_qopen = 0;
}

static int dg_q_ready(void)
{
    if (!g_dev || !g_ctx || dg_qbroken) return 0;
    if (dg_qdev != g_dev) {
        D3D11_QUERY_DESC d;
        int i, ok = 1;
        dg_q_release();
        dg_qdev = g_dev;
        memset(&d, 0, sizeof d);
        for (i = 0; i < DG_Q && ok; i++) {
            d.Query = D3D11_QUERY_TIMESTAMP_DISJOINT;
            ok = SUCCEEDED(ID3D11Device_CreateQuery(g_dev, &d, &dg_qd[i]));
            d.Query = D3D11_QUERY_TIMESTAMP;
            ok = ok && SUCCEEDED(ID3D11Device_CreateQuery(g_dev, &d, &dg_q0[i]));
            ok = ok && SUCCEEDED(ID3D11Device_CreateQuery(g_dev, &d, &dg_q1[i]));
        }
        if (!ok) {
            fprintf(stderr, "  [DIAG] GPU timestamps not available: gpu= and cola= stay '-'\n");
            dg_q_release();
            dg_qbroken = 1;
            return 0;
        }
    }
    return 1;
}

/* After Present: the next frame's first command. */
static void diag_gpu_begin(void)
{
    unsigned s;
    if (!tt_diag_on() || dg_qopen || !dg_q_ready()) return;
    if (dg_qhead - dg_qtail >= DG_Q) return;   /* the GPU is DG_Q frames behind: skip one */
    s = dg_qhead % DG_Q;
    ID3D11DeviceContext_Begin(g_ctx, (ID3D11Asynchronous *)dg_qd[s]);
    ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)dg_q0[s]);
    dg_qopen = 1;
}

/* Before the limiter and Present: the frame's last command, then whatever
 * results are already in. DONOTFLUSH: reading them must not change what it
 * measures. */
static void diag_gpu_end(void)
{
    double span = 0;
    unsigned got = 0, behind;
    if (!tt_diag_on() || !dg_q_ready()) return;
    if (dg_qopen) {
        unsigned s = dg_qhead % DG_Q;
        ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)dg_q1[s]);
        ID3D11DeviceContext_End(g_ctx, (ID3D11Asynchronous *)dg_qd[s]);
        dg_qhead++;
        dg_qopen = 0;
    }
    while (dg_qtail != dg_qhead) {
        unsigned s = dg_qtail % DG_Q;
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dj;
        UINT64 t0 = 0, t1 = 0;
        if (ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)dg_qd[s], &dj, sizeof dj,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) break;
        if (ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)dg_q0[s], &t0, sizeof t0,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(g_ctx, (ID3D11Asynchronous *)dg_q1[s], &t1, sizeof t1,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) break;
        if (!dj.Disjoint && dj.Frequency && t1 >= t0) {
            span += (double)(t1 - t0) * 1000.0 / (double)dj.Frequency;
            got++;
        }
        dg_qtail++;
    }
    /* Frames older than the one just ended that the GPU has not finished. */
    behind = dg_qhead - dg_qtail;
    if (behind) behind--;
    AcquireSRWLockExclusive(&dg_lock);
    {
        DgWin *w = &dg_acc;
        w->gpu += span;
        w->gpu_n += got;
        w->cola += behind;
        w->cola_n++;
    }
    ReleaseSRWLockExclusive(&dg_lock);
}

static void dg_utf8(const wchar_t *w, char *out, int n)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, n, NULL, NULL)) snprintf(out, (size_t)n, "?");
    out[n - 1] = 0;
}

/* What the frame is drawn with, once. */
static void diag_cfg(void)
{
    char gpu[160] = "?", mode[48] = "?";
    unsigned long vram = 0, mw = 0, mh = 0, mhz = 0;
    unsigned sw = 0, shh = 0;
    SYSTEM_INFO si;
    const char *fc = getenv("RECOMP_FRAME_CAP");
    {
        IDXGIDevice *dd = NULL;
        IDXGIAdapter *ad = NULL;
        DXGI_ADAPTER_DESC ds;
        if (g_dev && SUCCEEDED(ID3D11Device_QueryInterface(g_dev, &IID_IDXGIDevice, (void **)&dd)) && dd) {
            if (SUCCEEDED(IDXGIDevice_GetAdapter(dd, &ad)) && ad) {
                if (SUCCEEDED(IDXGIAdapter_GetDesc(ad, &ds))) {
                    dg_utf8(ds.Description, gpu, sizeof gpu);
                    vram = (unsigned long)(ds.DedicatedVideoMemory >> 20);
                }
                IDXGIAdapter_Release(ad);
            }
            IDXGIDevice_Release(dd);
        }
    }
    {
        HWND h = g_sc_hwnd;
        HMONITOR mon = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
        MONITORINFOEXW mi;
        DEVMODEW dm;
        RECT wr = { 0 };
        BOOL fs = FALSE;
        memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
        memset(&dm, 0, sizeof dm); dm.dmSize = sizeof dm;
        if (GetMonitorInfoW(mon, (MONITORINFO *)&mi) &&
            EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm)) {
            mw = dm.dmPelsWidth; mh = dm.dmPelsHeight; mhz = dm.dmDisplayFrequency;
        }
        if (g_sc) IDXGISwapChain_GetFullscreenState(g_sc, &fs, NULL);
        if (h) GetWindowRect(h, &wr);
        snprintf(mode, sizeof mode, "%s",
                 fs ? "exclusiva" :
                 (h && wr.left <= mi.rcMonitor.left && wr.top <= mi.rcMonitor.top &&
                  wr.right >= mi.rcMonitor.right && wr.bottom >= mi.rcMonitor.bottom &&
                  !(GetWindowLongW(h, GWL_STYLE) & WS_CAPTION)) ? "sin-bordes" : "ventana");
        if (g_sc) {
            DXGI_SWAP_CHAIN_DESC sd;
            if (SUCCEEDED(IDXGISwapChain_GetDesc(g_sc, &sd))) { sw = sd.BufferDesc.Width; shh = sd.BufferDesc.Height; }
        }
    }
    {
        const char *c = getenv("RECOMP_GUEST_CPUS"), *l = getenv("RECOMP_GUEST_LOCK");
        dg_one_core = (c && c[0] && _stricmp(c, "all") != 0) || (l && l[0] == '1');
    }
    dg_hz = (int)mhz;
    GetSystemInfo(&si);
    fprintf(stderr, "  [DIAG-CFG] pid=%lu gpu=\"%s\" vram_mb=%lu interna=%ux%u msaa=%d aniso=%d escala=%.2f "
                    "aspecto=%.3f vsync=%d tearing=%d tope_titulo=%d frame_cap=%s ventana=%s monitor=%lux%lu@%lu "
                    "swap=%ux%u nucleos=%lu un_nucleo=%d dxvk=%d\n",
            (unsigned long)GetCurrentProcessId(), gpu, vram, RSX_(640, 640, 480), RSY_(480, 640, 480), g_msaa,
            g_aniso, xbox_GfxScaleF(), g_aspect, g_vsync_on > 0 ? 1 : 0, g_tear ? 1 : 0, xbox_frame_cap_hz,
            fc ? fc : "-", mode, mw, mh, mhz, sw, shh, (unsigned long)si.dwNumberOfProcessors, dg_one_core,
            s_d3d11_vulkan ? 1 : 0);
    {   /* The settings as the launcher passed them. A value that looks like a
         * folder is left out: the report is meant to be shared. */
        wchar_t *env = GetEnvironmentStringsW(), *p;
        char line[2048], item[160];
        size_t k = 0;
        line[0] = 0;
        for (p = env; p && *p; p += wcslen(p) + 1) {
            char v[128];
            const wchar_t *eq;
            int n;
            if (wcsncmp(p, L"RECOMP_", 7) != 0 || !(eq = wcschr(p, L'='))) continue;
            dg_utf8(eq + 1, v, sizeof v);
            if (strchr(v, '\\') || strchr(v, '/') || strchr(v, ':')) snprintf(v, sizeof v, "<ruta>");
            n = snprintf(item, sizeof item, " %.*ls=%s", (int)(eq - p - 7), p + 7, v);
            if (n > 0 && k + (size_t)n < sizeof line) { memcpy(line + k, item, (size_t)n + 1); k += (size_t)n; }
        }
        if (env) FreeEnvironmentStringsW(env);
        fprintf(stderr, "  [DIAG-ENV]%s\n", line);
    }
    fflush(stderr);
}

typedef struct DgThread {
    DWORD tid;
    HANDLE h;
    unsigned long long cpu;   /* kernel + user, 100 ns */
    int seen, fresh;
    char fallback[40];
    double pct;
} DgThread;

static void dg_thread_fallback_name(DgThread *t)
{
    typedef HRESULT (WINAPI *PFN_GTD)(HANDLE, PWSTR *);
    typedef LONG (WINAPI *PFN_NQIT)(HANDLE, int, PVOID, ULONG, PULONG);
    static PFN_GTD gtd;
    static PFN_NQIT nqit;
    static int loaded;
    PWSTR desc = NULL;
    void *start = NULL;
    HMODULE mod = NULL;
    if (!loaded) {
        loaded = 1;
        gtd = (PFN_GTD)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription");
        nqit = (PFN_NQIT)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationThread");
    }
    snprintf(t->fallback, sizeof t->fallback, "hilo-%lu", (unsigned long)t->tid);
    if (gtd && SUCCEEDED(gtd(t->h, &desc)) && desc) {
        if (desc[0]) dg_utf8(desc, t->fallback, sizeof t->fallback);
        LocalFree(desc);
        if (strncmp(t->fallback, "hilo-", 5) != 0) return;
    }
    /* 9 = ThreadQuerySetWin32StartAddress: the module the thread started in */
    if (nqit && nqit(t->h, 9, &start, sizeof start, NULL) == 0 && start &&
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)start, &mod) && mod) {
        wchar_t path[MAX_PATH];
        if (mod == GetModuleHandleW(NULL))
            snprintf(t->fallback, sizeof t->fallback, "exe+%lx",
                     (unsigned long)((uintptr_t)start - (uintptr_t)mod));
        else if (GetModuleFileNameW(mod, path, MAX_PATH)) {
            const wchar_t *b = wcsrchr(path, L'\\');
            dg_utf8(b ? b + 1 : path, t->fallback, sizeof t->fallback);
        }
    }
}

static const char *dg_thread_name(const DgThread *t)
{
    LONG n = dg_names_n, i;
    if (n > DG_NAMES) n = DG_NAMES;
    for (i = n - 1; i >= 0; i--)
        if (dg_names[i].tid == t->tid) return dg_names[i].name;
    return t->fallback;
}

static unsigned long long dg_ft(FILETIME f) { return ((unsigned long long)f.dwHighDateTime << 32) | f.dwLowDateTime; }

typedef struct { char name[40]; double pct; int n; } DgGroup;

static int dg_group_cmp(const void *a, const void *b)
{
    double x = ((const DgGroup *)a)->pct, y = ((const DgGroup *)b)->pct;
    return x > y ? -1 : x < y;
}

#define DG_MAXTH 512
static DWORD WINAPI dg_thread(LPVOID unused)
{
    static DgThread th[DG_MAXTH];
    static DgGroup grp[DG_MAXTH];
    static float sorted[DG_MAXF];
    static DgWin w;
    int nth = 0;
    LARGE_INTEGER hz, prev, now;
    FILETIME a, b, k, u;
    unsigned long long proc0 = 0, sidle0 = 0, sk0 = 0, su0 = 0;
    long waits0 = xbox_GpuWaitCount();
    uint32_t vbl0 = xbox_VblankCount();
    long long gate0 = xbox_GateHeldTotalNs();
    IDXGIAdapter3 *a3 = NULL;
    ID3D11Device *a3_dev = NULL;
    double t_total = 0;
    (void)unused;
    xbox_DiagNameSelf("diag");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&prev);
    if (GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) proc0 = dg_ft(k) + dg_ft(u);
    if (GetSystemTimes(&a, &k, &u)) { sidle0 = dg_ft(a); sk0 = dg_ft(k); su0 = dg_ft(u); }
    for (;;) {
        DiagSeg s;
        double secs, frames;
        int i, ng = 0;
        char hilos[512], line[1400];
        size_t hk = 0;
        Sleep(1000);
        QueryPerformanceCounter(&now);
        secs = (double)(now.QuadPart - prev.QuadPart) / (double)hz.QuadPart;
        prev = now;
        if (secs <= 0) continue;
        t_total += secs;
        AcquireSRWLockExclusive(&dg_lock);
        memcpy(&w, &dg_acc, sizeof w);
        memset(&dg_acc, 0, sizeof dg_acc);
        ReleaseSRWLockExclusive(&dg_lock);

        diag_seg_vacio(&s);
        s.t = t_total;
        frames = w.frames;
        s.fps = frames / secs;
        if (w.n) {
            memcpy(sorted, w.dt, w.n * sizeof sorted[0]);
            qsort(sorted, w.n, sizeof sorted[0], ft_cmp);
            s.p50 = ft_pct(sorted, w.n, 0.50);
            s.p99 = ft_pct(sorted, w.n, 0.99);
            s.max = w.max;
            s.h33 = w.over33;
            s.h50 = w.over50;
        }
        if (frames > 0) {
            if (gpu_diag_timers()) {
                s.walk = w.walk / frames;
                s.cap = w.cap / frames;
                s.pres = (w.pres - w.cap) / frames;
                if (s.pres < 0) s.pres = 0;
            }
            if (tt_stall_trace_on()) {
                s.map = w.map / frames;
                s.vwait = w.vwait / frames;
                s.comp = w.comp / frames;
            }
            if (w.gpu_n) s.gpu = w.gpu / w.gpu_n;
            if (w.cola_n) s.cola = w.cola / w.cola_n;
        }

        /* every thread of the process, by CPU time over the second */
        for (i = 0; i < nth; i++) th[i].seen = 0;
        {
            HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
            THREADENTRY32 te;
            DWORD pid = GetCurrentProcessId();
            te.dwSize = sizeof te;
            if (snap != INVALID_HANDLE_VALUE) {
                if (Thread32First(snap, &te)) do {
                    DgThread *t = NULL;
                    if (te.th32OwnerProcessID != pid) continue;
                    for (i = 0; i < nth; i++) if (th[i].tid == te.th32ThreadID) { t = &th[i]; break; }
                    if (!t) {
                        HANDLE h;
                        if (nth >= DG_MAXTH) continue;
                        h = OpenThread(THREAD_QUERY_INFORMATION | THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                        if (!h) h = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, te.th32ThreadID);
                        if (!h) continue;
                        t = &th[nth++];
                        memset(t, 0, sizeof *t);
                        t->tid = te.th32ThreadID;
                        t->h = h;
                        t->fresh = 1;
                        dg_thread_fallback_name(t);
                    }
                    t->seen = 1;
                    t->pct = 0;
                    if (GetThreadTimes(t->h, &a, &b, &k, &u)) {
                        unsigned long long c = dg_ft(k) + dg_ft(u);
                        /* a thread born this second counts from its start */
                        t->pct = (double)(c - (t->fresh ? 0 : t->cpu)) / (secs * 1e7) * 100.0;
                        t->cpu = c;
                    }
                    t->fresh = 0;
                } while (Thread32Next(snap, &te));
                CloseHandle(snap);
            }
        }
        s.juego = s.juego_max = s.render = 0;
        for (i = 0; i < nth; i++) {
            const char *nm;
            int g;
            if (!th[i].seen) {   /* gone: forget it */
                CloseHandle(th[i].h);
                th[i] = th[--nth];
                i--;
                continue;
            }
            nm = dg_thread_name(&th[i]);
            if (!strncmp(nm, "juego", 5)) {
                s.juego += th[i].pct;
                if (th[i].pct > s.juego_max) s.juego_max = th[i].pct;
            }
            if (!strcmp(nm, "render")) s.render += th[i].pct;
            /* threads of the same name (a driver's pool) are one entry */
            for (g = 0; g < ng; g++) if (!strcmp(grp[g].name, nm)) break;
            if (g == ng) { snprintf(grp[ng].name, sizeof grp[ng].name, "%s", nm); grp[ng].pct = 0; grp[ng].n = 0; ng++; }
            grp[g].pct += th[i].pct;
            grp[g].n++;
        }
        qsort(grp, (size_t)ng, sizeof grp[0], dg_group_cmp);
        hilos[0] = 0;
        for (i = 0; i < ng && i < 10 && grp[i].pct >= 1.0; i++) {
            int n = grp[i].n > 1
                ? snprintf(hilos + hk, sizeof hilos - hk, "%s%s*%d %.0f", hk ? " " : "", grp[i].name, grp[i].n, grp[i].pct)
                : snprintf(hilos + hk, sizeof hilos - hk, "%s%s %.0f", hk ? " " : "", grp[i].name, grp[i].pct);
            if (n < 0 || (size_t)n >= sizeof hilos - hk) break;
            hk += (size_t)n;
        }
        if (GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) {
            unsigned long long c = dg_ft(k) + dg_ft(u);
            s.proc = (double)(c - proc0) / (secs * 1e7) * 100.0;
            proc0 = c;
        }
        if (GetSystemTimes(&a, &k, &u)) {   /* kernel time includes idle */
            unsigned long long idle = dg_ft(a) - sidle0, tot = (dg_ft(k) - sk0) + (dg_ft(u) - su0);
            if (tot) s.sis = (double)(tot - idle) / (double)tot * 100.0;
            sidle0 = dg_ft(a); sk0 = dg_ft(k); su0 = dg_ft(u);
        }
        {
            long wt = xbox_GpuWaitCount();
            uint32_t vb = xbox_VblankCount();
            long long gt = xbox_GateHeldTotalNs();
            s.waits = (double)(wt - waits0) / secs;
            s.vbl = (double)(uint32_t)(vb - vbl0) / secs;
            if (gt >= 0 && gate0 >= 0) s.gate = (double)(gt - gate0) / 1e6 / secs;
            waits0 = wt; vbl0 = vb; gate0 = gt;
        }
        {   /* video memory: local segment, use against the budget Windows gives the process */
            ID3D11Device *dev = g_dev;
            if (dev != a3_dev) {
                IDXGIDevice *dd = NULL;
                IDXGIAdapter *ad = NULL;
                if (a3) { IDXGIAdapter3_Release(a3); a3 = NULL; }
                a3_dev = dev;
                if (dev && SUCCEEDED(ID3D11Device_QueryInterface(dev, &IID_IDXGIDevice, (void **)&dd)) && dd) {
                    if (SUCCEEDED(IDXGIDevice_GetAdapter(dd, &ad)) && ad) {
                        IDXGIAdapter_QueryInterface(ad, &IID_IDXGIAdapter3, (void **)&a3);
                        IDXGIAdapter_Release(ad);
                    }
                    IDXGIDevice_Release(dd);
                }
            }
            if (a3) {
                DXGI_QUERY_VIDEO_MEMORY_INFO vm;
                if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(a3, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vm))) {
                    s.vram = (double)(vm.CurrentUsage >> 20);
                    s.vram_max = (double)(vm.Budget >> 20);
                }
            }
        }
        {
            const char *fc = getenv("RECOMP_FRAME_CAP");
            int cap = fc && atoi(fc) > 0 ? atoi(fc) : xbox_frame_cap_hz;
            s.vsync = g_vsync_on > 0 ? 1 : 0;
            s.hz = dg_hz > 0 ? dg_hz : -1;
            s.tope = cap > 0 ? cap : 0;
            s.un_nucleo = dg_one_core;
        }
        diag_format(&s, hilos, line, sizeof line);
        fprintf(stderr, "  [DIAG] %s\n", line);
        fflush(stderr);
    }
}

/* Each presented frame, on the render thread (before gpu_stall_frame clears
 * the stall counters). */
static void diag_frame(void)
{
    extern volatile long long g_perf_rt_ticks;
    extern long long g_perf_rt_begin;
    static LARGE_INTEGER prev;
    static long long walk0, pres0, cap0;
    static double ms;
    LARGE_INTEGER now;
    long long walk, pres, cap;
    double dt;
    if (!tt_diag_on()) return;
    QueryPerformanceCounter(&now);
    walk = g_perf_rt_ticks + (g_perf_rt_begin ? now.QuadPart - g_perf_rt_begin : 0);
    pres = g_perf_present_ticks;
    cap = g_perf_cap_ticks;
    if (!prev.QuadPart) {
        LARGE_INTEGER f;
        HANDLE h;
        QueryPerformanceFrequency(&f);
        ms = 1000.0 / (double)f.QuadPart;
        prev = now; walk0 = walk; pres0 = pres; cap0 = cap;
        diag_cfg();
        h = CreateThread(NULL, 0, dg_thread, NULL, 0, NULL);
        if (h) CloseHandle(h);
        else fprintf(stderr, "  [DIAG] could not start the measuring thread\n");
        return;
    }
    dt = (double)(now.QuadPart - prev.QuadPart) * ms;
    AcquireSRWLockExclusive(&dg_lock);
    {
        DgWin *w = &dg_acc;
        w->frames++;
        if (w->n < DG_MAXF) w->dt[w->n++] = (float)dt;
        if (dt > 33.4) w->over33++;
        if (dt > 50.0) w->over50++;
        if (dt > w->max) w->max = dt;
        w->walk += (double)(walk - walk0) * ms;
        w->pres += (double)(pres - pres0) * ms;
        w->cap += (double)(cap - cap0) * ms;
        w->map += (double)g_stall_map_ticks * ms;
        w->vwait += (double)g_stall_vertex_wait_ticks * ms;
        w->comp += (double)s_stall_compile_ticks * ms;
    }
    ReleaseSRWLockExclusive(&dg_lock);
    prev = now; walk0 = walk; pres0 = pres; cap0 = cap;
}

static uint32_t g_scanout_offset;

/* The XDK's 0x300/0x304 handler sends this address to PCRTC_START.
 * Consume it at the next FLIP_STALL, independently of the swap interval. */
void nv2a_gpu_tt_scanout(uint32_t offset)
{
    offset &= 0x7FFFFFFFu;
    g_scanout_offset = offset >= 0x1000u && offset < XBOX_CONTIG_SIZE && !(offset & 3u) ? offset : 0;
}

static GSurf *gsurf_scanout_view(uint32_t base)
{
    GSurf *chosen = NULL;
    uint64_t slots = *gsurf_bucket(base);
    while (slots) {
        GSurf *s = gsurf_next(&slots);
        /* Present samples a 640x480 guest picture. An offscreen view, an
         * alpha-only write or the previous flip's RGB cannot establish it. */
        if (s->is_depth || s->base != base || s->w < 640 || s->h < 480 ||
            s->rgb_frame != g_rgb_epoch || !s->rgb_write || !s->rgb_pitch)
            continue;
        if (!chosen || s->rgb_write > chosen->rgb_write) chosen = s;
    }
    return chosen;
}

/* The frame the title just finished, to the window (from TT's FLIP_STALL). */
void nv2a_gpu_tt_present(void)
{
    uint32_t done = s_gpu.drawn_offset ? s_gpu.drawn_offset : s_gpu.color_offset;
    uint32_t base = dma_resolve(done), pitch = s_gpu.pitch & 0xFFFFu;
    static int prefer_color_draw = -1;
    static int prefer_exact_view = -1;
    static int prefer_scanout = -1;
    int from_color_draw = 0;
    int from_scanout = 0;
    GSurf *view = NULL;
    uint32_t scanout = g_scanout_offset;
    g_scanout_offset = 0;
    if (s_cap_fp) {   /* what the captured frame shows, for perf_offline --replay */
        uint32_t shown[3] = { CAP_SHOWN, scanout, 0 };
        fwrite(shown, sizeof shown, 1, s_cap_fp);
    }
    cap_on_flip();
    g_nv2a_flips++;
    unsigned frame = g_present_n;
    { extern void xbox_FpsClampOnFlip(void); xbox_FpsClampOnFlip(); }   /* (Claude completo-9) RECOMP_FPSCLAMP */
    obiwan_ShadowTraceFlip();   /* (Claude, Jin'ha 5 h) RECOMP_SHADOW_TRACE, game side: src/sombras.c */
    /* (Claude, offline audit 2026-12-06) RECOMP_FIX_GPU_LOST_WINDOW (on; =0 off).
     * nv2a_gpu_tt_active() decides once, so after the graphics device is lost
     * mid-game (gpu_present: DEVICE_REMOVED -> s_gpu_mode 0) every flip still
     * came here. gpu_present went on drawing and presenting on the removed
     * device and logged the loss again every frame, and the frame the software
     * renderer drew never reached the window: v0.16's hand-off at FLIP_STALL
     * (nv2a_pb_exec.c) runs only when this renderer is off, and fb_present.c,
     * no longer GPU-owned, fell back to reading the AvSetDisplayMode address on
     * its own clock. Now the finished software frame goes to the window, as
     * this renderer's own flip does without a device (gpu_tt nv2a_pb_exec.c,
     * FLIP_STALL) (tests/perf_offline --lose-device). */
    if (s_gpu_mode == 0) {
        extern void xbox_FramebufferWindowPresent(uint32_t, uint32_t);
        static int lost_window = -1;
        if (lost_window < 0) lost_window = xbox_RecompFix("GPU_LOST_WINDOW");
        if (lost_window) {
            if (done && pitch) {
                xbox_FramebufferWindowSet(base, pitch);
                xbox_FramebufferWindowPresent(base, pitch);
            }
            return;
        }
    }
    if (prefer_color_draw < 0) prefer_color_draw = xbox_RecompFix("PRESENT_COLOR_DRAW");
    if (prefer_exact_view < 0) prefer_exact_view = xbox_RecompFix("PRESENT_EXACT_VIEW");
    if (prefer_scanout < 0) prefer_scanout = xbox_RecompFix("PRESENT_SCANOUT");
    if (prefer_color_draw || (prefer_scanout && scanout)) {
        PTF_WHY(PTF_PRESENT);
        gpu_mb_flush(); /* Report the merged RGB writes after submission. */
    }
    if (prefer_scanout && scanout) {
        view = gsurf_scanout_view(dma_resolve(scanout));
        if (view) {
            base = view->base;
            pitch = view->rgb_pitch;
            from_scanout = 1;
        }
    }
    if (prefer_color_draw && !from_scanout) {
        if (g_present_draw_pitch) {
            base = g_present_draw_base;
            pitch = g_present_draw_pitch;
            from_color_draw = 1;
            if (prefer_exact_view && g_present_draw_surface && g_present_draw_surface->tex &&
                g_present_draw_surface->allocation_id == g_present_draw_allocation)
                view = g_present_draw_surface;
        }
    }
    /* A flip without colour geometry can still be a CPU-written movie or loading screen. */
    g_present_draw_base = g_present_draw_pitch = 0;
    g_present_draw_surface = NULL;
    gpu_render_trace_present(base, view, scanout);
    ++g_rgb_epoch;
    if (from_scanout || from_color_draw || (done && s_gpu.pitch)) {
        int probe = stage_probe_enabled();
        /* Include any pending draws the presenter submits after this flip. */
        if (probe) g_stage_probe_flip_epoch = g_rgb_epoch - 1;
        gpu_present(base, pitch, view);
        if (probe) g_stage_probe_flip_epoch = 0;
    }
    {   /* (Claude completo-8) RECOMP_FLIP_LOG=1 (a measure, off by default):
         * one line per flip -- draws since the last one, the surface drawn,
         * the one now bound, and whether a frame reached the window. */
        static int fl = -1; static uint32_t d0;
        if (fl < 0) fl = getenv("RECOMP_FLIP_LOG") != NULL;
        if (fl) fprintf(stderr, "  [FLIPLOG] present %u draws %u done %08X color %08X shown %d base %08X pitch %u rgb_draw %d scanout %08X used %d\n",
                        frame, s_gpu.draws - d0, done, s_gpu.color_offset, g_present_n != frame,
                        base, pitch, from_color_draw, scanout, from_scanout);
        d0 = s_gpu.draws;
    }
    if (g_present_n == frame) return;
    diag_frame();   /* (Claude, 0.5.0) RECOMP_DIAG; before gpu_stall_frame clears the counters */
    gpu_stall_frame(frame);
    gpu_report_timing();
    if (ft_on()) ft_frame();
    if (g_inspect_frame == frame) {
        fprintf(stderr, "  [INSPECT] end frame %u\n", frame);
        g_inspect_frame = UINT32_MAX;
        xbox_TitleClockHold(0);
    }
    /* (Claude completo-7) RECOMP_GPU_INSPECT_EVERY=n: the same
     * capture as F12 (RECOMP_CAPTURA_FRAME) every n presents, without a
     * keyboard, so a scripted run (RECOMP_PAD_SCRIPT) can be studied. */
    static int insp_every = -1;
    static int insp_rng; static unsigned long long insp_from, insp_to;
    if (insp_every < 0) {
        const char *e = getenv("RECOMP_GPU_INSPECT_EVERY");
        insp_every = e && atoi(e) > 0 ? atoi(e) : 0;
        /* (Claude completo-8) RECOMP_GPU_INSPECT_FROM=f, RECOMP_GPU_INSPECT_N=n:
         * only presents f .. f+n-1, so that EVERY=1 captures a run of
         * consecutive frames (finding the draw that flickers). */
        e = getenv("RECOMP_GPU_INSPECT_FROM");
        if (e && atol(e) >= 0) {
            const char *n = getenv("RECOMP_GPU_INSPECT_N");
            insp_rng = 1;
            insp_from = (unsigned long long)atol(e);
            insp_to = insp_from + (unsigned long long)(n && atol(n) > 0 ? atol(n) : 60);
        }
    }
    if (xbox_FramebufferTakeGpuInspect() ||
        (insp_every && g_present_n % (unsigned)insp_every == 0 &&
         (!insp_rng || (g_present_n >= insp_from && g_present_n < insp_to)))) {
        static int hold = -1;   /* (Obi-Wan port) RECOMP_FIX_CAPTURA_PAUSA, kernel_hal.c */
        g_inspect_frame = g_present_n;
        fprintf(stderr, "  [INSPECT] begin frame %u pid %lu\n", g_inspect_frame,
                (unsigned long)GetCurrentProcessId());
        if (hold < 0) hold = xbox_RecompFix("CAPTURA_PAUSA");
        if (hold) xbox_TitleClockHold(1);
    }
}

/* ---------------------------------------------------------------------
 * Claude completo-7: RECOMP_PROF=1 (a measure, off by default).
 *
 * A sampling profiler inside the process, because the render thread's own
 * counters ([PORTPERF-RT]) leave half of walk_ms unexplained and this machine
 * has wpr but nothing to read its traces with. A thread registers itself
 * (xbox_ProfRegisterSelf); every millisecond the sampler suspends it, reads
 * its instruction pointer and resumes it -- nothing that can take a lock runs
 * while it is suspended. Every RECOMP_PROF_SECS seconds (default 20) the
 * samples are named through the .pdb next to the executable (dbghelp) and the
 * top functions are written as [PROF] lines, then counting starts again.
 */
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "winmm.lib")
#define PROF_MAXTH 8
#define PROF_HASH 65536
static HANDLE s_prof_th[PROF_MAXTH];
static char s_prof_name[PROF_MAXTH][32];
static volatile LONG s_prof_register_lock;
static unsigned s_prof_title_id;
static volatile LONG s_prof_n;
static struct { DWORD64 pc; unsigned n; } s_prof_h[PROF_MAXTH][PROF_HASH];
static unsigned s_prof_total[PROF_MAXTH], s_prof_lost[PROF_MAXTH];

static void prof_report(int t)
{
    static struct { char name[96]; unsigned n; char file[MAX_PATH]; DWORD line; } agg[4096];
    static int syms;
    static struct { char name[MAX_PATH]; unsigned n; } mods[256];
    int na = 0, nm_count = 0, i, j, top_mod = 0;
    unsigned waits = 0, total = s_prof_total[t];
    if (!total) {
        fprintf(stderr, "  [PROF] thread %s: 0 samples, top-module/espera: ?; 0.0%% en esperas (0 lost)\n",
                s_prof_name[t]);
        return;
    }
    if (!syms) {
        char dir[MAX_PATH], *sl;
        GetModuleFileNameA(NULL, dir, sizeof dir);
        if ((sl = strrchr(dir, 0x5C)) != NULL) *sl = 0;
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        syms = SymInitialize(GetCurrentProcess(), dir, TRUE) ? 1 : -1;
        if (syms < 0 && GetLastError() == ERROR_INVALID_PARAMETER) {   /* already initialised (crash handler) */
            SymSetSearchPath(GetCurrentProcess(), dir);
            SymRefreshModuleList(GetCurrentProcess());
            syms = 1;
        }
        fprintf(stderr, "  [PROF] symbols from %s: %s (error %lu)\n", dir, syms > 0 ? "ok" : "failed", GetLastError());
    }
    for (i = 0; i < PROF_HASH; i++) {
        char nm[96];
        unsigned c = s_prof_h[t][i].n;
        if (!c) continue;
        {
            union { SYMBOL_INFO si; char b[sizeof(SYMBOL_INFO) + 256]; } u;
            DWORD64 disp = 0;
            memset(&u.si, 0, sizeof u.si);
            u.si.SizeOfStruct = sizeof(SYMBOL_INFO); u.si.MaxNameLen = 255;
            if (syms > 0 && SymFromAddr(GetCurrentProcess(), s_prof_h[t][i].pc, &disp, &u.si))
                snprintf(nm, sizeof nm, "%s", u.si.Name);
            else {
                HMODULE m = NULL; char mod[MAX_PATH] = "?";
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                       (LPCSTR)(uintptr_t)s_prof_h[t][i].pc, &m) && m) {
                    char *b; GetModuleFileNameA(m, mod, sizeof mod);
                    b = strrchr(mod, '\\');
                    snprintf(nm, sizeof nm, "[%s]", b ? b + 1 : mod);
                } else snprintf(nm, sizeof nm, "[?]");
            }
        }
        /* (Claude completo-9) Leaf PCs often sit in ntdll's native waits,
         * rather than the title's Sleep/KeWait wrappers. This percentage
         * measures sampled residency, not elapsed wait duration. */
        if (strstr(nm, "Sleep") || strstr(nm, "DelayExecution") ||
            strstr(nm, "KeWait") || strstr(nm, "WaitForSingleObject") ||
            strstr(nm, "WaitForMultipleObjects") || strstr(nm, "NtWait") ||
            strstr(nm, "ZwWait"))
            waits += c;
        {
            HMODULE m = NULL;
            char mod[MAX_PATH] = "?", *base = mod;
            if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                  GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                  (LPCSTR)(uintptr_t)s_prof_h[t][i].pc, &m) && m) {
                GetModuleFileNameA(m, mod, sizeof mod);
                base = strrchr(mod, 0x5C);
                base = base ? base + 1 : mod;
            }
            for (j = 0; j < nm_count && strcmp(mods[j].name, base); j++) ;
            if (j == nm_count && nm_count < 256) {
                snprintf(mods[j].name, sizeof mods[j].name, "%s", base);
                mods[j].n = 0;
                nm_count++;
            }
            if (j < nm_count) mods[j].n += c;
        }
        for (j = 0; j < na && strcmp(agg[j].name, nm); j++) ;
        if (j == na) {
            IMAGEHLP_LINE64 li;
            DWORD ld = 0;
            if (na == 4096) continue;
            memcpy(agg[na].name, nm, sizeof nm); agg[na].n = 0;
            strcpy(agg[na].file, "?"); agg[na].line = 0;
            memset(&li, 0, sizeof li); li.SizeOfStruct = sizeof li;
            /* (Claude completo-9) Resolve lines only during a report, after
             * resuming sampled threads. No extra work on method hot paths. */
            if (syms > 0 && SymGetLineFromAddr64(GetCurrentProcess(), s_prof_h[t][i].pc, &ld, &li)) {
                snprintf(agg[na].file, sizeof agg[na].file, "%s", li.FileName);
                agg[na].line = li.LineNumber;
            }
            na++;
        }
        agg[j].n += c;
    }
    for (j = 1; j < nm_count; j++)
        if (mods[j].n > mods[top_mod].n) top_mod = j;
    fprintf(stderr, "  [PROF] thread %s: %u samples, top-module/espera: %s %.1f%%; %.1f%% en esperas (%u lost)\n",
            s_prof_name[t], total, nm_count ? mods[top_mod].name : "?",
            nm_count ? 100.0 * mods[top_mod].n / total : 0.0,
            100.0 * waits / total, s_prof_lost[t]);
    for (i = 0; i < 40 && i < na; i++) {
        int b = i;
        for (j = i + 1; j < na; j++) if (agg[j].n > agg[b].n) b = j;
        if (b != i) { char tmp[sizeof agg[0]]; memcpy(tmp, &agg[i], sizeof tmp); memcpy(&agg[i], &agg[b], sizeof tmp); memcpy(&agg[b], tmp, sizeof tmp); }
        fprintf(stderr, "  [PROF]   %5.1f%%  %s  %s:%lu\n", 100.0 * agg[i].n / total, agg[i].name, agg[i].file, (unsigned long)agg[i].line);
    }
    memset(s_prof_h[t], 0, sizeof s_prof_h[t]);
    s_prof_total[t] = s_prof_lost[t] = 0;
}

static DWORD WINAPI prof_thread(LPVOID arg)
{
    const char *e = getenv("RECOMP_PROF_SECS");
    DWORD every = (e && atoi(e) > 0 ? atoi(e) : 20) * 1000u, t0 = GetTickCount();
    (void)arg;
    timeBeginPeriod(1);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    for (;;) {
        int t, n = (int)s_prof_n;
        Sleep(1);
        for (t = 0; t < n; t++) {
            CONTEXT c;
            DWORD64 pc = 0;
            unsigned k, p;
            memset(&c, 0, sizeof c);
            c.ContextFlags = CONTEXT_CONTROL;
            if (SuspendThread(s_prof_th[t]) == (DWORD)-1) continue;
            if (GetThreadContext(s_prof_th[t], &c)) pc = c.Rip;
            ResumeThread(s_prof_th[t]);
            if (!pc) continue;
            s_prof_total[t]++;
            k = (unsigned)((pc * 0x9E3779B97F4A7C15ull) >> 48) & (PROF_HASH - 1);
            for (p = 0; p < 64; p++, k = (k + 1) & (PROF_HASH - 1)) {
                if (s_prof_h[t][k].pc == pc) { s_prof_h[t][k].n++; break; }
                if (!s_prof_h[t][k].n) { s_prof_h[t][k].pc = pc; s_prof_h[t][k].n = 1; break; }
            }
            if (p == 64) s_prof_lost[t]++;
        }
        if (GetTickCount() - t0 >= every) {
            for (t = 0; t < n; t++) prof_report(t);
            t0 = GetTickCount();
        }
    }
    return 0;
}

/* (Claude completo-9) The pushbuffer alone cannot explain title frame time.
 * Call at title thread startup only, gated by RECOMP_PROF at each caller:
 * no profiler call is added to guest dispatch/frame/wait hot paths.
 * Serialize registration and publish complete slots to the sampler.
 * NULL names get stable title-N storage, never a worker's stack buffer. */
void xbox_ProfRegisterSelf(const char *name)
{
    const char *e = getenv("RECOMP_PROF");
    HANDLE th;
    LONG i;
    if (!e || *e != '1') return;
    while (InterlockedCompareExchange(&s_prof_register_lock, 1, 0))
        Sleep(0);
    i = s_prof_n;
    if (i >= PROF_MAXTH ||
        !DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &th,
                         THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, 0)) {
        InterlockedExchange(&s_prof_register_lock, 0);
        return;
    }
    s_prof_th[i] = th;
    if (name) snprintf(s_prof_name[i], sizeof s_prof_name[i], "%s", name);
    else snprintf(s_prof_name[i], sizeof s_prof_name[i], "title-%u", ++s_prof_title_id);
    InterlockedIncrement(&s_prof_n);
    InterlockedExchange(&s_prof_register_lock, 0);
    fprintf(stderr, "  [PROF] sampling thread %s (tid %lu)\n", s_prof_name[i], GetCurrentThreadId());
    if (i == 0) CloseHandle(CreateThread(NULL, 0, prof_thread, NULL, 0, NULL));
}

#endif /* _WIN32 */
