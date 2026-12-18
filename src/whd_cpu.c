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
#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <string.h>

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

/* after the registers, for the log only (lines "  # ", which the window
 * of the error leaves out, launcher.c): what is needed to see where the
 * program went wrong, from a user's log */
extern uint32_t g_pc_ring[64];
extern unsigned g_pc_ring_pos;
static void prot_pause(void);
static void diag(cpu_t *c)
{
    const whd_t *w = &g_whd;
    g_in_insn = 0;                                  /* the protected areas can be read here */
    prot_pause();
    fprintf(stderr, "  # Slave %s/%s $%08X-$%08X, BaseMem $%X, ExpMem $%08X+$%X, Turbo %d\n", w->slavedir, w->slavefile,
            w->slave, w->slave_end, w->basemem, w->exp, w->expsize, w->turbo);
    if (*w->kickpath) fprintf(stderr, "  # Kickstart %s\n", w->kickpath);
    fprintf(stderr, "  # last blocks:");
    for (unsigned i = 0, n = 0; i < 64; i++) {
        uint32_t pc = g_pc_ring[(g_pc_ring_pos + i) & 63];
        if (pc) fprintf(stderr, "%s$%08X", n++ % 8 ? " " : "\n  #   ", pc);
    }
    fprintf(stderr, "\n");
    uint32_t at = (c->cur ? c->cur->pc : c->pc) & ~1u, s0, e0;
    if (whd_area(at - 32, &s0, &e0) && at + 32 <= e0) {     /* the program's memory only: the rest faults */
        fprintf(stderr, "  # code at $%08X:", at - 32);
        for (uint32_t i = 0; i < 64; i += 2) fprintf(stderr, "%s%04X", i % 32 ? " " : "\n  #   ", rd16(at - 32 + i));
        fprintf(stderr, "\n");
    }
    uint32_t sp = c->a[7] & ~1u;
    if (whd_area(sp, &s0, &e0) && sp + 64 <= e0) {
        fprintf(stderr, "  # stack at $%08X:", sp);
        for (uint32_t i = 0; i < 64; i += 4) fprintf(stderr, "%s%08X", i % 32 ? " " : "\n  #   ", rd32(sp + i));
        fprintf(stderr, "\n");
    }
}

static __attribute__((noreturn)) void exc_abort(cpu_t *c, uint32_t vec, uint32_t pc, uint32_t ia, const char *why)
{
    char b[32];
    fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_EXCEPTION: eccezione \"%s\" (vettore %u) a PC=$%08X, istruzione a $%08X%s%s\n"
                             : "WHDLoad: TDREASON_EXCEPTION: exception \"%s\" (vector %u) at PC=$%08X, instruction at $%08X%s%s\n",
            exc_name(vec, b, sizeof b), vec, pc, ia, why ? ": " : "", why ? why : "");
    cpu_dump(c);
    diag(c);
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
    whd_state_run(c);
    whd_tick(c);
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
            diag(c);
            whd_finish(20);
        }
    }
    if (c->pc & 1) take(c, 3, c->pc, c->cur ? c->cur->pc : 0, -1);
    if (!whd_code_ok(c->pc)) {
        fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_ACCESSFAULT: Instruction stream da $%08X (salto dall'istruzione a $%08X)\n"
                                 : "WHDLoad: TDREASON_ACCESSFAULT: Instruction stream from $%08X (jump from the instruction at $%08X)\n",
                c->pc, c->cur ? c->cur->pc : 0);
        cpu_dump(c);
        diag(c);
        whd_finish(100 + 24);
    }
}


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
    diag(c);
    whd_finish(100 + 24);
}

/* ---- resload_Protect*: WHDLoad's MMU, with the host's pages ----
 *
 * The pages an area touches lose their access on the host (none for a read
 * protection, read only for a write protection). A fault there comes to
 * on_page(): the x86 load or store is decoded (x86_emul_access); if the
 * 68000 runs an instruction (g_in_insn) and its bytes meet an area that
 * forbids it, that is WHDLoad's "Access Fault"; otherwise the access is
 * done on the page, unprotected for that moment. An access that is not
 * the 68000's (the blitter, the display, resload) turns the protection off
 * until the next block (g_prot_paused). ProtectSMC is a write protection
 * that notes who changed each byte; an instruction translated from changed
 * bytes is "SMC detected". */
#define NPROT 16
enum { P_READ = 1, P_WRITE = 2, P_SMC = 4 };
static struct { uint32_t a, n; int m; } prot[NPROT];
static int nprot;
static uint32_t *smc_pc;            /* ProtectSMC: by byte, the instruction that changed it (+1), 0 = not changed */
static uint32_t smc_a, smc_n;
extern int (*g_page_hook)(uint32_t ga, uint64_t *rip, uint64_t *const regs[16]);

