/* WHDLoad mode: resload_Patch, resload_PatchSeg and resload_Relocate.
 *
 * Patch lists (whdload.i, "commands used in patchlist"; autodoc
 * resload_Patch): a word per command; bit 15 set = the address that follows
 * is a word, else a long; bit 14 set = a control command (IF/ELSE/ENDIF),
 * without an address. Labels are signed 16-bit offsets from the start of
 * the list and must point into the Slave. The checks are the ones WHDLoad's
 * QA suite (Src/qa/qa.asm) expects, with its reasons:
 *  - a command not known: PATCHCMD; a list at an odd address, a word or
 *    long written at an odd address: PATCHALIGN. WHDLoad checks the
 *    alignment since 17.2 ("to avoid problems on 68000/10"), so only for
 *    Slaves made for WHDLoad 17 or later: an older one may write at an odd
 *    address, as a 68020 can (Cannon Fodder CD32 1.2, ws_Version 13, puts
 *    "DISK" with PL_L at an odd offset);
 *  - a write outside the memory the destination is in (BaseMem or ExpMem):
 *    PATCHDEST; with PatchSeg, an offset past the segments: PATCHSEGOFF;
 *  - an address written by PL_A outside that memory (its end included), a
 *    branch of PL_S that leaves it: PATCHDATA;
 *  - a value of PL_GA stored, or read by PL_V*, outside the Slave: PATCHSLAVE;
 *  - IF/ELSE/ENDIF that do not pair (also at PL_END and PL_NEXT): PATCHIF;
 *    a bit number above 31: PATCHIFBITS;
 *  - a segment list that does not hold together: PATCHBADSEG. */
#include "whd.h"
#include "cpu.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

enum {
    PL_END, PL_R, PL_P, PL_PS, PL_S, PL_I, PL_B, PL_W, PL_L, PL_A, PL_PA, PL_NOP, PL_C, PL_CB, PL_CW, PL_CL,
    PL_PSS, PL_NEXT, PL_AB, PL_AW, PL_AL, PL_DATA, PL_ORB, PL_ORW, PL_ORL, PL_GA, PL_BKPT, PL_BELL, PL_IFBW,
    PL_IFC1, PL_IFC5 = PL_IFC1 + 4, PL_IFC1X, PL_IFC5X = PL_IFC1X + 4, PL_ELSE, PL_ENDIF, PL_VB, PL_VW, PL_VL,
    PL_ANDB, PL_ANDW, PL_ANDL, PL_IFC1EQ, PL_IFC5EQ = PL_IFC1EQ + 4, PL_IFC1RG, PL_IFC5RG = PL_IFC1RG + 4,
    PL_IFVB, PL_IFVW, PL_IFVL, PL_IFVBEQ, PL_IFVWEQ, PL_IFVLEQ, PL_LAST = PL_IFVLEQ,
};

static const char *const plnames[] = {
    "END", "R", "P", "PS", "S", "I", "B", "W", "L", "A", "PA", "NOP", "C", "CB", "CW", "CL", "PSS", "NEXT", "AB", "AW",
    "AL", "DATA", "ORB", "ORW", "ORL", "GA", "BKPT", "BELL", "IFBW", "IFC1", "IFC2", "IFC3", "IFC4", "IFC5", "IFC1X",
    "IFC2X", "IFC3X", "IFC4X", "IFC5X", "ELSE", "ENDIF", "VB", "VW", "VL", "ANDB", "ANDW", "ANDL", "IFC1EQ", "IFC2EQ",
    "IFC3EQ", "IFC4EQ", "IFC5EQ", "IFC1RG", "IFC2RG", "IFC3RG", "IFC4RG", "IFC5RG", "IFVB", "IFVW", "IFVL", "IFVBEQ",
    "IFVWEQ", "IFVLEQ",
};

/* where the commands write: one memory area, or the segments of PatchSeg */
#define MAXSEG 4096
typedef struct {
    int seg;                       /* 0: Patch, 1: PatchSeg */
    uint32_t start, end;           /* Patch: the area of the destination */
    uint32_t base;                 /* Patch: the destination */
    int nseg;
    uint32_t *sa, *sl;             /* PatchSeg: data address and length of each segment */
    uint32_t total;
} target_t;

