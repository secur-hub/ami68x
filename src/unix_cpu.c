/* The Unix mode's processor: a 68030 with its MMU and a 68882.
 *
 * cpu.c (and fpu.inc) is compiled here a second time with other names and
 * with memory accesses that go through the 68030's address translation: the
 * instructions are the tested ones, and the Workbench's and WHDLoad's CPU is
 * not touched. Translations are kept in tables of 4 KB pages, one for reads
 * and one for writes, so that most accesses cost a comparison. An access
 * that the MMU refuses goes back (longjmp) to the run loop, which restores
 * the registers as they were before the instruction and takes the bus
 * error: after the handler's RTE the instruction starts again. */
#define CPU_MMU 1
#define g_cpu           u_cpu
#define g_guru_jmp      u_guru_jmp
#define g_guru_who      u_guru_who
#define g_ret_stub      u_ret_stub
#define g_sv_stacks     u_sv_stacks
#define g_trap_code     u_trap_code
#define g_exc_hook      u_exc_hook
#define get_sr          u_get_sr
#define set_sr          u_set_sr
#define test_cc         u_test_cc
#define cpu_dump        u_dump
#define cpu_frame       u_frame
#define cpu_exception   u_exception
#define decode_insn     u_decode_insn
#define guru            u_guru
#include "cpu.h"
#include "unix.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>

uint64_t u_time, u_next, u_idle;
int u_ipl, u_stop, u_trace;

/* ------------------------------------------------------------------ */
/* Address translation                                                  */

#define TN 1024                 /* entries of each table */
#define PG 0xFFFFF000u
typedef struct {
    uint32_t tag;               /* page whose accesses go straight to host, | epoch; 0 = none */
    uint32_t slow;              /* page known, but its accesses need more (registers, code), | epoch */
    uint32_t pa;
    uint8_t *host;              /* NULL: not RAM */
} tlb_t;
static tlb_t t_rd[2][TN], t_wr[2][TN];      /* [supervisor] */
static uint32_t epoch = 1;      /* 1 to $FFF: a flush makes the entries old by changing it */
#define KEY(a) (((a) & PG) | epoch)
static uint64_t n_flush, n_fill, n_dec, n_code;     /* for AMI68X_UNIXSTATS */

static uint32_t m_tc, m_tt[2], m_srp[2], m_crp[2], m_sfc, m_dfc, m_caar, m_msp;
static uint32_t m_psr;
static int mmu_fpu_used;

static uint8_t  *p_code;        /* a RAM page holds decoded instructions */
static uint32_t *p_gen;         /* ... and which: a number of its own, another one when it is written */
static uint32_t gen_last;
static uint32_t ip_key;         /* page the PC is in | supervisor; 2 = none */
static uint32_t ip_off;         /* its offset in u_ram */

static void tlb_flush(void)
{
    n_flush++;
    if (++epoch > 0xFFF) {
        memset(t_rd, 0, sizeof t_rd); memset(t_wr, 0, sizeof t_wr);
        epoch = 1;
    }
    ip_key = 2;
}

static void tlb_flush_page(uint32_t va)
{
    uint32_t ps = 1u << ((m_tc >> 20) & 15), n = ps > 4096 ? ps >> 12 : 1;
    va &= ~(ps - 1) & PG;
    for (uint32_t k = 0; k < n; k++, va += 4096)
        for (int s = 0; s < 2; s++) {
            tlb_t *r = &t_rd[s][(va >> 12) % TN], *w = &t_wr[s][(va >> 12) % TN];
            r->tag = r->slow = w->tag = w->slow = 0;
        }
    ip_key = 2;
}

#define ST_B 0x8000u            /* MMUSR: bus error, supervisor only, write protected, */
#define ST_S 0x2000u            /* invalid, modified, transparent */
#define ST_W 0x0800u
#define ST_I 0x0400u
#define ST_M 0x0200u
#define ST_T 0x0040u

