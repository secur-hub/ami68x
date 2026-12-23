/* 68000/68020 user-mode core.
 *
 * Instructions are decoded ONCE into insn_t records (operands, extension
 * words, PC-relative targets already resolved); translate.c groups them into
 * basic blocks and caches them.  The handlers below execute one decoded
 * instruction; the JIT (jit_x64.c) emits native code for the common ones and
 * calls these handlers for the rest.
 */
#include "cpu.h"
#include "util.h"
#include <stdarg.h>
#include <stdlib.h>
#include <setjmp.h>

#ifdef CPU_MMU
/* unix_cpu.c compiles this file a second time, as the 68030 with its MMU of
 * the Unix mode: every access goes through the address translation there */
#define rd8  mmu_rd8
#define rd16 mmu_rd16
#define rd32 mmu_rd32
#define wr8  mmu_wr8
#define wr16 mmu_wr16
#define wr32 mmu_wr32
#define rdsz mmu_rdsz
#define wrsz mmu_wrsz
#define push16 mmu_push16
#define push32 mmu_push32
#define pop16  mmu_pop16
#define pop32  mmu_pop32
#define code16 mmu_code16
#define code32 mmu_code32
#else
/* The interpreter's memory accesses: those to the CIAs and the custom chips
 * go straight to their registers (g_mmio in mem.h), without the fault that
 * the unmapped pages would give: games read some of them thousands of times
 * a frame. */
static inline uint32_t cpu_rd8(uint32_t a)
{
    uint8_t b[4];
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 1, 0)) return b[0];
    return rd8(a);
}
static inline uint32_t cpu_rd16(uint32_t a)
{
    uint8_t b[4];
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 2, 0)) return (uint32_t)b[0] << 8 | b[1];
    return rd16(a);
}
static inline uint32_t cpu_rd32(uint32_t a)
{
    uint8_t b[4];
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 4, 0))
        return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    return rd32(a);
}
static inline void cpu_wr8(uint32_t a, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)v };
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 1, 1)) return;
    wr8(a, v);
}
static inline void cpu_wr16(uint32_t a, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 8), (uint8_t)v };
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 2, 1)) return;
    wr16(a, v);
}
static inline void cpu_wr32(uint32_t a, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    if (__builtin_expect(mmio_near(a), 0) && g_mmio && g_mmio(a, b, 4, 1)) return;
    wr32(a, v);
}
static inline uint32_t cpu_rdsz(uint32_t a, int sz) { return sz == 4 ? cpu_rd32(a) : sz == 2 ? cpu_rd16(a) : cpu_rd8(a); }
static inline void cpu_wrsz(uint32_t a, int sz, uint32_t v) { if (sz == 4) cpu_wr32(a, v); else if (sz == 2) cpu_wr16(a, v); else cpu_wr8(a, v); }
#define rd8  cpu_rd8
#define rd16 cpu_rd16
#define rd32 cpu_rd32
#define wr8  cpu_wr8
#define wr16 cpu_wr16
#define wr32 cpu_wr32
#define rdsz cpu_rdsz
#define wrsz cpu_wrsz
#define code16 rd16
#define code32 rd32
#endif

cpu_t g_cpu;
jmp_buf *g_guru_jmp;   /* test harness: turn a guru into a longjmp */
uint32_t g_ret_stub;

#define MASK(sz) ((sz) == 4 ? 0xFFFFFFFFu : (sz) == 2 ? 0xFFFFu : 0xFFu)
#define MSB(sz)  ((sz) == 4 ? 0x80000000u : (sz) == 2 ? 0x8000u : 0x80u)

static inline int32_t sext(uint32_t v, int sz)
{
    return sz == 1 ? (int8_t)v : sz == 2 ? (int16_t)v : (int32_t)v;
}

static inline void setd(cpu_t *c, int r, int sz, uint32_t v)
{
    if (sz == 4) c->d[r] = v;
    else if (sz == 2) c->d[r] = (c->d[r] & 0xFFFF0000u) | (v & 0xFFFF);
    else c->d[r] = (c->d[r] & 0xFFFFFF00u) | (v & 0xFF);
}

static inline void flags_nz(cpu_t *c, uint32_t r, int sz)
{
    r &= MASK(sz);
    c->n = (r & MSB(sz)) != 0;
    c->z = r == 0;
}

static inline void flags_logic(cpu_t *c, uint32_t r, int sz)
{
    flags_nz(c, r, sz);
    c->v = 0;
    c->c = 0;
}

uint32_t get_sr(cpu_t *c)
{
    return c->sr_hi | (c->x << 4) | (c->n << 3) | (c->z << 2) | (c->v << 1) | c->c;
}

static inline void set_ccr(cpu_t *c, uint32_t v)
{
    c->x = (v >> 4) & 1; c->n = (v >> 3) & 1; c->z = (v >> 2) & 1;
    c->v = (v >> 1) & 1; c->c = v & 1;
}

/* WHDLoad mode: separate supervisor and user stacks (other_sp holds the
 * one not in use). Under AmigaOS ami68x keeps one stack, as before. */
int g_sv_stacks;

void set_sr(cpu_t *c, uint32_t v)
{
    if (g_sv_stacks && ((c->sr_hi ^ v) & 0x2000)) {
        uint32_t t = c->a[7];
        c->a[7] = c->other_sp;
        c->other_sp = t;
    }
    c->sr_hi = v & 0xF700;
    set_ccr(c, v);
}

int test_cc(cpu_t *c, int cc)
{
    switch (cc) {
    case 0:  return 1;
    case 1:  return 0;
    case 2:  return !c->c && !c->z;
    case 3:  return c->c || c->z;
    case 4:  return !c->c;
    case 5:  return c->c;
    case 6:  return !c->z;
    case 7:  return c->z;
    case 8:  return !c->v;
    case 9:  return c->v;
    case 10: return !c->n;
    case 11: return c->n;
    case 12: return c->n == c->v;
    case 13: return c->n != c->v;
    case 14: return !c->z && c->n == c->v;
    default: return c->z || c->n != c->v;
    }
}

/* ------------------------------------------------------------------ */
/* Diagnostics                                                         */

#ifndef CPU_MMU
extern uint32_t g_pc_ring[64];
extern unsigned g_pc_ring_pos;
#endif

void cpu_dump(cpu_t *c)
{
#ifndef CPU_MMU
    if (getenv("AMI68X_PCTRACE")) {
        fprintf(stderr, "  last blocks:");
        for (unsigned i = 0; i < 64; i++) {
            uint32_t pc = g_pc_ring[(g_pc_ring_pos + i) & 63];
            if (pc) fprintf(stderr, "%s$%08x", i % 8 ? " " : "\n    ", pc);
        }
        fprintf(stderr, "\n");
        const char *dm = getenv("AMI68X_DUMP");          /* addr,len (hex) */
        unsigned da, dl;
        if (dm && sscanf(dm, "%x,%x", &da, &dl) == 2 && mem_valid(da, dl)) {
            fprintf(stderr, "  memory at $%08x:", da);
            for (uint32_t i = 0; i < dl; i += 4) fprintf(stderr, "%s%08x", i % 32 ? " " : "\n    ", rd32(da + i));
            fprintf(stderr, "\n");
        }
        uint32_t at = (c->cur ? c->cur->pc : c->pc) & ~1u;
        extern const char *hle_name(uint32_t id) __attribute__((weak));   /* absent in the test harnesses */
        if (hle_name && mem_valid(at, 2) && (rd16(at) & 0xF000) == 0xA000)
            fprintf(stderr, "  native at $%08x: %s\n", at, hle_name(rd16(at) & 0x0FFF));
        if (mem_valid(at - 32, 64)) {
            fprintf(stderr, "  code at $%08x:", at - 32);
            for (uint32_t i = 0; i < 64; i += 2) fprintf(stderr, "%s%04x", i % 32 ? " " : "\n    ", rd16(at - 32 + i));
            fprintf(stderr, "\n");
        }
    }
#endif
    fprintf(stderr, "  PC=$%08x SR=$%04x  (insn at $%08x)\n", c->pc, get_sr(c),
            c->cur ? c->cur->pc : 0);
    for (int i = 0; i < 8; i++)
        fprintf(stderr, "  D%d=$%08x%s", i, c->d[i], i == 3 || i == 7 ? "\n" : "");
    for (int i = 0; i < 8; i++)
        fprintf(stderr, "  A%d=$%08x%s", i, c->a[i], i == 3 || i == 7 ? "\n" : "");
}

const char *(*g_guru_who)(void);    /* the OS layer names the running task */

void guru(cpu_t *c, const char *fmt, ...)
{
    va_list ap;
    if (g_guru_jmp) {
        if (getenv("GURU_DEBUG")) { va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap); fprintf(stderr, "\n"); }
        longjmp(*g_guru_jmp, 1);
    }
    fflush(stdout);
    fprintf(stderr, "\n*** Guru Meditation: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    if (g_guru_who && g_guru_who()) fprintf(stderr, " (task \"%s\")", g_guru_who());
    fprintf(stderr, "\n");
    cpu_dump(c);
    exit(20);
}

/* ------------------------------------------------------------------ */
/* Effective addresses                                                 */

