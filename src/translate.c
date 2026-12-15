/* Translation cache.
 *
 * A block is a run of 68k instructions ending at the first control-flow
 * change.  It is decoded once, kept in a hash table keyed by its start
 * address, compiled to x86-64 by the JIT, and reused every time the program
 * gets there again.
 *
 * Self-modifying code (common on the Amiga): every 256-byte chunk that holds
 * translated code is flagged in g_codepage; a guest store into a flagged
 * chunk takes the slow path in smc_write(), which throws away exactly the
 * blocks whose bytes were overwritten (and unlinks chained jumps into them).
 */
#include "cpu.h"
#include "util.h"
int exec_mt_active(void);
#include <stdlib.h>

#define HBITS 16
#define HSIZE (1u << HBITS)
#define MAX_BLOCK_INSNS 128

int g_use_jit = 1;

static block_t *htab[HSIZE];
static block_t *dead;

typedef struct { block_t **v; uint32_t n, cap; } plist_t;
static plist_t *pages;   /* per 4 KB page: blocks overlapping it */

static struct {
    uint64_t translated, insns, invalidated, smc_writes, jitted;
} st;

static inline uint32_t hash(uint32_t pc) { return (pc ^ (pc >> HBITS)) >> 1 & (HSIZE - 1); }

static void page_add(uint32_t pg, block_t *b)
{
    plist_t *p = &pages[pg];
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 8;
        p->v = realloc(p->v, p->cap * sizeof *p->v);
        if (!p->v) fatal("out of memory");
    }
    p->v[p->n++] = b;
}

static void page_del(uint32_t pg, block_t *b)
{
    plist_t *p = &pages[pg];
    for (uint32_t i = 0; i < p->n; i++) {
        if (p->v[i] == b) { p->v[i] = p->v[--p->n]; break; }
    }
}

static void chunks_mark(uint32_t start, uint32_t end)
{
    for (uint32_t ch = start >> SMC_SHIFT; ch <= (end - 1) >> SMC_SHIFT; ch++) g_codepage[ch] = 1;
}

/* After removing a block, clear the chunk flags no other block needs. */
static void chunks_recalc(uint32_t start, uint32_t end)
{
    for (uint32_t ch = start >> SMC_SHIFT; ch <= (end - 1) >> SMC_SHIFT; ch++) {
        uint32_t lo = ch << SMC_SHIFT, hi = lo + (1u << SMC_SHIFT);
        plist_t *p = &pages[lo >> PAGE_SHIFT];
        int used = 0;
        for (uint32_t i = 0; i < p->n && !used; i++)
            if (p->v[i]->start < hi && p->v[i]->end > lo) used = 1;
        g_codepage[ch] = (uint8_t)used;
    }
}

static block_t *translate(uint32_t pc)
{
    static insn_t tmp[MAX_BLOCK_INSNS];
    cpu_t *c = &g_cpu;

    if (pc & 1) guru(c, "jump to odd address $%08x", pc);
    if (!mem_valid(pc, 2)) guru(c, "jump to unmapped address $%08x", pc);

    uint32_t n = 0, p = pc;
    while (n < MAX_BLOCK_INSNS) {
        if (!mem_valid(p, 2)) break;
        decode_insn(p, &tmp[n]);
        p = tmp[n].next;
        if (tmp[n++].flow) break;
    }
    if (n == 0) guru(c, "cannot decode code at $%08x", pc);

    block_t *b = malloc(sizeof *b + n * sizeof(insn_t));
    if (!b) fatal("out of memory");
    memset(b, 0, sizeof *b);
    memcpy(b->ins, tmp, n * sizeof(insn_t));
    b->start = pc;
    b->end = p;
    b->ninsn = n;
    b->valid = 1;

    uint32_t h = hash(pc);
    b->hnext = htab[h];
    htab[h] = b;
    for (uint32_t pg = pc >> PAGE_SHIFT; pg <= (p - 1) >> PAGE_SHIFT; pg++) page_add(pg, b);
    chunks_mark(pc, p);

    st.translated++;
    st.insns += n;
    if (g_use_jit) {
        b->native = (void (*)(cpu_t *))jit_compile(b);
        if (b->native) st.jitted++;
    }
    return b;
}