static int phys32(uint32_t pa, uint32_t *v)
{
    uint32_t o = u_ram_off(pa & ~3u);
    if (o == ~0u) return 0;
    uint32_t x; memcpy(&x, u_ram + o, 4);
    *v = __builtin_bswap32(x);
    return 1;
}
static void phys_or(uint32_t pa, uint32_t bits)
{
    u_ram[u_ram_off(pa & ~3u) + 3] |= (uint8_t)bits;    /* U and M are in the low byte */
}

static int tt_match(uint32_t va, int fc, int write)
{
    for (int i = 0; i < 2; i++) {
        uint32_t t = m_tt[i];
        if (!(t & 0x8000)) continue;
        if (((va >> 24) ^ (t >> 24)) & ~(t >> 16) & 0xFF) continue;
        if (((uint32_t)fc ^ (t >> 4)) & ~t & 7) continue;
        if (!(t & 0x100) && (t & 0x200 ? 0 : 1) != write) continue;    /* RWM, R/W (1 = read) */
        return 1;
    }
    return 0;
}

/* The table search. 0 = *pa set, else the MMUSR bits that say why not.
 * test: PTEST, which leaves the tables as they are; *st gets the MMUSR. */
static uint32_t walk(uint32_t va, int sup, int write, uint32_t *pa, int test, uint32_t *st)
{
    const uint32_t *rp = sup && (m_tc & 0x02000000) ? m_srp : m_crp;
    int is = (m_tc >> 16) & 15, left = 32 - is, lvl = 0;
    uint32_t dt = rp[0] & 3, addr = rp[1] & ~15u, wp = 0, d0, d1, da, r = 0;
    if (dt == 0) { r = ST_I; goto out; }
    if (dt == 1) { *pa = addr + (va & (uint32_t)(((uint64_t)1 << left) - 1)); goto out; }
    for (;; lvl++) {
        int w = (int)(m_tc >> (12 - 4 * lvl)) & 15;
        if (!w) { r = ST_I; goto out; }
        left -= w;
        int last = lvl == 3 || !((m_tc >> (8 - 4 * lvl)) & 15);
        uint32_t idx = (va >> left) & ((1u << w) - 1);
        int lng = dt == 3;
        da = addr + idx * (lng ? 8 : 4);
        for (int ind = 0;; ind = 1) {
            d1 = 0;
            if (!phys32(da, &d0) || (lng && !phys32(da + 4, &d1))) { r = ST_B | ST_I; goto out; }
            if (!lng) d1 = d0;
            dt = d0 & 3;
            if (dt == 0) { r = ST_I; goto out; }
            if (lng && (d0 & 0x100) && !sup) { r = ST_S; goto out; }
            if (dt == 1 || !last || ind) break;
            da = d1 & ~3u;                      /* an indirect descriptor */
            lng = dt == 3;
        }
        wp |= d0 & 4;
        if (dt == 1) break;
        if (last) { r = ST_I; goto out; }
        if (!test && !(d0 & 8)) phys_or(da, 8);
        addr = d1 & ~15u;
    }
    if (write && wp) { r = ST_W; goto out; }
    if (!test) {
        uint32_t nb = 8 | (write ? 0x10 : 0);
        if ((d0 & nb) != nb) phys_or(da, nb);
    }
    {
        uint32_t m = (uint32_t)(((uint64_t)1 << left) - 1);
        *pa = (d1 & ~0xFFu & ~m) | (va & m);
        if (st) *st = (wp ? ST_W : 0) | (d0 & 0x10 ? ST_M : 0);
    }
    return 0;
out:
    if (st) *st = r;
    return r;
}

/* the access that failed, for the bus error's frame */
static struct { uint32_t va; int write, sz, code, fc, vec; } flt;
static jmp_buf u_env;

__attribute__((noreturn, noinline, cold))
static void mmu_fault(uint32_t va, int write, int sz, int code, int fc)
{
    flt.va = va; flt.write = write; flt.sz = sz; flt.code = code; flt.fc = fc; flt.vec = 2;
    longjmp(u_env, 1);
}