/* the address of [off, off+n) in the target; for PatchSeg also the segment */
static uint32_t at(target_t *t, uint32_t off, uint32_t n, int *seg)
{
    if (!t->seg) {
        uint64_t a = (uint64_t)t->base + off;
        if (a < t->start || a + n > t->end)
            whd_fail(TDREASON_PATCHDEST, g_whd.it ? "scrittura a $%X fuori dalla memoria $%X-$%X" : "write at $%X outside the memory $%X-$%X",
                     (uint32_t)a, t->start, t->end - 1);
        return (uint32_t)a;
    }
    uint32_t o = off;
    for (int i = 0; i < t->nseg; i++) {
        if (o < t->sl[i]) {
            if ((uint64_t)o + n > t->sl[i])
                whd_fail(TDREASON_PATCHSEGOFF, g_whd.it ? "offset $%X oltre la fine del segmento %d" : "offset $%X past the end of segment %d", off, i);
            if (seg) *seg = i;
            return t->sa[i] + o;
        }
        o -= t->sl[i];
    }
    whd_fail(TDREASON_PATCHSEGOFF, g_whd.it ? "offset $%X outside the segment list ($%X bytes)" : "offset $%X outside the segment list ($%X bytes)",
             off, t->total);
}

static uint32_t slave_ref(uint32_t list, int16_t rel, uint32_t n)
{
    uint32_t a = list + (uint32_t)(int32_t)rel;
    if (a < g_whd.slave || (uint64_t)a + n > g_whd.slave_end)
        whd_fail(TDREASON_PATCHSLAVE, g_whd.it ? "$%X non è nello Slave ($%X-$%X)" : "$%X is not in the Slave ($%X-$%X)",
                 a, g_whd.slave, g_whd.slave_end - 1);
    return a;
}

/* the alignment is checked for Slaves made for WHDLoad 17 or later */
static int strict_align(void) { return g_whd.s.version >= 17; }

static void align(uint32_t a, uint32_t cmd)
{
    if ((a & 1) && strict_align()) whd_fail(TDREASON_PATCHALIGN, g_whd.it ? "PLCMD_%s a un indirizzo dispari $%X" : "PLCMD_%s at an odd address $%X", plnames[cmd], a);
}

static void put(uint32_t a, uint32_t n, uint32_t v)
{
    if (n == 1) wr8(a, v); else if (n == 2) wr16(a, v); else wr32(a, v);
    whd_wrote(a, n);
}

static void bad_ref(uint32_t v)
{
    whd_fail(TDREASON_PATCHDATA, "reference to address $%X", v);
}

static uint32_t custom(int i) { return (uint32_t)g_whd.custom[i]; }