static inline uint32_t xidx(cpu_t *c, const ea_t *e)
{
    uint32_t x = e->xreg < 8 ? c->d[e->xreg] : c->a[e->xreg - 8];
    if (!e->xlong) x = (uint32_t)(int32_t)(int16_t)x;
    return x << e->scale;
}

static uint32_t ea_full(cpu_t *c, const ea_t *e)
{
    uint32_t base = (e->base ? c->a[e->reg] : 0) + (uint32_t)e->disp;
    uint32_t x = e->xreg != 0xFF ? xidx(c, e) : 0;
    switch (e->ind) {
    case 0:  return base + x;
    case 1:  return rd32(base + x) + (uint32_t)e->od;
    default: return rd32(base) + x + (uint32_t)e->od;
    }
}

static inline uint32_t ea_addr(cpu_t *c, const ea_t *e, int sz)
{
    uint32_t a;
    switch (e->mode) {
    case EA_IND:     return c->a[e->reg];
    case EA_POSTINC: a = c->a[e->reg]; c->a[e->reg] = a + ((sz == 1 && e->reg == 7) ? 2 : sz); return a;
    case EA_PREDEC:  a = c->a[e->reg] - ((sz == 1 && e->reg == 7) ? 2 : sz); c->a[e->reg] = a; return a;
    case EA_DISP:    return c->a[e->reg] + (uint32_t)e->disp;
    case EA_INDEX:   return c->a[e->reg] + (uint32_t)e->disp + xidx(c, e);
    case EA_ABS:     return (uint32_t)e->disp;
    case EA_FULL:    return ea_full(c, e);
    }
    guru(c, "internal: no address for EA mode %d", e->mode);
}

static inline uint32_t ea_read(cpu_t *c, const ea_t *e, int sz)
{
    switch (e->mode) {
    case EA_DREG: return c->d[e->reg] & MASK(sz);
    case EA_AREG: return c->a[e->reg] & MASK(sz);
    case EA_IMM:  return (uint32_t)e->disp & MASK(sz);
    default:      return rdsz(ea_addr(c, e, sz), sz);
    }
}

static inline void ea_write(cpu_t *c, const ea_t *e, int sz, uint32_t v)
{
    switch (e->mode) {
    case EA_DREG: setd(c, e->reg, sz, v); break;
    case EA_AREG: c->a[e->reg] = v; break;
    default:      wrsz(ea_addr(c, e, sz), sz, v); break;
    }
}

/* Read-modify-write helper: resolves the address once. */
typedef struct { uint32_t addr; int reg; } rmw_t;   /* always initialised by rmw_read */

static inline uint32_t rmw_read(cpu_t *c, const ea_t *e, int sz, rmw_t *r)
{
    if (e->mode == EA_DREG) { r->reg = e->reg; r->addr = 0; return c->d[e->reg] & MASK(sz); }
    r->reg = -1;
    r->addr = ea_addr(c, e, sz);
    return rdsz(r->addr, sz);
}

static inline void rmw_write(cpu_t *c, int sz, const rmw_t *r, uint32_t v)
{
    if (r->reg >= 0) setd(c, r->reg, sz, v);
    else wrsz(r->addr, sz, v);
}

/* ------------------------------------------------------------------ */
/* ALU                                                                 */


static inline uint32_t do_add(cpu_t *c, uint32_t s, uint32_t d, int sz)
{
    uint32_t m = MSB(sz), r = (d + s) & MASK(sz);
    c->n = (r & m) != 0;
    c->z = r == 0;
    c->v = (((s ^ r) & (d ^ r)) & m) != 0;
    c->c = c->x = (((s & d) | (~r & (s | d))) & m) != 0;
    return r;
}

static inline uint32_t do_sub(cpu_t *c, uint32_t s, uint32_t d, int sz)
{
    uint32_t m = MSB(sz), r = (d - s) & MASK(sz);
    c->n = (r & m) != 0;
    c->z = r == 0;
    c->v = (((s ^ d) & (r ^ d)) & m) != 0;
    c->c = c->x = (((s & ~d) | (r & ~d) | (s & r)) & m) != 0;
    return r;
}

static inline void do_cmp(cpu_t *c, uint32_t s, uint32_t d, int sz)
{
    uint32_t m = MSB(sz), r = (d - s) & MASK(sz);
    c->n = (r & m) != 0;
    c->z = r == 0;
    c->v = (((s ^ d) & (r ^ d)) & m) != 0;
    c->c = (((s & ~d) | (r & ~d) | (s & r)) & m) != 0;
}

static inline uint32_t alu(cpu_t *c, int op, uint32_t s, uint32_t d, int sz)
{
    uint32_t r;
    switch (op) {
    case ALU_ADD: return do_add(c, s, d, sz);
    case ALU_SUB: return do_sub(c, s, d, sz);
    case ALU_CMP: do_cmp(c, s, d, sz); return d;
    case ALU_AND: r = s & d; break;
    case ALU_OR:  r = s | d; break;
    default:      r = s ^ d; break;
    }
    flags_logic(c, r, sz);
    return r;
}

/* ------------------------------------------------------------------ */
/* Handlers                                                            */

#define OP(name) static void name(cpu_t *c, const insn_t *in)

OP(op_nop) { (void)c; (void)in; }

OP(op_move)
{
    uint32_t v = ea_read(c, &in->src, in->sz);
    ea_write(c, &in->dst, in->sz, v);
    flags_logic(c, v, in->sz);
}

OP(op_movea) { c->a[in->r1] = (uint32_t)sext(ea_read(c, &in->src, in->sz), in->sz); }
OP(op_moveq) { c->d[in->r1] = (uint32_t)in->imm; flags_logic(c, (uint32_t)in->imm, 4); }
OP(op_lea)   { c->a[in->r1] = ea_addr(c, &in->src, 4); }
OP(op_pea)   { uint32_t a = ea_addr(c, &in->src, 4); push32(c, a); }

OP(op_alu_to_dn)
{
    uint32_t s = ea_read(c, &in->src, in->sz);
    uint32_t r = alu(c, in->cc, s, c->d[in->r1] & MASK(in->sz), in->sz);
    if (in->cc != ALU_CMP) setd(c, in->r1, in->sz, r);
}

OP(op_alu_to_ea)
{
    rmw_t m;
    uint32_t s = ea_read(c, &in->src, in->sz);
    uint32_t d = rmw_read(c, &in->dst, in->sz, &m);
    uint32_t r = alu(c, in->cc, s, d, in->sz);
    if (in->cc != ALU_CMP) rmw_write(c, in->sz, &m, r);
}

OP(op_adda) { c->a[in->r1] += (uint32_t)sext(ea_read(c, &in->src, in->sz), in->sz); }
OP(op_suba) { c->a[in->r1] -= (uint32_t)sext(ea_read(c, &in->src, in->sz), in->sz); }
OP(op_cmpa) { do_cmp(c, (uint32_t)sext(ea_read(c, &in->src, in->sz), in->sz), c->a[in->r1], 4); }

OP(op_addx)
{
    rmw_t m;
    int sz = in->sz;
    uint32_t s = ea_read(c, &in->src, sz);
    uint32_t d = rmw_read(c, &in->dst, sz, &m);
    uint32_t r = (d + s + c->x) & MASK(sz), msb = MSB(sz);
    c->n = (r & msb) != 0;
    if (r) c->z = 0;
    c->v = (((s ^ r) & (d ^ r)) & msb) != 0;
    c->c = c->x = (((s & d) | (~r & (s | d))) & msb) != 0;
    rmw_write(c, sz, &m, r);
}

OP(op_subx)
{
    rmw_t m;
    int sz = in->sz;
    uint32_t s = ea_read(c, &in->src, sz);
    uint32_t d = rmw_read(c, &in->dst, sz, &m);
    uint32_t r = (d - s - c->x) & MASK(sz), msb = MSB(sz);
    c->n = (r & msb) != 0;
    if (r) c->z = 0;
    c->v = (((s ^ d) & (r ^ d)) & msb) != 0;
    c->c = c->x = (((s & ~d) | (r & ~d) | (s & r)) & msb) != 0;
    rmw_write(c, sz, &m, r);
}

OP(op_neg)
{
    rmw_t m;
    uint32_t d = rmw_read(c, &in->dst, in->sz, &m);
    rmw_write(c, in->sz, &m, do_sub(c, d, 0, in->sz));
}

OP(op_negx)
{
    rmw_t m;
    int sz = in->sz;
    uint32_t s = rmw_read(c, &in->dst, sz, &m), d = 0;
    uint32_t r = (d - s - c->x) & MASK(sz), msb = MSB(sz);
    c->n = (r & msb) != 0;
    if (r) c->z = 0;
    c->v = (((s ^ d) & (r ^ d)) & msb) != 0;
    c->c = c->x = (((s & ~d) | (r & ~d) | (s & r)) & msb) != 0;
    rmw_write(c, sz, &m, r);
}

OP(op_not)
{
    rmw_t m;
    uint32_t r = ~rmw_read(c, &in->dst, in->sz, &m);
    flags_logic(c, r, in->sz);
    rmw_write(c, in->sz, &m, r);
}