/* the entry of a page, looked up; does not come back when the MMU refuses */
static tlb_t *tlb_fill(uint32_t va, int sup, int write, int sz, int code, int fc)
{
    tlb_t *t = write ? &t_wr[sup][(va >> 12) % TN] : &t_rd[sup][(va >> 12) % TN];
    uint32_t pa = va;
    if ((m_tc & 0x80000000u) && !tt_match(va, fc, write) && walk(va, sup, write, &pa, 0, NULL)) {
        if (u_trace > 1) fprintf(stderr, "[mmu: %s $%08x fc %d pc $%08x]\n", code ? "code" : write ? "write" : "read", va, fc, g_cpu.pc);
        mmu_fault(va, write, sz, code, fc);
    }
    uint32_t o = u_ram_off(pa & PG);
    t->pa = pa & PG;
    t->host = o == ~0u ? NULL : u_ram + o;
    t->slow = KEY(va);
    n_fill++;
    t->tag = t->host && !(write && p_code[o >> 12]) ? KEY(va) : 0;
    return t;
}

static __attribute__((noinline)) uint32_t rd_slow(uint32_t a, int sz, int fc, int code)
{
    int sup = fc >> 2;
    if ((a & 0xFFF) + (uint32_t)sz > 0x1000) {
        uint32_t v = 0;
        for (int i = 0; i < sz; i++) v = v << 8 | rd_slow(a + (uint32_t)i, 1, fc, code);
        return v;
    }
    tlb_t *t = &t_rd[sup][(a >> 12) % TN];
    if (t->slow != KEY(a)) t = tlb_fill(a, sup, 0, sz, code, fc);
    uint32_t v = 0;
    if (t->host) {
        const uint8_t *p = t->host + (a & 0xFFF);
        for (int i = 0; i < sz; i++) v = v << 8 | p[i];
    } else if (!u_io_read(t->pa | (a & 0xFFF), sz, &v)) mmu_fault(a, 0, sz, code, fc);
    return v;
}

static __attribute__((noinline)) void wr_slow(uint32_t a, int sz, uint32_t v, int fc)
{
    int sup = fc >> 2;
    if ((a & 0xFFF) + (uint32_t)sz > 0x1000) {
        for (int i = 0; i < sz; i++) wr_slow(a + (uint32_t)i, 1, v >> (8 * (sz - 1 - i)), fc);
        return;
    }
    tlb_t *t = &t_wr[sup][(a >> 12) % TN];
    if (t->slow != KEY(a)) t = tlb_fill(a, sup, 1, sz, 0, fc);
    if (t->host) {
        uint32_t pn = (uint32_t)(t->host - u_ram) >> 12;
        uint8_t *p = t->host + (a & 0xFFF);
        if (p_code[pn]) { p_gen[pn] = ++gen_last; p_code[pn] = 0; }        /* the instructions decoded there are gone */
        t->tag = KEY(a);
        for (int i = 0; i < sz; i++) p[i] = (uint8_t)(v >> (8 * (sz - 1 - i)));
    } else if (!u_io_write(t->pa | (a & 0xFFF), sz, v)) mmu_fault(a, 1, sz, 0, fc);
}

#define SUP ((g_cpu.sr_hi >> 13) & 1)
#define FCD (SUP << 2 | 1)
#define FCP (SUP << 2 | 2)

