/* x86-64 back end: turns a translated 68k block into native code.
 *
 * Register use inside generated code:
 *   rbx = cpu_t*            (68k registers and flags live in the cpu_t)
 *   r12 = g_mem             (guest address a  ->  [r12 + a])
 *   r13 = g_codepage        (self-modifying-code check on every store)
 *   eax, ecx, edx, r8, r9   scratch
 *
 * Common instructions are emitted inline; everything else calls the C
 * handler from cpu.c with the pre-decoded insn_t, so semantics never differ
 * from the interpreter.  A backward liveness pass drops condition-code
 * updates nobody reads, and a Bcc right after a compare uses the host flags
 * directly.  Exits to known addresses go through patchable slots: once the
 * target is translated the slot points straight at it (block chaining).
 */
#include "cpu.h"
#include "util.h"
#include <sys/mman.h>
#include <stdlib.h>
#include <stdio.h>

#define JIT_SIZE  (128u << 20)
#define MIN_FREE  (512u << 10)
#define MAX_EXITS 8
#define MAX_STUBS 512

static uint8_t *jbuf, *jptr, *jend;
static uint8_t *exit_code;       /* shared epilogue */
static int need_reset;

typedef struct { uint8_t *start, *end; uint32_t n; uint32_t *offs, *pcs; } jmap_t;
static jmap_t *jmaps;
static uint32_t njmaps, capjmaps;

static struct { uint64_t blocks, insns, inlined, bytes, links, resets, reglinks, adapters, repins; } js;

/* Indirect branch target cache: RTS, JMP (An), library returns jump
 * straight to the next block when its address is in here. */
#define IBTC_BITS 12
typedef struct { uint32_t pc, regmap; void *body, *body_reg, *pad; } ibtc_t;   /* 32 bytes */
static ibtc_t ibtc[1u << IBTC_BITS];
static inline uint32_t ibtc_idx(uint32_t pc) { return (pc >> 1) & ((1u << IBTC_BITS) - 1); }

#define O_D(n)  ((int32_t)(offsetof(cpu_t, d) + 4 * (n)))
#define O_A(n)  ((int32_t)(offsetof(cpu_t, a) + 4 * (n)))
#define O_PC    ((int32_t)offsetof(cpu_t, pc))
#define O_N     ((int32_t)offsetof(cpu_t, n))
#define O_Z     ((int32_t)offsetof(cpu_t, z))
#define O_V     ((int32_t)offsetof(cpu_t, v))
#define O_C     ((int32_t)offsetof(cpu_t, c))
#define O_X     ((int32_t)offsetof(cpu_t, x))
#define O_EXIT  ((int32_t)offsetof(cpu_t, exit_req))
#define O_CUR   ((int32_t)offsetof(cpu_t, cur))
#define O_SLOT  ((int32_t)offsetof(cpu_t, last_slot))
#define O_STOP  ((int32_t)offsetof(cpu_t, stop_run))

enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15 };
enum { X_O, X_NO, X_B, X_AE, X_E, X_NE, X_BE, X_A, X_S, X_NS, X_P, X_NP, X_L, X_GE, X_LE, X_G };
enum { MT_RBX, MT_G };          /* [rbx+disp] or guest memory [r12+rcx] */

#define F_N 1
#define F_Z 2
#define F_V 4
#define F_C 8
#define F_X 16
#define F_NZVC (F_N | F_Z | F_V | F_C)
#define F_ALL 31

/* ------------------------------------------------------------------ */
/* Encoder                                                             */

static uint8_t *ep;
static void e8(uint32_t v)  { *ep++ = (uint8_t)v; }
static void e16(uint32_t v) { uint16_t x = (uint16_t)v; memcpy(ep, &x, 2); ep += 2; }
static void e32(uint32_t v) { memcpy(ep, &v, 4); ep += 4; }
static void e64(uint64_t v) { memcpy(ep, &v, 8); ep += 8; }

static void modrm_mem(int reg, int mt, int32_t disp)
{
    if (mt == MT_G) { e8(0x04 | ((reg & 7) << 3)); e8(0x0C); return; }    /* [r12+rcx] */
    if (disp >= -128 && disp <= 127) { e8(0x40 | ((reg & 7) << 3) | 3); e8((uint32_t)disp); }
    else { e8(0x80 | ((reg & 7) << 3) | 3); e32((uint32_t)disp); }
}

static void op_r(int osz, const char *opc, int nopc, int reg, int rm);

/* Loop blocks keep some 68k registers in host registers: cache_reg[i] is
 * the host register holding the longword at [rbx + 4*i], or -1. */
static int8_t cache_reg[18];
static int cache_on;

/* osz: operand size prefix (2 = 0x66, 8 = REX.W, otherwise none) */
static void op_m(int osz, const char *opc, int nopc, int reg, int mt, int32_t disp)
{
    if (cache_on && mt == MT_RBX && disp >= 0 && disp < 64 && !(disp & 3) && cache_reg[disp >> 2] >= 0) {
        op_r(osz, opc, nopc, reg, cache_reg[disp >> 2]);       /* the same instruction on the register */
        return;
    }
    if (osz == 2) e8(0x66);
    int rex = 0x40 | (osz == 8 ? 8 : 0) | ((reg & 8) ? 4 : 0) | (mt == MT_G ? 1 : 0);
    if (rex != 0x40) e8(rex);
    for (int i = 0; i < nopc; i++) e8((uint8_t)opc[i]);
    modrm_mem(reg, mt, disp);
}

static void op_r(int osz, const char *opc, int nopc, int reg, int rm)
{
    if (osz == 2) e8(0x66);
    int rex = 0x40 | (osz == 8 ? 8 : 0) | ((reg & 8) ? 4 : 0) | ((rm & 8) ? 1 : 0);
    if (rex != 0x40) e8(rex);
    for (int i = 0; i < nopc; i++) e8((uint8_t)opc[i]);
    e8(0xC0 | ((reg & 7) << 3) | (rm & 7));
}

/* load sized value, zero- or sign-extended to 32 bits */
static void ld(int sz, int sext, int reg, int mt, int32_t disp)
{
    if (sz == 4) op_m(4, "\x8B", 1, reg, mt, disp);
    else if (sz == 2) op_m(4, sext ? "\x0F\xBF" : "\x0F\xB7", 2, reg, mt, disp);
    else op_m(4, sext ? "\x0F\xBE" : "\x0F\xB6", 2, reg, mt, disp);
}

static void st(int sz, int mt, int32_t disp, int reg)
{
    if (sz == 4) op_m(4, "\x89", 1, reg, mt, disp);
    else if (sz == 2) op_m(2, "\x89", 1, reg, mt, disp);
    else op_m(4, "\x88", 1, reg, mt, disp);
}

static void st_imm(int sz, int32_t disp, uint32_t imm)
{
    if (sz == 4) { op_m(4, "\xC7", 1, 0, MT_RBX, disp); e32(imm); }
    else if (sz == 2) { op_m(2, "\xC7", 1, 0, MT_RBX, disp); e16(imm); }
    else { op_m(4, "\xC6", 1, 0, MT_RBX, disp); e8(imm); }
}

static void set_byte(int32_t disp, int v) { st_imm(1, disp, (uint32_t)v); }
static void mov_r_imm(int reg, uint32_t imm) { if (reg & 8) e8(0x41); e8(0xB8 + (reg & 7)); e32(imm); }
static void mov_r_r(int dst, int src) { op_r(4, "\x89", 1, src, dst); }
static void setcc(int cc, int32_t disp) { char o[2] = { 0x0F, (char)(0x90 + cc) }; op_m(4, o, 2, 0, MT_RBX, disp); }
static void bswap_r(int reg) { e8(0x0F); e8(0xC8 + reg); }
static void rol16_8(int reg) { e8(0x66); e8(0xC1); e8(0xC0 + reg); e8(8); }

static void test_rr(int sz, int r)
{
    if (sz == 1) op_r(4, "\x84", 1, r, r);
    else op_r(sz == 2 ? 2 : 4, "\x85", 1, r, r);
}

/* x86 ALU groups: index = /ext of 81 */
enum { XA_ADD = 0, XA_OR = 1, XA_AND = 4, XA_SUB = 5, XA_XOR = 6, XA_CMP = 7 };
static const int alu_map[6] = { XA_OR, XA_AND, XA_SUB, XA_ADD, XA_XOR, XA_CMP };  /* ALU_* -> XA_* */