OP(op_clr) { ea_write(c, &in->dst, in->sz, 0); c->n = 0; c->z = 1; c->v = 0; c->c = 0; }
OP(op_tst) { flags_logic(c, ea_read(c, &in->src, in->sz), in->sz); }
OP(op_scc) { ea_write(c, &in->dst, 1, test_cc(c, in->cc) ? 0xFF : 0); }

OP(op_tas)
{
    rmw_t m;
    uint32_t v = rmw_read(c, &in->dst, 1, &m);
    flags_logic(c, v, 1);
    rmw_write(c, 1, &m, v | 0x80);
}

OP(op_ext)
{
    uint32_t v = c->d[in->r1];
    if (in->cc == 0) { v = (uint32_t)(int8_t)v & 0xFFFF; setd(c, in->r1, 2, v); flags_logic(c, v, 2); }
    else if (in->cc == 1) { v = (uint32_t)(int16_t)v; c->d[in->r1] = v; flags_logic(c, v, 4); }
    else { v = (uint32_t)(int8_t)v; c->d[in->r1] = v; flags_logic(c, v, 4); }
}

OP(op_swap)
{
    uint32_t v = c->d[in->r1];
    v = (v >> 16) | (v << 16);
    c->d[in->r1] = v;
    flags_logic(c, v, 4);
}

OP(op_exg)
{
    uint32_t *x = in->cc == 1 ? &c->a[in->r1] : &c->d[in->r1];
    uint32_t *y = in->cc == 0 ? &c->d[in->r2] : &c->a[in->r2];
    uint32_t t = *x; *x = *y; *y = t;
}

OP(op_link)
{
    push32(c, c->a[in->r1] - (in->r1 == 7 ? 4 : 0));   /* LINK A7 stores the decremented SP */
    c->a[in->r1] = c->a[7];
    c->a[7] += (uint32_t)in->imm;
}

OP(op_unlk)
{
    c->a[7] = c->a[in->r1];
    c->a[in->r1] = pop32(c);
}

/* --- control flow --- */
OP(op_bra)  { c->pc = (uint32_t)in->imm; }
OP(op_bsr)  { push32(c, c->pc); c->pc = (uint32_t)in->imm; }
OP(op_bcc)  { if (test_cc(c, in->cc)) c->pc = (uint32_t)in->imm; }
OP(op_dbcc)
{
    if (!test_cc(c, in->cc)) {
        uint32_t w = (c->d[in->r1] - 1) & 0xFFFF;
        c->d[in->r1] = (c->d[in->r1] & 0xFFFF0000u) | w;
        if (w != 0xFFFF) c->pc = (uint32_t)in->imm;
    }
}
OP(op_jmp) { c->pc = ea_addr(c, &in->src, 4); }
OP(op_jsr) { uint32_t a = ea_addr(c, &in->src, 4); push32(c, c->pc); c->pc = a; }
OP(op_rts) { c->pc = pop32(c); }
OP(op_rtd) { c->pc = pop32(c); c->a[7] += (uint32_t)in->imm; }
OP(op_rtr) { set_ccr(c, pop16(c)); c->pc = pop32(c); }
static int exception(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia);
int (*g_exc_hook)(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia);
static inline int priv(cpu_t *c, const insn_t *in)
{
    if (!g_exc_hook || (c->sr_hi & 0x2000)) return 0;
    exception(c, 8, in->pc, in->pc);
    return 1;
}

OP(op_rte)
{
    if (priv(c, in)) return;
    uint32_t sr = pop16(c);
    c->pc = pop32(c);
    uint32_t fmt = pop16(c) >> 12;
    if (fmt == 2) c->a[7] += 4;
#ifdef CPU_MMU
    else if (fmt == 9) c->a[7] += 12;           /* coprocessor, mid-instruction */
    else if (fmt == 10) c->a[7] += 24;          /* bus error: the instruction starts again */
    else if (fmt == 11) c->a[7] += 84;
#endif
    else if (fmt != 0) guru(c, "RTE with unsupported stack frame format %u", fmt);
    set_sr(c, sr);
}

/* An exception the running task catches: with a tc_TrapCode of its own, the
 * CPU's frame (format 0: SR, PC, vector offset) is built in supervisor mode,
 * the trap number pushed on top, and the handler runs, as exec does on a
 * real Amiga (ShowConfig catches the line-F of a PMOVE to find the MMU).
 * The handler drops the number and returns with RTE. 0: nobody catches it. */
uint32_t (*g_trap_code)(void);

/* The 68020's frame for vector vec, in supervisor mode (SR's S set, T
 * cleared, the interrupt mask raised to ipl if not -1), then on through
 * the handler. Format 2 (with the instruction's address) for CHK, TRAPV,
 * TRAPcc, division by zero and trace, format 0 for the others. */
void cpu_frame(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia, uint32_t handler, int ipl)
{
    uint32_t sr = get_sr(c);
    uint32_t nsr = (sr | 0x2000) & ~0xD000u;
    if (ipl >= 0) nsr = (nsr & ~0x0700u) | (uint32_t)ipl << 8;
    set_sr(c, nsr);
    if (vec == 5 || vec == 6 || vec == 7 || vec == 9) { push32(c, ia); push16(c, 0x2000 | vec * 4); }
    else push16(c, vec * 4);
    push32(c, pc);
    push16(c, sr);
    c->pc = handler;
    c->stopped = 0;
    c->exit_req = 1;
}

/* An exception: pc is the address the frame holds, ia the instruction's.
 * With g_exc_hook (the WHDLoad mode) the hook decides: it builds the frame
 * or stops the program; otherwise only the ones AmigaOS hands to a task's
 * tc_TrapCode are caught. 1 = taken (c->pc set), 0 = nobody catches it. */
static int exception(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia)
{
    if (g_exc_hook) { c->exit_req = 1; return g_exc_hook(c, vec, pc, ia); }
    /* a vector the program put in the table itself (the VBR is 0): the CPU
       goes there, as on the Amiga, before exec's tc_TrapCode. Games for the
       Workbench do so to catch TRAP #n (WBArmy: its own handlers at $80);
       ami68x leaves the table empty */
    if ((vec >= 4 && vec <= 11) || (vec >= 32 && vec <= 47)) {
        uint32_t v = rd32(vec * 4);
        if (v && !(v & 1) && mem_valid(v, 2)) { cpu_frame(c, vec, pc, ia, v, -1); return 1; }
    }
    if (vec != 4 && vec != 10 && vec != 11 && (vec < 32 || vec > 47)) return 0;
    uint32_t h = g_trap_code ? g_trap_code() : 0;
    if (!h || h & 1) return 0;
    uint32_t sr = get_sr(c);
    push16(c, vec * 4);
    push32(c, pc);
    push16(c, sr);
    set_sr(c, (sr | 0x2000) & ~0x8000u);
    push32(c, vec);
    c->pc = h;
    return 1;
}

OP(op_illegal)
{
    if (exception(c, (in->op & 0xF000) == 0xA000 ? 10 : (in->op & 0xF000) == 0xF000 ? 11 : 4, in->pc, in->pc)) return;
    if ((in->op & 0xF000) == 0xF000)
        guru(c, "unimplemented line-F instruction $%04x at $%08x (FPU/MMU code?)", in->op, in->pc);
    guru(c, "illegal instruction $%04x at $%08x", in->op, in->pc);
}
OP(op_trap)
{
    if (exception(c, 32 + (uint32_t)in->imm, c->pc, in->pc)) return;
    guru(c, "TRAP #%d at $%08x (no trap handler)", in->imm, in->pc);
}
/* user mode on a privileged instruction: the exception (WHDLoad mode only;
 * under AmigaOS ami68x lets programs run them, as before) */
int cpu_exception(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia) { return exception(c, vec, pc, ia); }

OP(op_trapv)   { if (c->v && !exception(c, 7, c->pc, in->pc)) guru(c, "TRAPV at $%08x", in->pc); }
OP(op_trapcc)  { if (test_cc(c, in->cc) && !exception(c, 7, c->pc, in->pc)) guru(c, "TRAPcc at $%08x", in->pc); }
OP(op_stop)
{
    if (!g_exc_hook) guru(c, "STOP instruction at $%08x", in->pc);
    if (priv(c, in)) return;
    set_sr(c, (uint32_t)in->imm);
    c->stopped = 1;                 /* cpu_run's hook waits for an interrupt */
    c->exit_req = 1;
}
#ifdef CPU_MMU
OP(op_reset)   { if (priv(c, in)) return; mmu_reset_insn(c); }
#else
OP(op_reset)   { if (priv(c, in)) return; /* harmless without hardware */ }
#endif

OP(op_chk)
{
    int32_t bound = sext(ea_read(c, &in->src, in->sz), in->sz);
    int32_t v = sext(c->d[in->r1], in->sz);
    c->z = v == 0; c->v = 0; c->c = 0;
    if (v < 0) { c->n = 1; if (!exception(c, 6, c->pc, in->pc)) guru(c, "CHK exception at $%08x", in->pc); return; }
    if (v > bound) { c->n = 0; if (!exception(c, 6, c->pc, in->pc)) guru(c, "CHK exception at $%08x", in->pc); }
}

