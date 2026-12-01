/* (Claude 0.3.0) RECOMP_FIX_GATE_HOLD_TRACE=1: a measure, off by default.
 *
 * The Jin'ha stall of 6418 ms (cx_s30g_jinha.log, PID 18084) was not render
 * work: [GATE] reported one hold of 5708 ms "taken by the runtime on tid
 * 7184", the APU interrupt waited 5701 ms for it and the vblank gap was
 * 5707 ms. Nothing said what that thread was running. This watchdog names it.
 *
 * Every 10 ms it reads the dispatch gate's owner and the hold count
 * (kernel_hal.c). When one hold lasts RECOMP_GATE_HOLD_MS (default 200),
 * it suspends the holder, copies its registers and the top of its stack into
 * static buffers, and resumes it; nothing that can take a lock runs while the
 * thread is suspended. Afterwards the instruction pointer and the stack words
 * that are return addresses into this executable (the bytes before them are
 * a call) are named through the .pdb next to the executable. Up to
 * RECOMP_GATE_HOLD_SAMPLES (default 8) samples per hold, 100 ms apart, then
 * one line when the hold ends with its length.
 *
 * The stack scan can list stale return addresses still on the stack: read
 * the first frames and look for the ones every sample repeats. dbghelp is
 * not thread-safe; RECOMP_PROF=1 also uses it from its own thread, so prefer
 * running the two measures separately. */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dbghelp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gate_hold_trace.h"

#pragma comment(lib, "dbghelp.lib")

int xbox_RecompFix(const char *name);   /* kernel_bridge.c */

#define GHT_STACK_BYTES (32u * 1024u)
#define GHT_MAX_CALLERS 14

static uint8_t s_ght_stack[GHT_STACK_BYTES];
static uintptr_t s_ght_image_lo, s_ght_image_hi;
static int s_ght_syms;

static void ght_image_range(void)
{
    const uint8_t *base = (const uint8_t *)GetModuleHandleW(NULL);
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt;
    if (s_ght_image_hi || !base || dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    s_ght_image_lo = (uintptr_t)base;
    s_ght_image_hi = (uintptr_t)base + nt->OptionalHeader.SizeOfImage;
}

static void ght_symbols(void)
{
    char dir[MAX_PATH], *slash;
    if (s_ght_syms) return;
    GetModuleFileNameA(NULL, dir, sizeof dir);
    if ((slash = strrchr(dir, '\\')) != NULL) *slash = 0;
    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    if (SymInitialize(GetCurrentProcess(), dir, TRUE)) {
        s_ght_syms = 1;
    } else if (GetLastError() == ERROR_INVALID_PARAMETER) {
        /* Already initialised by the crash handler or RECOMP_PROF. */
        SymRefreshModuleList(GetCurrentProcess());
        s_ght_syms = 1;
    } else {
        s_ght_syms = -1;
    }
}

/* Executable bytes before a return address that encode a call ending there. */
static int ght_after_call(uintptr_t ret)
{
    const uint8_t *p = (const uint8_t *)ret;
    if (ret < s_ght_image_lo + 7 || ret >= s_ght_image_hi) return 0;
    if (p[-5] == 0xE8) return 1;                                   /* call rel32 */
    if (p[-6] == 0xFF && (p[-5] & 0x38) == 0x10) return 1;         /* call [rip+d32], [r+d32] */
    if (p[-7] == 0xFF && (p[-6] & 0x38) == 0x10) return 1;         /* call [r+sib+d32] */
    if (p[-3] == 0xFF && (p[-2] & 0x38) == 0x10) return 1;         /* call [r+d8] */
    if (p[-4] == 0xFF && (p[-3] & 0x38) == 0x10) return 1;         /* call [r+sib+d8] */
    if (p[-2] == 0xFF && (p[-1] & 0xF8) == 0xD0) return 1;         /* call reg */
    if (p[-2] == 0xFF && (p[-1] & 0x38) == 0x10 && (p[-1] & 0xC0) == 0) return 1;  /* call [reg] */
    return 0;
}

static size_t ght_name(uintptr_t pc, char *out, size_t n)
{
    union { SYMBOL_INFO si; char buf[sizeof(SYMBOL_INFO) + 256]; } u;
    DWORD64 disp = 0;
    memset(&u, 0, sizeof u);
    u.si.SizeOfStruct = sizeof(SYMBOL_INFO);
    u.si.MaxNameLen = 255;
    if (s_ght_syms > 0 && SymFromAddr(GetCurrentProcess(), (DWORD64)pc, &disp, &u.si))
        return (size_t)snprintf(out, n, "%s+0x%llX", u.si.Name, (unsigned long long)disp);
    if (pc >= s_ght_image_lo && pc < s_ght_image_hi)
        return (size_t)snprintf(out, n, "exe+0x%llX", (unsigned long long)(pc - s_ght_image_lo));
    return (size_t)snprintf(out, n, "%p", (void *)pc);
}

int xbox_GateHoldSample(unsigned long tid, char *out, size_t n)
{
    HANDLE th;
    CONTEXT c;
    MEMORY_BASIC_INFORMATION mbi;
    uintptr_t rsp, rip, avail = 0;
    size_t used = 0, i;
    unsigned callers = 0;
    uintptr_t seen[GHT_MAX_CALLERS];

    if (!n) return 0;
    out[0] = 0;
    ght_image_range();
    ght_symbols();
    th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION,
                    FALSE, (DWORD)tid);
    if (!th) return 0;
    memset(&c, 0, sizeof c);
    c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
    if (SuspendThread(th) == (DWORD)-1) {
        CloseHandle(th);
        return 0;
    }
    /* While suspended: system calls and copies into static memory only. */
    if (!GetThreadContext(th, &c)) {
        ResumeThread(th);
        CloseHandle(th);
        return 0;
    }
    rip = (uintptr_t)c.Rip;
    rsp = (uintptr_t)c.Rsp;
    if (VirtualQuery((const void *)rsp, &mbi, sizeof mbi) == sizeof mbi &&
            mbi.State == MEM_COMMIT && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) {
        avail = (uintptr_t)mbi.BaseAddress + mbi.RegionSize - rsp;
        if (avail > GHT_STACK_BYTES) avail = GHT_STACK_BYTES;
        memcpy(s_ght_stack, (const void *)rsp, avail);
    }
    ResumeThread(th);
    CloseHandle(th);

    used += ght_name(rip, out + used, n - used);
    for (i = 0; i + sizeof(uintptr_t) <= avail && callers < GHT_MAX_CALLERS && used + 1 < n;
         i += sizeof(uintptr_t)) {
        uintptr_t v;
        unsigned k;
        memcpy(&v, s_ght_stack + i, sizeof v);
        if (!ght_after_call(v)) continue;
        for (k = 0; k < callers && seen[k] != v; k++) {}
        if (k < callers) continue;
        seen[callers++] = v;
        if (used + 5 < n) {
            memcpy(out + used, " <- ", 4);
            used += 4;
            out[used] = 0;
            used += ght_name(v, out + used, n - used);
            if (used >= n) used = n - 1;
        }
    }
    return 1;
}