static void alu_m_r(int xa, int sz, int mt, int32_t disp, int reg)     /* [m] op= reg */
{
    char o = (char)(xa * 8 + (sz == 1 ? 0 : 1));
    op_m(sz == 2 ? 2 : 4, &o, 1, reg, mt, disp);
}

static void alu_r_r(int xa, int sz, int dst, int src)                  /* dst op= src */
{
    char o = (char)(xa * 8 + (sz == 1 ? 0 : 1));
    op_r(sz == 2 ? 2 : 4, &o, 1, src, dst);
}

static void alu_m_i(int xa, int sz, int32_t disp, uint32_t imm)        /* [rbx+disp] op= imm */
{
    int32_t s = sz == 1 ? (int8_t)imm : sz == 2 ? (int16_t)imm : (int32_t)imm;
    if (sz == 1) { op_m(4, "\x80", 1, xa, MT_RBX, disp); e8(imm); return; }
    if (s >= -128 && s <= 127) { op_m(sz == 2 ? 2 : 4, "\x83", 1, xa, MT_RBX, disp); e8((uint32_t)s); return; }
    op_m(sz == 2 ? 2 : 4, "\x81", 1, xa, MT_RBX, disp);
    if (sz == 2) e16(imm); else e32(imm);
}

static void lea_rcx_disp(int32_t disp)                                /* lea ecx,[rcx+disp] */
{
    if (!disp) return;
    if (disp >= -128 && disp <= 127) { e8(0x8D); e8(0x49); e8((uint32_t)disp); }
    else { e8(0x8D); e8(0x89); e32((uint32_t)disp); }
}

static uint8_t *jcc32(int cc) { e8(0x0F); e8(0x80 + cc); e32(0); return ep - 4; }
static uint8_t *jmp32(void) { e8(0xE9); e32(0); return ep - 4; }
static void patch32(uint8_t *at, uint8_t *target) { int32_t r = (int32_t)(target - (at + 4)); memcpy(at, &r, 4); }
static void jmp_to(uint8_t *target) { patch32(jmp32(), target); }
static void call_abs(void *fn) { e8(0x48); e8(0xB8); e64((uint64_t)(uintptr_t)fn); e8(0xFF); e8(0xD0); }

/* write the cached registers back to the cpu_t, or load them from it */
static void cache_sync(int store)
{
    if (!cache_on) return;
    cache_on = 0;                                   /* plain memory operands */
    for (int i = 0; i < 16; i++)
        if (cache_reg[i] >= 0) {
            if (store) st(4, MT_RBX, 4 * i, cache_reg[i]);
            else ld(4, 0, cache_reg[i], MT_RBX, 4 * i);
        }
    cache_on = 1;
}

/* ------------------------------------------------------------------ */
/* Per-block emission state                                            */

typedef struct { uint8_t *jmp_at; uint32_t target; } exit_t;
typedef struct { uint8_t *jcc_at; uint32_t len, resume; } stub_t;
#define PC_ALREADY_SET 0xFFFFFFFFu   /* stub must not overwrite c->pc */

static exit_t exits[MAX_EXITS];
static const int cache_hosts[4] = { R10, R11, R14, R15 };
static uint32_t cur_regmap;      /* the block's cache_reg as a regmap (see block_t) */
/* the registers every block that is not a loop keeps in host registers:
 * D0, D1, A0, A1 at first, then the most used in the translated code */
static int8_t g_pin[4] = { 15, 0, 1, 8 };   /* A7 D0 D1 A0 until the program shows its own */
static int8_t g_pin_next[4];
static int g_pin_pending;
static uint32_t g_regcnt[16], g_regcnt_blocks, g_regcnt_next = 32;
static int nexits;
/* uncommon cases of an inlined instruction: an out-of-line call of its C
 * handler, then back to the instruction after it */
#define MAX_SLOW 64
typedef struct { uint8_t *jcc[3]; int njcc; const insn_t *in; uint8_t *resume; } slow_t;
static slow_t slows[MAX_SLOW];
static int nslows;
static stub_t stubs[MAX_STUBS];
static int nstubs;
static int ef_ok;                /* host EFLAGS == 68k NZVC of the last instruction */
static int overflow;             /* too many exits/stubs: give up on this block */

static void exit_generic(void) { jmp_to(exit_code); }
static uint32_t loop_start;      /* a block that jumps back to its start: guest pc */
static uint8_t *loop_label;      /*  ... and where its loop body begins (registers loaded) */

/* Leave towards the address in eax (already stored in c->pc): look it up in
 * the IBTC and jump there directly, or return to the dispatcher. */
static void ibtc_lookup(void)
{
    static const uint8_t seq[] = {
        0x89, 0xC2,                         /* mov edx, eax        */
        0xD1, 0xEA,                         /* shr edx, 1          */
        0x81, 0xE2, 0, 0, 0, 0,             /* and edx, mask       */
        0xC1, 0xE2, 0x05,                   /* shl edx, 5          */
    };
    memcpy(ep, seq, sizeof seq);
    uint32_t mask = (1u << IBTC_BITS) - 1;
    memcpy(ep + 6, &mask, 4);
    ep += sizeof seq;
    e8(0x49); e8(0xB8); e64((uint64_t)(uintptr_t)ibtc);             /* mov r8, ibtc */
    e8(0x41); e8(0x39); e8(0x04); e8(0x10);                         /* cmp [r8+rdx], eax */
}

/* With cached registers: a target that keeps them in the same host
 * registers is entered past its loads, without writing them back. */
static void exit_dynamic_raw(void);
static void exit_dynamic(void)
{
    if (!cache_on || cur_regmap == 0xFFFFFFFFu) { cache_sync(1); exit_dynamic_raw(); return; }
    ibtc_lookup();
    uint8_t *miss = jcc32(X_NE);
    e8(0x41); e8(0x81); e8(0x7C); e8(0x10); e8(0x04); e32(cur_regmap);   /* cmp dword [r8+rdx+4], regmap */
    uint8_t *other = jcc32(X_NE);
    e8(0x41); e8(0xFF); e8(0x64); e8(0x10); e8(0x10);               /* jmp [r8+rdx+16]: body_reg */
    patch32(other, ep);
    cache_sync(1);                                                  /* keeps eax, rdx, r8 */
    e8(0x41); e8(0xFF); e8(0x64); e8(0x10); e8(0x08);               /* jmp [r8+rdx+8]: body */
    patch32(miss, ep);
    cache_sync(1);
    jmp_to(exit_code);
}

static void exit_dynamic_raw(void)
{
    ibtc_lookup();
    patch32(jcc32(X_NE), exit_code);
    e8(0x41); e8(0xFF); e8(0x64); e8(0x10); e8(0x08);               /* jmp [r8+rdx+8] */
}

/* Leave the block towards a constant address through a chainable slot.
 * The fast path is a single "jmp [slot]": once the target is linked it goes
 * straight there.  Until then the slot points at an out-of-line stub that
 * writes the cached registers back, stores c->pc and the slot address and
 * returns to the dispatcher, which links it.  The cached registers stay in
 * the host registers along the jump: the target (or an adapter between the
 * two register maps, made when linking) takes them as they are.  Each slot
 * is { current target, stub, register map of this block }. */
static void exit_chain(uint32_t target)
{
    if (loop_label && target == loop_start) { jmp_to(loop_label); return; }   /* around the loop: registers stay */
    if (nexits == MAX_EXITS) { overflow = 1; return; }
    e8(0xFF); e8(0x25); e32(0);                                 /* jmp [rip+slot] */
    exits[nexits].jmp_at = ep - 4;
    exits[nexits].target = target;
    nexits++;
}