static int page_mode(uint32_t pg)
{
    int m = 0;
    for (int i = 0; i < nprot; i++)
        if ((uint64_t)prot[i].a < (uint64_t)pg + 0x1000 && (uint64_t)prot[i].a + prot[i].n > pg) m |= prot[i].m;
    return m;
}

static void page_apply(uint32_t pg)
{
    int m = g_prot_paused ? 0 : page_mode(pg);
    if (host_mem_protect(g_mem + pg, 0x1000, (m & P_READ) ? 0 : m ? 1 : 2) != 0)
        fatal("mprotect failed for $%08x", pg);
}

static void area_apply(uint32_t a, uint32_t n)
{
    for (uint64_t pg = a & ~0xFFFu; pg < (uint64_t)a + n; pg += 0x1000) page_apply((uint32_t)pg);
}

static void prot_all(void) { for (int i = 0; i < nprot; i++) area_apply(prot[i].a, prot[i].n); }
static void prot_resume(void) { g_prot_paused = 0; prot_all(); }
static void prot_pause(void) { if (!g_prot_paused && nprot) { g_prot_paused = 1; prot_all(); } }

/* resload: what it does to memory is WHDLoad's, never a fault */
void whd_prot_hold(int on)
{
    if (!nprot) return;
    if (on) prot_pause();
    else prot_resume();
}

static const char *const pname[] = { "", "Read", "Write", "ReadWrite", "", "", "SMC", "SMC" };

static __attribute__((noreturn)) void prot_fault(int i, uint32_t ga, int w, int write)
{
    cpu_t *c = &g_cpu;
    char why[160];
    snprintf(why, sizeof why, g_whd.it ? "%s %s $%08X, nell'area di resload_Protect%s $%X (+$%X)" : "%s %s $%08X, in the resload_Protect%s area $%X (+$%X)",
             w == 1 ? "Byte" : w == 2 ? "Word" : "Long", write ? "Write to" : "Read from", ga, pname[prot[i].m & 7], prot[i].a, prot[i].n);
    exc_abort(c, 2, c->pc, c->cur ? c->cur->pc : 0, why);
}

static int acc_out;                 /* the access goes on outside BaseMem and ExpMem */

static int in_mem(uint32_t pg)
{
    uint32_t s, e;
    int k = whd_area(pg, &s, &e);
    return k == 1 || k == 2;
}

static int prot_acc(uint32_t ga, uint8_t *b, int w, int write)
{
    uint32_t p0 = ga & ~0xFFFu, p1 = (ga + (uint32_t)w - 1) & ~0xFFFu;
    if (!in_mem(p0) || !in_mem(p1)) { acc_out = 1; return 0; }
    if (g_in_insn) {
        int need = write ? (P_WRITE | P_SMC) : P_READ;
        for (int i = 0; i < nprot; i++)
            if ((prot[i].m & need) && (uint64_t)ga < (uint64_t)prot[i].a + prot[i].n && (uint64_t)ga + (uint32_t)w > prot[i].a) {
                if (prot[i].m != P_SMC) prot_fault(i, ga, w, write);
                for (int k = 0; k < w; k++)             /* SMC: the write is allowed, and noted */
                    if (ga + (uint32_t)k - smc_a < smc_n) smc_pc[ga + (uint32_t)k - smc_a] = (g_cpu.cur ? g_cpu.cur->pc : 0) + 1;
            }
    }
    host_mem_protect(g_mem + p0, p1 - p0 + 0x1000, 2);
    if (write) memcpy(g_mem + ga, b, (size_t)w);
    else memcpy(b, g_mem + ga, (size_t)w);
    page_apply(p0);
    if (p1 != p0) page_apply(p1);
    return 1;
}

static int on_page(uint32_t ga, uint64_t *rip, uint64_t *const regs[16])
{
    if (!nprot || g_prot_paused || !in_mem(ga & ~0xFFFu) || !page_mode(ga & ~0xFFFu)) return 0;
    if (g_in_insn) {
        acc_out = 0;
        if (x86_emul_access(rip, regs, ga, prot_acc)) return 1;
        if (acc_out) return 0;                          /* past BaseMem: the usual fault */
    }
    prot_pause();                                        /* not the 68000's, or not a plain load or store: retried */
    return 1;
}

static void smc_check(const insn_t *in, uint32_t n)
{
    if (!smc_pc) return;
    for (uint32_t i = 0; i < n; i++)
        for (uint32_t a = in[i].pc; a < in[i].next; a++)
            if (a - smc_a < smc_n && smc_pc[a - smc_a]) {
                fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_SMC: codice automodificante: l'istruzione a $%08X è stata cambiata dall'istruzione a $%08X\n"
                                         : "WHDLoad: TDREASON_SMC: self-modifying code: the instruction at $%08X was changed by the instruction at $%08X\n",
                        in[i].pc, smc_pc[a - smc_a] - 1);
                cpu_dump(&g_cpu);
                whd_finish(100 + 29);
            }
}

