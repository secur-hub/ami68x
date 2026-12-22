/* Guest (Amiga) address space.
 *
 * The whole 32-bit 68k address space is reserved as one 4 GB host mapping,
 * so a guest address maps to host memory with a single add and never needs
 * a bounds check.  Only the regions that hold RAM are made accessible; the
 * custom-chip / CIA / ROM areas stay unmapped, so a program that "bangs the
 * hardware" faults and is reported instead of silently misbehaving.
 *
 * The 68k is big-endian, the host is little-endian: every multi-byte access
 * goes through a byte swap.
 */
#ifndef AMI_MEM_H
#define AMI_MEM_H

#include <stdint.h>
#include <string.h>

extern uint8_t *g_mem;          /* host address of guest address 0 */
extern uint8_t *g_codepage;     /* 1 byte per 256-byte chunk: holds translated code */

#define PAGE_SHIFT 12   /* granularity of the block lists */
#define SMC_SHIFT  8    /* granularity of the write check */

void mem_init(uint32_t fast_mb);
void mem_map(uint32_t start, uint32_t size);  /* make a region accessible */

/* Regions (see mem.c) */
#define CHIP_BASE   0x00000000u
#define CHIP_SIZE   0x00200000u     /* 2 MB "chip" RAM */
#define FAST_BASE   0x40000000u     /* big 32-bit fast RAM, like A3000/A4000 */

extern uint32_t g_fast_size;
extern uint32_t g_avail_cap;     /* -a: AvailMem tells at most this (0: all) */

static inline uint8_t *H(uint32_t a) { return g_mem + a; }

static inline uint32_t rd8(uint32_t a)  { return g_mem[a]; }
static inline uint32_t rd16(uint32_t a) { uint16_t v; memcpy(&v, g_mem + a, 2); return __builtin_bswap16(v); }
static inline uint32_t rd32(uint32_t a) { uint32_t v; memcpy(&v, g_mem + a, 4); return __builtin_bswap32(v); }

/* Raw stores, no self-modifying-code check: for the OS layer writing data. */
static inline void wr8_raw(uint32_t a, uint32_t v)  { g_mem[a] = (uint8_t)v; }
static inline void wr16_raw(uint32_t a, uint32_t v) { uint16_t x = __builtin_bswap16((uint16_t)v); memcpy(g_mem + a, &x, 2); }
static inline void wr32_raw(uint32_t a, uint32_t v) { uint32_t x = __builtin_bswap32(v); memcpy(g_mem + a, &x, 4); }

/* Stores done by guest code: may hit a page that holds translated code. */
void smc_write(uint32_t a, uint32_t len);
extern void (*g_mirror_hook)(uint32_t a, uint32_t len);   /* bit 1 of g_codepage: a mirrored chunk */

static inline void wr8(uint32_t a, uint32_t v)
{
    wr8_raw(a, v);
    if (__builtin_expect(g_codepage[a >> SMC_SHIFT], 0)) smc_write(a, 1);
}
static inline void wr16(uint32_t a, uint32_t v)
{
    wr16_raw(a, v);
    if (__builtin_expect(g_codepage[a >> SMC_SHIFT] | g_codepage[(a + 1) >> SMC_SHIFT], 0)) smc_write(a, 2);
}
static inline void wr32(uint32_t a, uint32_t v)
{
    wr32_raw(a, v);
    if (__builtin_expect(g_codepage[a >> SMC_SHIFT] | g_codepage[(a + 3) >> SMC_SHIFT], 0)) smc_write(a, 4);
}

static inline uint32_t rdsz(uint32_t a, int sz)
{
    return sz == 4 ? rd32(a) : sz == 2 ? rd16(a) : rd8(a);
}
static inline void wrsz(uint32_t a, int sz, uint32_t v)
{
    if (sz == 4) wr32(a, v); else if (sz == 2) wr16(a, v); else wr8(a, v);
}

/* The pages of the CIAs and of the custom chips are not mapped: an access
 * faults and is done on the registers (main.c: on_mmio), at the price of a
 * trap of the host. The interpreter asks here first and spares it: does the
 * access (n bytes at a, in memory order) and returns 1, or returns 0 when
 * it is an access like any other. */
extern int (*g_mmio)(uint32_t a, uint8_t *b, int n, int write);
static inline int mmio_near(uint32_t a) { return a - 0x00BFD000u < 0x00E00000u - 0x00BFD000u; }   /* CIAs to custom chips */

/* Is [a, a+len) mapped?  Used by the OS layer to validate pointers. */
int mem_valid(uint32_t a, uint32_t len);

/* Memory-type of an address for exec TypeOfMem(). */
uint32_t mem_type(uint32_t a);

#endif