/* Self-modifying-code check after a guest store of 'len' bytes at ecx. */
static void smc_check(uint32_t len, uint32_t resume)
{
    if (nstubs + 2 > MAX_STUBS) { overflow = 1; return; }
    static const uint8_t a[] = { 0x41, 0x89, 0xC8, 0x41, 0xC1, 0xE8, SMC_SHIFT, 0x43, 0x80, 0x7C, 0x05, 0x00, 0x00 };
    memcpy(ep, a, sizeof a); ep += sizeof a;
    stubs[nstubs].jcc_at = jcc32(X_NE); stubs[nstubs].len = len; stubs[nstubs].resume = resume; nstubs++;
    if (len > 1) {
        static const uint8_t b[] = { 0x41, 0xC1, 0xE9, SMC_SHIFT, 0x43, 0x80, 0x7C, 0x0D, 0x00, 0x00 };
        e8(0x44); e8(0x8D); e8(0x49); e8(len - 1);              /* lea r9d,[rcx+len-1] */
        memcpy(ep, b, sizeof b); ep += sizeof b;
        stubs[nstubs].jcc_at = jcc32(X_NE); stubs[nstubs].len = len; stubs[nstubs].resume = resume; nstubs++;
    }
}

/* ------------------------------------------------------------------ */
/* Operands                                                            */

static int ea_inline(const ea_t *e)
{
    switch (e->mode) {
    case EA_DREG: case EA_AREG: case EA_IMM: case EA_IND: case EA_POSTINC:
    case EA_PREDEC: case EA_DISP: case EA_INDEX: case EA_ABS:
        return 1;
    }
    return 0;
}

static int is_memea(const ea_t *e) { return e->mode != EA_DREG && e->mode != EA_AREG && e->mode != EA_IMM; }

/* address of a memory operand -> ecx (applies (An)+ / -(An)) */
static void ea_addr(const ea_t *e, int sz)
{
    int inc = (sz == 1 && e->reg == 7) ? 2 : sz;
    switch (e->mode) {
    case EA_IND:
        ld(4, 0, RCX, MT_RBX, O_A(e->reg));
        break;
    case EA_POSTINC:
        ld(4, 0, RCX, MT_RBX, O_A(e->reg));
        op_m(4, "\x83", 1, XA_ADD, MT_RBX, O_A(e->reg)); e8(inc);
        break;
    case EA_PREDEC:
        op_m(4, "\x83", 1, XA_SUB, MT_RBX, O_A(e->reg)); e8(inc);
        ld(4, 0, RCX, MT_RBX, O_A(e->reg));
        break;
    case EA_DISP:
        ld(4, 0, RCX, MT_RBX, O_A(e->reg));
        lea_rcx_disp(e->disp);
        break;
    case EA_INDEX: {
        ld(4, 0, RCX, MT_RBX, O_A(e->reg));
        int32_t xo = e->xreg < 8 ? O_D(e->xreg) : O_A(e->xreg - 8);
        ld(e->xlong ? 4 : 2, 1, RDX, MT_RBX, xo);
        /* lea ecx,[rcx + rdx*scale + disp32] */
        e8(0x8D); e8(0x8C); e8((uint32_t)((e->scale << 6) | (RDX << 3) | RCX)); e32((uint32_t)e->disp);
        break;
    }
    case EA_ABS:
        mov_r_imm(RCX, (uint32_t)e->disp);
        break;
    }
}

static void guest_ld(int sz, int sext, int reg)
{
    if (sz == 4) { ld(4, 0, reg, MT_G, 0); bswap_r(reg); }
    else if (sz == 2) {
        ld(2, 0, reg, MT_G, 0);
        rol16_8(reg);
        if (sext) op_r(4, "\x0F\xBF", 2, reg, reg);   /* movsx reg, reg16 */
    } else ld(1, sext, reg, MT_G, 0);
}

static void guest_st(int sz, int reg, uint32_t resume)
{
    if (sz == 4) bswap_r(reg);
    else if (sz == 2) rol16_8(reg);
    st(sz, MT_G, 0, reg);
    smc_check((uint32_t)sz, resume);
}

/* operand value -> reg (eax/edx), zero- or sign-extended to 32 bits */
static void get(const ea_t *e, int sz, int reg, int sext)
{
    switch (e->mode) {
    case EA_DREG: ld(sz, sext, reg, MT_RBX, O_D(e->reg)); return;
    case EA_AREG: ld(sz, sext, reg, MT_RBX, O_A(e->reg)); return;
    case EA_IMM: {
        uint32_t v = (uint32_t)e->disp;
        if (sext) v = sz == 1 ? (uint32_t)(int8_t)v : sz == 2 ? (uint32_t)(int16_t)v : v;
        else v &= sz == 1 ? 0xFF : sz == 2 ? 0xFFFF : 0xFFFFFFFF;
        mov_r_imm(reg, v);
        return;
    }
    default:
        ea_addr(e, sz);
        guest_ld(sz, sext, reg);
    }
}

/* value in reg -> operand */
static void put(const ea_t *e, int sz, int reg, uint32_t resume)
{
    switch (e->mode) {
    case EA_DREG: st(sz, MT_RBX, O_D(e->reg), reg); return;
    case EA_AREG: st(4, MT_RBX, O_A(e->reg), reg); return;
    default:
        ea_addr(e, sz);
        guest_st(sz, reg, resume);
    }
}

/* store host NZ (and V=C=0) after a logical result */
static void flags_logic(int need)
{
    if (need & F_N) setcc(X_S, O_N);
    if (need & F_Z) setcc(X_E, O_Z);
    if (need & F_V) set_byte(O_V, 0);
    if (need & F_C) set_byte(O_C, 0);
}

/* store host NZVC (+X) after add/sub/cmp/neg */
static void flags_arith(int need, int with_x)
{
    if (need & F_N) setcc(X_S, O_N);
    if (need & F_Z) setcc(X_E, O_Z);
    if (need & F_V) setcc(X_O, O_V);
    if (need & F_C) setcc(X_B, O_C);
    if (with_x && (need & F_X)) setcc(X_B, O_X);
}

/* ------------------------------------------------------------------ */
/* Conditions                                                          */

static int cc_reads(int cc)
{
    switch (cc) {
    case 0: case 1: return 0;
    case 2: case 3: return F_C | F_Z;
    case 4: case 5: return F_C;
    case 6: case 7: return F_Z;
    case 8: case 9: return F_V;
    case 10: case 11: return F_N;
    case 12: case 13: return F_N | F_V;
    default: return F_N | F_V | F_Z;
    }
}

static const int cc_x86[16] = { -1, -1, X_A, X_BE, X_AE, X_B, X_NE, X_E, X_NO, X_O, X_NS, X_S, X_GE, X_L, X_G, X_LE };

/* Emit a test of 68k condition cc; returns the x86 condition that is true
 * when cc holds (-1 = always, -2 = never). */
static int cond(int cc)
{
    if (cc == 0) return -1;
    if (cc == 1) return -2;
    if (ef_ok) return cc_x86[cc];
    int32_t f;
    switch (cc) {
    case 4: case 5: f = O_C; goto one;
    case 6: case 7: f = O_Z; goto one;
    case 8: case 9: f = O_V; goto one;
    case 10: case 11: f = O_N; goto one;
    case 2: case 3:       /* HI: !C && !Z */
        ld(1, 0, RAX, MT_RBX, O_C);
        op_m(4, "\x0A", 1, RAX, MT_RBX, O_Z);                       /* or al,[z] */
        return cc == 2 ? X_E : X_NE;
    case 12: case 13:     /* GE: N == V */
        ld(1, 0, RAX, MT_RBX, O_N);
        op_m(4, "\x3A", 1, RAX, MT_RBX, O_V);                       /* cmp al,[v] */
        return cc == 12 ? X_E : X_NE;
    default:              /* GT: !Z && N == V */
        ld(1, 0, RAX, MT_RBX, O_N);
        op_m(4, "\x32", 1, RAX, MT_RBX, O_V);                       /* xor al,[v] */
        op_m(4, "\x0A", 1, RAX, MT_RBX, O_Z);                       /* or al,[z] */
        return cc == 14 ? X_E : X_NE;
    }
one:
    op_m(4, "\x80", 1, XA_CMP, MT_RBX, f); e8(0);                   /* cmp byte [f],0 */
    /* odd codes (EQ, CS, VS, MI) are "flag set" */
    return (cc & 1) ? X_NE : X_E;
}

/* ------------------------------------------------------------------ */
/* Instructions                                                        */

