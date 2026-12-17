/* WHDLoad mode, M4: the CPU as WHDLoad leaves it to the Slave (WHDLOAD.md).
 *
 * - Exceptions. WHDLoad moves the vector table with the VBR (unless
 *   NoVBRMove/S): the Slave sees VBR = 0, its table at $0 of BaseMem, but
 *   an exception reaches the Slave's handler only when WHDLoad lets it
 *   through: the autovector interrupts and trace always, TRAP #n with WHDLF_EmulTrap,
 *   and the others with their WHDLF_Emul* flag (Illegal, DivZero, Chk,
 *   TrapV, Priv, LineA, LineF). A division by zero with WHDLF_NoDivZero is
 *   ignored. Any other exception ends the program with TDREASON_EXCEPTION,
 *   naming it. With NoVBRMove every exception but the bus and address
 *   errors goes to the table. The frames are a 68020's (format 0, format 2
 *   for CHK, TRAPV/TRAPcc, division by zero and trace).
 * - Interrupts: before each block the level that INTENA/INTREQ ask for is
 *   compared with SR's mask; above it (or 7), the autovector is taken.
 *   STOP waits for one.
 * - Access faults: outside BaseMem, ExpMem, the Slave, the resload tower,
 *   the custom chips and the CIAs nothing is mapped, as under WHDLoad with
 *   an MMU; a read or write there ends the program with
 *   TDREASON_ACCESSFAULT, "Word Read from $FFFFFFFF". Code may only run in
 *   BaseMem, ExpMem, the Slave and the tower.
 * - FullChip/S: the chip memory past BaseMem is filled with a pattern and
 *   checked at the end, as WHDLoad does; a change there (the blitter
 *   writing past BaseMem, say) gives TDREASON_FULLCHIP. */
#include "whd.h"
#include "cpu.h"
#include "chip.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

extern void (*g_fault_hook)(uint32_t ga, int write, int width);

#define FULLCHIP_FILL 0xF1u

static const char *exc_name(uint32_t vec, char *buf, size_t n)
{
    static const char *const names[] = {
        [2] = "Access Fault", "Address Error", "Illegal Instruction", "Division by Zero", "CHK, CHK2 Instruction",
        "TRAPV, TRAPcc Instruction", "Privilege Violation", "Trace", "Line-A Emulator", "Line-F Emulator",
        [13] = "Coprocessor Protocol Violation", "Format Error", "Uninitialized Interrupt",
        [24] = "Spurious Interrupt",
    };
    if (vec < sizeof names / sizeof *names && names[vec]) return names[vec];
    if (vec >= 25 && vec <= 31) snprintf(buf, n, "Level %u Interrupt", vec - 24);
    else if (vec >= 32 && vec <= 47) snprintf(buf, n, "TRAP #%u", vec - 32);
    else snprintf(buf, n, "vector %u", vec);
    return buf;
}

int whd_code_ok(uint32_t pc)
{
    uint32_t s, e;
    return whd_area(pc, &s, &e) || (pc >= g_whd.tower && pc < g_whd.tower + 0x100);
}

static __attribute__((noreturn)) void exc_abort(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia, const char *why)
{
    char b[32];
    fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_EXCEPTION: eccezione \"%s\" (vettore %u) a PC=$%08X, istruzione a $%08X%s%s\n"
                             : "WHDLoad: TDREASON_EXCEPTION: exception \"%s\" (vector %u) at PC=$%08X, instruction at $%08X%s%s\n",
            exc_name(vec, b, sizeof b), vec, pc, ia, why ? ": " : "", why ? why : "");
    cpu_dump(c);
    whd_finish(100 + 3);
}

/* which exceptions the Slave's handlers get (WHDLoad with its VBR moved) */
static int forwarded(uint32_t vec)
{
    uint16_t f = g_whd.s.flags;
    if (vec >= 25 && vec <= 31) return 1;           /* autovectors: always */
    if (vec == 9) return 1;                          /* trace: the program set T itself (Copylock and the like) */
    if (vec == 2 || vec == 3) return 0;              /* bus and address errors: WHDLoad's */
    if (g_whd.novbrmove) return 1;
    switch (vec) {
    case 4:  return f & WHDLF_EmulIllegal;
    case 5:  return f & WHDLF_EmulDivZero;
    case 6:  return f & WHDLF_EmulChk;
    case 7:  return f & WHDLF_EmulTrapV;
    case 8:  return f & WHDLF_EmulPriv;
    case 10: return f & WHDLF_EmulLineA;
    case 11: return f & WHDLF_EmulLineF;
    }
    return vec >= 32 && vec <= 47 && (f & WHDLF_EmulTrap);
}

static int take(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia, int ipl)
{
    if (!forwarded(vec)) {
        if (vec == 5 && (g_whd.s.flags & WHDLF_NoDivZero)) return 1;      /* ignored: on with the next instruction */
        exc_abort(c, vec, pc, ia, NULL);
    }
    uint32_t va = c->vbr + vec * 4, s, e;
    if (!whd_area(va, &s, &e) || va + 4 > e) {
        char why[96];
        snprintf(why, sizeof why, g_whd.it ? "la tabella dei vettori (VBR $%08X) non è in memoria" : "the vector table (VBR $%08X) is not in memory", c->vbr);
        exc_abort(c, vec, pc, ia, why);
    }
    uint32_t h = rd32(va);
    if ((h & 1) || !whd_code_ok(h)) {
        char why[96];
        snprintf(why, sizeof why, g_whd.it ? "il vettore a $%X vale $%08X, che non è codice" : "the vector at $%X holds $%08X, which is not code", va, h);
        exc_abort(c, vec, pc, ia, why);
    }
    if (g_whd.trace) fprintf(stderr, "[whd] exception %u at $%08X -> $%08X\n", vec, pc, h);
    cpu_frame(c, vec, pc, ia, h, ipl);
    return 1;
}

