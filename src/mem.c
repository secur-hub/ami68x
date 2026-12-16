#include "mem.h"
#include "util.h"
#include <sys/mman.h>
#include <stdlib.h>

uint8_t *g_mem;
uint8_t *g_codepage;
uint32_t g_fast_size;

static struct { uint32_t start, size; } regions[8];
static int nregions;

void mem_map(uint32_t start, uint32_t size)
{
    if (mprotect(g_mem + start, size, PROT_READ | PROT_WRITE) != 0)
        fatal("mprotect failed for guest region $%08x+$%x", start, size);
    regions[nregions].start = start;
    regions[nregions].size = size;
    nregions++;
}

void mem_init(uint32_t fast_mb)
{
    /* 4 GB + slack so that a 4-byte access at $FFFFFFFF stays inside. */
    size_t total = (size_t)1 << 32;
    void *p = mmap(NULL, total + 65536, PROT_NONE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) fatal("cannot reserve the 4 GB guest address space");
    g_mem = p;
    g_codepage = calloc(1u << (32 - SMC_SHIFT), 1);
    if (!g_codepage) fatal("out of memory");

    mem_map(CHIP_BASE, CHIP_SIZE);
    g_fast_size = fast_mb << 20;
    mem_map(FAST_BASE, g_fast_size);
    /* The Zorro II space above chip RAM ($200000-$9FFFFF) reads as zeroes
     * instead of faulting: a real Amiga has no MMU, and programs that read
     * a stale pointer there (SAS/C's exit code does) go on unharmed.  Not a
     * region for mem_valid(): native code still refuses such pointers.
     * AMI68X_STRICTMEM=1 keeps it unmapped, to find those reads. */
    const char *strict = getenv("AMI68X_STRICTMEM");
    if (!(strict && *strict == '1') && mprotect(g_mem + 0x00200000u, 0x00800000u, PROT_READ | PROT_WRITE) != 0)
        fatal("mprotect failed for the Zorro II space");
    /* The custom chips' identity, read-only: VPOSR ($DFF004) with the
     * Agnus/Alice ID and DENISEID ($DFF07C) of an AGA machine, as GfxBase's
     * ChipRevBits0 says; the rest reads 0. Programs that only look (ShowConfig)
     * go on; one that writes to the chips still stops with a Guru. */
    if (!(strict && *strict == '1') && mprotect(g_mem + 0x00DFF000u, 4096, PROT_READ | PROT_WRITE) == 0) {
        g_mem[0xDFF004] = 0x23;          /* Alice, PAL */
        g_mem[0xDFF07D] = 0xF8;          /* Lisa */
        mprotect(g_mem + 0x00DFF000u, 4096, PROT_READ);
    }
}

int mem_valid(uint32_t a, uint32_t len)
{
    for (int i = 0; i < nregions; i++) {
        uint64_t s = regions[i].start, e = s + regions[i].size;
        if (a >= s && (uint64_t)a + len <= e) return 1;
    }
    return 0;
}

uint32_t mem_type(uint32_t a)
{
    /* MEMF_PUBLIC=1, MEMF_CHIP=2, MEMF_FAST=4 */
    if (a < CHIP_BASE + CHIP_SIZE) return 1 | 2;
    if (a >= FAST_BASE && a < FAST_BASE + g_fast_size) return 1 | 4;
    return 0;
}