static int can_inline(const insn_t *in, int kind, int need)
{
    switch (kind) {
    case K_MOVE: case K_ALU_EA:
        return ea_inline(&in->src) && ea_inline(&in->dst);
    case K_ALU_DN: case K_TST: case K_MOVEA: case K_ADDA: case K_SUBA: case K_CMPA:
        return ea_inline(&in->src);
    case K_CLR:
        return ea_inline(&in->dst);
    case K_LEA: case K_PEA: case K_JMP: case K_JSR:
        return ea_inline(&in->src) && is_memea(&in->src);
    case K_MOVEQ: case K_SWAP: case K_EXG: case K_BRA: case K_BSR: case K_BCC:
    case K_DBCC: case K_RTS: case K_NOP: case K_EXT:
        return 1;
    case K_NOT: case K_NEG: case K_SCC:
        return in->dst.mode == EA_DREG;
    case K_MULU_W: case K_MULS_W:
        return ea_inline(&in->src);
    case K_MOVEM_RM:
        return ea_inline(&in->dst);
    case K_MOVEM_MR:
        return ea_inline(&in->src);
    case K_MULL:
        return ea_inline(&in->src);
    case K_SHIFT:
        if (in->cc == 2) return 0;                          /* ROXL/ROXR */
        if (in->src.mode == EA_DREG && nslows >= MAX_SLOW - 1) return 0;
        if (in->cc == 0 && in->r2 && (need & F_V)) return 0; /* ASL whose V is read */
        return 1;
    }
    return 0;
}

static void flag_rw(const insn_t *in, int kind, int inl, int *rd, int *wr)
{
    *rd = 0; *wr = 0;
    if (!inl) {
        /* handled by C code: it reads whatever it wants, writes its own flags */
        *rd = kind == K_BCC || kind == K_DBCC || kind == K_SCC ? cc_reads(in->cc) : F_ALL;
        return;
    }
    switch (kind) {
    case K_MOVE: case K_MOVEQ: case K_TST: case K_CLR: case K_NOT: case K_EXT: case K_SWAP:
    case K_MULU_W: case K_MULS_W: case K_MULL: case K_CMPA:
        *wr = F_NZVC; break;
    case K_ALU_DN: case K_ALU_EA:
        *wr = (in->cc == ALU_ADD || in->cc == ALU_SUB) ? F_ALL : F_NZVC; break;
    case K_NEG:
        *wr = F_ALL; break;
    case K_SHIFT:
        *wr = in->cc == 3 ? F_NZVC : F_ALL;
        if (in->src.mode == EA_DREG && in->cc != 3) *rd = F_X;   /* a count of 0 leaves X as it was */
        break;
    case K_BCC: case K_DBCC: case K_SCC:
        *rd = cc_reads(in->cc); break;
    }
}

static void fallback(const insn_t *in)
{
    cache_sync(1);                                   /* the C handler works on the cpu_t */
    st_imm(4, O_PC, in->next);
    e8(0x48); e8(0xB8); e64((uint64_t)(uintptr_t)in);             /* mov rax, in */
    op_m(8, "\x89", 1, RAX, MT_RBX, O_CUR);                         /* mov [rbx+cur], rax */
#ifdef _WIN32
    e8(0x48); e8(0x89); e8(0xC2);                                   /* mov rdx, rax (Win64: rcx, rdx) */
    e8(0x48); e8(0x89); e8(0xD9);                                   /* mov rcx, rbx */
#else
    e8(0x48); e8(0x89); e8(0xC6);                                   /* mov rsi, rax */
    e8(0x48); e8(0x89); e8(0xDF);                                   /* mov rdi, rbx */
#endif
    call_abs((void *)in->fn);
    if (in->flow) {
        ld(1, 0, RAX, MT_RBX, O_EXIT);
        op_m(4, "\x0A", 1, RAX, MT_RBX, O_STOP);                    /* or al,[stop_run] */
        patch32(jcc32(X_NE), exit_code);
        ld(4, 0, RAX, MT_RBX, O_PC);
        exit_dynamic_raw();                          /* the cpu_t is current: no write back */
        return;
    }
    op_m(4, "\x80", 1, XA_CMP, MT_RBX, O_EXIT); e8(0);              /* cmp byte [exit_req],0 */
    patch32(jcc32(X_NE), exit_code);
    cache_sync(0);                                   /* it may have changed any register */
}

static void push32_eax(uint32_t resume)
{
    op_m(4, "\x83", 1, XA_SUB, MT_RBX, O_A(7)); e8(4);
    ld(4, 0, RCX, MT_RBX, O_A(7));
    guest_st(4, RAX, resume);
}