static inline uint32_t mmu_rd8(uint32_t a)
{
    const tlb_t *t = &t_rd[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a), 1)) return t->host[a & 0xFFF];
    return rd_slow(a, 1, FCD, 0);
}
static inline uint32_t mmu_rd16(uint32_t a)
{
    const tlb_t *t = &t_rd[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a) && (a & 0xFFF) != 0xFFF, 1)) {
        uint16_t v; memcpy(&v, t->host + (a & 0xFFF), 2); return __builtin_bswap16(v);
    }
    return rd_slow(a, 2, FCD, 0);
}
static inline uint32_t mmu_rd32(uint32_t a)
{
    const tlb_t *t = &t_rd[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a) && (a & 0xFFF) <= 0xFFC, 1)) {
        uint32_t v; memcpy(&v, t->host + (a & 0xFFF), 4); return __builtin_bswap32(v);
    }
    return rd_slow(a, 4, FCD, 0);
}
static inline void mmu_wr8(uint32_t a, uint32_t v)
{
    const tlb_t *t = &t_wr[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a), 1)) { t->host[a & 0xFFF] = (uint8_t)v; return; }
    wr_slow(a, 1, v & 0xFF, FCD);
}
static inline void mmu_wr16(uint32_t a, uint32_t v)
{
    const tlb_t *t = &t_wr[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a) && (a & 0xFFF) != 0xFFF, 1)) {
        uint16_t x = __builtin_bswap16((uint16_t)v); memcpy(t->host + (a & 0xFFF), &x, 2); return;
    }
    wr_slow(a, 2, v & 0xFFFF, FCD);
}
static inline void mmu_wr32(uint32_t a, uint32_t v)
{
    const tlb_t *t = &t_wr[SUP][(a >> 12) % TN];
    if (__builtin_expect(t->tag == KEY(a) && (a & 0xFFF) <= 0xFFC, 1)) {
        uint32_t x = __builtin_bswap32(v); memcpy(t->host + (a & 0xFFF), &x, 4); return;
    }
    wr_slow(a, 4, v, FCD);
}
static inline uint32_t mmu_rdsz(uint32_t a, int sz) { return sz == 4 ? mmu_rd32(a) : sz == 2 ? mmu_rd16(a) : mmu_rd8(a); }
static inline void mmu_wrsz(uint32_t a, int sz, uint32_t v) { if (sz == 4) mmu_wr32(a, v); else if (sz == 2) mmu_wr16(a, v); else mmu_wr8(a, v); }
static inline void mmu_push32(cpu_t *c, uint32_t v) { c->a[7] -= 4; mmu_wr32(c->a[7], v); }
static inline void mmu_push16(cpu_t *c, uint32_t v) { c->a[7] -= 2; mmu_wr16(c->a[7], v); }
static inline uint32_t mmu_pop32(cpu_t *c) { uint32_t v = mmu_rd32(c->a[7]); c->a[7] += 4; return v; }
static inline uint32_t mmu_pop16(cpu_t *c) { uint32_t v = mmu_rd16(c->a[7]); c->a[7] += 2; return v; }
static uint32_t mmu_code16(uint32_t a)
{
    const tlb_t *t = &t_rd[SUP][(a >> 12) % TN];
    if (t->tag == KEY(a) && !(a & 1)) return (uint32_t)t->host[a & 0xFFF] << 8 | t->host[(a & 0xFFF) + 1];
    return rd_slow(a, 2, FCP, 1);
}
static uint32_t mmu_code32(uint32_t a) { uint32_t h = mmu_code16(a); return h << 16 | mmu_code16(a + 2); }

/* MOVEC: 0 = the 68030 has no such register */
static int mmu_movec(cpu_t *c, int cr, uint32_t *reg, int write)
{
    uint32_t *p;
    switch (cr) {
    case 0x000: p = &m_sfc; break;
    case 0x001: p = &m_dfc; break;
    case 0x002: p = &c->cacr; break;
    case 0x800: p = &c->other_sp; break;
    case 0x801: p = &c->vbr; break;
    case 0x802: p = &m_caar; break;
    case 0x803: p = &m_msp; break;
    case 0x804: p = &c->a[7]; break;
    default: return 0;
    }
    if (!write) *reg = *p;
    else *p = cr < 2 ? *reg & 7 : cr == 2 ? *reg & 0x3313 : *reg;   /* CACR: the "clear" bits read as 0 */
    return 1;
}

/* RESET: the kernel's last instruction before it jumps to the ROM */
static void mmu_reset_insn(cpu_t *c) { (void)c; u_stop = 1; }

#include "cpu.c"

/* ------------------------------------------------------------------ */
/* Execution                                                            */

#define ICN 131072
/* the decoded instructions, a cache line each: fields that only the JIT and
 * the WHDLoad mode use hold, from flow on, the page's p_gen when it was decoded */
