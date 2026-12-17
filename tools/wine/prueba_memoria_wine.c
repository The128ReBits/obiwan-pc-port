/* prueba_memoria_wine.c - checks, without the game or an ISO, that Wine/Proton
 * can do what the port's memory setup does under Wine since 0.5.5.
 *
 * It repeats the call sequence of win_reserve_guest_window, layout_map_view and
 * layout_commit_at in work/xboxrecomp-claude-completo9/src/kernel/xbox_memory_layout.c
 * for the windows Obi-Wan maps: 64 MB of RAM and its 28 mirrors, the contiguous
 * window (guest 0x80000000), the tiled aperture (0xF0000000) and the NV2A, MCPX and
 * flash apertures. It is a copy of that logic, not the real file: if the real code
 * changes, update this too.
 *
 * Build (Linux):  x86_64-w64-mingw32-gcc -O1 -o prueba_memoria_wine.exe prueba_memoria_wine.c
 * Build (MSVC):   cl /O1 prueba_memoria_wine.c
 * Run:            wine prueba_memoria_wine.exe      (exit code 0 = everything mapped)
 *
 * Result on Wine 9.0 (Ubuntu 24.04), 2026-12-16: 34 windows mapped, 0 failed,
 * aliasing checks 2/2. See docs/LINUX_WINE_0.5.5.md. */
#include <windows.h>
#include <stdio.h>
#include <stdint.h>

#define MEM_REPLACE_PLACEHOLDER_  0x00004000
#define MEM_RESERVE_PLACEHOLDER_  0x00040000
#define MEM_PRESERVE_PLACEHOLDER_ 0x00000002

typedef PVOID (WINAPI *pfn_VirtualAlloc2)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, void *, ULONG);
typedef PVOID (WINAPI *pfn_MapViewOfFile3)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG, void *, ULONG);
static pfn_VirtualAlloc2 pVA2;
static pfn_MapViewOfFile3 pMV3;

static void *map_view(HANDLE mapping, size_t size, uintptr_t addr)
{
    VirtualFree((void *)addr, size, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER_);
    return pMV3(mapping, GetCurrentProcess(), (void *)addr, 0, size,
                MEM_REPLACE_PLACEHOLDER_, PAGE_READWRITE, NULL, 0);
}

static void *commit_at(uintptr_t addr, size_t size)
{
    VirtualFree((void *)addr, size, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER_);
    if (!pVA2(GetCurrentProcess(), (void *)addr, size, MEM_RESERVE | MEM_REPLACE_PLACEHOLDER_,
              PAGE_NOACCESS, NULL, 0))
        return NULL;
    return VirtualAlloc((void *)addr, size, MEM_COMMIT, PAGE_READWRITE);
}

static int ok, failed;
static uintptr_t base;

static void check(const char *name, uint64_t guest, void *p)
{
    if (p) { ok++; return; }
    failed++;
    printf("  FAILED %-8s guest 0x%08llX host %p (error %lu)\n", name,
           (unsigned long long)guest, (void *)(base + guest), GetLastError());
}

static int committed(const void *p)
{
    MEMORY_BASIC_INFORMATION mbi;
    return VirtualQuery(p, &mbi, sizeof mbi) && mbi.State == MEM_COMMIT;
}

int main(void)
{
    const size_t RAM = 64u << 20, CONTIG = 64u << 20;
    const int MIRRORS = 28;
    typedef const char *(*pfn_wine_get_version)(void);
    pfn_wine_get_version wv = (pfn_wine_get_version)(void (*)(void))
        GetProcAddress(GetModuleHandleA("ntdll.dll"), "wine_get_version");
    HMODULE kb = GetModuleHandleA("kernelbase.dll");
    HANDLE ram, contig;
    void *r, *c;
    int alias = 0;

    printf("Wine: %s\n", wv ? wv() : "no (native Windows)");
    pVA2 = (pfn_VirtualAlloc2)(void (*)(void))GetProcAddress(kb, "VirtualAlloc2");
    pMV3 = (pfn_MapViewOfFile3)(void (*)(void))GetProcAddress(kb, "MapViewOfFile3");
    printf("VirtualAlloc2: %s, MapViewOfFile3: %s\n", pVA2 ? "found" : "MISSING", pMV3 ? "found" : "MISSING");
    if (!pVA2 || !pMV3)
        return 3;

    ram = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)RAM, NULL);
    contig = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, (DWORD)CONTIG, NULL);
    base = (uintptr_t)pVA2(GetCurrentProcess(), NULL, 0x100000000ULL,
                           MEM_RESERVE | MEM_RESERVE_PLACEHOLDER_, PAGE_NOACCESS, NULL, 0);
    if (!ram || !contig || !base) {
        printf("4 GB placeholder reservation failed (error %lu)\n", GetLastError());
        return 1;
    }
    printf("Guest window: 4 GB at host %p\n", (void *)base);

    r = map_view(ram, RAM, base);
    check("RAM", 0, r);
    for (int m = 1; m <= MIRRORS; m++)
        check("mirror", (uint64_t)m * RAM, map_view(ram, RAM, base + (uint64_t)m * RAM));
    c = map_view(contig, CONTIG, base + 0x80000000u);
    check("contig", 0x80000000u, c);
    check("tiled", 0xF0000000u, map_view(contig, CONTIG, base + 0xF0000000u));
    check("NV2A", 0xFD000000u, commit_at(base + 0xFD000000u, 16u << 20));
    check("MCPX", 0xFE800000u, commit_at(base + 0xFE800000u, 8u << 20));
    check("flash", 0xFF000000u, commit_at(base + 0xFF000000u, 1u << 20));

    /* A write through RAM must show in a mirror, and one through the contiguous
     * window must show in the tiled aperture: they are views of the same memory. */
    if (r && committed((void *)(base + 5 * RAM))) {
        ((volatile uint32_t *)r)[0x1000] = 0xC0FFEE01;
        alias += ((volatile uint32_t *)(base + 5 * RAM))[0x1000] == 0xC0FFEE01;
    }
    if (c && committed((void *)(base + 0xF0000000u))) {
        ((volatile uint32_t *)c)[7] = 0xBEEF0002;
        alias += ((volatile uint32_t *)(base + 0xF0000000u))[7] == 0xBEEF0002;
    }
    printf("Windows mapped: %d ok, %d failed | aliasing checks: %d/2\n", ok, failed, alias);
    return (failed || alias != 2) ? 2 : 0;
}