/* returns 1 if the host flags afterwards still reflect this insn's NZVC */
static int emit(const insn_t *in, int kind, int need)
{
    int sz = in->sz;
    switch (kind) {
    case K_NOP:
        return ef_ok;

    case K_MOVEQ:
        st_imm(4, O_D(in->r1), (uint32_t)in->imm);
        if (need & F_N) set_byte(O_N, in->imm < 0);
        if (need & F_Z) set_byte(O_Z, in->imm == 0);
        if (need & F_V) set_byte(O_V, 0);
        if (need & F_C) set_byte(O_C, 0);
        return 0;

    case K_MOVE:
        get(&in->src, sz, RAX, 0);
        if (need & (F_N | F_Z)) test_rr(sz, RAX);
        flags_logic(need);
        put(&in->dst, sz, RAX, in->next);
        return in->dst.mode == EA_DREG && (need & (F_N | F_Z));

    case K_MOVEA:
        get(&in->src, sz, RAX, 1);
        st(4, MT_RBX, O_A(in->r1), RAX);
        return 0;

    case K_LEA:
        ea_addr(&in->src, 4);
        st(4, MT_RBX, O_A(in->r1), RCX);
        return 0;

    case K_PEA:
        ea_addr(&in->src, 4);
        mov_r_r(RAX, RCX);
        push32_eax(in->next);
        return 0;

    case K_TST:
        get(&in->src, sz, RAX, 0);
        test_rr(sz, RAX);
        flags_logic(need);
        return 1;

    case K_CLR:
        if (in->dst.mode == EA_DREG) st_imm(sz, O_D(in->dst.reg), 0);
        else { mov_r_imm(RAX, 0); put(&in->dst, sz, RAX, in->next); }
        if (need & F_N) set_byte(O_N, 0);
        if (need & F_Z) set_byte(O_Z, 1);
        if (need & F_V) set_byte(O_V, 0);
        if (need & F_C) set_byte(O_C, 0);
        return 0;

    case K_ALU_DN: {
        int xa = alu_map[in->cc];
        if (in->src.mode == EA_IMM) alu_m_i(xa, sz, O_D(in->r1), (uint32_t)in->src.disp);
        else { get(&in->src, sz, RAX, 0); alu_m_r(xa, sz, MT_RBX, O_D(in->r1), RAX); }
        if (in->cc == ALU_ADD || in->cc == ALU_SUB) flags_arith(need, 1);
        else if (in->cc == ALU_CMP) flags_arith(need, 0);
        else flags_logic(need);
        return 1;
    }

    case K_ALU_EA: {
        int xa = alu_map[in->cc];
        int arith = in->cc == ALU_ADD || in->cc == ALU_SUB || in->cc == ALU_CMP;
        if (in->dst.mode == EA_DREG) {
            if (in->src.mode == EA_IMM) alu_m_i(xa, sz, O_D(in->dst.reg), (uint32_t)in->src.disp);
            else { get(&in->src, sz, RAX, 0); alu_m_r(xa, sz, MT_RBX, O_D(in->dst.reg), RAX); }
            if (arith) flags_arith(need, in->cc != ALU_CMP); else flags_logic(need);
            return 1;
        }
        get(&in->src, sz, RAX, 0);
        ea_addr(&in->dst, sz);
        guest_ld(sz, 0, RDX);
        alu_r_r(xa, sz, RDX, RAX);
        if (arith) flags_arith(need, in->cc != ALU_CMP); else flags_logic(need);
        if (in->cc == ALU_CMP) return 1;
        guest_st(sz, RDX, in->next);
        return 0;
    }

    case K_ADDA: case K_SUBA:
        if (in->src.mode == EA_IMM) {
            uint32_t v = (uint32_t)in->src.disp;
            if (sz == 2) v = (uint32_t)(int16_t)v;
            alu_m_i(kind == K_ADDA ? XA_ADD : XA_SUB, 4, O_A(in->r1), v);
        } else {
            get(&in->src, sz, RAX, 1);
            alu_m_r(kind == K_ADDA ? XA_ADD : XA_SUB, 4, MT_RBX, O_A(in->r1), RAX);
        }
        return 0;

    case K_CMPA:
        get(&in->src, sz, RAX, 1);
        alu_m_r(XA_CMP, 4, MT_RBX, O_A(in->r1), RAX);
        flags_arith(need, 0);
        return 1;

    case K_NOT:
        alu_m_i(XA_XOR, sz, O_D(in->dst.reg), 0xFFFFFFFFu);
        flags_logic(need);
        return 1;

    case K_NEG:
        op_m(sz == 2 ? 2 : 4, sz == 1 ? "\xF6" : "\xF7", 1, 3, MT_RBX, O_D(in->dst.reg));
        flags_arith(need, 1);
        return 1;

    case K_EXT:
        if (in->cc == 0) { ld(1, 1, RAX, MT_RBX, O_D(in->r1)); st(2, MT_RBX, O_D(in->r1), RAX); test_rr(2, RAX); }
        else { ld(in->cc == 1 ? 2 : 1, 1, RAX, MT_RBX, O_D(in->r1)); st(4, MT_RBX, O_D(in->r1), RAX); test_rr(4, RAX); }
        flags_logic(need);
        return 1;

    case K_SWAP:
        ld(4, 0, RAX, MT_RBX, O_D(in->r1));
        e8(0xC1); e8(0xC0); e8(16);                                  /* rol eax,16 */
        st(4, MT_RBX, O_D(in->r1), RAX);
        test_rr(4, RAX);
        flags_logic(need);
        return 1;

    case K_EXG: {
        int32_t x = in->cc == 1 ? O_A(in->r1) : O_D(in->r1);
        int32_t y = in->cc == 0 ? O_D(in->r2) : O_A(in->r2);
        ld(4, 0, RAX, MT_RBX, x);
        ld(4, 0, RDX, MT_RBX, y);
        st(4, MT_RBX, x, RDX);
        st(4, MT_RBX, y, RAX);
        return ef_ok;
    }

    case K_MULU_W: case K_MULS_W: {
        int s = kind == K_MULS_W;
        get(&in->src, 2, RDX, s);
        ld(2, s, RAX, MT_RBX, O_D(in->r1));
        op_r(4, "\x0F\xAF", 2, RAX, RDX);                           /* imul eax,edx */
        st(4, MT_RBX, O_D(in->r1), RAX);
        test_rr(4, RAX);
        flags_logic(need);
        return 1;
    }

    case K_MULL: {
        int dl = (in->ext >> 12) & 7;
        if (in->ext & 0x400) {                  /* 32 x 32 -> 64: Dh:Dl (Dh written first) */
            int dh = in->ext & 7;
            get(&in->src, 4, RDX, 0);
            ld(4, 0, RAX, MT_RBX, O_D(dl));
            e8(0xF7); e8((in->ext & 0x800) ? 0xEA : 0xE2);           /* imul edx / mul edx */
            st(4, MT_RBX, O_D(dh), RDX);
            st(4, MT_RBX, O_D(dl), RAX);
            if (need & F_N) { test_rr(4, RDX); setcc(X_S, O_N); }
            if (need & F_Z) { mov_r_r(RCX, RAX); alu_r_r(XA_OR, 4, RCX, RDX); setcc(X_E, O_Z); }
            if (need & F_V) set_byte(O_V, 0);
            if (need & F_C) set_byte(O_C, 0);
            return 0;
        }
        get(&in->src, 4, RDX, 0);
        ld(4, 0, RAX, MT_RBX, O_D(dl));
        if (in->ext & 0x800) op_r(4, "\x0F\xAF", 2, RAX, RDX);     /* imul eax,edx */
        else { e8(0xF7); e8(0xE2); }                                /* mul edx */
        if (need & F_V) setcc(X_O, O_V);
        st(4, MT_RBX, O_D(dl), RAX);
        test_rr(4, RAX);
        if (need & F_N) setcc(X_S, O_N);
        if (need & F_Z) setcc(X_E, O_Z);
        if (need & F_C) set_byte(O_C, 0);
        return 0;
    }

    case K_SHIFT: {
        /* cc: 0 AS, 1 LS, 3 RO;  r2: 1 = left */
        int ext = in->cc == 3 ? (in->r2 ? 0 : 1) : in->r2 ? 4 : (in->cc == 0 ? 7 : 5);
        int32_t d = O_D(in->r1);
        slow_t *sl = NULL;
        if (in->src.mode == EA_DREG) {
            /* count in a register: inline for 1 .. size-1; 0 and larger
             * counts (68k: modulo 64, x86: modulo 32) go to the C handler */
            sl = &slows[nslows++];
            sl->in = in;
            sl->njcc = 0;
            ld(4, 0, RCX, MT_RBX, O_D(in->src.reg));
            e8(0x83); e8(0xE1); e8(63);                             /* and ecx,63 */
            sl->jcc[sl->njcc++] = jcc32(X_E);
            e8(0x83); e8(0xF9); e8((uint32_t)(sz * 8 - 1));         /* cmp ecx,bits-1 */
            sl->jcc[sl->njcc++] = jcc32(X_A);
            op_m(sz == 2 ? 2 : 4, sz == 1 ? "\xD2" : "\xD3", 1, ext, MT_RBX, d);   /* shift [Dn],cl */
        } else {
            op_m(sz == 2 ? 2 : 4, sz == 1 ? "\xC0" : "\xC1", 1, ext, MT_RBX, d);
            e8((uint32_t)in->imm);
        }
        if (sl) {                                   /* flags as for an immediate count, then join */
            int r = 0;
            if (in->cc == 3) {
                if (need & F_C) setcc(X_B, O_C);
                if (need & (F_N | F_Z)) { ld(sz, 0, RAX, MT_RBX, d); test_rr(sz, RAX); }
                if (need & F_N) setcc(X_S, O_N);
                if (need & F_Z) setcc(X_E, O_Z);
                if (need & F_V) set_byte(O_V, 0);
            } else {
                if (need & F_N) setcc(X_S, O_N);
                if (need & F_Z) setcc(X_E, O_Z);
                if (need & F_C) setcc(X_B, O_C);
                if (need & F_X) setcc(X_B, O_X);
                if (need & F_V) set_byte(O_V, 0);
            }
            sl->resume = ep;
            return r;
        }
        if (in->cc == 3) {
            if (need & F_C) setcc(X_B, O_C);
            if (need & (F_N | F_Z)) { ld(sz, 0, RAX, MT_RBX, d); test_rr(sz, RAX); }
            if (need & F_N) setcc(X_S, O_N);
            if (need & F_Z) setcc(X_E, O_Z);
            if (need & F_V) set_byte(O_V, 0);
            return 0;
        }
        if (need & F_N) setcc(X_S, O_N);
        if (need & F_Z) setcc(X_E, O_Z);
        if (need & F_C) setcc(X_B, O_C);
        if (need & F_X) setcc(X_B, O_X);
        if (need & F_V) set_byte(O_V, 0);
        return 0;
    }

    case K_SCC: {
        int x = cond(in->cc);
        if (x == -1) st_imm(1, O_D(in->dst.reg), 0xFF);
        else if (x == -2) st_imm(1, O_D(in->dst.reg), 0);
        else {
            e8(0x0F); e8(0x90 + x); e8(0xC0);                       /* setcc al */
            e8(0xF6); e8(0xD8);                                     /* neg al */
            st(1, MT_RBX, O_D(in->dst.reg), RAX);
        }
        return 0;
    }

    case K_MOVEM_RM: {                          /* registers -> memory */
        uint32_t mask = in->ext;
        int nreg = __builtin_popcount(mask & 0xFFFF);
        if (!nreg) return ef_ok;
        if (in->dst.mode == EA_PREDEC) {
            ld(4, 0, RCX, MT_RBX, O_A(in->dst.reg));
            for (int i = 0; i < 16; i++) {
                if (!(mask & (1u << i))) continue;
                int r = 15 - i;                       /* reversed mask; An itself: its value before */
                lea_rcx_disp(-sz);
                ld(4, 0, RAX, MT_RBX, r < 8 ? O_D(r) : O_A(r - 8));
                if (sz == 4) bswap_r(RAX); else rol16_8(RAX);
                st(sz, MT_G, 0, RAX);
            }
            st(4, MT_RBX, O_A(in->dst.reg), RCX);     /* ecx = lowest address written */
        } else {
            ea_addr(&in->dst, sz);
            mov_r_r(RDX, RCX);
            for (int r = 0; r < 16; r++) {
                if (!(mask & (1u << r))) continue;
                ld(4, 0, RAX, MT_RBX, r < 8 ? O_D(r) : O_A(r - 8));
                if (sz == 4) bswap_r(RAX); else rol16_8(RAX);
                st(sz, MT_G, 0, RAX);
                lea_rcx_disp(sz);
            }
            mov_r_r(RCX, RDX);
        }
        /* one self-modifying-code check for the whole range (at most 64
         * bytes, so its two ends cover it), after every store and the
         * register update: leaving here never splits the instruction */
        smc_check((uint32_t)(nreg * sz), in->next);
        return 0;
    }

    case K_MOVEM_MR: {                          /* memory -> registers */
        uint32_t mask = in->ext;
        if (in->src.mode == EA_POSTINC) ld(4, 0, RCX, MT_RBX, O_A(in->src.reg));
        else ea_addr(&in->src, sz);
        for (int r = 0; r < 16; r++) {
            if (!(mask & (1u << r))) continue;
            guest_ld(sz, 1, RAX);                   /* words are sign-extended */
            st(4, MT_RBX, r < 8 ? O_D(r) : O_A(r - 8), RAX);
            lea_rcx_disp(sz);
        }
        if (in->src.mode == EA_POSTINC) st(4, MT_RBX, O_A(in->src.reg), RCX);   /* wins over a loaded An */
        return 0;
    }

    case K_BRA:
        exit_chain((uint32_t)in->imm);
        return 0;

    case K_BSR:
        mov_r_imm(RAX, in->next);
        push32_eax((uint32_t)in->imm);
        exit_chain((uint32_t)in->imm);
        return 0;

    case K_BCC: {
        int x = cond(in->cc);
        if (x == -1) { exit_chain((uint32_t)in->imm); return 0; }
        if (x == -2) { exit_chain(in->next); return 0; }
        uint8_t *taken = jcc32(x);
        exit_chain(in->next);
        patch32(taken, ep);
        exit_chain((uint32_t)in->imm);
        return 0;
    }

    case K_DBCC: {
        uint8_t *skip = NULL;
        int x = cond(in->cc);
        if (x == -1) { exit_chain(in->next); return 0; }
        if (x != -2) skip = jcc32(x);                               /* condition true: fall through */
        op_m(2, "\x83", 1, XA_SUB, MT_RBX, O_D(in->r1)); e8(1);     /* sub word [Dn],1 */
        uint8_t *loop = jcc32(X_AE);                                /* no borrow: counter != -1 */
        if (skip) patch32(skip, ep);
        exit_chain(in->next);
        patch32(loop, ep);
        exit_chain((uint32_t)in->imm);
        return 0;
    }

    case K_JMP:
        if (in->src.mode == EA_ABS) { exit_chain((uint32_t)in->src.disp); return 0; }
        ea_addr(&in->src, 4);
        st(4, MT_RBX, O_PC, RCX);
        mov_r_r(RAX, RCX);
        exit_dynamic();
        return 0;

    case K_JSR:
        if (in->src.mode == EA_ABS) {
            mov_r_imm(RAX, in->next);
            push32_eax((uint32_t)in->src.disp);
            exit_chain((uint32_t)in->src.disp);
            return 0;
        }
        ea_addr(&in->src, 4);
        st(4, MT_RBX, O_PC, RCX);                                   /* target first: push uses ecx */
        mov_r_imm(RAX, in->next);
        op_m(4, "\x83", 1, XA_SUB, MT_RBX, O_A(7)); e8(4);
        ld(4, 0, RCX, MT_RBX, O_A(7));
        guest_st(4, RAX, PC_ALREADY_SET);
        ld(4, 0, RAX, MT_RBX, O_PC);
        exit_dynamic();
        return 0;

    case K_RTS:
        ld(4, 0, RCX, MT_RBX, O_A(7));
        guest_ld(4, 0, RAX);
        op_m(4, "\x83", 1, XA_ADD, MT_RBX, O_A(7)); e8(4);
        st(4, MT_RBX, O_PC, RAX);
        exit_dynamic();
        return 0;
    }
    return 0;
}