static __attribute__((noreturn)) void bad_args(const char *fn, const char *what)
{
    fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_ILLEGALARGS: argomenti inaccettabili per resload_%s: %s\n"
                             : "WHDLoad: TDREASON_ILLEGALARGS: unacceptable arguments for resload_%s: %s\n", fn, what);
    whd_finish(100 + 21);
}

/* resload_ProtectRead (mode 1), ProtectWrite (2), ProtectReadWrite (3), ProtectSMC (4): D0 length, A0 address */
int whd_Protect(cpu_t *c, int mode)
{
    uint32_t n = c->d[0], a = c->a[0], s, e;
    const char *fn = g_whd.fn, *it = NULL, *en = NULL;
    uint32_t ssp = (c->sr_hi & 0x2000) ? c->a[7] : c->other_sp;
    int k = whd_area(a, &s, &e);
    if (!n) { it = "la lunghezza è 0"; en = "the length is 0"; }
    else if ((k != 1 && k != 2) || (uint64_t)a + n > e) { it = "l'area non è tutta nella BaseMem o nella ExpMem"; en = "the area is not all inside BaseMem or ExpMem"; }
    else if (nprot >= NPROT) { it = "ci sono già 16 aree protette"; en = "16 areas are protected already"; }
    else if ((mode == P_SMC && nprot) || smc_pc) { it = "ProtectSMC non va con altre protezioni"; en = "ProtectSMC does not go with other protections"; }
    else if ((uint64_t)(ssp & ~0xFFFu) < (uint64_t)a + n && (uint64_t)(ssp & ~0xFFFu) + 0x1000 > a) {
        it = "l'area tocca la pagina dove punta l'SSP"; en = "the area meets the page the SSP points to";
    }
    if (it) bad_args(fn, g_whd.it ? it : en);
    prot[nprot].a = a; prot[nprot].n = n; prot[nprot].m = mode;
    nprot++;
    if (mode == P_SMC) {
        smc_pc = calloc(n, sizeof *smc_pc);
        if (!smc_pc) fatal("out of memory");
        smc_a = a; smc_n = n;
        g_xlate_hook = smc_check;
    }
    g_page_hook = on_page;
    g_prot_resume = prot_resume;
    area_apply(a, n);
    return 1;
}

int whd_ProtectRemove(cpu_t *c)
{
    uint32_t n = c->d[0], a = c->a[0];
    int i = 0;
    while (i < nprot && !(prot[i].a == a && prot[i].n == n)) i++;
    if (i == nprot) bad_args(g_whd.fn, g_whd.it ? "nessuna area protetta è proprio questa" : "no protected area is exactly this one");
    if (prot[i].m == P_SMC) { free(smc_pc); smc_pc = NULL; smc_n = 0; g_xlate_hook = NULL; }
    prot[i] = prot[--nprot];
    area_apply(a, n);                                    /* what the other areas still want */
    return 1;
}

static void protect(uint32_t a, uint32_t end)
{
    a = (a + 0xFFF) & ~0xFFFu;
    end &= ~0xFFFu;
    if (end > a && mprotect(g_mem + a, end - a, PROT_NONE) != 0)
        fatal("mprotect failed for $%08x-$%08x", a, end);
}

void whd_mem_off(uint32_t a, uint32_t end) { protect(a, end); }

int whd_prot_active(void) { return nprot > 0; }

void whd_cpu_setup(void)
{
    whd_t *w = &g_whd;
    /* chip RAM past BaseMem: off, or under FullChip/S a pattern checked at the end */
    if (w->fullchip) memset(H(w->basemem), FULLCHIP_FILL, CHIP_SIZE - w->basemem);
    else protect(w->basemem, CHIP_SIZE);
    if (w->expsize && w->exp >= CHIP_SIZE && w->exp < 0x00A00000u) {   /* ExpMem of kickemu (whd_kick.c) */
        protect(CHIP_SIZE, w->exp);
        protect(w->exp + w->expsize, 0x00A00000u);
    } else protect(CHIP_SIZE, 0x00A00000u);           /* the Zorro II space reads zeroes under AmigaOS */
    /* fast RAM: only the tower and private data, the Slave and ExpMem */
    protect(w->priv + 0x1000, w->slave);
    uint32_t top = FAST_BASE + g_fast_size;
    if (w->expsize && w->exp >= FAST_BASE) { protect(w->slave_end, w->exp); protect(w->exp + w->expsize, top); }
    else protect(w->slave_end, top);                  /* ExpMem of kickemu, below 16 MB (whd_kick.c) */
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
