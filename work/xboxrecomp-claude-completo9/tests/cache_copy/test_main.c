/*
 * Copies of disc files on the cache drive (kernel_file.c, xbox_CacheCopyCheck).
 *
 * Obi-Wan takes a sound's copy on Z: as good when its size matches the disc
 * file, but its CopyFile sets the full size before the data: a copy cut short
 * is silent for good. Opening such a copy must answer "not found", so that the
 * title goes back to the disc; everything else must open as before.
 * argv[1]: 1 = the check is on, 0 = RECOMP_FIX_CACHE_COPY_CHECK=0.
 */
#include "kernel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void (*recomp_func_t)(void);
recomp_func_t recomp_lookup(uint32_t xbox_va);
recomp_func_t recomp_lookup(uint32_t xbox_va) { (void)xbox_va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t xbox_va);
recomp_func_t recomp_lookup_manual(uint32_t xbox_va) { (void)xbox_va; return NULL; }

void xbox_CacheCopyCheck(const char *dir);

static int failures;

static void check(int ok, const char *what)
{
    printf("  %-60s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

/* Host file behind an Xbox path: total bytes, good of them as the disc has. */
static void put(const char *xbox, unsigned total, unsigned good)
{
    WCHAR path[MAX_PATH];
    unsigned char *d = calloc(total + 1, 1);
    DWORD wrote = 0;
    HANDLE h;
    if (!d || !xbox_translate_path(xbox, path, MAX_PATH)) exit(2);
    for (unsigned i = 0; i < good; i++) d[i] = (unsigned char)(i * 7 + 1) | 1;
    for (WCHAR *c = path + 3; *c; c++)
        if (*c == L'\\' || *c == L'/') {
            WCHAR k = *c; *c = 0; CreateDirectoryW(path, NULL); *c = k;
        }
    h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE || !WriteFile(h, d, total, &wrote, NULL) || wrote != total) exit(2);
    CloseHandle(h);
    free(d);
}

static NTSTATUS open_file(const char *path, ACCESS_MASK access, ULONG disposition, HANDLE *h)
{
    XBOX_ANSI_STRING s;
    XBOX_OBJECT_ATTRIBUTES oa;
    XBOX_IO_STATUS_BLOCK ios;
    s.Length = (USHORT)strlen(path);
    s.MaximumLength = (USHORT)(s.Length + 1);
    s.Buffer = (PCHAR)path;
    oa.RootDirectory = NULL;
    oa.ObjectName = &s;
    oa.Attributes = 0x40;
    return xbox_NtCreateFile(h, access, &oa, &ios, NULL, 0, 3, disposition, 0x60);
}

static int opens(const char *path)
{
    HANDLE h = NULL;
    NTSTATUS st = open_file(path, 0x80100080u, XBOX_FILE_OPEN, &h);
    if (st >= 0) xbox_NtClose(h);
    return st >= 0;
}

int main(int argc, char **argv)
{
    char tmp[MAX_PATH], root[600], game[700], save[700];
    int on = argc > 1 && atoi(argv[1]);
    unsigned n = 0;
    HANDLE h = NULL;

    setvbuf(stdout, NULL, _IONBF, 0);
    GetTempPathA(MAX_PATH, tmp);
    do snprintf(root, sizeof root, "%scachecopy-%lu-%u", tmp, (unsigned long)GetCurrentProcessId(), n);
    while (!CreateDirectoryA(root, NULL) && ++n < 1000);
    if (n == 1000) return 2;
    snprintf(game, sizeof game, "%s\\game", root);
    snprintf(save, sizeof save, "%s\\save", root);
    CreateDirectoryA(game, NULL);
    CreateDirectoryA(save, NULL);
    xbox_path_init(game, save);

    put("D:\\data\\good.wav", 50000, 50000);  put("Z:\\data\\good.wav", 50000, 50000);
    put("D:\\data\\cut.wav", 50000, 50000);   put("Z:\\data\\cut.wav", 50000, 20000);
    put("D:\\data\\near.wav", 50000, 50000);  put("Z:\\data\\near.wav", 50000, 49999);
    put("D:\\data\\tiny.wav", 100, 100);      put("Z:\\data\\tiny.wav", 100, 0);
    put("D:\\data\\size.wav", 50000, 50000);  put("Z:\\data\\size.wav", 40000, 40000);
    put("D:\\data\\busy.wav", 50000, 50000);  put("Z:\\data\\busy.wav", 50000, 8192);
    put("Z:\\data\\own.wav", 50000, 10);
    put("D:\\other\\cut.wav", 50000, 50000);  put("Z:\\other\\cut.wav", 50000, 20000);

    check(opens("Z:\\data\\cut.wav"), "no directory named by the title: nothing is checked");
    xbox_CacheCopyCheck("data");

    check(opens("Z:\\data\\good.wav"), "a good copy opens");
    check(opens("Z:\\data\\good.wav"), "... and again");
    check(opens("Z:\\data\\cut.wav") == !on, "a copy cut short is gone");
    check(opens("Z:\\data\\near.wav") == !on, "... one missing only its last byte too");
    check(opens("\\Device\\Harddisk0\\Partition5\\data\\tiny.wav") == !on,
          "... and a small one, by its device path");
    check(opens("D:\\data\\cut.wav"), "the disc file is untouched");
    check(opens("Z:\\data\\size.wav"), "another size is left to the title");
    check(opens("Z:\\data\\own.wav"), "a file the disc does not have opens");
    check(opens("Z:\\other\\cut.wav"), "a directory the title did not name opens");

    check(open_file("Z:\\data\\busy.wav", 0xC0100080u, XBOX_FILE_OPEN_IF, &h) >= 0,
          "a copy being written ...");
    check(opens("Z:\\data\\busy.wav"), "... is left alone");
    xbox_NtClose(h);

    if (on) {
        put("Z:\\data\\cut.wav", 50000, 50000);
        check(opens("Z:\\data\\cut.wav"), "copied again in full: it opens");
    }
    printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}