/* --- status register --- */
OP(op_move_to_ccr)   { set_ccr(c, ea_read(c, &in->src, 2)); }
OP(op_move_to_sr)    { if (priv(c, in)) return; set_sr(c, ea_read(c, &in->src, 2)); if (g_exc_hook) c->exit_req = 1; }   /* an interrupt the new mask lets through: now */
#ifdef CPU_MMU
OP(op_move_from_sr)  { if (priv(c, in)) return; ea_write(c, &in->dst, 2, get_sr(c)); }
#else
OP(op_move_from_sr)  { ea_write(c, &in->dst, 2, get_sr(c)); }   /* privileged from the 68010 on, but WHDLoad emulates it in user mode, as a 68000 has it */
#endif
OP(op_move_from_ccr) { ea_write(c, &in->dst, 2, get_sr(c) & 0x1F); }

OP(op_ccr_imm)
{
    if (in->sz != 1 && priv(c, in)) return;
    uint32_t v = in->sz == 1 ? get_sr(c) & 0xFF : get_sr(c);
    uint32_t i = (uint32_t)in->imm;
    v = in->cc == 0 ? v | i : in->cc == 1 ? v & i : v ^ i;
    if (in->sz == 1) set_ccr(c, v); else { set_sr(c, v); if (g_exc_hook) c->exit_req = 1; }
}

OP(op_movec)
{
    if (priv(c, in)) return;
    int r = (in->ext >> 12) & 15;
    uint32_t *reg = r < 8 ? &c->d[r] : &c->a[r - 8];
    int cr = in->ext & 0xFFF;
#ifdef CPU_MMU
    if (!mmu_movec(c, cr, reg, in->op & 1)) exception(c, 4, in->pc, in->pc);
    return;
#endif
    if (in->op & 1) {   /* Rn -> Rc */
        if (cr == 0x801) c->vbr = *reg;
        else if (cr == 0x002) c->cacr = *reg;
    } else {
        *reg = cr == 0x801 ? c->vbr : cr == 0x002 ? c->cacr : cr == 0x800 ? c->a[7] : 0;
    }
}

OP(op_move_usp)
{
    if (priv(c, in)) return;
    if (in->cc) c->a[in->r1] = g_sv_stacks || c->other_sp ? c->other_sp : c->a[7];
    else c->other_sp = c->a[in->r1];
}

/* --- multiply / divide --- */
OP(op_mulu_w)
{
    uint32_t r = (c->d[in->r1] & 0xFFFF) * ea_read(c, &in->src, 2);
    c->d[in->r1] = r;
    flags_logic(c, r, 4);
}

OP(op_muls_w)
{
    uint32_t r = (uint32_t)((int16_t)c->d[in->r1] * (int16_t)ea_read(c, &in->src, 2));
    c->d[in->r1] = r;
    flags_logic(c, r, 4);
}

static void div_zero(cpu_t *c, const insn_t *in)
{
    if (!exception(c, 5, c->pc, in->pc)) guru(c, "division by zero at $%08x", in->pc);
}

OP(op_divu_w)
{
    uint32_t s = ea_read(c, &in->src, 2), d = c->d[in->r1];
    if (!s) { div_zero(c, in); return; }
    uint32_t q = d / s, r = d % s;
    c->c = 0;
    if (q > 0xFFFF) { c->v = 1; return; }
    c->d[in->r1] = (r << 16) | q;
    c->n = (q & 0x8000) != 0; c->z = q == 0; c->v = 0;
}

OP(op_divs_w)
{
    int32_t s = (int16_t)ea_read(c, &in->src, 2), d = (int32_t)c->d[in->r1];
    if (!s) { div_zero(c, in); return; }
    c->c = 0;
    if (d == INT32_MIN && s == -1) { c->v = 1; return; }
    int32_t q = d / s, r = d % s;
    if (q != (int16_t)q) { c->v = 1; return; }
    c->d[in->r1] = ((uint32_t)(r & 0xFFFF) << 16) | (q & 0xFFFF);
    c->n = (q & 0x8000) != 0; c->z = (q & 0xFFFF) == 0; c->v = 0;
}

OP(op_mull)
{
    uint32_t s = ea_read(c, &in->src, 4);
    int dl = (in->ext >> 12) & 7, dh = in->ext & 7;
    int sgn = (in->ext & 0x800) != 0, big = (in->ext & 0x400) != 0;
    c->c = 0;
    if (sgn) {
        int64_t r = (int64_t)(int32_t)s * (int32_t)c->d[dl];
        if (big) {
            c->d[dh] = (uint32_t)((uint64_t)r >> 32); c->d[dl] = (uint32_t)r;
            c->n = r < 0; c->z = r == 0; c->v = 0;
        } else {
            c->d[dl] = (uint32_t)r;
            c->n = ((uint32_t)r >> 31) & 1; c->z = (uint32_t)r == 0; c->v = r != (int32_t)r;
        }
    } else {
        uint64_t r = (uint64_t)s * c->d[dl];
        if (big) {
            c->d[dh] = (uint32_t)(r >> 32); c->d[dl] = (uint32_t)r;
            c->n = (r >> 63) & 1; c->z = r == 0; c->v = 0;
        } else {
            c->d[dl] = (uint32_t)r;
            c->n = ((uint32_t)r >> 31) & 1; c->z = (uint32_t)r == 0; c->v = (r >> 32) != 0;
        }
    }
}

OP(op_divl)
{
    uint32_t s = ea_read(c, &in->src, 4);
    int dq = (in->ext >> 12) & 7, dr = in->ext & 7;
    int sgn = (in->ext & 0x800) != 0, big = (in->ext & 0x400) != 0;
    if (!s) { div_zero(c, in); return; }
    c->c = 0;
    if (sgn) {
        int64_t dd = big ? (int64_t)(((uint64_t)c->d[dr] << 32) | c->d[dq]) : (int64_t)(int32_t)c->d[dq];
        int64_t ds = (int32_t)s;
        if (ds == -1 && dd == INT64_MIN) { c->v = 1; return; }
        int64_t q = dd / ds, r = dd % ds;
        if (q != (int32_t)q) { c->v = 1; return; }
        c->d[dr] = (uint32_t)r; c->d[dq] = (uint32_t)q;
        c->n = ((uint32_t)q >> 31) & 1; c->z = (uint32_t)q == 0; c->v = 0;
    } else {
        uint64_t dd = big ? (((uint64_t)c->d[dr] << 32) | c->d[dq]) : c->d[dq];
        uint64_t q = dd / s, r = dd % s;
        if (q > 0xFFFFFFFFu) { c->v = 1; return; }
        c->d[dr] = (uint32_t)r; c->d[dq] = (uint32_t)q;
        c->n = ((uint32_t)q >> 31) & 1; c->z = (uint32_t)q == 0; c->v = 0;
    }
}

/* --- BCD (flag behaviour follows Musashi) --- */
OP(op_abcd)
{
    rmw_t m;
    uint32_t s = ea_read(c, &in->src, 1);
    uint32_t d = rmw_read(c, &in->dst, 1, &m);
    uint32_t r = (s & 15) + (d & 15) + c->x;
    uint32_t v = ~r;
    if (r > 9) r += 6;
    r += (s & 0xF0) + (d & 0xF0);
    c->c = c->x = r > 0x99;
    if (c->c) r -= 0xA0;
    c->v = ((v & r) & 0x80) != 0;
    c->n = (r & 0x80) != 0;
    r &= 0xFF;
    if (r) c->z = 0;
    rmw_write(c, 1, &m, r);
}

OP(op_sbcd)
{
    rmw_t m;
    uint32_t s = ea_read(c, &in->src, 1);
    uint32_t d = rmw_read(c, &in->dst, 1, &m);
    uint32_t r = (d & 15) - (s & 15) - c->x;
    uint32_t v = ~r;
    if (r > 9) r -= 6;
    r += (d & 0xF0) - (s & 0xF0);
    c->c = c->x = r > 0x99;
    if (c->c) r += 0xA0;
    c->v = ((v & r) & 0x80) != 0;
    c->n = (r & 0x80) != 0;
    r &= 0xFF;
    if (r) c->z = 0;
    rmw_write(c, 1, &m, r);
}

OP(op_nbcd)
{
    rmw_t m;
    uint32_t d = rmw_read(c, &in->dst, 1, &m);
    uint32_t r = (0x9A - d - c->x) & 0xFF;
    if (r != 0x9A) {
        uint32_t v = ~r;
        if ((r & 0x0F) == 0x0A) r = (r & 0xF0) + 0x10;
        r &= 0xFF;
        c->v = ((v & r) & 0x80) != 0;
        rmw_write(c, 1, &m, r);
        if (r) c->z = 0;
        c->c = c->x = 1;
    } else {
        c->v = 0; c->c = c->x = 0;
    }
    c->n = (r & 0x80) != 0;
}

/* --- bit operations --- */
OP(op_bit)
{
    uint32_t bit = in->src.mode == EA_DREG ? c->d[in->src.reg] : (uint32_t)in->imm;
    if (in->dst.mode == EA_DREG) {
        uint32_t *r = &c->d[in->dst.reg];
        bit &= 31;
        c->z = !((*r >> bit) & 1);
        if (in->cc == 1) *r ^= 1u << bit;
        else if (in->cc == 2) *r &= ~(1u << bit);
        else if (in->cc == 3) *r |= 1u << bit;
        return;
    }
    bit &= 7;
    if (in->cc == 0) {
        c->z = !((ea_read(c, &in->dst, 1) >> bit) & 1);
        return;
    }
    uint32_t a = ea_addr(c, &in->dst, 1), v = rd8(a);
    c->z = !((v >> bit) & 1);
    if (in->cc == 1) v ^= 1u << bit;
    else if (in->cc == 2) v &= ~(1u << bit);
    else v |= 1u << bit;
    wr8(a, v);
}