static void run_list(uint32_t list, target_t *t)
{
    uint32_t pc = list, lists = 0;
    uint32_t stack = 0;            /* one bit per IF level: 1 = the block runs */
    uint32_t elsed = 0;            /* one bit per IF level: ELSE seen */
    int depth = 0, active = 1;
    if ((list & 1) && strict_align()) whd_fail(TDREASON_PATCHALIGN, g_whd.it ? "patch list a un indirizzo dispari $%X" : "patch list at an odd address $%X", list);
    for (;;) {
        if (!mem_valid(pc, 2)) whd_fail(TDREASON_PATCHCMD, g_whd.it ? "patch list fuori memoria a $%X" : "patch list outside memory at $%X", pc);
        uint32_t w = rd16(pc), at_pc = pc;
        pc += 2;
        uint32_t cmd = w & 0x3FFF;
        if (w & 0x4000) {                             /* control: no address */
            int cond = -1;
            int k;
            switch (cmd) {
            case PL_IFBW: cond = g_whd.buttonwait; break;
            case PL_IFC1: case PL_IFC1 + 1: case PL_IFC1 + 2: case PL_IFC1 + 3: case PL_IFC5:
                cond = custom((int)(cmd - PL_IFC1)) != 0; break;
            case PL_IFC1X: case PL_IFC1X + 1: case PL_IFC1X + 2: case PL_IFC1X + 3: case PL_IFC5X: {
                uint32_t bit = rd16(pc);
                pc += 2;
                if (bit > 31) whd_fail(TDREASON_PATCHIFBITS, g_whd.it ? "bit %u in PLCMD_%s" : "bit %u in PLCMD_%s", bit, plnames[cmd]);
                cond = (custom((int)(cmd - PL_IFC1X)) >> bit) & 1;
                break;
            }
            case PL_IFC1EQ: case PL_IFC1EQ + 1: case PL_IFC1EQ + 2: case PL_IFC1EQ + 3: case PL_IFC5EQ: {
                uint16_t v = (uint16_t)rd16(pc);
                pc += 2;
                cond = (uint16_t)custom((int)(cmd - PL_IFC1EQ)) == v;
                break;
            }
            case PL_IFC1RG: case PL_IFC1RG + 1: case PL_IFC1RG + 2: case PL_IFC1RG + 3: case PL_IFC5RG: {
                int16_t lo = (int16_t)rd16(pc), hi = (int16_t)rd16(pc + 2);
                pc += 4;
                int16_t v = (int16_t)custom((int)(cmd - PL_IFC1RG));
                cond = v >= lo && v <= hi;
                break;
            }
            case PL_IFVB: case PL_IFVW: case PL_IFVL: {
                uint32_t n = cmd == PL_IFVB ? 1 : cmd == PL_IFVW ? 2 : 4;
                uint32_t a = slave_ref(list, (int16_t)rd16(pc), n);
                pc += 2;
                cond = rdsz(a, (int)n) != 0;
                break;
            }
            case PL_IFVBEQ: case PL_IFVWEQ: case PL_IFVLEQ: {
                uint32_t n = cmd == PL_IFVBEQ ? 1 : cmd == PL_IFVWEQ ? 2 : 4;
                uint32_t a = slave_ref(list, (int16_t)rd16(pc), n);
                uint32_t v = n == 4 ? rd32(pc + 2) : rd16(pc + 2);
                pc += n == 4 ? 6 : 4;
                cond = n == 1 ? (rd8(a) == (v & 0xFF)) : rdsz(a, (int)n) == v;
                break;
            }
            case PL_ELSE:
                if (!depth || (elsed >> (depth - 1) & 1)) whd_fail(TDREASON_PATCHIF, "command PLCMD_ELSE");
                elsed |= 1u << (depth - 1);
                stack ^= 1u << (depth - 1);
                break;
            case PL_ENDIF:
                if (!depth) whd_fail(TDREASON_PATCHIF, "command PLCMD_ENDIF");
                depth--;
                stack &= ~(1u << depth);
                elsed &= ~(1u << depth);
                break;
            default:
                whd_fail(TDREASON_PATCHCMD, "invalid command PLCMD_%u", cmd);
            }
            if (cond >= 0) {
                if (depth >= 31) whd_fail(TDREASON_PATCHIF, g_whd.it ? "più di 31 IF uno dentro l'altro" : "more than 31 nested IFs");
                if (cond) stack |= 1u << depth;
                depth++;
            }
            active = 1;
            for (k = 0; k < depth; k++) if (!(stack >> k & 1)) active = 0;
            continue;
        }
        if (w == PL_END) {
            if (depth) whd_fail(TDREASON_PATCHIF, "command PLCMD_END");
            return;
        }
        uint32_t off;
        if (w & 0x8000) { off = rd16(pc); pc += 2; }
        else { off = rd32(pc); pc += 4; }
        if (cmd > PL_LAST || cmd == PL_END || (cmd >= PL_IFBW && cmd <= PL_ENDIF) || (cmd >= PL_IFC1EQ))
            whd_fail(TDREASON_PATCHCMD, "invalid command PLCMD_%u $%X", cmd, off);
        uint32_t arg = 0, arg2 = 0;
        switch (cmd) {                                /* the arguments, read even when the block does not run */
        case PL_P: case PL_PS: case PL_PA: case PL_GA: case PL_VB: case PL_VW: case PL_VL: case PL_NEXT:
        case PL_S: case PL_B: case PL_W: case PL_AB: case PL_AW: case PL_ORB: case PL_ORW: case PL_ANDB: case PL_ANDW:
        case PL_NOP: case PL_C: case PL_BELL:
            arg = rd16(pc); pc += 2; break;
        case PL_L: case PL_A: case PL_AL: case PL_ORL: case PL_ANDL:
            arg = rd32(pc); pc += 4; break;
        case PL_PSS:
            arg = rd16(pc); arg2 = rd16(pc + 2); pc += 4; break;
        case PL_DATA:
            arg = rd16(pc); pc += 2; arg2 = pc; pc += (arg + 1) & ~1u; break;
        }
        if (cmd == PL_NEXT) {
            if (depth) whd_fail(TDREASON_PATCHIF, "command PLCMD_NEXT");
            list = slave_ref(list, (int16_t)arg, 2);
            if (++lists > 10000) whd_fail(TDREASON_PATCHCMD, g_whd.it ? "PLCMD_NEXT in un giro senza fine" : "PLCMD_NEXT in an endless loop");
            if ((list & 1) && strict_align()) whd_fail(TDREASON_PATCHALIGN, g_whd.it ? "patch list a un indirizzo dispari $%X" : "patch list at an odd address $%X", list);
            pc = list;
            continue;
        }
        if (!active) continue;
        if (g_whd.trace) fprintf(stderr, "[whd]   $%08X PLCMD_%s $%X $%X\n", at_pc, plnames[cmd], off, arg);
        uint32_t a;
        int seg = 0;
        switch (cmd) {
        case PL_R: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, 0x4E75); break;
        case PL_I: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, 0x4AFC); break;
        case PL_P: case PL_PS: {
            uint32_t dst = slave_ref(list, (int16_t)arg, 2);
            a = at(t, off, 6, NULL); align(a, cmd);
            put(a, 2, cmd == PL_P ? 0x4EF9 : 0x4EB9); put(a + 2, 4, dst);
            break;
        }
        case PL_PSS: {
            uint32_t dst = slave_ref(list, (int16_t)arg, 2);
            a = at(t, off, 6 + arg2, NULL); align(a, cmd);
            put(a, 2, 0x4EB9); put(a + 2, 4, dst);
            for (uint32_t i = 0; i + 1 < arg2; i += 2) put(a + 6 + i, 2, 0x4E71);
            break;
        }
        case PL_S: {
            /* a skip of 2 bytes has no room for a BRA.W: WHDLoad writes a
             * NOP there (13.0: "bug removed in resload_Patch and command Skip
             * when using a distance of 2"); Cannon Fodder CD32 uses it */
            if (arg == 0) { a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, 0x4e71); break; }
            a = at(t, off, 4, &seg); align(a, cmd);
            uint32_t to = a + 2 + (uint32_t)(int32_t)(int16_t)arg;
            uint32_t lo = t->seg ? t->sa[seg] : t->start, hi = t->seg ? t->sa[seg] + t->sl[seg] : t->end;
            if (to < lo || to >= hi) bad_ref(to);
            put(a, 2, 0x6000); put(a + 2, 2, arg);
            break;
        }
        case PL_B: a = at(t, off, 1, NULL); put(a, 1, arg); break;
        case PL_W: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, arg); break;
        case PL_L: a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, arg); break;
        case PL_A: {
            a = at(t, off, 4, NULL); align(a, cmd);
            uint32_t v;
            if (t->seg) {                             /* an offset in the segments */
                if (arg >= t->total) bad_ref(arg);
                v = at(t, arg, 1, NULL);
            } else {
                v = t->base + arg;
                if ((int32_t)arg < 0 ? v > t->base : v < t->base) bad_ref(v);   /* wrapped around */
                if (v < t->start || v > t->end) bad_ref(v);
            }
            put(a, 4, v);
            break;
        }
        case PL_PA: { uint32_t v = slave_ref(list, (int16_t)arg, 1); a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, v); break; }
        case PL_NOP: a = at(t, off, arg, NULL); align(a, cmd); for (uint32_t i = 0; i + 1 < arg; i += 2) put(a + i, 2, 0x4E71); break;
        case PL_C: { uint32_t n = arg ? arg : 0x10000; a = at(t, off, n, NULL); for (uint32_t i = 0; i < n; i++) put(a + i, 1, 0); break; }
        case PL_CB: a = at(t, off, 1, NULL); put(a, 1, 0); break;
        case PL_CW: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, 0); break;
        case PL_CL: a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, 0); break;
        case PL_AB: a = at(t, off, 1, NULL); put(a, 1, rd8(a) + arg); break;
        case PL_AW: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, rd16(a) + arg); break;
        case PL_AL: a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, rd32(a) + arg); break;
        case PL_ORB: a = at(t, off, 1, NULL); put(a, 1, rd8(a) | arg); break;
        case PL_ORW: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, rd16(a) | arg); break;
        case PL_ORL: a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, rd32(a) | arg); break;
        case PL_ANDB: a = at(t, off, 1, NULL); put(a, 1, rd8(a) & arg); break;
        case PL_ANDW: a = at(t, off, 2, NULL); align(a, cmd); put(a, 2, rd16(a) & arg); break;
        case PL_ANDL: a = at(t, off, 4, NULL); align(a, cmd); put(a, 4, rd32(a) & arg); break;
        case PL_DATA: a = at(t, off, arg, NULL); for (uint32_t i = 0; i < arg; i++) put(a + i, 1, rd8(arg2 + i)); break;
        case PL_GA: {
            uint32_t dst = slave_ref(list, (int16_t)arg, 4);
            uint32_t v = t->seg ? at(t, off, 1, NULL) : t->base + off;
            if (!t->seg && (v < t->start || v > t->end)) bad_ref(v);
            put(dst, 4, v);
            break;
        }
        case PL_VB: case PL_VW: case PL_VL: {
            uint32_t n = cmd == PL_VB ? 1 : cmd == PL_VW ? 2 : 4;
            uint32_t src = slave_ref(list, (int16_t)arg, n);
            a = at(t, off, n, NULL);
            if (n > 1) align(a, cmd);
            put(a, n, rdsz(src, (int)n));
            break;
        }
        case PL_BKPT:                                 /* a breakpoint for a freezer: there is none here */
        case PL_BELL:                                 /* a visual bell: no display yet (M6) */
            at(t, off, 2, NULL);
            break;
        }
    }
}

