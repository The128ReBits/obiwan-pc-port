/* The heap and the contiguous window never share a physical number (#25).
 *
 * argv[2] says which layout to expect: 1 = the heap starts above the window's
 * 64 MB of numbers (RECOMP_FIX_HEAP_ABOVE_WINDOW with a 384 MB map), 0 = it
 * starts right above the stack, as before (switch off, or a small map).
 *
 * With 1, both copies stay reachable at once however either is named: a heap
 * page named through MmGetPhysicalAddress reads the heap, and every number the
 * window can hand out reads the window. That is what the console has, and what
 * one name per page could not give. */
#include "kernel.h"
#include "xbox_memory_layout.h"
#include "apu_shim.h"

#include <stdio.h>
#include <stdlib.h>

/* Provided by the generated title; this harness has none. */
typedef void (*recomp_func_t)(void);
recomp_func_t recomp_lookup(uint32_t xbox_va);
recomp_func_t recomp_lookup(uint32_t xbox_va) { (void)xbox_va; return NULL; }
recomp_func_t recomp_lookup_manual(uint32_t xbox_va);
recomp_func_t recomp_lookup_manual(uint32_t xbox_va) { (void)xbox_va; return NULL; }

static int failures;

static void check(int ok, const char *what)
{
    printf("  %-62s %s\n", what, ok ? "PASS" : "FAIL");
    if (!ok) failures++;
}

static unsigned char *load_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *buf;
    long n;

    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    rewind(f);
    buf = malloc((size_t)n);
    if (!buf || fread(buf, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        free(buf);
        return NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return buf;
}

/* Where the resolver sends a physical address: 0 for RAM, 1 for the window. */
static int side(uint32_t phys)
{
    uintptr_t off = (uintptr_t)(mcpx_apu_phys(phys) - g_apu_ram_ptr);
    if (off == phys) return 0;
    if (off == 0x80000000u + (uintptr_t)phys) return 1;
    return -1;
}

int main(int argc, char **argv)
{
    size_t len = 0;
    unsigned char *xbe;
    uint32_t h, w, p;
    int above;

    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 3) return 2;
    above = atoi(argv[2]);
    xbe = load_file(argv[1], &len);
    if (!xbe || !xbox_MemoryLayoutInit(xbe, len)) {
        puts("no conformance XBE, or xbox_MemoryLayoutInit failed");
        return 2;
    }
    g_apu_ram_ptr = (uint8_t *)(uintptr_t)xbox_GetMemoryOffset();

    h = xbox_HeapAlloc(0x3000, 4096);
    if (!above) {
        check(h == ((XBOX_HEAP_BASE + 0xFFFu) & ~0xFFFu), "the heap starts right above the stack");
        printf("heap_window: %s\n", failures ? "FAILED" : "all passed");
        return failures ? 1 : 0;
    }
    check(h >= XBOX_CONTIG_SIZE, "the heap starts above the window's numbers");

    /* The window up to its last page, then a name for each side. */
    w = xbox_ContiguousAlloc(40u << 20, 4096);
    check(w != 0, "the window still serves 40 MB");
    p = (uint32_t)xbox_MmGetPhysicalAddress((PVOID)(uintptr_t)h);
    check(p == h && side(p) == 0, "a heap page the title named reads the heap");
    p = (uint32_t)xbox_MmGetPhysicalAddress((PVOID)(uintptr_t)(w + 0x1234));
    check(p < XBOX_CONTIG_SIZE && side(p) == 1, "a window page reads the window");
    check(side((h & 0x0FFFFFFFu) + 0x2FFF) == 0, "and the heap still reads the heap");
    for (p = 0; p < XBOX_CONTIG_SIZE >> 12 && !xbox_PhysRamNameMap()[p]; p++)
        ;
    check(p == XBOX_CONTIG_SIZE >> 12, "no window number is marked as heap");

    /* The kernel's own checks accept a pointer up there. */
    check(xbox_HeapBlockSize(h) == 0x3000, "the block is known by its size");
    xbox_HeapFree(h);
    check(xbox_HeapBlockSize(h) == 0, "and is freed");

    printf("heap_window: %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