OP(op_movep)
{
    uint32_t a = c->a[in->r2] + (uint32_t)in->imm;
    switch (in->cc) {
    case 0: setd(c, in->r1, 2, (rd8(a) << 8) | rd8(a + 2)); break;
    case 1: c->d[in->r1] = (rd8(a) << 24) | (rd8(a + 2) << 16) | (rd8(a + 4) << 8) | rd8(a + 6); break;
    case 2: wr8(a, c->d[in->r1] >> 8); wr8(a + 2, c->d[in->r1]); break;
    default:
        wr8(a, c->d[in->r1] >> 24); wr8(a + 2, c->d[in->r1] >> 16);
        wr8(a + 4, c->d[in->r1] >> 8); wr8(a + 6, c->d[in->r1]);
        break;
    }
}

/* --- MOVEM --- */
OP(op_movem_rm)
{
    uint32_t mask = in->ext;
    int sz = in->sz;
    if (in->dst.mode == EA_PREDEC) {
        uint32_t a = c->a[in->dst.reg];
        for (int i = 0; i < 16; i++) {
            if (!(mask & (1u << i))) continue;
            int r = 15 - i;
            uint32_t v = r < 8 ? c->d[r] : c->a[r - 8];
            a -= sz;
            if (sz == 4) wr32(a, v); else wr16(a, v);
        }
        c->a[in->dst.reg] = a;
        return;
    }
    uint32_t a = ea_addr(c, &in->dst, sz);
    for (int r = 0; r < 16; r++) {
        if (!(mask & (1u << r))) continue;
        uint32_t v = r < 8 ? c->d[r] : c->a[r - 8];
        if (sz == 4) wr32(a, v); else wr16(a, v);
        a += sz;
    }
}

OP(op_movem_mr)
{
    uint32_t mask = in->ext;
    int sz = in->sz;
    uint32_t a = in->src.mode == EA_POSTINC ? c->a[in->src.reg] : ea_addr(c, &in->src, sz);
    for (int r = 0; r < 16; r++) {
        if (!(mask & (1u << r))) continue;
        uint32_t v = sz == 4 ? rd32(a) : (uint32_t)(int16_t)rd16(a);
        if (r < 8) c->d[r] = v; else c->a[r - 8] = v;
        a += sz;
    }
    if (in->src.mode == EA_POSTINC) c->a[in->src.reg] = a;
}

/* --- shifts and rotates --- */
static uint32_t shift(cpu_t *c, int type, int left, uint32_t v, unsigned cnt, int sz)
{
    unsigned bits = sz * 8;
    uint32_t mask = MASK(sz), msb = MSB(sz);
    uint64_t r;
    v &= mask;
    c->v = 0;
    if (cnt == 0) {
        c->c = type == 2 ? c->x : 0;
        flags_nz(c, v, sz);
        return v;
    }
    switch (type) {
    case 0: /* AS */
        if (left) {
            if (cnt < bits) {
                r = ((uint64_t)v << cnt) & mask;
                c->c = (v >> (bits - cnt)) & 1;
                uint32_t m = (uint32_t)((mask << (bits - cnt - 1)) & mask);
                c->v = (v & m) != 0 && (v & m) != m;
            } else {
                r = 0;
                c->c = cnt == bits ? v & 1 : 0;
                c->v = v != 0;
            }
        } else {
            int32_t s = sext(v, sz);
            if (cnt < bits) {
                r = (uint32_t)(s >> cnt) & mask;
                c->c = (s >> (cnt - 1)) & 1;
            } else {
                r = s < 0 ? mask : 0;
                c->c = s < 0;
            }
        }
        c->x = c->c;
        break;
    case 1: /* LS */
        if (left) {
            r = cnt <= bits ? ((uint64_t)v << cnt) & mask : 0;
            c->c = cnt <= bits ? (v >> (bits - cnt)) & 1 : 0;
        } else {
            r = cnt <= bits ? (uint64_t)v >> cnt : 0;
            c->c = cnt <= bits ? (v >> (cnt - 1)) & 1 : 0;
        }
        c->x = c->c;
        break;
    case 2: { /* ROX */
        unsigned k = cnt % (bits + 1);
        uint32_t x = c->x;
        r = v;
        for (unsigned i = 0; i < k; i++) {
            uint32_t nx;
            if (left) { nx = (r & msb) != 0; r = ((r << 1) | x) & mask; }
            else { nx = r & 1; r = (r >> 1) | ((uint64_t)x << (bits - 1)); }
            x = nx;
        }
        c->x = c->c = x;
        break;
    }
    default: { /* RO */
        unsigned k = cnt % bits;
        if (left) r = k ? (((uint64_t)v << k) | (v >> (bits - k))) & mask : v;
        else r = k ? ((v >> k) | ((uint64_t)v << (bits - k))) & mask : v;
        c->c = left ? r & 1 : (r & msb) != 0;
        break;
    }
    }
    flags_nz(c, (uint32_t)r, sz);
    return (uint32_t)r;
}

OP(op_shift_reg)
{
    unsigned cnt = in->src.mode == EA_DREG ? c->d[in->src.reg] & 63 : (unsigned)in->imm;
    uint32_t r = shift(c, in->cc, in->r2, c->d[in->r1], cnt, in->sz);
    setd(c, in->r1, in->sz, r);
}

OP(op_shift_mem)
{
    rmw_t m;
    uint32_t v = rmw_read(c, &in->dst, 2, &m);
    rmw_write(c, 2, &m, shift(c, in->cc, in->r2, v, 1, 2));
}

/* --- 68020 bit fields --- */
OP(op_bf)
{
    uint32_t ext = in->ext;
    int32_t off = (ext & 0x800) ? (int32_t)c->d[(ext >> 6) & 7] : (int32_t)((ext >> 6) & 31);
    unsigned w = (ext & 0x20) ? c->d[ext & 7] & 31 : ext & 31;
    if (w == 0) w = 32;
    int dreg = (ext >> 12) & 7;
    uint32_t wmask = w == 32 ? 0xFFFFFFFFu : (1u << w) - 1;
    uint32_t field, nf = 0;
    int type = in->cc;

    if (in->dst.mode == EA_DREG) {
        uint32_t *rp = &c->d[in->dst.reg];
        unsigned o = (unsigned)off & 31;
        uint32_t rot = o ? (*rp << o) | (*rp >> (32 - o)) : *rp;   /* field now at msb */
        field = (rot >> (32 - w)) & wmask;
        c->n = (field >> (w - 1)) & 1; c->z = field == 0; c->v = 0; c->c = 0;
        switch (type) {
        case 2: nf = ~field; break;
        case 4: nf = 0; break;
        case 6: nf = wmask; break;
        case 7: nf = c->d[dreg]; c->n = (nf >> (w - 1)) & 1; c->z = (nf & wmask) == 0; break;
        }
        if (type == 2 || type == 4 || type == 6 || type == 7) {
            nf &= wmask;
            uint32_t fm = wmask << (32 - w), nv = nf << (32 - w);
            rot = (rot & ~fm) | nv;
            *rp = o ? (rot >> o) | (rot << (32 - o)) : rot;
        }
    } else {
        uint32_t a = ea_addr(c, &in->dst, 1) + (uint32_t)(off >> 3);
        unsigned bo = (unsigned)off & 7;
        uint64_t data = 0;
        unsigned nbytes = (bo + w + 7) / 8;
        for (unsigned i = 0; i < nbytes; i++) data = (data << 8) | rd8(a + i);
        unsigned shiftr = nbytes * 8 - bo - w;
        field = (uint32_t)(data >> shiftr) & wmask;
        c->n = (field >> (w - 1)) & 1; c->z = field == 0; c->v = 0; c->c = 0;
        int wr = 1;
        switch (type) {
        case 2: nf = ~field; break;
        case 4: nf = 0; break;
        case 6: nf = wmask; break;
        case 7: nf = c->d[dreg]; c->n = (nf >> (w - 1)) & 1; c->z = (nf & wmask) == 0; break;
        default: wr = 0;
        }
        if (wr) {
            uint64_t fm = (uint64_t)wmask << shiftr;
            data = (data & ~fm) | ((uint64_t)(nf & wmask) << shiftr);
            for (unsigned i = 0; i < nbytes; i++) wr8(a + i, (uint32_t)(data >> ((nbytes - 1 - i) * 8)));
        }
    }
    switch (type) {
    case 1: c->d[dreg] = field; break;                                   /* BFEXTU */
    case 3: c->d[dreg] = w == 32 ? field : (uint32_t)((int32_t)(field << (32 - w)) >> (32 - w)); break;
    case 5: {                                                            /* BFFFO */
        unsigned i = 0;
        while (i < w && !((field >> (w - 1 - i)) & 1)) i++;
        /* a data-register operand uses the offset modulo 32 */
        c->d[dreg] = (in->dst.mode == EA_DREG ? ((uint32_t)off & 31) : (uint32_t)off) + i;
        break;
    }
    }
}