int whd_Patch(cpu_t *c)
{
    target_t t = { 0 };
    t.base = c->a[1];
    if (!whd_area(t.base, &t.start, &t.end) || (t.start == g_whd.slave))
        whd_fail(TDREASON_PATCHDEST, g_whd.it ? "destinazione $%X fuori da BaseMem ed ExpMem" : "destination $%X outside BaseMem and ExpMem", t.base);
    run_list(c->a[0], &t);
    return 0;
}

/* the segments of a list from dos.LoadSeg or resload_Relocate: BPTR to the
 * next segment, length of the memory block (header included) before it */
static void segments(uint32_t bptr, target_t *t)
{
    static uint32_t sa[MAXSEG], sl[MAXSEG];
    t->seg = 1;
    t->sa = sa;
    t->sl = sl;
    while (bptr) {
        uint32_t s = bptr * 4, st, en;
        if (t->nseg >= MAXSEG || bptr >= 0x40000000u || !whd_area(s - 4, &st, &en) || s + 4 > en)
            whd_fail(TDREASON_PATCHBADSEG, g_whd.it ? "segmento %d a $%X non valido" : "segment %d at $%X not valid", t->nseg, s);
        uint32_t len = rd32(s - 4);
        if (len < 8 || (uint64_t)s - 4 + len > en)
            whd_fail(TDREASON_PATCHBADSEG, g_whd.it ? "segmento %d a $%X: lunghezza $%X non valida" : "segment %d at $%X: length $%X not valid",
                     t->nseg, s, len);
        sa[t->nseg] = s + 4;
        sl[t->nseg] = len - 8;
        t->total += len - 8;
        t->nseg++;
        bptr = rd32(s);
    }
    if (!t->nseg) whd_fail(TDREASON_PATCHBADSEG, g_whd.it ? "lista di segmenti vuota" : "empty segment list");
}

