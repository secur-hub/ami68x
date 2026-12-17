/* How many cycles a 68000 takes for each instruction (the WHDLoad mode's
 * clock, whd_chips.c): the timing tables of the M68000 User's Manual,
 * worked out once per decoded instruction. What depends on the data is
 * taken at a typical value: a conditional branch as taken, a shift by a
 * register as 4 bits, MULU/MULS 70 cycles; an absolute address (or a
 * PC-relative one, which the decoder folds into an absolute) as the mean
 * of abs.w and abs.l. No wait states: chip RAM shared with the display is
 * not slower here. */
#include "cpu.h"

/* effective address calculation, read (byte/word, long) */
static int ea_r(const ea_t *e, int sz)
{
    int l = sz == 4;
    switch (e->mode) {
    case EA_IND: case EA_POSTINC: return l ? 8 : 4;
    case EA_PREDEC: return l ? 10 : 6;
    case EA_DISP: return l ? 12 : 8;
    case EA_INDEX: return l ? 14 : 10;
    case EA_ABS: return l ? 14 : 10;
    case EA_IMM: return l ? 8 : 4;
    case EA_FULL: return l ? 16 : 12;
    }
    return 0;
}

/* ... for MOVE's destination: -(An) costs no more than (An) */
static int ea_w(const ea_t *e, int sz)
{
    if (e->mode == EA_PREDEC) return sz == 4 ? 8 : 4;
    return ea_r(e, sz);
}

static int is_mem(const ea_t *e) { return e->mode != EA_DREG && e->mode != EA_AREG && e->mode != EA_IMM && e->mode != EA_NONE; }

/* LEA, PEA, JMP, JSR: the address only */
static int ea_c(const ea_t *e)
{
    switch (e->mode) {
    case EA_IND: return 0;
    case EA_DISP: return 4;
    case EA_INDEX: return 8;
    case EA_ABS: return 6;
    case EA_FULL: return 10;
    }
    return 0;
}

static const ea_t *mem_ea(const insn_t *in) { return is_mem(&in->dst) ? &in->dst : &in->src; }