/* Condition codes the code at pc may read before writing them: decode a
 * few instructions there (the successor of a block).  *end = first byte
 * not looked at, so the caller can register the dependency. */
static int scan_live(uint32_t pc, uint32_t *end)
{
    int written = 0, live = 0;
    uint32_t p = pc;
    *end = pc;
    for (int k = 0; k < 8; k++) {
        insn_t in;
        if ((p & 1) || !mem_valid(p, 24) || !decode_insn(p, &in)) return F_ALL;
        int kd = insn_kind(&in), rd, wr;
        flag_rw(&in, kd, can_inline(&in, kd, F_ALL), &rd, &wr);
        live |= rd & ~written;
        written |= wr;
        p = in.next;
        *end = p;
        if ((written & F_ALL) == F_ALL) return live;
        if (in.flow) return live | (F_ALL & ~written);
    }
    return live | (F_ALL & ~written);
}

/* condition codes live when the block is left */
static int live_out(block_t *b)
{
    const insn_t *last = &b->ins[b->ninsn - 1];
    uint32_t t[2];
    int nt = 0;
    if (!last->flow) t[nt++] = last->next;
    else switch (insn_kind(last)) {
    case K_BCC: case K_DBCC: t[nt++] = (uint32_t)last->imm; t[nt++] = last->next; break;
    case K_BRA: case K_BSR: t[nt++] = (uint32_t)last->imm; break;
    case K_JSR:
        if (last->src.mode == EA_ABS) t[nt++] = (uint32_t)last->src.disp;
        break;
    }
    if (!nt) return F_ALL;
    int live = 0;
    for (int i = 0; i < nt; i++) {
        uint32_t e;
        int l = scan_live(t[i], &e);
        if (l == F_ALL && e == t[i]) return F_ALL;        /* could not decode: no dependency either */
        b->xs[i] = t[i];
        b->xe[i] = e > t[i] ? e : t[i] + 2;
        live |= l;
    }
    return live;
}

/* ------------------------------------------------------------------ */