block_t *block_get(uint32_t pc)
{
    for (block_t *b = htab[hash(pc)]; b; b = b->hnext)
        if (b->start == pc) return b;
    return translate(pc);
}

static void invalidate(block_t *b)
{
    block_t **pp = &htab[hash(b->start)];
    while (*pp && *pp != b) pp = &(*pp)->hnext;
    if (*pp) *pp = b->hnext;
    for (uint32_t pg = b->start >> PAGE_SHIFT; pg <= (b->end - 1) >> PAGE_SHIFT; pg++) page_del(pg, b);
    chunks_recalc(b->start, b->end);
    jit_unlink(b);
    b->valid = 0;
    b->dnext = dead;
    dead = b;
    st.invalidated++;
    g_cpu.exit_req = 1;   /* the current block may be the one that changed */
}

uint64_t g_smc_calls;

void smc_write(uint32_t a, uint32_t len)
{
    st.smc_writes++;
    g_smc_calls++;
    uint32_t end = a + len;
    for (uint32_t pg = a >> PAGE_SHIFT; pg <= (end - 1) >> PAGE_SHIFT; pg++) {
        plist_t *p = &pages[pg];
        for (uint32_t i = 0; i < p->n;) {
            block_t *b = p->v[i];
            if (a < b->end && end > b->start) invalidate(b);   /* removes p->v[i] */
            else i++;
        }
    }
}

/* Called from the run loop when no translated code is executing. */
void blocks_flush_dead(void)
{
    while (dead) {
        block_t *b = dead;
        dead = b->dnext;
        free(b->in_slots);
        free(b);
    }
}

void blocks_flush_range(uint32_t a, uint32_t len)
{
    if (len == 0xFFFFFFFFu) {
        for (uint32_t h = 0; h < HSIZE; h++)
            while (htab[h]) invalidate(htab[h]);
        return;
    }
    smc_write(a, len);
}

void translate_init(void)
{
    pages = calloc(1u << (32 - PAGE_SHIFT), sizeof(plist_t));
    if (!pages) fatal("out of memory");
}

void translate_stats(void)
{
    fprintf(stderr, "[ami68x] blocks translated: %llu (%llu insns, avg %.1f/block), JIT-compiled: %llu\n",
            (unsigned long long)st.translated, (unsigned long long)st.insns,
            st.translated ? (double)st.insns / st.translated : 0.0, (unsigned long long)st.jitted);
    fprintf(stderr, "[ami68x] dispatcher entries: %llu, code-chunk writes: %llu, blocks invalidated: %llu\n",
            (unsigned long long)g_cpu.blocks_run, (unsigned long long)st.smc_writes,
            (unsigned long long)st.invalidated);
}

/* ------------------------------------------------------------------ */
/* Run loop                                                            */

void cpu_run(cpu_t *c)
{
    while (!c->stop_run) {
        if (c->call_depth == 0 && jit_needs_reset() && !exec_mt_active()) {   /* no other task is inside a block */
            blocks_flush_range(0, 0xFFFFFFFFu);
            blocks_flush_dead();
            jit_reset();
            c->exit_req = 0;
        }
        block_t *b = block_get(c->pc);
        if (c->last_slot) {                     /* a JIT block exited through a chainable jump */
            if (b->native) jit_link(c->last_slot, b);
            c->last_slot = NULL;
        }
        if (b->native) { jit_ibtc_set(b); b->native(c); }
        else exec_block_interp(c, b);
        c->blocks_run++;
        if (c->exit_req) {
            c->exit_req = 0;
            c->last_slot = NULL;
            if (c->call_depth == 0 && !exec_mt_active()) blocks_flush_dead();
        }
    }
    c->stop_run = 0;
}