int insn_cycles(const insn_t *in)
{
    unsigned op = in->op;
    int sz = in->sz ? in->sz : 2, l = sz == 4;
    int ea = ea_r(&in->src, sz) + ea_r(&in->dst, sz);
    int dmem = is_mem(&in->dst);
    switch (op >> 12) {
    case 1: case 2: case 3:                                   /* MOVE, MOVEA */
        return 4 + ea_r(&in->src, sz) + ea_w(&in->dst, sz);
    case 7: return 4;                                         /* MOVEQ */
    case 6: {                                                 /* Bcc, BRA, BSR */
        int cc = (op >> 8) & 15;
        return cc == 1 ? 18 : 10;
    }
    case 5:
        if ((op & 0xC0) == 0xC0) {
            if ((op & 0x38) == 0x08) return 10;               /* DBcc */
            return dmem ? 8 + ea : 6;                         /* Scc */
        }
        if (in->dst.mode == EA_AREG) return 8;                /* ADDQ/SUBQ */
        return dmem ? (l ? 12 : 8) + ea : (l ? 8 : 4);
    case 0xE:                                                 /* shifts and rotates */
        if ((op & 0xC0) == 0xC0) return 8 + ea;               /* memory, by one */
        {
            int n = (op & 0x20) ? 4 : (((op >> 9) & 7) ? (int)((op >> 9) & 7) : 8);
            return (l ? 8 : 6) + 2 * n;
        }
    case 4:
        if (op == 0x4E75) return 16;                          /* RTS */
        if (op == 0x4E73 || op == 0x4E77) return 20;          /* RTE, RTR */
        if (op == 0x4E71 || op == 0x4E72) return 4;           /* NOP, STOP */
        if ((op & 0xFFF0) == 0x4E40) return 34;               /* TRAP */
        if ((op & 0xFFF8) == 0x4E50) return 16;               /* LINK */
        if ((op & 0xFFF8) == 0x4E58) return 12;               /* UNLK */
        if ((op & 0xFFF0) == 0x4E60) return 4;                /* MOVE USP */
        if ((op & 0xFFC0) == 0x4E80) return 16 + ea_c(&in->src);   /* JSR */
        if ((op & 0xFFC0) == 0x4EC0) return 8 + ea_c(&in->src);    /* JMP */
        if ((op & 0xF1C0) == 0x41C0) return 4 + ea_c(&in->src);    /* LEA */
        if ((op & 0xFFF8) == 0x4840) return 4;                /* SWAP */
        if ((op & 0xFFC0) == 0x4840) return 12 + ea_c(&in->src);   /* PEA */
        if ((op & 0xFEB8) == 0x4880) return 4;                /* EXT */
        if ((op & 0xFB80) == 0x4880) {                        /* MOVEM */
            int n = __builtin_popcount(in->ext & 0xFFFF);
            const ea_t *e = mem_ea(in);
            return ((op & 0x400) ? 12 : 8) + n * (l ? 8 : 4) + ea_c(e);
        }
        if ((op & 0xFFC0) == 0x46C0 || (op & 0xFFC0) == 0x44C0) return 12 + ea;   /* MOVE to SR/CCR */
        if ((op & 0xFFC0) == 0x40C0) return dmem ? 8 + ea : 6;                    /* MOVE from SR */
        if ((op & 0xFF00) == 0x4A00) return 4 + ea;           /* TST */
        if ((op & 0xF900) == 0x4000 || (op & 0xFF00) == 0x4600 || (op & 0xFF00) == 0x4400 || (op & 0xFF00) == 0x4200)
            return dmem ? (l ? 12 : 8) + ea : (l ? 6 : 4);    /* NEGX, CLR, NEG, NOT */
        if ((op & 0xF1C0) == 0x4180) return 10 + ea;          /* CHK */
        return 8;
    case 0:
        if ((op & 0x138) == 0x108) return l ? 24 : 16;        /* MOVEP */
        if ((op & 0x100) || (op & 0xFF00) == 0x0800) {        /* bit operations */
            int k = (op >> 6) & 3, imm = (op & 0x100) == 0;
            if (!dmem) return (k == 0 ? 6 : 8) + (imm ? 4 : 0);
            return (k == 0 ? 4 : 8) + ea_r(&in->dst, 1) + (imm ? 4 : 0);
        }
        if ((op & 0x00FF) == 0x003C || (op & 0x00FF) == 0x007C) return 20;   /* to CCR/SR */
        if ((op & 0x0F00) == 0x0C00)                          /* CMPI */
            return dmem ? (l ? 12 : 8) + ea_r(&in->dst, sz) : (l ? 14 : 8);
        return dmem ? (l ? 20 : 12) + ea_r(&in->dst, sz) : (l ? 16 : 8);   /* ORI ANDI SUBI ADDI EORI */
    case 8:
        if ((op & 0x1C0) == 0x0C0) return 140 + ea_r(&in->src, 2);   /* DIVU */
        if ((op & 0x1C0) == 0x1C0) return 158 + ea_r(&in->src, 2);   /* DIVS */
        if ((op & 0x1F0) == 0x100) return (op & 8) ? 18 : 6;        /* SBCD */
        break;
    case 0xC:
        if ((op & 0x1C0) == 0x0C0 || (op & 0x1C0) == 0x1C0) return 70 + ea_r(&in->src, 2);   /* MULU, MULS */
        if ((op & 0x1F0) == 0x100) return (op & 8) ? 18 : 6;        /* ABCD */
        if ((op & 0x130) == 0x100) return 6;                        /* EXG */
        break;
    case 0x9: case 0xD:
        if ((op & 0xC0) == 0xC0) {                                  /* ADDA, SUBA */
            int r = !is_mem(&in->src);
            return (l ? (r ? 8 : 6) : 8) + ea_r(&in->src, (op & 0x100) ? 4 : 2);
        }
        if ((op & 0x130) == 0x100) return (op & 8) ? (l ? 30 : 18) : (l ? 8 : 4);   /* ADDX, SUBX */
        break;
    case 0xB:
        if ((op & 0xC0) == 0xC0) return 6 + ea_r(&in->src, (op & 0x100) ? 4 : 2);   /* CMPA */
        if ((op & 0x138) == 0x108) return l ? 20 : 12;              /* CMPM */
        if (!(op & 0x100)) return (l ? 6 : 4) + ea;                 /* CMP */
        break;                                                      /* EOR: as the others */
    case 0xA: case 0xF:
        return 34;                                                  /* line A/F: a trap */
    }
    /* OR, SUB, AND, ADD, EOR */
    if (dmem) return (l ? 12 : 8) + ea;                             /* Dn,<ea> */
    if (l) return (in->src.mode == EA_DREG || in->src.mode == EA_AREG || in->src.mode == EA_IMM ? 8 : 6) + ea;
    return 4 + ea;
}
