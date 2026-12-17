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

int g_cpu_timing;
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

/* the guest bytes a block depends on: its own code and, for the JIT's
 * flag analysis, the start of its successors */
static int nranges(const block_t *b, uint32_t lo[3], uint32_t hi[3])
{
    int n = 0;
    lo[n] = b->start; hi[n] = b->end; n++;
    for (int k = 0; k < 2; k++) if (b->xe[k] > b->xs[k]) { lo[n] = b->xs[k]; hi[n] = b->xe[k]; n++; }
    return n;
}

static int overlaps(const block_t *b, uint32_t a, uint32_t end)
{
    uint32_t lo[3], hi[3];
    int n = nranges(b, lo, hi);
    for (int i = 0; i < n; i++) if (a < hi[i] && end > lo[i]) return 1;
    return 0;
}

/* calls fn for every page the block depends on, once each */
static void block_pages(block_t *b, void (*fn)(uint32_t pg, block_t *b))
{
    uint32_t lo[3], hi[3], seen[16];
    int n = nranges(b, lo, hi), ns = 0;
    for (int i = 0; i < n; i++)
        for (uint32_t pg = lo[i] >> PAGE_SHIFT; pg <= (hi[i] - 1) >> PAGE_SHIFT; pg++) {
            int dup = 0;
            for (int k = 0; k < ns; k++) if (seen[k] == pg) dup = 1;
            if (dup) continue;
            if (ns < 16) seen[ns++] = pg;
            fn(pg, b);
        }
}

static void chunks_mark(uint32_t start, uint32_t end)
{
    for (uint32_t ch = start >> SMC_SHIFT; ch <= (end - 1) >> SMC_SHIFT; ch++) g_codepage[ch] |= 1;
}

/* After removing a block, clear the chunk flags no other block needs. */
static void chunks_recalc(uint32_t start, uint32_t end)
{
    for (uint32_t ch = start >> SMC_SHIFT; ch <= (end - 1) >> SMC_SHIFT; ch++) {
        uint32_t lo = ch << SMC_SHIFT, hi = lo + (1u << SMC_SHIFT);
        plist_t *p = &pages[lo >> PAGE_SHIFT];
        int used = 0;
        for (uint32_t i = 0; i < p->n && !used; i++)
            if (overlaps(p->v[i], lo, hi)) used = 1;
        g_codepage[ch] = (uint8_t)((g_codepage[ch] & 2) | used);   /* bit 1: a mirrored chunk (g_mirror_hook) */
    }
}

/* WHDLoad's resload_ProtectSMC: sees each block's instructions before they run */
void (*g_xlate_hook)(const insn_t *ins, uint32_t n);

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
        if (g_cpu_timing) tmp[n].cyc = (uint16_t)insn_cycles(&tmp[n]);
        p = tmp[n].next;
        if (tmp[n++].flow) break;
    }
    if (n == 0) guru(c, "cannot decode code at $%08x", pc);
    if (g_xlate_hook) g_xlate_hook(tmp, n);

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

    st.translated++;
    st.insns += n;
    if (g_use_jit) {
        b->native = (void (*)(cpu_t *))jit_compile(b);   /* may set b->xs/xe */
        if (b->native) st.jitted++;
        else b->xs[0] = b->xe[0] = b->xs[1] = b->xe[1] = 0;
    }
    block_pages(b, page_add);
    uint32_t lo[3], hi[3];
    int nr = nranges(b, lo, hi);
    for (int i = 0; i < nr; i++) chunks_mark(lo[i], hi[i]);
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
    block_pages(b, page_del);
    uint32_t lo[3], hi[3];
    int nr = nranges(b, lo, hi);
    b->xs[0] = b->xe[0] = b->xs[1] = b->xe[1] = 0;      /* chunks_recalc must not count it */
    for (int i = 0; i < nr; i++) chunks_recalc(lo[i], hi[i]);
    jit_unlink(b);
    b->valid = 0;
    b->dnext = dead;
    dead = b;
    st.invalidated++;
    g_cpu.exit_req = 1;   /* the current block may be the one that changed */
}

uint64_t g_smc_calls;

/* chunks flagged with bit 1 in g_codepage have a second copy elsewhere
 * (WHDLoad mode: the Kickstart in ExpMem and at the ROM's address); a store
 * there, or memory written by the host (blocks_flush_range), goes to it */
void (*g_mirror_hook)(uint32_t a, uint32_t len);

void smc_write(uint32_t a, uint32_t len)
{
    st.smc_writes++;
    g_smc_calls++;
    uint32_t end = a + len;
    for (uint32_t pg = a >> PAGE_SHIFT; pg <= (end - 1) >> PAGE_SHIFT; pg++) {
        plist_t *p = &pages[pg];
        for (uint32_t i = 0; i < p->n;) {
            block_t *b = p->v[i];
            if (overlaps(b, a, end)) invalidate(b);           /* removes p->v[i] */
            else i++;
        }
    }
    if (g_mirror_hook) g_mirror_hook(a, len);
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

/* the last blocks entered through the dispatcher (all of them with -i), for
 * AMI68X_PCTRACE: cpu_dump() prints them */
uint32_t g_pc_ring[64];
unsigned g_pc_ring_pos;
uint32_t g_watch_addr, g_watch_val;

void (*g_run_hook)(cpu_t *c);

void cpu_run(cpu_t *c)
{
    while (!c->stop_run) {
        if (c->call_depth == 0 && jit_needs_reset() && !exec_mt_active()) {   /* no other task is inside a block */
            blocks_flush_range(0, 0xFFFFFFFFu);
            blocks_flush_dead();
            jit_reset();
            c->exit_req = 0;
        }
        if (g_run_hook) { g_run_hook(c); if (c->stop_run) break; }
        block_t *b = block_get(c->pc);
        if (c->last_slot) {                     /* a JIT block exited through a chainable jump */
            if (b->native) jit_link(c->last_slot, b);
            c->last_slot = NULL;
        }
        g_pc_ring[g_pc_ring_pos++ & 63] = c->pc;
        uint32_t blk_pc = c->pc;
        if (b->native) { jit_ibtc_set(b); b->native(c); }
        else exec_block_interp(c, b);
        if (g_watch_addr) {                     /* AMI68X_WATCH: who changes this longword? */
            uint32_t v = rd32(g_watch_addr);
            if (v != g_watch_val) {
                extern const char *hle_name(uint32_t id) __attribute__((weak));
                fprintf(stderr, "[watch] $%08x: $%08x -> $%08x in the block at $%08x%s%s\n", g_watch_addr, g_watch_val, v, blk_pc,
                        hle_name && mem_valid(blk_pc, 2) && (rd16(blk_pc) & 0xF000) == 0xA000 ? ", native " : "",
                        hle_name && mem_valid(blk_pc, 2) && (rd16(blk_pc) & 0xF000) == 0xA000 ? hle_name(rd16(blk_pc) & 0x0FFF) : "");
                g_watch_val = v;
            }
        }
        c->blocks_run++;
        if (c->exit_req) {
            c->exit_req = 0;
            c->last_slot = NULL;
            if (c->call_depth == 0 && !exec_mt_active()) blocks_flush_dead();
        }
    }
    c->stop_run = 0;
}