_Static_assert(sizeof(insn_t) == 64 && offsetof(insn_t, flow) == 60, "insn_t: see unix_cpu.c");
static insn_t *ic;
static inline uint32_t ic_gen(const insn_t *i) { uint32_t g; memcpy(&g, &i->flow, 4); return g; }
static cpu_t snap;              /* the registers before the instruction */
static uint32_t u_ring[32];
static unsigned u_ringpos;
#define SNAP_SIZE offsetof(cpu_t, cur)

static int exc(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia)
{
    if (u_trace && (vec < 32 || u_trace > 1)) fprintf(stderr, "[exception %u at $%08x, sr $%04x]\n", vec, ia, get_sr(c));
    uint32_t a = c->vbr + vec * 4, h;
    tlb_t *t = &t_rd[1][(a >> 12) % TN];
    h = t->tag == KEY(a) ? __builtin_bswap32(*(uint32_t *)(void *)(t->host + (a & 0xFFF))) : rd_slow(a, 4, 5, 0);
    cpu_frame(c, vec, pc, ia, h, -1);
    return 1;
}

/* the bus error (vector 2) or address error (3) flt describes, in the
 * 68030's frames: $A for data, $B for an instruction, whose address the
 * short one could not tell */
static void bus_error(cpu_t *c)
{
    uint32_t sr = get_sr(c), sp;
    uint32_t h = rd_slow(c->vbr + (uint32_t)flt.vec * 4, 4, 5, 0);
    set_sr(c, (sr | 0x2000) & ~0xD000u);
    int n = flt.code ? 92 : 32;
    sp = c->a[7] - (uint32_t)n;
    for (int i = 0; i < n; i += 2) wr16(sp + (uint32_t)i, 0);
    wr16(sp, sr);
    wr32(sp + 2, c->pc);
    wr16(sp + 6, (flt.code ? 0xB000u : 0xA000u) | (uint32_t)flt.vec * 4);
    wr32(sp + 0x10, flt.va);
    if (flt.code) {
        wr16(sp + 0x0A, 0x5000u | (uint32_t)flt.fc);                                     /* stage B: fault, run it again */
        wr32(sp + 0x24, flt.va);
    } else {
        int sz = flt.sz == 4 ? 0 : flt.sz;
        wr16(sp + 0x0A, 0x0100u | (flt.write ? 0 : 0x40u) | (uint32_t)sz << 4 | (uint32_t)flt.fc);
    }
    c->a[7] = sp;
    c->pc = h;
}

void u_cpu_init(void)
{
    uint32_t np = (U_CHIP + u_fast_size) >> 12;
    p_code = calloc(np, 1);
    p_gen = calloc(np, sizeof *p_gen);
    uint8_t *raw = calloc(ICN + 1, sizeof *ic);
    ic = raw ? (insn_t *)(void *)(((uintptr_t)raw + 63) & ~(uintptr_t)63) : NULL;
    if (!p_code || !p_gen || !ic) { fprintf(stderr, "ami68x: out of memory\n"); exit(20); }
}

void u_cpu_start(const uint32_t d[8], const uint32_t a[8], uint32_t pc)
{
    cpu_t *c = &g_cpu;
    memset(c, 0, sizeof *c);
    memset(p_code, 0, (U_CHIP + u_fast_size) >> 12);
    for (uint32_t i = 0; i < (U_CHIP + u_fast_size) >> 12; i++) p_gen[i] = ++gen_last;
    for (int i = 0; i < ICN; i++) ic[i].pc = 1;
    m_tc = m_tt[0] = m_tt[1] = 0;
    mmu_fpu_used = 0;
    tlb_flush();
    memcpy(c->d, d, 32);
    memcpy(c->a, a, 32);
    c->pc = pc;
    c->sr_hi = 0x2700;
    g_sv_stacks = 1;
    g_exc_hook = exc;
}