int whd_PatchSeg(cpu_t *c)
{
    target_t t = { 0 };
    segments(c->a[1], &t);
    run_list(c->a[0], &t);
    return 0;
}

/* ---- resload_Relocate: an AmigaDOS executable relocated over itself ---- */

#define WHDLTAG_CHIPPTR 0x88100000u
#define WHDLTAG_FASTPTR 0x88100001u
#define WHDLTAG_ALIGN   0x88100002u
#define WHDLTAG_LOADSEG 0x88100003u
#define MAXHUNK 512

static __attribute__((noreturn)) void bad_exe(const char *why, uint32_t at_)
{
    whd_fail(TDREASON_BADEXE, g_whd.it ? "eseguibile non valido: %s (a $%X)" : "bad executable: %s (at $%X)", why, at_);
}

int whd_Relocate(cpu_t *c)
{
    uint32_t exe = c->a[0], tags = c->a[1];
    uint32_t chipptr = 0, fastptr = 0, al = 1, chiptag = 0, fasttag = 0;
    int loadseg = 0, haschip = 0, hasfast = 0;
    for (uint32_t p = tags, k = 0; p && k < 100; k++) {
        uint32_t as, ae;
        if (!whd_area(p, &as, &ae) || p + 4 > ae) whd_fail(TDREASON_ILLEGALARGS, "A1 = $%X", tags);
        uint32_t tag = rd32(p);
        if (!tag) break;                                /* TAG_DONE: no ti_Data read */
        if (p + 8 > ae) whd_fail(TDREASON_ILLEGALARGS, "A1 = $%X", tags);
        uint32_t d = rd32(p + 4);
        if (tag == 1) { p += 8; continue; }
        if (tag == 2) { p = d; continue; }
        if (tag == WHDLTAG_CHIPPTR) { chipptr = d; haschip = 1; chiptag = p + 4; }
        else if (tag == WHDLTAG_FASTPTR) { fastptr = d; hasfast = 1; fasttag = p + 4; }
        else if (tag == WHDLTAG_ALIGN) {
            if (!d || (d & (d - 1))) whd_fail(TDREASON_ILLEGALARGS, "WHDLTAG_ALIGN = $%X", d);
            al = d;
        } else if (tag == WHDLTAG_LOADSEG) loadseg = d != 0;
        p += 8;
    }

    /* the header */
    uint32_t p = exe, st, en;
    if (!whd_area(exe, &st, &en)) whd_fail(TDREASON_ILLEGALARGS, "A0 = $%X", exe);
#define RD(v) do { if (p + 4 > en) bad_exe("end of memory", p); (v) = rd32(p); p += 4; } while (0)
    uint32_t v, nh, first, last;
    RD(v);
    if (v != 0x3F3) bad_exe("no HUNK_HEADER", exe);
    for (;;) { RD(v); if (!v) break; p += v * 4; }    /* resident library names */
    RD(nh); RD(first); RD(last);
    if (first > last || last - first + 1 > MAXHUNK || last >= nh) bad_exe("hunk table", p);
    uint32_t n = last - first + 1;
    uint32_t size[MAXHUNK], kind[MAXHUNK], dest[MAXHUNK];
    for (uint32_t i = 0; i < n; i++) {
        RD(v);
        size[i] = (v & 0x3FFFFFFF) * 4;
        kind[i] = v >> 30;                              /* 1 chip, 2 fast, 3 attributes follow */
        if (kind[i] == 3) { uint32_t attr; RD(attr); kind[i] = attr & 2 ? 1 : attr & 4 ? 2 : 0; }
    }
    uint8_t *data[MAXHUNK];
    for (uint32_t i = 0; i < n; i++) {
        uint64_t sz = ((uint64_t)size[i] + al - 1) & ~(uint64_t)(al - 1);
        size[i] = (uint32_t)sz;
        data[i] = calloc(1, size[i] + 8);
        if (!data[i]) fatal("out of memory");
    }
    /* the hunks into host buffers first: the executable is overwritten */
    typedef struct { uint32_t hunk, to, off; } rel_t;
    rel_t *rels = NULL;
    size_t nrel = 0, caprel = 0;
    /* the hunk number moves on at each CODE/DATA/BSS block, not at HUNK_END,
     * as in AmigaOS's LoadSeg: some executables have no HUNK_END between them */
    uint32_t h = 0, done = 0;
    int started = 0;
    while (!done) {
        uint32_t type;
        if (p + 4 > en) break;
        RD(type);
        type &= 0x3FFFFFFF;
        if (type == 0x3E9 || type == 0x3EA || type == 0x3EB) {
            if (started) h++;
            started = 1;
            if (h >= n) { h = n; break; }               /* more blocks than hunks: the rest is not loaded */
        }
        switch (type) {
        case 0x3E9: case 0x3EA: {                       /* HUNK_CODE, HUNK_DATA */
            uint32_t l;
            RD(l);
            l = (l & 0x3FFFFFFF) * 4;
            if (l > size[h] || p + l > en) bad_exe("hunk longer than its table entry", p);
            memcpy(data[h], H(p), l);
            p += l;
            break;
        }
        case 0x3EB: RD(v); break;                       /* HUNK_BSS: zeroes */
        case 0x3EC: case 0x3F7: case 0x3FC: {           /* HUNK_RELOC32, DREL32/RELOC32SHORT */
            int shrt = type != 0x3EC;
            for (;;) {
                uint32_t cnt, to;
                if (shrt) { if (p + 2 > en) bad_exe("end of memory", p); cnt = rd16(p); p += 2; } else RD(cnt);
                if (!cnt) break;
                if (shrt) { to = rd16(p); p += 2; } else RD(to);
                if (to < first || to > last) bad_exe("relocation to a hunk not there", p);
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t off;
                    if (shrt) { off = rd16(p); p += 2; } else RD(off);
                    if (off + 4 > size[h]) bad_exe("relocation outside its hunk", p);
                    if (nrel == caprel) { caprel = caprel ? caprel * 2 : 256; rels = realloc(rels, caprel * sizeof *rels); }
                    rels[nrel++] = (rel_t){ h, to - first, off };
                }
            }
            if (shrt && (p & 2)) p += 2;
            break;
        }
        case 0x3E8: case 0x3F1: RD(v); p += v * 4; break;   /* HUNK_NAME, HUNK_DEBUG */
        case 0x3F0:                                     /* HUNK_SYMBOL */
            for (;;) { RD(v); if (!v) break; p += (v & 0xFFFFFF) * 4 + 4; }
            break;
        case 0x3F2: if (started && h + 1 == n) done = 1; break;   /* HUNK_END: after the last hunk, the end */
        default: bad_exe("hunk type not supported", p - 4);
        }
    }