/* --- 68020 CAS, PACK, UNPK --- */
OP(op_cas)
{
    int du = (in->ext >> 6) & 7, dc = in->ext & 7, sz = in->sz;
    uint32_t a = ea_addr(c, &in->dst, sz), v = rdsz(a, sz);
    do_cmp(c, c->d[dc] & MASK(sz), v, sz);
    if (c->z) wrsz(a, sz, c->d[du]);
    else setd(c, dc, sz, v);
}

OP(op_pack)
{
    uint32_t v;
    if (in->src.mode == EA_DREG) {
        v = (c->d[in->src.reg] & 0xFFFF) + (uint32_t)in->imm;
        setd(c, in->dst.reg, 1, ((v >> 4) & 0xF0) | (v & 0x0F));
    } else {
        uint32_t lo = ea_read(c, &in->src, 1), hi = ea_read(c, &in->src, 1);
        v = ((hi << 8) | lo) + (uint32_t)in->imm;
        ea_write(c, &in->dst, 1, ((v >> 4) & 0xF0) | (v & 0x0F));
    }
}

OP(op_unpk)
{
    uint32_t s = ea_read(c, &in->src, 1);
    uint32_t v = (((s & 0xF0) << 4) | (s & 0x0F)) + (uint32_t)in->imm;
    if (in->dst.mode == EA_DREG) setd(c, in->dst.reg, 2, v);
    else { ea_write(c, &in->dst, 1, v); ea_write(c, &in->dst, 1, v >> 8); }
}

/* --- native OS calls --- */
OP(op_linea)
{
#ifdef CPU_MMU
    exception(c, 10, in->pc, in->pc);
    return;
#endif
    if (!hle_dispatch(c, in->op & 0x0FFF)) c->pc = pop32(c);
}

/* ------------------------------------------------------------------ */
/* Decoder                                                             */

static uint32_t dpc;   /* decode position */
static int dec_pcrel;  /* last decoded EA was PC-relative */

static inline uint32_t fetch16(void) { uint32_t v = code16(dpc); dpc += 2; return v; }
static inline uint32_t fetch32(void) { uint32_t v = code32(dpc); dpc += 4; return v; }

static int dec_index(ea_t *e, int reg, int is_pc, uint32_t pcbase)
{
    uint32_t ext = fetch16();
    e->xreg = (ext >> 12) & 15;
    e->xlong = (ext >> 11) & 1;
    e->scale = (ext >> 9) & 3;
    if (!(ext & 0x100)) {
        int32_t d8 = (int8_t)(ext & 0xFF);
        if (is_pc) { e->mode = EA_FULL; e->base = 0; e->disp = (int32_t)(pcbase + d8); e->ind = 0; }
        else { e->mode = EA_INDEX; e->reg = reg; e->disp = d8; }
        return 1;
    }
    /* Full format.  Reserved encodings are accepted the way Musashi does. */
    int bs = ext & 0x80, is = ext & 0x40, iis = ext & 7;
    int32_t bd = (ext & 0x20) ? ((ext & 0x10) ? (int32_t)fetch32() : (int16_t)fetch16()) : 0;
    if (is) e->xreg = 0xFF;
    e->mode = EA_FULL;
    if (is_pc) { e->base = 0; e->disp = bs ? bd : (int32_t)(pcbase + bd); }
    else { e->base = bs ? 0 : 1; e->reg = reg; e->disp = bd; }
    if (iis == 0) { e->ind = 0; return 1; }
    e->ind = (iis & 4) ? 2 : 1;
    e->od = (iis & 2) ? ((iis & 1) ? (int32_t)fetch32() : (int16_t)fetch16()) : 0;
    return 1;
}

static int dec_ea(int mode, int reg, int sz, ea_t *e)
{
    dec_pcrel = 0;
    e->reg = reg;
    switch (mode) {
    case 0: e->mode = EA_DREG; return 1;
    case 1: e->mode = EA_AREG; return 1;
    case 2: e->mode = EA_IND; return 1;
    case 3: e->mode = EA_POSTINC; return 1;
    case 4: e->mode = EA_PREDEC; return 1;
    case 5: e->mode = EA_DISP; e->disp = (int16_t)fetch16(); return 1;
    case 6: return dec_index(e, reg, 0, 0);
    }
    switch (reg) {
    case 0: e->mode = EA_ABS; e->disp = (int16_t)fetch16(); return 1;
    case 1: e->mode = EA_ABS; e->disp = (int32_t)fetch32(); return 1;
    case 2: { uint32_t b = dpc; dec_pcrel = 1; e->mode = EA_ABS; e->disp = (int32_t)(b + (int16_t)fetch16()); return 1; }
    case 3: { uint32_t b = dpc; dec_pcrel = 1; return dec_index(e, 0, 1, b); }
    case 4:
        e->mode = EA_IMM;
        if (sz == 1) e->disp = fetch16() & 0xFF;
        else if (sz == 2) e->disp = fetch16();
        else if (sz == 4) e->disp = (int32_t)fetch32();
        else return 0;
        return 1;
    }
    return 0;
}

#include "fpu.inc"
#ifdef CPU_MMU
#include "unix_mmu.inc"     /* PMOVE, PTEST, PFLUSH, MOVES */
#endif

static const uint8_t sizes[4] = { 1, 2, 4, 0 };

/* Addressing-mode classes (Motorola terminology) */
#define C_DN   0x01
#define C_AN   0x02
#define C_MEM  0x04   /* (An) (An)+ -(An) d16(An) d8(An,Xn) abs */
#define C_PC   0x08
#define C_IMM  0x10
#define C_NOPP 0x20   /* no (An)+ / -(An) */
#define C_PRE  0x40   /* ...except -(An) */
#define C_POST 0x80   /* ...except (An)+ */
#define ALL   (C_DN | C_AN | C_MEM | C_PC | C_IMM)
#define DATA  (C_DN | C_MEM | C_PC | C_IMM)
#define ALT   (C_DN | C_AN | C_MEM)
#define DALT  (C_DN | C_MEM)
#define MALT  (C_MEM)
#define CTRL  (C_MEM | C_PC | C_NOPP)
#define CALT  (C_MEM | C_NOPP)

static int ea_ok(const ea_t *e, int pcrel, int cls, int sz)
{
    switch (e->mode) {
    case EA_DREG: return cls & C_DN;
    case EA_AREG: return (cls & C_AN) && sz != 1;
    case EA_IMM:  return cls & C_IMM;
    case EA_POSTINC: return (cls & C_MEM) && (!(cls & C_NOPP) || (cls & C_POST));
    case EA_PREDEC:  return (cls & C_MEM) && (!(cls & C_NOPP) || (cls & C_PRE));
    default: return pcrel ? (cls & C_PC) != 0 : (cls & C_MEM) != 0;
    }
}

#define EA_SRC(sz, cls) do { ok &= dec_ea((op >> 3) & 7, op & 7, (sz), &in->src); ok &= ea_ok(&in->src, dec_pcrel, (cls), (sz)) != 0; } while (0)
#define EA_DST(sz, cls) do { ok &= dec_ea((op >> 3) & 7, op & 7, (sz), &in->dst); ok &= ea_ok(&in->dst, dec_pcrel, (cls), (sz)) != 0; } while (0)