static int on_exception(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia)
{
    return take(c, vec, pc, ia, -1);
}

/* before each block: interrupts, STOP, the PC */
static void on_block(cpu_t *c)
{
    for (;;) {
        int lvl = chip_irq_level();
        int mask = (c->sr_hi >> 8) & 7;
        if (lvl && (lvl > mask || lvl == 7)) {
            take(c, 24 + (uint32_t)lvl, c->pc, c->pc, lvl);
            break;
        }
        if (!c->stopped) break;
        if (!whd_wait_irq(c)) {
            fprintf(stderr, g_whd.it ? "ami68x: WHDLoad: STOP a $%08X (SR $%04X) e nessun interrupt può arrivare: il programma si ferma qui\n"
                                     : "ami68x: WHDLoad: STOP at $%08X (SR $%04X) and no interrupt can come: the program stops here\n",
                    c->pc - 4, get_sr(c));
            cpu_dump(c);
            whd_finish(20);
        }
    }
    if (c->pc & 1) take(c, 3, c->pc, c->cur ? c->cur->pc : 0, -1);
    if (!whd_code_ok(c->pc)) {
        fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_ACCESSFAULT: Instruction stream da $%08X (salto dall'istruzione a $%08X)\n"
                                 : "WHDLoad: TDREASON_ACCESSFAULT: Instruction stream from $%08X (jump from the instruction at $%08X)\n",
                c->pc, c->cur ? c->cur->pc : 0);
        cpu_dump(c);
        whd_finish(100 + 24);
    }
}

/* M5 gives the chips a clock; until then nothing raises an interrupt while
 * the CPU waits */
__attribute__((weak)) int whd_wait_irq(cpu_t *c) { (void)c; return 0; }

static void on_fault(uint32_t ga, int write, int width)
{
    cpu_t *c = &g_cpu;
    const char *what = width == 1 ? "Byte" : width == 2 ? "Word" : width == 4 ? "Long" : NULL;
    if (!what && c->cur) what = c->cur->sz == 1 ? "Byte" : c->cur->sz == 2 ? "Word" : "Long";
    if (!what) what = "Long";
    if (g_chip_in_blit)
        fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_ACCESSFAULT: il blitter %s $%08X, fuori dalla memoria del programma (blit avviato a $%08X)\n"
                                 : "WHDLoad: TDREASON_ACCESSFAULT: the blitter %s $%08X, outside the program's memory (blit started at $%08X)\n",
                write == 1 ? (g_whd.it ? "scrive a" : "writes to") : (g_whd.it ? "legge da" : "reads from"), ga, c->cur ? c->cur->pc : 0);
    else
        fprintf(stderr, "WHDLoad: TDREASON_ACCESSFAULT: %s %s %s $%08X %s $%08X\n", what,
                write == 1 ? "Write" : "Read", write == 1 ? "to" : "from", ga, g_whd.it ? "dall'istruzione a" : "by the instruction at",
                c->cur ? c->cur->pc : 0);
    cpu_dump(c);
    whd_finish(100 + 24);
}

static void protect(uint32_t a, uint32_t end)
{
    a = (a + 0xFFF) & ~0xFFFu;
    end &= ~0xFFFu;
    if (end > a && mprotect(g_mem + a, end - a, PROT_NONE) != 0)
        fatal("mprotect failed for $%08x-$%08x", a, end);
}

void whd_cpu_setup(void)
{
    whd_t *w = &g_whd;
    /* chip RAM past BaseMem: off, or under FullChip/S a pattern checked at the end */
    if (w->fullchip) memset(H(w->basemem), FULLCHIP_FILL, CHIP_SIZE - w->basemem);
    else protect(w->basemem, CHIP_SIZE);
    protect(CHIP_SIZE, 0x00A00000u);                  /* the Zorro II space reads zeroes under AmigaOS */
    /* fast RAM: only the tower and private data, the Slave and ExpMem */
    protect(w->priv + 0x1000, w->slave);
    uint32_t top = FAST_BASE + g_fast_size;
    if (w->expsize) { protect(w->slave_end, w->exp); protect(w->exp + w->expsize, top); }
    else protect(w->slave_end, top);
    g_exc_hook = on_exception;
    g_run_hook = on_block;
    g_fault_hook = on_fault;
}

/* at the end, whatever the reason: FullChip/S finds what changed past BaseMem */
int whd_fullchip_check(void)
{
    whd_t *w = &g_whd;
    if (!w->fullchip) return 0;
    uint32_t first = 0, last = 0;
    int any = 0;
    for (uint32_t a = w->basemem; a < CHIP_SIZE; a++)
        if (g_mem[a] != FULLCHIP_FILL) { if (!any) first = a; last = a; any = 1; }
    if (!any) return 0;
    fprintf(stderr, w->it ? "WHDLoad: TDREASON_FULLCHIP: la memoria chip oltre la BaseMem ($%X) è cambiata, fra $%X e $%X\n"
                          : "WHDLoad: TDREASON_FULLCHIP: the chip memory past BaseMem ($%X) has changed, between $%X and $%X\n",
            w->basemem, first, last);
    return 1;
}