#undef RD
    if (started && h < n) h++;
    if (h < n) bad_exe("fewer hunks than the header says", p);

    /* where each hunk goes */
    uint32_t hdr = loadseg ? 8 : 0, main_len = 0, chip_len = 0, fast_len = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *len = haschip && kind[i] == 1 ? &chip_len : hasfast && kind[i] == 2 ? &fast_len : &main_len;
        uint32_t base = len == &chip_len ? chipptr : len == &fast_len ? fastptr : exe;
        dest[i] = base + *len + hdr;
        *len += hdr + size[i];
    }
    whd_chk(c, exe, main_len, "A0", g_whd.it ? "lunghezza" : "length", 1);
    if (haschip) whd_chk(c, chipptr, chip_len, "WHDLTAG_CHIPPTR", g_whd.it ? "lunghezza" : "length", 1);
    if (hasfast) whd_chk(c, fastptr, fast_len, "WHDLTAG_FASTPTR", g_whd.it ? "lunghezza" : "length", 1);
    struct { uint32_t a, l; } ar[3] = { { exe, main_len }, { chipptr, haschip ? chip_len : 0 }, { fastptr, hasfast ? fast_len : 0 } };
    for (int i = 0; i < 3; i++)
        for (int j = i + 1; j < 3; j++)
            if (ar[i].l && ar[j].l && ar[i].a < ar[j].a + ar[j].l && ar[j].a < ar[i].a + ar[i].l)
                whd_fail(TDREASON_RELOCATEOVERLAP, g_whd.it ? "le aree $%X-$%X e $%X-$%X si sovrappongono" : "the areas $%X-$%X and $%X-$%X overlap",
                         ar[i].a, ar[i].a + ar[i].l - 1, ar[j].a, ar[j].a + ar[j].l - 1);

    for (size_t k = 0; k < nrel; k++) {
        uint8_t *q = data[rels[k].hunk] + rels[k].off;
        uint32_t x = (uint32_t)q[0] << 24 | (uint32_t)q[1] << 16 | (uint32_t)q[2] << 8 | q[3];
        x += dest[rels[k].to];
        q[0] = (uint8_t)(x >> 24); q[1] = (uint8_t)(x >> 16); q[2] = (uint8_t)(x >> 8); q[3] = (uint8_t)x;
    }
    for (uint32_t i = 0; i < n; i++) {
        memcpy(H(dest[i]), data[i], size[i]);
        whd_wrote(dest[i], size[i]);
        if (loadseg) {                                 /* as dos.LoadSeg: length, BPTR to the next */
            wr32(dest[i] - 8, size[i] + 8);
            wr32(dest[i] - 4, i + 1 < n ? (dest[i + 1] - 4) >> 2 : 0);
            whd_wrote(dest[i] - 8, 8);
        }
        free(data[i]);
    }
    free(rels);
    if (haschip) { wr32(chiptag, chip_len); whd_wrote(chiptag, 4); }
    if (hasfast) { wr32(fasttag, fast_len); whd_wrote(fasttag, 4); }
    c->d[0] = main_len;
    return 0;
}