int decode_insn(uint32_t pc, insn_t *in)
{
    memset(in, 0, sizeof *in);
    dpc = pc + 2;
    uint32_t op = code16(pc);
    int ok = 1;
    int r = (op >> 9) & 7, opm = (op >> 6) & 7, mode = (op >> 3) & 7, ss = (op >> 6) & 3;
    in->op = (uint16_t)op;
    in->pc = pc;
    in->src.xreg = in->dst.xreg = 0xFF;

    switch (op >> 12) {
    case 0x0:
#ifdef CPU_MMU
        if ((op & 0xFF00) == 0x0E00 && ss != 3) {
            in->fn = op_moves; in->sz = sizes[ss];
            in->ext = fetch16();
            EA_DST(in->sz, MALT);
            break;
        }
#endif
        if ((op & 0xFFBF) == 0x003C || (op & 0xFFBF) == 0x023C || (op & 0xFFBF) == 0x0A3C) {
            in->fn = op_ccr_imm;
            in->cc = (op >> 9) & 7;
            in->cc = in->cc == 0 ? 0 : in->cc == 1 ? 1 : 2;
            in->sz = (op & 0x40) ? 2 : 1;
            in->imm = fetch16();
            if (in->sz == 1) in->imm &= 0xFF;
            in->flow = in->sz == 2;
            break;
        }
        if (op & 0x100) {
            if (mode == 1) {
                in->fn = op_movep; in->r1 = r; in->r2 = op & 7; in->cc = ss;
                in->imm = (int16_t)fetch16();
            } else {
                in->fn = op_bit; in->cc = ss;
                in->src.mode = EA_DREG; in->src.reg = r;
                EA_DST(1, in->cc == 0 ? DATA : DALT);
            }
            break;
        }
        if (r == 4) {
            in->fn = op_bit; in->cc = ss;
            in->src.mode = EA_NONE;
            in->imm = fetch16() & 0xFF;
            EA_DST(1, in->cc == 0 ? (C_DN | C_MEM | C_PC) : DALT);
            break;
        }
        if (ss == 3 && (r == 5 || r == 6 || r == 7) && (op & 0x3F) != 0x3C) {
            in->fn = op_cas; in->sz = r == 5 ? 1 : r == 6 ? 2 : 4;
            in->ext = fetch16();
            EA_DST(in->sz, MALT);
            break;
        }
        if (ss == 3 || r == 7 || r == 4) { ok = 0; break; }
        in->sz = sizes[ss];
        in->src.mode = EA_IMM;
        in->src.disp = in->sz == 4 ? (int32_t)fetch32() : (int32_t)(fetch16() & MASK(in->sz));
        EA_DST(in->sz, r == 6 ? (C_DN | C_MEM | C_PC) : DALT);
        in->fn = op_alu_to_ea;
        in->cc = r == 0 ? ALU_OR : r == 1 ? ALU_AND : r == 2 ? ALU_SUB : r == 3 ? ALU_ADD : r == 5 ? ALU_EOR : ALU_CMP;
        break;

    case 0x1: case 0x2: case 0x3:
        in->sz = (op >> 12) == 1 ? 1 : (op >> 12) == 3 ? 2 : 4;
        EA_SRC(in->sz, ALL);
        if (opm == 1) {
            if (in->sz == 1) { ok = 0; break; }
            in->fn = op_movea; in->r1 = r;
        } else {
            ok &= dec_ea(opm, r, in->sz, &in->dst);
            ok &= ea_ok(&in->dst, dec_pcrel, DALT, in->sz) != 0;
            in->fn = op_move;
        }
        break;

    case 0x4:
        if (op == 0x4AFC) { ok = 0; break; }
        if ((op & 0xFFF8) == 0x49C0) { in->fn = op_ext; in->r1 = op & 7; in->cc = 2; break; }
        if ((op & 0x1C0) == 0x1C0) { in->fn = op_lea; in->r1 = r; EA_SRC(4, CTRL); break; }
        if ((op & 0x1C0) == 0x180 || (op & 0x1C0) == 0x100) {
            in->fn = op_chk; in->r1 = r; in->sz = (op & 0x80) ? 2 : 4;
            EA_SRC(in->sz, DATA);
            break;
        }
        switch ((op >> 8) & 0xF) {
        case 0x0:
            if (ss == 3) { in->fn = op_move_from_sr; EA_DST(2, DALT); }
            else { in->fn = op_negx; in->sz = sizes[ss]; EA_DST(in->sz, DALT); }
            break;
        case 0x2:
            if (ss == 3) { in->fn = op_move_from_ccr; EA_DST(2, DALT); }
            else { in->fn = op_clr; in->sz = sizes[ss]; EA_DST(in->sz, DALT); }
            break;
        case 0x4:
            if (ss == 3) { in->fn = op_move_to_ccr; EA_SRC(2, DATA); }
            else { in->fn = op_neg; in->sz = sizes[ss]; EA_DST(in->sz, DALT); }
            break;
        case 0x6:
            if (ss == 3) { in->fn = op_move_to_sr; EA_SRC(2, DATA); in->flow = 1; }
            else { in->fn = op_not; in->sz = sizes[ss]; EA_DST(in->sz, DALT); }
            break;
        case 0x8:
            if (ss == 0) {
                if (mode == 1) { in->fn = op_link; in->r1 = op & 7; in->imm = (int32_t)fetch32(); }
                else { in->fn = op_nbcd; in->sz = 1; EA_DST(1, DALT); }
            } else if (ss == 1) {
                if (mode == 0) { in->fn = op_swap; in->r1 = op & 7; }
                else if (mode == 1) ok = 0;   /* BKPT */
                else { in->fn = op_pea; EA_SRC(4, CTRL); }
            } else {
                if (mode == 0) { in->fn = op_ext; in->r1 = op & 7; in->cc = ss == 2 ? 0 : 1; }
                else {
                    in->fn = op_movem_rm; in->sz = ss == 2 ? 2 : 4;
                    in->ext = fetch16();
                    EA_DST(in->sz, CALT | C_PRE);
                }
            }
            break;
        case 0x9:
            if ((op & 0xFFF8) == 0x49C0) { in->fn = op_ext; in->r1 = op & 7; in->cc = 2; }
            else ok = 0;
            break;
        case 0xA:
            if (ss == 3) { in->fn = op_tas; in->sz = 1; EA_DST(1, DALT); }
            else { in->fn = op_tst; in->sz = sizes[ss]; EA_SRC(in->sz, ALL); }
            break;
        case 0xC:
            if (ss == 0) { in->fn = op_mull; in->ext = fetch16(); in->sz = 4; EA_SRC(4, DATA); }
            else if (ss == 1) { in->fn = op_divl; in->ext = fetch16(); in->sz = 4; EA_SRC(4, DATA); }
            else {
                in->fn = op_movem_mr; in->sz = ss == 2 ? 2 : 4;
                in->ext = fetch16();
                EA_SRC(in->sz, CTRL | C_POST);
            }
            break;
        case 0xE:
            if ((op & 0xFFF0) == 0x4E40) { in->fn = op_trap; in->imm = op & 15; in->flow = 1; break; }
            switch (op & 0xFFF8) {
            case 0x4E50: in->fn = op_link; in->r1 = op & 7; in->imm = (int16_t)fetch16(); goto done;
            case 0x4E58: in->fn = op_unlk; in->r1 = op & 7; goto done;
            case 0x4E60: in->fn = op_move_usp; in->r1 = op & 7; in->cc = 0; goto done;
            case 0x4E68: in->fn = op_move_usp; in->r1 = op & 7; in->cc = 1; goto done;
            }
            switch (op) {
            case 0x4E70: in->fn = op_reset; goto done;
            case 0x4E71: in->fn = op_nop; goto done;
            case 0x4E72: in->fn = op_stop; in->imm = (int32_t)fetch16(); in->flow = 1; goto done;
            case 0x4E73: in->fn = op_rte; in->flow = 1; goto done;
            case 0x4E74: in->fn = op_rtd; in->imm = (int16_t)fetch16(); in->flow = 1; goto done;
            case 0x4E75: in->fn = op_rts; in->flow = 1; goto done;
            case 0x4E76: in->fn = op_trapv; goto done;
            case 0x4E77: in->fn = op_rtr; in->flow = 1; goto done;
            case 0x4E7A: case 0x4E7B: in->fn = op_movec; in->ext = fetch16(); goto done;
            }
            if ((op & 0xFFC0) == 0x4E80) { in->fn = op_jsr; EA_SRC(4, CTRL); in->flow = 1; }
            else if ((op & 0xFFC0) == 0x4EC0) { in->fn = op_jmp; EA_SRC(4, CTRL); in->flow = 1; }
            else ok = 0;
            break;
        default:
            ok = 0;
        }
        break;

    case 0x5:
        if (ss != 3) {
            int q = r ? r : 8;
            in->sz = sizes[ss];
            in->src.mode = EA_IMM; in->src.disp = q;
            if (mode == 1) {
                if (in->sz == 1) { ok = 0; break; }
                in->fn = (op & 0x100) ? op_suba : op_adda;
                in->r1 = op & 7; in->sz = 4;
            } else {
                in->fn = op_alu_to_ea;
                in->cc = (op & 0x100) ? ALU_SUB : ALU_ADD;
                EA_DST(in->sz, DALT);
            }
        } else {
            in->cc = (op >> 8) & 15;
            if (mode == 1) {
                in->fn = op_dbcc; in->r1 = op & 7;
                uint32_t b = dpc;
                in->imm = (int32_t)(b + (int16_t)fetch16());
                in->flow = 1;
            } else if (mode == 7 && (op & 7) >= 2 && (op & 7) <= 4) {
                in->fn = op_trapcc;
                if ((op & 7) == 2) fetch16(); else if ((op & 7) == 3) fetch32();
            } else {
                in->fn = op_scc; in->sz = 1; EA_DST(1, DALT);
            }
        }
        break;

    case 0x6: {
        int32_t d = (int8_t)(op & 0xFF);
        uint32_t base = pc + 2;
        if ((op & 0xFF) == 0) d = (int16_t)fetch16();
        else if ((op & 0xFF) == 0xFF) d = (int32_t)fetch32();
        in->imm = (int32_t)(base + d);
        in->cc = (op >> 8) & 15;
        in->fn = in->cc == 0 ? op_bra : in->cc == 1 ? op_bsr : op_bcc;
        in->flow = 1;
        break;
    }

    case 0x7:
        if (op & 0x100) { ok = 0; break; }
        in->fn = op_moveq; in->r1 = r; in->imm = (int8_t)(op & 0xFF);
        break;

    case 0x8: case 0xC:
        if (opm == 3) { in->fn = (op >> 12) == 8 ? op_divu_w : op_mulu_w; in->r1 = r; in->sz = 2; EA_SRC(2, DATA); break; }
        if (opm == 7) { in->fn = (op >> 12) == 8 ? op_divs_w : op_muls_w; in->r1 = r; in->sz = 2; EA_SRC(2, DATA); break; }
        if ((op & 0x1F0) == 0x100) {
            in->fn = (op >> 12) == 8 ? op_sbcd : op_abcd; in->sz = 1;
            int rm = (op >> 3) & 1;
            in->src.mode = rm ? EA_PREDEC : EA_DREG; in->src.reg = op & 7;
            in->dst.mode = rm ? EA_PREDEC : EA_DREG; in->dst.reg = r;
            break;
        }
        if ((op >> 12) == 0xC) {
            if ((op & 0x1F8) == 0x140) { in->fn = op_exg; in->r1 = r; in->r2 = op & 7; in->cc = 0; break; }
            if ((op & 0x1F8) == 0x148) { in->fn = op_exg; in->r1 = r; in->r2 = op & 7; in->cc = 1; break; }
            if ((op & 0x1F8) == 0x188) { in->fn = op_exg; in->r1 = r; in->r2 = op & 7; in->cc = 2; break; }
        } else if ((op & 0x1F0) == 0x140 || (op & 0x1F0) == 0x180) {
            int rm = (op >> 3) & 1;
            in->fn = (op & 0x1F0) == 0x140 ? op_pack : op_unpk;
            in->src.mode = rm ? EA_PREDEC : EA_DREG; in->src.reg = op & 7;
            in->dst.mode = rm ? EA_PREDEC : EA_DREG; in->dst.reg = r;
            in->imm = fetch16();
            break;
        }
        in->sz = sizes[opm & 3];
        in->cc = (op >> 12) == 8 ? ALU_OR : ALU_AND;
        if (opm & 4) {
            in->fn = op_alu_to_ea;
            in->src.mode = EA_DREG; in->src.reg = r;
            EA_DST(in->sz, MALT);
        } else {
            in->fn = op_alu_to_dn; in->r1 = r;
            EA_SRC(in->sz, DATA);
        }
        break;

    case 0x9: case 0xD: {
        int add = (op >> 12) == 0xD;
        if (opm == 3 || opm == 7) {
            in->fn = add ? op_adda : op_suba; in->r1 = r; in->sz = opm == 3 ? 2 : 4;
            EA_SRC(in->sz, ALL);
            break;
        }
        in->sz = sizes[opm & 3];
        if ((opm & 4) && (mode == 0 || mode == 1)) {
            in->fn = add ? op_addx : op_subx;
            in->src.mode = mode ? EA_PREDEC : EA_DREG; in->src.reg = op & 7;
            in->dst.mode = mode ? EA_PREDEC : EA_DREG; in->dst.reg = r;
            break;
        }
        in->cc = add ? ALU_ADD : ALU_SUB;
        if (opm & 4) {
            in->fn = op_alu_to_ea;
            in->src.mode = EA_DREG; in->src.reg = r;
            EA_DST(in->sz, MALT);
        } else {
            in->fn = op_alu_to_dn; in->r1 = r;
            EA_SRC(in->sz, ALL);
        }
        break;
    }

    case 0xB:
        if (opm == 3 || opm == 7) {
            in->fn = op_cmpa; in->r1 = r; in->sz = opm == 3 ? 2 : 4;
            EA_SRC(in->sz, ALL);
            break;
        }
        in->sz = sizes[opm & 3];
        if (opm & 4) {
            in->fn = op_alu_to_ea;
            if (mode == 1) {
                in->cc = ALU_CMP;
                in->src.mode = EA_POSTINC; in->src.reg = op & 7;
                in->dst.mode = EA_POSTINC; in->dst.reg = r;
            } else {
                in->cc = ALU_EOR;
                in->src.mode = EA_DREG; in->src.reg = r;
                EA_DST(in->sz, DALT);
            }
        } else {
            in->fn = op_alu_to_dn; in->r1 = r; in->cc = ALU_CMP;
            EA_SRC(in->sz, ALL);
        }
        break;

    case 0xE:
        if ((op & 0xC0) == 0xC0) {
            if (op & 0x800) {
                in->fn = op_bf; in->cc = (op >> 8) & 7;
                in->ext = fetch16();
                int t = in->cc;   /* BFTST BFEXTU BFEXTS BFFFO may read PC-relative */
                EA_DST(1, (t == 0 || t == 1 || t == 3 || t == 5) ? (C_DN | CTRL) : (C_DN | CALT));
            } else {
                in->fn = op_shift_mem; in->cc = (op >> 9) & 3; in->r2 = (op >> 8) & 1; in->sz = 2;
                EA_DST(2, MALT);
            }
        } else {
            in->fn = op_shift_reg;
            in->sz = sizes[ss];
            in->cc = (op >> 3) & 3;
            in->r2 = (op >> 8) & 1;
            in->r1 = op & 7;
            if (op & 0x20) { in->src.mode = EA_DREG; in->src.reg = r; }
            else { in->src.mode = EA_NONE; in->imm = r ? r : 8; }
        }
        break;

    case 0xA:
        in->fn = op_linea;
        in->flow = 1;
        break;

    case 0xF:
        if ((op & 0x0E00) == 0x0200) {
            ok = decode_fpu(in);
#ifdef CPU_MMU
        } else if ((op & 0x0FC0) == 0) {
            in->fn = op_pmmu; in->flow = 1;
            in->ext = fetch16();
            ok = dec_ea(mode, op & 7, 4, &in->dst);
#endif
        } else ok = 0;
        break;
    }
done:
    if (!ok || !in->fn) {
        uint16_t o = in->op;
        memset(in, 0, sizeof *in);
        in->op = o; in->pc = pc;
        in->fn = op_illegal;
        in->flow = 1;
        dpc = pc + 2;
    }
    in->next = dpc;
    return (int)(dpc - pc);
}