void u_cpu_dump(void)
{
    cpu_t *c = &g_cpu;
    fprintf(stderr, "  %llu flushes, %llu pages looked up, %llu instructions decoded, %llu pages of code\n",
            (unsigned long long)n_flush, (unsigned long long)n_fill, (unsigned long long)n_dec, (unsigned long long)n_code);
    fprintf(stderr, "  last instructions:");
    for (unsigned i = 0; i < 32; i++) fprintf(stderr, "%s$%08x", i % 8 ? " " : "\n    ", u_ring[(u_ringpos + i) & 31]);
    fprintf(stderr, "\n  tc $%08x srp $%08x crp $%08x vbr $%08x other sp $%08x\n", m_tc, m_srp[1], m_crp[1], c->vbr, c->other_sp);
    cpu_dump(c);
}

/* the instruction at the PC, decoded: from the cache, or now */
static const insn_t *fetch(cpu_t *c)
{
    static insn_t once;
    uint32_t pc = c->pc, key = (pc & PG) | SUP;
    if (__builtin_expect(key != ip_key, 0)) {
        if (pc & 1) { mmu_code16(pc & ~1u); flt.va = pc; flt.write = 0; flt.sz = 2; flt.code = 1; flt.fc = FCP; flt.vec = 3; longjmp(u_env, 1); }
        tlb_t *t = &t_rd[SUP][(pc >> 12) % TN];
        if (t->slow != KEY(pc)) t = tlb_fill(pc, SUP, 0, 2, 1, FCP);
        if (!t->host) mmu_fault(pc, 0, 2, 1, FCP);
        ip_off = (uint32_t)(t->host - u_ram);
        ip_key = key;
    }
    if (__builtin_expect(pc & 1, 0)) { ip_key = 2; return fetch(c); }
    uint32_t pn = ip_off >> 12;
    insn_t *e = &ic[((ip_off | (pc & 0xFFF)) >> 1) % ICN];
    if (__builtin_expect(e->pc == pc && ic_gen(e) == p_gen[pn], 1)) return e;
    decode_insn(pc, &once);
    n_dec++;
    if (((once.next - 1) ^ pc) & PG) return &once;      /* its end is in another page: not kept */
    if (!p_code[pn]) {                                  /* writes there must be seen from now on */
        p_code[pn] = 1;
        n_code++;
        for (int s = 0; s < 2; s++)
            for (int i = 0; i < TN; i++)
                if (t_wr[s][i].host == u_ram + ip_off) t_wr[s][i].tag = 0;
    }
    memcpy(&once.flow, &p_gen[pn], 4);
    *e = once;
    return e;
}

void u_cpu_run(void)
{
    cpu_t *c = &g_cpu;
    static int nested;
    nested = 0;
    if (setjmp(u_env)) {
        c = &g_cpu;
        if (nested) {
            fprintf(stderr, "\n*** ami68x: double bus error at $%08x, the 68030 halts\n", flt.va);
            u_stop = 2;
            return;
        }
        memcpy(c, &snap, SNAP_SIZE);
        nested = 1;
        bus_error(c);
        nested = 0;
        u_time++;
    }
    while (!u_stop) {
        if (__builtin_expect(u_time >= u_next, 0)) u_events();
        if (__builtin_expect(u_ipl > ((c->sr_hi >> 8) & 7), 0)) {
            c->stopped = 0;
            memcpy(&snap, c, SNAP_SIZE);
            uint32_t vec = 24 + (uint32_t)u_ipl;
            int l = u_ipl;
            cpu_frame(c, vec, c->pc, c->pc, rd_slow(c->vbr + vec * 4, 4, 5, 0), l);
        }
        if (__builtin_expect(c->stopped, 0)) { if (u_next > u_time) { u_idle += u_next - u_time; u_time = u_next; } continue; }
        memcpy(&snap, c, SNAP_SIZE);    /* what a bus error goes back to */
        const insn_t *in = fetch(c);
        __builtin_prefetch(in + 6);     /* the table does not fit in the host's cache: ask for what comes next */
        u_ring[u_ringpos++ & 31] = in->pc;
        uint16_t tr = c->sr_hi & 0x8000;
        c->cur = in;
        c->pc = in->next;
        in->fn(c, in);
        if (__builtin_expect(tr, 0)) { memcpy(&snap, c, SNAP_SIZE); exc(c, 9, c->pc, in->pc); }
        u_time++;
    }
}
