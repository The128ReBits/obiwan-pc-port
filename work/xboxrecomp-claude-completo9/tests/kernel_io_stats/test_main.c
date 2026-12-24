#include "../../src/kernel/kernel_file.c"
/* (Claude, 0.5.6) RECOMP_IO_STATS, the read timing in kernel_file.c. Includes
 * the file backend, as tests/kernel_directory does, to reach its counters.
 *
 * What it guards: off unless asked (RECOMP_IO_STATS, or RECOMP_MEDIR without
 * RECOMP_IO_STATS=0); with it on, xbox_NtReadFile returns the same status,
 * byte count and data as with it off, the end-of-file result included (the
 * timing saves and restores GetLastError around itself); the counters, the
 * thread name hook and the ten-second summary behave as documented. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void *recomp_lookup(ULONG a) { (void)a; abort(); }
void *recomp_lookup_manual(ULONG a) { (void)a; abort(); }

static int failures;
static void check(int ok, const char *what)
{
    printf("  %-64s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

static void set_env(const char *stats, const char *medir)
{
    char b[64];
    snprintf(b, sizeof b, "RECOMP_IO_STATS=%s", stats ? stats : "");
    _putenv(b);
    snprintf(b, sizeof b, "RECOMP_MEDIR=%s", medir ? medir : "");
    _putenv(b);
    s_io_on = -1;
}

static void reset_counters(void)
{
    s_io_t0 = 0; s_io_reads = s_io_slow4 = s_io_slow16 = 0;
    s_io_bytes = 0; s_io_total_ms = s_io_max_ms = 0.0;
    s_io_max_who[0] = 0; s_io_lines = 0;
}

typedef struct { NTSTATUS st, iost; ULONG_PTR info; int data_ok; } read_result;

static unsigned char s_file[65536];

static read_result do_read(HANDLE h, LONGLONG off, ULONG len)
{
    static unsigned char buf[8192];
    XBOX_IO_STATUS_BLOCK io;
    LARGE_INTEGER o;
    read_result r;
    memset(buf, 0xCC, sizeof buf);
    memset(&io, 0, sizeof io);
    o.QuadPart = off;
    r.st = xbox_NtReadFile(h, NULL, NULL, NULL, &io, buf, len, &o);
    r.iost = io.Status;
    r.info = io.Information;
    r.data_ok = off < (LONGLONG)sizeof s_file
        ? memcmp(buf, s_file + off, (size_t)r.info) == 0 : r.info == 0;
    return r;
}

static int same(read_result a, read_result b)
{
    return a.st == b.st && a.iost == b.iost && a.info == b.info &&
           a.data_ok && b.data_ok;
}

int main(void)
{
    char dir[MAX_PATH], path[MAX_PATH];
    HANDLE h;
    DWORD wrote;
    read_result off_mid, on_mid, off_eof, on_eof;
    size_t i;

    for (i = 0; i < sizeof s_file; i++) s_file[i] = (unsigned char)(i * 7u + 3u);
    GetTempPathA(MAX_PATH, dir);
    snprintf(path, sizeof path, "%sio-stats-test-%lu.bin", dir, GetCurrentProcessId());
    h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) { puts("cannot create the test file"); return 10; }
    if (!WriteFile(h, s_file, sizeof s_file, &wrote, NULL) || wrote != sizeof s_file) return 11;

    printf("kernel_io_stats: switch\n");
    set_env(NULL, NULL);   check(io_stats_on() == 0, "off with neither variable set");
    set_env("1", NULL);    check(io_stats_on() == 1, "on with RECOMP_IO_STATS=1");
    set_env(NULL, "1");    check(io_stats_on() == 1, "on with RECOMP_MEDIR=1");
    set_env("0", "1");     check(io_stats_on() == 0, "off with RECOMP_MEDIR=1 and RECOMP_IO_STATS=0");
    set_env(NULL, "0");    check(io_stats_on() == 0, "off with RECOMP_MEDIR=0");

    printf("kernel_io_stats: reads, off then on\n");
    set_env(NULL, NULL); reset_counters();
    off_mid = do_read(h, 1000, 4096);
    off_eof = do_read(h, (LONGLONG)sizeof s_file + 10, 512);
    check(s_io_reads == 0, "off: nothing counted");
    check(off_mid.st == STATUS_SUCCESS && off_mid.info == 4096 && off_mid.data_ok,
          "off: read returns its bytes");
    check(off_eof.st == STATUS_END_OF_FILE, "off: read past the end is end-of-file");

    set_env("1", NULL); reset_counters();
    on_mid = do_read(h, 1000, 4096);
    on_eof = do_read(h, (LONGLONG)sizeof s_file + 10, 512);
    check(same(off_mid, on_mid), "on: same status, count and data as off");
    check(same(off_eof, on_eof), "on: same end-of-file result as off");
    check(s_io_reads == 2 && s_io_bytes == 4096, "on: two reads, 4096 bytes counted");

    printf("kernel_io_stats: counters and summary\n");
    reset_counters();
    SetThreadDescription(GetCurrentThread(), L"juego-1");   /* as xbox_DiagNameSelf does */
    {
        LONGLONG f = s_io_freq, base = 1000 * f;
        io_stats_add(base, base + f / 500, 100, 100, NULL);            /* 2 ms */
        io_stats_add(base, base + f / 200, 100, 100, NULL);            /* 5 ms */
        io_stats_add(base, base + f / 50, 100, 100, NULL);             /* 20 ms */
        check(s_io_reads == 3 && s_io_slow4 == 2 && s_io_slow16 == 1,
              "thresholds: 3 reads, 2 of 4 ms or more, 1 of 16 ms or more");
        check(s_io_lines == 1, "one [IO-SLOW] line, for the 20 ms read");
        check(strcmp(s_io_max_who, "juego-1") == 0, "slowest read names the thread by its description");
        io_stats_add(base + 11 * f, base + 11 * f + f / 1000, 100, 100, NULL);
        check(s_io_reads == 0 && s_io_max_ms == 0.0, "ten-second summary prints and resets");
    }
    SetThreadDescription(GetCurrentThread(), L"");
    reset_counters();
    {
        LONGLONG f = s_io_freq;
        io_stats_add(0, f / 50, 1, 1, NULL);
        check(strncmp(s_io_max_who, "tid ", 4) == 0, "without a description: thread id");
    }

    CloseHandle(h);
    printf("%s\n", failures ? "kernel_io_stats: FAILED" : "kernel_io_stats: all passed");
    return failures ? 1 : 0;
}