#ifndef CPU_MMU
/* ------------------------------------------------------------------ */
/* Execution                                                           */

/* 1 while the interpreter runs an instruction: a memory access now is the
 * 68000's (WHDLoad's resload_Protect* tell it from the chips' and the
 * resload functions') */
int g_in_insn;
/* resload_Protect*: protection off for an access that was not the 68000's; back on here */
int g_prot_paused;
void (*g_prot_resume)(void);

void exec_block_interp(cpu_t *c, block_t *b)
{
    if (__builtin_expect(g_prot_paused, 0)) g_prot_resume();
    const insn_t *in = b->ins, *last = b->ins + b->ninsn - 1;
    uint32_t cy = 0;
    for (;; in++) {
        cy += in->cyc;
        c->cur = in;
        c->pc = in->next;
        uint16_t t = c->sr_hi & 0x8000;     /* trace: set only in the WHDLoad mode */
        g_in_insn = 1;
        in->fn(c, in);
        g_in_insn = 0;
        if (__builtin_expect(t, 0) && g_exc_hook && !c->exit_req) exception(c, 9, c->pc, in->pc);
        if (in == last || c->exit_req) break;
    }
    c->icount += (uint64_t)(in - b->ins) + 1;
    c->cycles += cy;
}

void cpu_call(cpu_t *c, uint32_t addr)
{
    uint32_t save_pc = c->pc;
    const insn_t *save_cur = c->cur;
    push32(c, g_ret_stub);
    c->pc = addr;
    c->call_depth++;
    cpu_run(c);
    c->call_depth--;
    c->pc = save_pc;
    c->cur = save_cur;
}

void cpu_reset(cpu_t *c)
{
    memset(c, 0, sizeof *c);
    c->sr_hi = 0x0000;   /* user mode, IPL 0 */
}

/* For the JIT: what kind of instruction a decoded insn_t is. */
int insn_kind(const insn_t *in)
{
    op_fn f = in->fn;
    if (f == op_move) return K_MOVE;
    if (f == op_movea) return K_MOVEA;
    if (f == op_moveq) return K_MOVEQ;
    if (f == op_lea) return K_LEA;
    if (f == op_pea) return K_PEA;
    if (f == op_alu_to_dn) return K_ALU_DN;
    if (f == op_alu_to_ea) return K_ALU_EA;
    if (f == op_adda) return K_ADDA;
    if (f == op_suba) return K_SUBA;
    if (f == op_cmpa) return K_CMPA;
    if (f == op_tst) return K_TST;
    if (f == op_clr) return K_CLR;
    if (f == op_not) return K_NOT;
    if (f == op_neg) return K_NEG;
    if (f == op_ext) return K_EXT;
    if (f == op_swap) return K_SWAP;
    if (f == op_exg) return K_EXG;
    if (f == op_mulu_w) return K_MULU_W;
    if (f == op_muls_w) return K_MULS_W;
    if (f == op_mull) return K_MULL;
    if (f == op_shift_reg) return K_SHIFT;
    if (f == op_bra) return K_BRA;
    if (f == op_bsr) return K_BSR;
    if (f == op_bcc) return K_BCC;
    if (f == op_dbcc) return K_DBCC;
    if (f == op_scc) return K_SCC;
    if (f == op_jmp) return K_JMP;
    if (f == op_jsr) return K_JSR;
    if (f == op_rts) return K_RTS;
    if (f == op_nop) return K_NOP;
    if (f == op_movem_rm) return K_MOVEM_RM;
    if (f == op_movem_mr) return K_MOVEM_MR;
    if (f == op_addx || f == op_subx || f == op_negx) return K_XREAD;
    if (f == op_move_to_ccr || f == op_move_to_sr || f == op_ccr_imm || f == op_rtr || f == op_rte) return K_SETCCR;
    return K_OTHER;
}
#endif