void *jit_compile(block_t *b)
{
    if ((size_t)(jend - jptr) < MIN_FREE) { need_reset = 1; return NULL; }
    int n = (int)b->ninsn;
    int kind[128], inl[128], need[128];
    uint32_t offs[128];

    /* liveness of condition codes, backwards from what the successors read */
    b->xs[0] = b->xe[0] = b->xs[1] = b->xe[1] = 0;
    static int noscan = -1;
    if (noscan < 0) noscan = getenv("AMI68X_NOFLAGSCAN") != NULL;
    int live = noscan ? F_ALL : live_out(b);
    for (int i = n - 1; i >= 0; i--) {
        kind[i] = insn_kind(&b->ins[i]);
        inl[i] = can_inline(&b->ins[i], kind[i], live);
        int rd, wr;
        flag_rw(&b->ins[i], kind[i], inl[i], &rd, &wr);
        need[i] = wr & live;
        live = (live & ~wr) | rd;
    }

    /* a loop (the block branches back to its start): the registers it uses
     * most live in host registers while it goes round */
    memset(cache_reg, -1, sizeof cache_reg);
    cache_on = 0;
    loop_label = NULL;
    loop_start = 0;
    static int nocache = -1;
    if (nocache < 0) nocache = getenv("AMI68X_NOREGCACHE") != NULL;
    {
        const insn_t *last = &b->ins[n - 1];
        int kl = kind[n - 1];
        int is_loop = (kl == K_BCC || kl == K_DBCC || kl == K_BRA) && (uint32_t)last->imm == b->start;
        static int straight = -1;
        if (straight < 0) straight = getenv("AMI68X_NOBLOCKCACHE") == NULL;
        if (!nocache && (is_loop || straight)) {
            int cnt[16] = { 0 };
            for (int i = 0; i < n; i++) {
                const insn_t *in = &b->ins[i];
                const ea_t *e2[2] = { &in->src, &in->dst };
                for (int k = 0; k < 2; k++) {
                    const ea_t *e = e2[k];
                    if (e->mode == EA_DREG) cnt[e->reg & 7]++;
                    else if (e->mode >= EA_AREG && e->mode <= EA_INDEX) cnt[8 + (e->reg & 7)]++;
                    if (e->mode == EA_INDEX && e->xreg < 16) cnt[e->xreg]++;
                }
                switch (kind[i]) {
                case K_ALU_DN: case K_MOVEQ: case K_SHIFT: case K_MULU_W: case K_MULS_W: case K_EXT: case K_SWAP: case K_DBCC:
                    cnt[in->r1 & 7]++; break;
                case K_MOVEA: case K_LEA: case K_ADDA: case K_SUBA: case K_CMPA:
                    cnt[8 + (in->r1 & 7)]++; break;
                }
            }
            /* Each 68k register has a preferred host register, so that
             * different choices still tend to agree on where a register is.
             * A loop keeps the registers it uses most.  Every other block
             * keeps the same global set, the registers the code translated
             * so far uses most: along chained jumps they then stay in the
             * host registers, also through blocks that do not touch them. */
            int8_t pick[4];
            int npick = 0;
            if (!is_loop) for (int r = 0; r < 16; r++) g_regcnt[r] += (uint32_t)cnt[r];
            if (++g_regcnt_blocks == g_regcnt_next) {
                /* choose again after 32, 64, 128... blocks; when the set
                 * changes, start the translations again so that every
                 * block agrees.  The new set takes effect at that reset:
                 * until then new blocks agree with the old ones. */
                g_regcnt_next = g_regcnt_next < 4096 ? g_regcnt_next * 2 : g_regcnt_next + 4096;
                uint32_t c2[16];
                memcpy(c2, g_regcnt, sizeof c2);
                int8_t np[4];
                int changed = 0;
                for (int k = 0; k < 4; k++) {
                    int best = 0;
                    for (int r = 1; r < 16; r++) if (c2[r] > c2[best]) best = r;
                    np[k] = (int8_t)best;
                    c2[best] = 0;
                }
                for (int k = 0; k < 4; k++) {
                    int found = 0;
                    for (int m = 0; m < 4; m++) if (g_pin[m] == np[k]) found = 1;
                    if (!found) changed = 1;
                }
                if (changed) { memcpy(g_pin_next, np, sizeof np); g_pin_pending = 1; need_reset = 1; }
                for (int r = 0; r < 16; r++) g_regcnt[r] /= 2;
            }
            if (is_loop) {
                for (int k = 0; k < 4; k++) {
                    int best = -1;
                    for (int r = 0; r < 16; r++) if (cnt[r] && (best < 0 || cnt[r] > cnt[best])) best = r;
                    if (best < 0) break;
                    pick[npick++] = (int8_t)best;
                    cnt[best] = 0;
                }
            } else {
                for (int k = 0; k < 4; k++) pick[npick++] = g_pin[k];
            }
            /* where the global set lives: a loop puts the registers it
             * shares with that set in the same host registers, so that
             * entering and leaving it moves only the others */
            int gh[16], used[4] = { 0 };
            for (int r = 0; r < 16; r++) gh[r] = -1;
            for (int k = 0; k < 4; k++) {
                int r = g_pin[k];
                int h = (r ^ (r >> 3)) & 3;
                while (used[h]) h = (h + 1) & 3;
                used[h] = 1;
                gh[r] = h;
            }
            memset(used, 0, sizeof used);
            int8_t host_of[4] = { -1, -1, -1, -1 };
            for (int k = 0; k < npick; k++)
                if (gh[pick[k]] >= 0) { host_of[k] = (int8_t)gh[pick[k]]; used[gh[pick[k]]] = 1; }
            for (int k = 0; k < npick; k++) {
                int r = pick[k];
                int h = host_of[k];
                if (h < 0) {
                    h = (r ^ (r >> 3)) & 3;
                    while (used[h]) h = (h + 1) & 3;
                    used[h] = 1;
                }
                cache_reg[r] = (int8_t)cache_hosts[h];    /* cpu_t: d[0..7] then a[0..7] */
                cache_on = 1;
            }
        }
    }

    ep = jptr;
    nexits = nstubs = nslows = 0;
    ef_ok = 0;
    overflow = 0;
    uint8_t *entry = ep;
    e8(0x53); e8(0x41); e8(0x54); e8(0x41); e8(0x55);               /* push rbx, r12, r13 */
    e8(0x41); e8(0x56); e8(0x41); e8(0x57);                         /* push r14, r15 */
#ifdef _WIN32
    e8(0x48); e8(0x83); e8(0xEC); e8(0x20);                         /* sub rsp, 32: Win64 shadow space */
    e8(0x48); e8(0x89); e8(0xCB);                                   /* mov rbx, rcx */
#else
    e8(0x48); e8(0x89); e8(0xFB);                                   /* mov rbx, rdi */
#endif
    e8(0x49); e8(0xBC); e64((uint64_t)(uintptr_t)g_mem);            /* mov r12, g_mem */
    e8(0x49); e8(0xBD); e64((uint64_t)(uintptr_t)g_codepage);       /* mov r13, g_codepage */
    uint8_t *body = ep, *body_reg = ep;
    cur_regmap = 0xFFFFFFFFu;
    for (int r = 0; r < 16; r++)
        for (int h = 0; h < 4; h++)
            if (cache_reg[r] == cache_hosts[h]) cur_regmap = (cur_regmap & ~(0xFFu << (8 * h))) | ((uint32_t)r << (8 * h));
    if (cache_on) {
        cache_sync(0);                                               /* load the cached registers */
        body_reg = ep;
        int kl2 = kind[n - 1];
        if ((kl2 == K_BCC || kl2 == K_DBCC || kl2 == K_BRA) && (uint32_t)b->ins[n - 1].imm == b->start) {
            loop_label = ep;
            loop_start = b->start;
        }
    }

    for (int i = 0; i < n && !overflow; i++) {
        const insn_t *in = &b->ins[i];
        offs[i] = (uint32_t)(ep - entry);
        if (inl[i]) {
            ef_ok = emit(in, kind[i], need[i]);
            js.inlined++;
        } else {
            fallback(in);
            ef_ok = 0;
        }
        if ((size_t)(ep - jptr) > MIN_FREE / 2) overflow = 1;
    }
    if (!b->ins[n - 1].flow) exit_chain(b->ins[n - 1].next);
    if (overflow) return NULL;   /* nothing committed: jptr unchanged */

    for (int i = 0; i < nslows; i++) {
        for (int k = 0; k < slows[i].njcc; k++) patch32(slows[i].jcc[k], ep);
        fallback(slows[i].in);                   /* the C handler: every flag, exit_req check */
        jmp_to(slows[i].resume);
    }
    for (int i = 0; i < nstubs; i++) {
        patch32(stubs[i].jcc_at, ep);
        cache_sync(1);                                               /* leaving: the cpu_t must be current */
        if (stubs[i].resume != PC_ALREADY_SET) st_imm(4, O_PC, stubs[i].resume);
#ifdef _WIN32
        e8(0xBA); e32(stubs[i].len);                                /* mov edx, len (address already in ecx) */
#else
        e8(0x89); e8(0xCF);                                         /* mov edi, ecx */
        e8(0xBE); e32(stubs[i].len);                                /* mov esi, len */
#endif
        call_abs((void *)smc_write);
        exit_generic();
    }
    /* exit stubs, then the slots: { target, stub } */
    uint8_t *stub_at[MAX_EXITS], *lea_at[MAX_EXITS];
    for (int i = 0; i < nexits; i++) {
        stub_at[i] = ep;
        cache_sync(1);                                               /* to the dispatcher: the cpu_t must be current */
        st_imm(4, O_PC, exits[i].target);
        e8(0x48); e8(0x8D); e8(0x05); e32(0);                  /* lea rax,[rip+slot] */
        lea_at[i] = ep - 4;
        op_m(8, "\x89", 1, RAX, MT_RBX, O_SLOT);              /* mov [rbx+last_slot],rax */
        exit_generic();
    }
    while ((uintptr_t)ep & 15) e8(0xCC);
    for (int i = 0; i < nexits; i++) {
        uint8_t *slot = ep;
        e64((uint64_t)(uintptr_t)stub_at[i]);
        e64((uint64_t)(uintptr_t)stub_at[i]);
        e64(cur_regmap);
        e64(0);                                                  /* 32 bytes: the next block stays 16-aligned */
        patch32(lea_at[i], slot);
        patch32(exits[i].jmp_at, slot);
    }

    if (njmaps == capjmaps) {
        capjmaps = capjmaps ? capjmaps * 2 : 1024;
        jmaps = realloc(jmaps, capjmaps * sizeof *jmaps);
    }
    jmap_t *m = &jmaps[njmaps++];
    m->start = entry; m->end = ep; m->n = (uint32_t)n;
    m->offs = malloc(n * sizeof(uint32_t));
    m->pcs = malloc(n * sizeof(uint32_t));
    memcpy(m->offs, offs, n * sizeof(uint32_t));
    for (int i = 0; i < n; i++) m->pcs[i] = b->ins[i].pc;

    static FILE *dump;
    static int dump_checked;
    if (!dump_checked) { const char *d = getenv("AMI68X_JITDUMP"); dump = d ? fopen(d, "wb") : NULL; dump_checked = 1; }
    if (dump) {                       /* guest pc, length, host address, x86 code: for objdump */
        uint32_t hdr[2] = { b->start, (uint32_t)(ep - entry) };
        uint64_t host = (uint64_t)(uintptr_t)entry;
        fwrite(hdr, 4, 2, dump);
        fwrite(&host, 8, 1, dump);
        fwrite(entry, 1, (size_t)(ep - entry), dump);
        fflush(dump);
    }
    js.blocks++;
    js.insns += (uint64_t)n;
    js.bytes += (uint64_t)(ep - jptr);
    jptr = ep;
    b->body = body;
    b->body_reg = body_reg;
    b->regmap = cur_regmap;
    return entry;
}

