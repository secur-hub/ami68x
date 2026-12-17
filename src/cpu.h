/* 68000/68020 user-mode CPU: state, pre-decoded instructions, translated blocks. */
#ifndef AMI_CPU_H
#define AMI_CPU_H

#include <stdint.h>
#include <stddef.h>
#include "mem.h"

typedef struct cpu cpu_t;
typedef struct insn insn_t;
typedef void (*op_fn)(cpu_t *, const insn_t *);

/* The layout of cpu_t is used by the x86-64 JIT: keep the first fields fixed. */
struct cpu {
    uint32_t d[8];          /*  0 */
    uint32_t a[8];          /* 32 */
    uint32_t pc;            /* 64: address of the next instruction */
    uint8_t  n, z, v, c, x; /* 68..72: condition codes, one byte each (0/1) */
    uint8_t  exit_req;      /* 73: leave the current block at the next check */
    uint8_t  stop_run;      /* 74: leave cpu_run() */
    uint8_t  pad0;
    uint16_t sr_hi;         /* 76: system byte of SR (T, S, M, IPL) */
    uint16_t pad1;
    uint32_t vbr, cacr, other_sp;
    const insn_t *cur;      /* instruction being executed (for diagnostics) */
    uint64_t blocks_run;
    int      call_depth;
    /* 68881/68882: kept as host doubles (not 80-bit extended) */
    double   fp[8];
    uint32_t fpcr, fpsr, fpiar;
    void   **last_slot;     /* JIT: exit slot to patch for block chaining */
    uint8_t  stopped;       /* STOP: waiting for an interrupt (WHDLoad mode) */
    uint64_t icount;        /* instructions run by the interpreter */
    uint64_t cycles;        /* their 68000 cycles, with g_cpu_timing (the WHDLoad mode's clock) */
};

extern cpu_t g_cpu;

/* Effective address, fully decoded: extension words are already read and
 * PC-relative addresses are folded into constants at translation time. */
enum {
    EA_NONE, EA_DREG, EA_AREG, EA_IND, EA_POSTINC, EA_PREDEC, EA_DISP,
    EA_INDEX,   /* d8(An,Xn*s) */
    EA_ABS,     /* absolute address (also d16(PC), folded) */
    EA_IMM,     /* #imm in disp */
    EA_FULL     /* 68020 full format: [bd,base,Xn*s,od] incl. PC-relative */
};

typedef struct {
    uint8_t mode, reg;
    uint8_t xreg;     /* index register 0..15 (D0-D7, A0-A7), 0xFF = none */
    uint8_t xlong;    /* index register used as long */
    uint8_t scale;    /* shift 0..3 */
    uint8_t base;     /* EA_FULL: 0 = no base register, 1 = An */
    uint8_t ind;      /* EA_FULL: 0 none, 1 pre-indexed, 2 post-indexed indirect */
    uint8_t pad;
    int32_t disp;     /* displacement / absolute address / immediate / base disp */
    int32_t od;       /* EA_FULL outer displacement */
} ea_t;

struct insn {
    op_fn    fn;
    uint32_t pc;       /* address of this instruction */
    uint32_t next;     /* address of the following instruction */
    uint16_t op;       /* first opcode word */
    uint16_t ext;      /* extension word (MOVEM mask, bitfield, MULL/DIVL...) */
    uint8_t  sz;       /* operand size 1, 2, 4 */
    uint8_t  cc;       /* condition / sub-operation */
    uint8_t  r1, r2;   /* register fields */
    int32_t  imm;      /* immediate, quick data, branch target */
    ea_t     src, dst;
    uint8_t  flow;     /* ends a block: branch, jump, return, trap */
    uint8_t  jkind;    /* hint for the JIT */
    uint16_t cyc;      /* 68000 cycles (g_cpu_timing, cputime.c) */
};

typedef struct block {
    uint32_t start, end;     /* guest bytes [start, end) */
    struct block *hnext;     /* hash chain */
    struct block *dnext;     /* dead list */
    void   (*native)(cpu_t *); /* translated x86-64 code, or NULL */
    void    *body;           /* entry point for chained jumps (after the prologue) */
    void    *body_reg;       /* ... with its cached 68k registers already in host registers */
    uint32_t regmap;         /* the 68k register in each cache host register (0xFF: none) */
    void  ***in_slots;       /* exit slots of other blocks that jump here */
    uint32_t n_in, cap_in;
    uint32_t ninsn;
    uint8_t  valid;
    uint32_t runs;
    uint32_t xs[2], xe[2];   /* successor code the JIT's flag analysis looked at */
    insn_t   ins[];
} block_t;