static DWORD WINAPI ght_thread(LPVOID arg)
{
    const char *e;
    unsigned limit_ms, max_samples, samples = 0;
    unsigned long last_tid = 0;
    long last_seq = 0;
    ULONGLONG since = 0, next = 0;
    static char line[4096];
    (void)arg;
    e = getenv("RECOMP_GATE_HOLD_MS");
    limit_ms = e && atoi(e) > 0 ? (unsigned)atoi(e) : 200u;
    e = getenv("RECOMP_GATE_HOLD_SAMPLES");
    max_samples = e && atoi(e) > 0 ? (unsigned)atoi(e) : 8u;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    for (;;) {
        unsigned long tid;
        long seq;
        ULONGLONG now;
        Sleep(10);
        tid = xbox_DispatchGateOwner();
        seq = xbox_DispatchGateSeq();
        now = GetTickCount64();
        if (!tid || tid != last_tid || seq != last_seq) {
            if (samples) {
                fprintf(stderr, "  [GATEHOLD] tid %lu released after about %llu ms\n",
                        last_tid, (unsigned long long)(now - since));
                fflush(stderr);
            }
            last_tid = tid;
            last_seq = seq;
            since = now;
            samples = 0;
            next = now + limit_ms;
            continue;
        }
        if (now < next || samples >= max_samples) continue;
        if (xbox_GateHoldSample(tid, line, sizeof line)) {
            fprintf(stderr, "  [GATEHOLD] tid %lu held %llu ms, sample %u: %s\n",
                    tid, (unsigned long long)(now - since), samples + 1, line);
            fflush(stderr);
        }
        samples++;
        next = now + 100;
    }
}

void xbox_GateHoldTraceStart(void)
{
    static volatile LONG started;
    const char *v = getenv("RECOMP_FIX_GATE_HOLD_TRACE");
    HANDLE th;
    if (!v || v[0] != '1' || InterlockedExchange(&started, 1)) return;
    if (!xbox_RecompFix("GATE_HOLD_TRACE")) return;
    th = CreateThread(NULL, 64 * 1024, ght_thread, NULL, 0, NULL);
    if (th) CloseHandle(th);
}