/* Where a chained jump from a block with register map 'smap' enters t:
 * straight into t past its register loads when the two maps agree, at its
 * body when the source caches nothing, otherwise through a small adapter
 * that writes back what t does not keep in the same place and loads what t
 * expects (the cpu_t is the meeting point, so the order cannot clash). */
static void *jit_adapter(uint32_t smap, block_t *t)
{
    uint32_t tmap = t->regmap;
    if (smap == tmap) { js.reglinks++; return t->body_reg; }
    if (smap == 0xFFFFFFFFu) return t->body;
    if ((size_t)(jend - jptr) < MIN_FREE) return NULL;          /* stays unlinked until the reset */
    int save = cache_on;
    cache_on = 0;
    ep = jptr;
    uint8_t *start = ep;
    for (int h = 0; h < 4; h++) {
        uint32_t g = (smap >> (8 * h)) & 0xFF, tg = (tmap >> (8 * h)) & 0xFF;
        if (g != 0xFF && g != tg) st(4, MT_RBX, 4 * (int32_t)g, cache_hosts[h]);
    }
    for (int h = 0; h < 4; h++) {
        uint32_t g = (smap >> (8 * h)) & 0xFF, tg = (tmap >> (8 * h)) & 0xFF;
        if (tg != 0xFF && g != tg) ld(4, 0, cache_hosts[h], MT_RBX, 4 * (int32_t)tg);
    }
    jmp_to(t->body_reg);
    while ((uintptr_t)ep & 15) e8(0xCC);
    js.bytes += (uint64_t)(ep - jptr);
    jptr = ep;
    cache_on = save;
    js.adapters++;
    return start;
}

void jit_link(void **slot, block_t *t)
{
    /* only a slot that still leads to the dispatcher is the one we left by */
    if (!t->body || slot[0] != slot[1]) return;                  /* only an unlinked slot */
    if (t->n_in == t->cap_in) {
        t->cap_in = t->cap_in ? t->cap_in * 2 : 4;
        t->in_slots = realloc(t->in_slots, t->cap_in * sizeof *t->in_slots);
    }
    void *to = jit_adapter((uint32_t)(uintptr_t)slot[2], t);
    if (!to) return;
    t->in_slots[t->n_in++] = slot;
    *slot = to;
    js.links++;
}

void jit_ibtc_set(block_t *b)
{
    ibtc_t *e = &ibtc[ibtc_idx(b->start)];
    e->pc = b->start;
    e->regmap = b->regmap;
    e->body = b->body;
    e->body_reg = b->body_reg;
}

void jit_unlink(block_t *b)
{
    ibtc_t *e = &ibtc[ibtc_idx(b->start)];
    if (e->pc == b->start) { e->pc = 1; e->body = NULL; }
    for (uint32_t i = 0; i < b->n_in; i++) b->in_slots[i][0] = b->in_slots[i][1];   /* back to its stub */
    b->n_in = 0;
    b->body = NULL;
    b->native = NULL;
}

int jit_needs_reset(void) { return need_reset; }

void jit_reset(void)
{
    for (uint32_t i = 0; i < njmaps; i++) { free(jmaps[i].offs); free(jmaps[i].pcs); }
    njmaps = 0;
    for (uint32_t i = 0; i < (1u << IBTC_BITS); i++) ibtc[i].pc = 1;
    jptr = exit_code + 16;
    need_reset = 0;
    js.resets++;
    if (g_pin_pending) { memcpy(g_pin, g_pin_next, sizeof g_pin); g_pin_pending = 0; js.repins++; }
}

uint32_t jit_guest_pc(uintptr_t host_pc)
{
    uint8_t *p = (uint8_t *)host_pc;
    if (!jbuf || p < jbuf || p >= jptr) return 0;
    uint32_t lo = 0, hi = njmaps;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (jmaps[mid].end <= p) lo = mid + 1; else hi = mid;
    }
    if (lo >= njmaps || p < jmaps[lo].start) return 0;
    jmap_t *m = &jmaps[lo];
    uint32_t off = (uint32_t)(p - m->start), pc = m->pcs[0];
    for (uint32_t i = 0; i < m->n && m->offs[i] <= off; i++) pc = m->pcs[i];
    return pc;
}

void jit_init(void)
{
    jbuf = mmap(NULL, JIT_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (jbuf == MAP_FAILED) { warn("cannot allocate JIT memory; interpreting"); jbuf = NULL; g_use_jit = 0; return; }
    jend = jbuf + JIT_SIZE;
    ep = jbuf;
    exit_code = ep;
#ifdef _WIN32
    e8(0x48); e8(0x83); e8(0xC4); e8(0x20);                         /* add rsp, 32 */
#endif
    e8(0x41); e8(0x5F); e8(0x41); e8(0x5E);                         /* pop r15, pop r14 */
    e8(0x41); e8(0x5D); e8(0x41); e8(0x5C); e8(0x5B); e8(0xC3);     /* pop r13, pop r12, pop rbx, ret */
    jptr = exit_code + 16;
    for (uint32_t i = 0; i < (1u << IBTC_BITS); i++) ibtc[i].pc = 1;   /* odd: never matches */
}

void jit_stats(void)
{
    if (!g_use_jit) return;
    fprintf(stderr, "[ami68x] JIT: %llu blocks, %llu insns (%llu inline, %.0f%%), %llu KB code, %llu chained exits "
            "(%llu keep the registers, %llu through an adapter), %llu resets (%llu for the register set)\n",
            (unsigned long long)js.blocks, (unsigned long long)js.insns, (unsigned long long)js.inlined,
            js.insns ? 100.0 * (double)js.inlined / (double)js.insns : 0.0,
            (unsigned long long)(js.bytes >> 10), (unsigned long long)js.links, (unsigned long long)js.reglinks,
            (unsigned long long)js.adapters, (unsigned long long)js.resets, (unsigned long long)js.repins);
    fprintf(stderr, "[ami68x] JIT: registers kept along chained jumps:");
    for (int k = 0; k < 4; k++) fprintf(stderr, " %c%d", g_pin[k] < 8 ? 'D' : 'A', g_pin[k] & 7);
    fprintf(stderr, "\n");
}