/* translate.c */
block_t *block_get(uint32_t pc);
void     blocks_flush_dead(void);
void     translate_stats(void);
void     translate_init(void);
void     blocks_flush_range(uint32_t a, uint32_t len);
extern int g_use_jit;
extern int g_cpu_timing;                /* blocks carry each instruction's 68000 cycles */
int insn_cycles(const insn_t *in);      /* cputime.c */

/* cpu.c */
void cpu_reset(cpu_t *c);
void cpu_run(cpu_t *c);                 /* run until stop_run */
void cpu_call(cpu_t *c, uint32_t addr); /* call 68k subroutine from native code */
int  decode_insn(uint32_t pc, insn_t *in);  /* returns length; 0 = invalid */
void exec_block_interp(cpu_t *c, block_t *b);
extern uint32_t (*g_trap_code)(void);   /* the running task's tc_TrapCode (0: none) */
/* WHDLoad mode: every exception goes to this hook (vector, PC for the frame,
 * the instruction's address); it calls cpu_frame or stops the program.
 * Returns 1 when c->pc is set. Privileged instructions in user mode, STOP
 * and the trace bit only work while it is set. */
extern int (*g_exc_hook)(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia);
extern int g_in_insn, g_prot_paused;
extern void (*g_prot_resume)(void);
extern void (*g_xlate_hook)(const insn_t *ins, uint32_t n);
void cpu_frame(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia, uint32_t handler, int ipl);
int  cpu_exception(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia);
extern void (*g_run_hook)(cpu_t *c);    /* before each block (WHDLoad mode: interrupts, STOP, odd PC) */
__attribute__((noreturn, format(printf, 2, 3))) void guru(cpu_t *c, const char *fmt, ...);
extern const char *(*g_guru_who)(void);
void cpu_dump(cpu_t *c);
int  test_cc(cpu_t *c, int cc);
uint32_t get_sr(cpu_t *c);
void set_sr(cpu_t *c, uint32_t v);
extern uint32_t g_ret_stub;             /* address that returns to native code */

static inline void push32(cpu_t *c, uint32_t v) { c->a[7] -= 4; wr32(c->a[7], v); }
static inline uint32_t pop32(cpu_t *c) { uint32_t v = rd32(c->a[7]); c->a[7] += 4; return v; }
static inline void push16(cpu_t *c, uint32_t v) { c->a[7] -= 2; wr16(c->a[7], v); }
static inline uint32_t pop16(cpu_t *c) { uint32_t v = rd16(c->a[7]); c->a[7] += 2; return v; }

/* Line-A opcodes $Axxx are free on the Amiga: they call native code. */
#define LINEA_BASE   0xA000
#define HLE_RET      0x0FFF   /* return from cpu_call() */
#define HLE_EXIT     0x0FFE   /* program returned from its entry point */
int hle_dispatch(cpu_t *c, uint32_t id);  /* os.c: 0 = do RTS, 1 = pc set */

/* Instruction kinds the JIT knows how to inline (cpu.c: insn_kind) */
enum {
    K_OTHER, K_MOVE, K_MOVEA, K_MOVEQ, K_LEA, K_PEA, K_ALU_DN, K_ALU_EA, K_ADDA, K_SUBA,
    K_CMPA, K_TST, K_CLR, K_NOT, K_NEG, K_EXT, K_SWAP, K_EXG, K_MULU_W, K_MULS_W, K_MULL,
    K_SHIFT, K_BRA, K_BSR, K_BCC, K_DBCC, K_SCC, K_JMP, K_JSR, K_RTS, K_NOP, K_XREAD, K_SETCCR,
    K_MOVEM_RM, K_MOVEM_MR
};
int insn_kind(const insn_t *in);
enum { ALU_OR, ALU_AND, ALU_SUB, ALU_ADD, ALU_EOR, ALU_CMP };

/* jit_x64.c */
void *jit_compile(block_t *b);
void  jit_init(void);
void  jit_stats(void);
void  jit_unlink(block_t *b);               /* undo chained jumps into b */
void  jit_link(void **slot, block_t *target);
void  jit_ibtc_set(block_t *b);
int   jit_needs_reset(void);
void  jit_reset(void);
uint32_t jit_guest_pc(uintptr_t host_pc);  /* for fault reports, 0 = not JIT code */

#endif
