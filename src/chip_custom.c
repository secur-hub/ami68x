/* Custom chip registers and the blitter (see chip.h).
 *
 * What a well-behaved program can see: DMACON/DMACONR (with the blitter's
 * BZERO flag, BBUSY never set: a blit is over as soon as it starts; in the
 * WHDLoad mode a blit takes its time, see whd_chips.c), INTENA,
 * INTREQ, ADKCON, the beam position (VPOSR/VHPOSR follow the host clock: a
 * PAL frame of 313 lines every 20 ms), the chip IDs, idle mouse buttons and
 * serial port. Every other register keeps what was written. The blitter
 * follows the Hardware Reference Manual, area mode (four channels, shifts,
 * masks, descending mode, inclusive and exclusive fill) and line mode, as
 * the ECS registers allow (BLTSIZV/BLTSIZH). It reads and writes any guest
 * RAM: in ami68x bitmaps may sit in fast RAM, where a real blitter cannot
 * reach, and the program still expects them blitted. */
#include "chip.h"
#include "mem.h"
#include "util.h"
#include "gfx.h"
#include "cpu.h"
#include "whd.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

int g_chip_log;

static uint16_t latch[0x100];       /* last value written, by register */
static uint16_t dmacon = 0x03F0;    /* as AmigaOS leaves it: DMAEN BPLEN COPEN BLTEN SPREN DSKEN */
static uint16_t intena = 0x602C, intreq, adkcon;
static int ecs;                     /* WHDLoad mode: an ECS machine (OCS/ECS display, M6) */
static int ntsc;                    /* WHDLoad mode: an NTSC machine */
void (*g_chip_wr_hook)(uint32_t reg, uint16_t v);
int g_beam_lof;                     /* VPOSR's LOF: a long frame (interlace) */
uint16_t *chip_latch(void) { return latch; }
uint16_t chip_dmacon(void) { return dmacon; }
uint16_t chip_adkcon(void) { return adkcon; }
static int bzero_flag = 1;

/* ---- the beam ---- */

uint32_t (*g_beam_hook)(void);

static uint32_t beam(void)         /* line << 16 | horizontal position (colour clocks) */
{
    if (g_beam_hook) return g_beam_hook();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ns = (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
    uint64_t in_frame = ns % 20000000u;                 /* PAL: 50 frames a second */
    uint32_t clocks = (uint32_t)(in_frame * (313u * 227u) / 20000000u);
    return (clocks / 227u) << 16 | (clocks % 227u);
}

/* ---- the blitter ---- */

static uint32_t ptr(int hi) { return (uint32_t)latch[hi / 2] << 16 | (latch[hi / 2 + 1] & 0xFFFE); }
static void set_ptr(int hi, uint32_t v) { latch[hi / 2] = (uint16_t)(v >> 16); latch[hi / 2 + 1] = (uint16_t)v; }

static int on_screen;               /* the blit meets a screen's planes: gfx_chip_* */

static uint16_t bget(uint32_t a)
{
    uint16_t v;
    a &= ~1u;
    if (on_screen && gfx_chip_rd(a, &v)) return v;
    return mem_valid(a, 2) ? (uint16_t)rd16(a) : 0;
}
static void bput(uint32_t a, uint16_t v)
{
    a &= ~1u;
    if (on_screen && gfx_chip_wr(a, v)) return;
    if (mem_valid(a, 2)) wr16(a, v);
}

/* the bytes a channel goes over: from p, h rows of w words and a modulo */
static void span(uint32_t p, int w, int h, int32_t mod, int desc, uint32_t *lo, uint32_t *hi)
{
    int64_t ext = (int64_t)h * (w * 2 + mod) - mod;
    if (ext < 2) ext = 2;
    if (desc) { *lo = p + 2 - (uint32_t)ext; *hi = p + 2; }
    else { *lo = p; *hi = p + (uint32_t)ext; }
    if (*hi < *lo) { *lo = 0; *hi = 0xFFFFFFFFu; }
}

static uint16_t minterm(uint16_t a, uint16_t b, uint16_t c, uint8_t mt)
{
    uint16_t r = 0;
    if (mt & 0x80) r |= a & b & c;
    if (mt & 0x40) r |= a & b & ~c;
    if (mt & 0x20) r |= a & ~b & c;
    if (mt & 0x10) r |= a & ~b & ~c;
    if (mt & 0x08) r |= ~a & b & c;
    if (mt & 0x04) r |= ~a & b & ~c;
    if (mt & 0x02) r |= ~a & ~b & c;
    if (mt & 0x01) r |= ~a & ~b & ~c;
    return r;
}

enum { BLTCON0 = 0x40, BLTCON1 = 0x42, BLTAFWM = 0x44, BLTALWM = 0x46, BLTCPT = 0x48, BLTBPT = 0x4C,
       BLTAPT = 0x50, BLTDPT = 0x54, BLTSIZE = 0x58, BLTCON0L = 0x5A, BLTSIZV = 0x5C, BLTSIZH = 0x5E,
       BLTCMOD = 0x60, BLTBMOD = 0x62, BLTAMOD = 0x64, BLTDMOD = 0x66, BLTCDAT = 0x70, BLTBDAT = 0x72,
       BLTADAT = 0x74 };
#define R(x) latch[(x) / 2]

static void blit_area(int w, int h)
{
    uint16_t con0 = R(BLTCON0), con1 = R(BLTCON1);
    int usea = con0 & 0x800, useb = con0 & 0x400, usec = con0 & 0x200, used = con0 & 0x100;
    uint8_t mt = (uint8_t)con0;
    int ash = con0 >> 12, bsh = con1 >> 12, desc = con1 & 2;
    int fill = con1 & 0x18, ife = con1 & 0x08, fci = (con1 >> 2) & 1;
    int32_t inc = desc ? -2 : 2;
    int32_t amod = (int16_t)R(BLTAMOD), bmod = (int16_t)R(BLTBMOD), cmod = (int16_t)R(BLTCMOD), dmod = (int16_t)R(BLTDMOD);
    if (desc) { amod = -amod; bmod = -bmod; cmod = -cmod; dmod = -dmod; }
    uint32_t pa = ptr(BLTAPT), pb = ptr(BLTBPT), pc = ptr(BLTCPT), pd = ptr(BLTDPT);
    uint16_t adat = R(BLTADAT), bdat = R(BLTBDAT), cdat = R(BLTCDAT);
    uint16_t preva = 0, prevb = 0;
    uint32_t bhold = 0;
    int zero = 1;
    if (!useb)                                  /* B off: its data register, shifted once */
        bhold = desc ? (uint32_t)((bdat << 16) | 0) >> (16 - bsh) : (uint32_t)bdat >> bsh;
    for (int y = 0; y < h; y++) {
        int carry = fci;
        for (int x = 0; x < w; x++) {
            if (usea) { adat = bget(pa); pa += (uint32_t)inc; }
            uint16_t am = adat;
            if (x == 0) am &= R(BLTAFWM);
            if (x == w - 1) am &= R(BLTALWM);
            uint16_t ahold = desc ? (uint16_t)((((uint32_t)am << 16) | preva) >> (16 - ash))
                                  : (uint16_t)((((uint32_t)preva << 16) | am) >> ash);
            preva = am;
            if (useb) {
                bdat = bget(pb); pb += (uint32_t)inc;
                bhold = desc ? (uint16_t)((((uint32_t)bdat << 16) | prevb) >> (16 - bsh))
                             : (uint16_t)((((uint32_t)prevb << 16) | bdat) >> bsh);
                prevb = bdat;
            }
            if (usec) { cdat = bget(pc); pc += (uint32_t)inc; }
            uint16_t d = minterm(ahold, (uint16_t)bhold, cdat, mt);
            if (fill) {                         /* from the right edge (descending), bit by bit */
                uint16_t out = 0;
                for (int i = 0; i < 16; i++) {
                    int bit = (d >> i) & 1;
                    if (ife) { if (carry | bit) out |= (uint16_t)(1u << i); }
                    else if (carry ^ bit) out |= (uint16_t)(1u << i);
                    carry ^= bit;
                }
                d = out;
            }
            if (d) zero = 0;
            if (used) { bput(pd, d); pd += (uint32_t)inc; }
        }
        if (usea) pa += (uint32_t)amod;
        if (useb) pb += (uint32_t)bmod;
        if (usec) pc += (uint32_t)cmod;
        if (used) pd += (uint32_t)dmod;
    }
    set_ptr(BLTAPT, pa); set_ptr(BLTBPT, pb); set_ptr(BLTCPT, pc); set_ptr(BLTDPT, pd);
    R(BLTADAT) = adat; R(BLTBDAT) = bdat; R(BLTCDAT) = cdat;
    bzero_flag = zero;
}

/* line mode: h = the line's length in dots, w must be 2 */
static void blit_line(int h)
{
    uint16_t con0 = R(BLTCON0), con1 = R(BLTCON1);
    uint8_t mt = (uint8_t)con0;
    int ash = con0 >> 12, bsh = con1 >> 12;
    int sing = con1 & 2, sign = (con1 >> 6) & 1, oct_sud = con1 & 0x10, oct_sul = con1 & 0x08, oct_aul = con1 & 0x04;
    int32_t err = (int32_t)ptr(BLTAPT);         /* the error term lives in BLTAPT */
    err = (int16_t)(uint16_t)err;
    uint32_t pc = ptr(BLTCPT), pd = ptr(BLTDPT);
    int32_t cmod = (int16_t)R(BLTCMOD), amod = (int16_t)R(BLTAMOD), bmod = (int16_t)R(BLTBMOD);
    uint16_t adat = R(BLTADAT), bdat = R(BLTBDAT);
    uint16_t texture = (uint16_t)((bdat >> bsh) | (bdat << ((16 - bsh) & 15)));
    int onedot = 0, zero = 1;
    for (int i = 0; i < h; i++) {
        uint16_t cdat = bget(pc);
        uint16_t ahold = (uint16_t)((adat & R(BLTAFWM)) >> ash);
        if (sing && onedot) ahold = 0;
        onedot = 1;
        uint16_t d = minterm(ahold, (texture & 1) ? 0xFFFF : 0, cdat, mt);
        if (d) zero = 0;
        bput(pd, d);
        /* step: the error term, then the minor and major axes */
        int moved_minor = 0;
        if (con0 & 0x800) err += sign ? (int16_t)bmod : (int16_t)amod;
        if (!sign) {
            moved_minor = 1;
            if (oct_sud) { if (oct_sul) { pc -= (uint32_t)cmod; } else { pc += (uint32_t)cmod; } onedot = 0; }
            else { if (oct_sul) { if (ash-- == 0) { ash = 15; pc -= 2; } } else { if (++ash == 16) { ash = 0; pc += 2; } } }
        }
        (void)moved_minor;
        if (oct_sud) { if (oct_aul) { if (ash-- == 0) { ash = 15; pc -= 2; } } else { if (++ash == 16) { ash = 0; pc += 2; } } }
        else { if (oct_aul) pc -= (uint32_t)cmod; else pc += (uint32_t)cmod; onedot = 0; }
        sign = (int16_t)err < 0;
        pd = pc;
        texture = (uint16_t)((texture << 1) | (texture >> 15));
    }
    R(BLTCON0) = (uint16_t)((con0 & 0x0FFF) | (ash << 12));
    R(BLTCON1) = (uint16_t)((con1 & ~0x40) | (sign << 6));
    set_ptr(BLTAPT, (uint32_t)(uint16_t)err | (ptr(BLTAPT) & 0xFFFF0000u));
    set_ptr(BLTCPT, pc); set_ptr(BLTDPT, pd);
    bzero_flag = zero;
}

int g_chip_in_blit;                 /* a blit is running: a fault now is the blitter's */

/* the 68000 interrupt level Paula asks for: the highest of the enabled
 * requests, with INTEN (master) on; 0 = none */
int chip_irq_level(void)
{
    static const uint8_t lvl[14] = { 1, 1, 1, 2, 3, 3, 3, 4, 4, 4, 4, 5, 5, 6 };
    if (!(intena & 0x4000)) return 0;
    uint16_t p = intena & intreq & 0x3FFF;
    for (int b = 13; b >= 0; b--)
        if (p & (1u << b)) return lvl[b];
    return 0;
}

/* WHDLoad mode: the blit takes its time (whd_chips.c); 1 = BLIT comes later */
int (*g_blit_hook)(uint32_t cycles);
int (*g_blit_busy)(void);
void (*g_blit_save)(int w, int h);          /* before an area blit: what the beam still sees (whd_chips.c) */
uint16_t (*g_input_rd)(uint32_t reg);       /* WHDLoad mode: JOY0DAT, JOY1DAT, POTGOR (whd_input.c) */

/* CPU cycles a blit takes: memory cycles a word by the channels in use
 * (Hardware Reference Manual, the blitter's cycle chart), 2 CPU cycles
 * each; a line, 4 memory cycles a dot */
static uint32_t blit_cycles(uint16_t con0, uint16_t con1, int w, int h)
{
    static const uint8_t per[16] = { 2, 2, 2, 3, 3, 3, 3, 4, 2, 2, 2, 3, 3, 3, 3, 4 };   /* by USEA USEB USEC USED */
    if (con1 & 1) return (uint32_t)h * 8 + 8;
    return (uint32_t)w * (uint32_t)h * per[(con0 >> 8) & 15] * 2 + 8;
}

static void blit(int w, int h)
{
    if (g_chip_log)
        warn("blitter: %s %dx%d con0 $%04x con1 $%04x A $%08x B $%08x C $%08x D $%08x mod %d/%d/%d/%d",
             (R(BLTCON1) & 1) ? "line" : "area", w, h, R(BLTCON0), R(BLTCON1), ptr(BLTAPT), ptr(BLTBPT), ptr(BLTCPT), ptr(BLTDPT),
             (int16_t)R(BLTAMOD), (int16_t)R(BLTBMOD), (int16_t)R(BLTCMOD), (int16_t)R(BLTDMOD));
    uint32_t lo[4], hi[4];
    int n = 0;
    uint16_t con0 = R(BLTCON0), con1 = R(BLTCON1);
    if (con1 & 1) {                             /* a line: C and D around its start, a row and a word a dot */
        int64_t r = (int64_t)h * (llabs((int16_t)R(BLTCMOD)) + 2) + 2;
        lo[n] = ptr(BLTCPT) - (uint32_t)r; hi[n++] = ptr(BLTCPT) + (uint32_t)r;
        lo[n] = ptr(BLTDPT) - (uint32_t)r; hi[n++] = ptr(BLTDPT) + (uint32_t)r;
    } else {
        int desc = con1 & 2;
        if (con0 & 0x800) { span(ptr(BLTAPT), w, h, (int16_t)R(BLTAMOD), desc, &lo[n], &hi[n]); n++; }
        if (con0 & 0x400) { span(ptr(BLTBPT), w, h, (int16_t)R(BLTBMOD), desc, &lo[n], &hi[n]); n++; }
        if (con0 & 0x200) { span(ptr(BLTCPT), w, h, (int16_t)R(BLTCMOD), desc, &lo[n], &hi[n]); n++; }
        if (con0 & 0x100) { span(ptr(BLTDPT), w, h, (int16_t)R(BLTDMOD), desc, &lo[n], &hi[n]); n++; }
    }
    on_screen = n && gfx_chip_begin(lo, hi, n);
    if (g_chip_log) warn("blitter: %s", on_screen ? "on a screen" : "in memory");
    g_chip_in_blit = 1;
    if (g_blit_save && !(con1 & 1)) g_blit_save(w, h);
    if (con1 & 1) blit_line(h);
    else blit_area(w, h);
    g_chip_in_blit = 0;
    if (on_screen) gfx_chip_end();
    on_screen = 0;
    if (g_blit_hook && g_blit_hook(blit_cycles(con0, con1, w, h))) return;
    intreq |= 0x0040;                           /* BLIT: done */
}

/* ---- registers ---- */

/* reads by the 68000's instructions of the registers a program waits on
 * (DMACONR, VPOSR, VHPOSR, INTENAR, INTREQR) and of the CIAs: the WHDLoad
 * mode's automatic Turbo
 * tells a loop that waits from one that works (whd_chips.c) */
uint32_t g_chip_polls;

uint16_t chip_read16(uint32_t reg)
{
    reg &= 0x1FE;
    if (g_in_insn && (reg <= 0x006 || reg == 0x01C || reg == 0x01E)) g_chip_polls++;
    switch (reg) {
    case 0x002: return (uint16_t)(dmacon | (bzero_flag ? 0x2000 : 0) | (g_blit_busy && g_blit_busy() ? 0x4000 : 0));   /* DMACONR: BBUSY only in the WHDLoad mode */
    case 0x004: { uint32_t b = beam(); return (uint16_t)((ecs ? 0x2000 : 0x2300) | (ntsc ? 0x1000 : 0) | (g_beam_lof ? 0x8000 : 0) | (b >> 24 & 7)); }   /* VPOSR: Alice PAL (ECS Agnus in the WHDLoad mode, NTSC with its option), LOF, V10-V8 */
    case 0x006: { uint32_t b = beam(); return (uint16_t)((b >> 16 & 0xFF) << 8 | (b & 0xFF)); }   /* VHPOSR */
    case 0x00A: case 0x00C: return g_input_rd ? g_input_rd(reg) : 0;   /* JOY0DAT, JOY1DAT: the mouse does not move here */
    case 0x00E: return 0;                       /* CLXDAT */
    case 0x010: return adkcon;                  /* ADKCONR */
    case 0x012: case 0x014: return 0;           /* POT0DAT, POT1DAT */
    case 0x016: return g_input_rd ? g_input_rd(reg) : 0xFF00;          /* POTGOR: buttons up */
    case 0x018: return 0x3000;                  /* SERDATR: transmit buffer empty */
    case 0x01C: return intena;                  /* INTENAR */
    case 0x01E: return intreq;                  /* INTREQR */
    case 0x07C: return ecs ? 0x00FC : 0x00F8;   /* DENISEID: Lisa (ECS Denise in the WHDLoad mode) */
    }
    return latch[reg / 2];
}

void chip_write16(uint32_t reg, uint16_t v)
{
    reg &= 0x1FE;
    latch[reg / 2] = v;
    switch (reg) {
    case 0x096: dmacon = (uint16_t)((v & 0x8000) ? (dmacon | (v & 0x07FF)) : (dmacon & ~(v & 0x07FF))); break;
    case 0x09A: intena = (uint16_t)((v & 0x8000) ? (intena | (v & 0x7FFF)) : (intena & ~(v & 0x7FFF))); g_cpu.exit_req = 1; break;
    case 0x09C: intreq = (uint16_t)((v & 0x8000) ? (intreq | (v & 0x7FFF)) : (intreq & ~(v & 0x7FFF))); g_cpu.exit_req = 1; break;
    case 0x09E: adkcon = (uint16_t)((v & 0x8000) ? (adkcon | (v & 0x7FFF)) : (adkcon & ~(v & 0x7FFF))); break;
    case BLTSIZE: {
        int w = v & 0x3F, h = v >> 6;
        blit(w ? w : 64, h ? h : 1024);
        break;
    }
    case BLTSIZH: {                             /* ECS: BLTSIZV first, then this starts it */
        int w = v & 0x7FF, h = R(BLTSIZV) & 0x7FFF;
        blit(w ? w : 2048, h ? h : 32768);
        break;
    }
    case BLTCON0L: R(BLTCON0) = (uint16_t)((R(BLTCON0) & 0xFF00) | (v & 0xFF)); break;
    }
    if (g_chip_wr_hook) g_chip_wr_hook(reg, v);
}

/* WHDLoad mode: the chips as WHDLoad leaves them for the Slave (autodoc,
 * "CONVENTIONS for ws_GameLoader"): all DMA and interrupts off, both copper
 * lists at $1000, where BaseMem holds the end of a copper list. */
void chip_whd_reset(int aga, int is_ntsc)
{
    ecs = !aga;                                 /* AGA: Alice and Lisa, as outside the WHDLoad mode */
    ntsc = is_ntsc;
    latch[0x1DC / 2] = ntsc ? 0x0000 : 0x0020;  /* BEAMCON0: the machine's PAL bit */
    g_beam_lof = 1;
    if (aga) { latch[0x106 / 2] = 0x0C00; latch[0x10C / 2] = 0x0011; }   /* BPLCON3 (PF2OF 8), BPLCON4 (sprites at 16) */
    dmacon = 0;
    intena = 0;
    intreq = 0;
    latch[0x080 / 2] = 0; latch[0x082 / 2] = 0x1000;   /* COP1LC */
    latch[0x084 / 2] = 0; latch[0x086 / 2] = 0x1000;   /* COP2LC */
}

/* ---- the faulting host instruction ---- */

/* the custom registers as bytes, the way guest memory holds them */
uint8_t (*g_cia_rd)(uint32_t ga);
void (*g_cia_wr)(uint32_t ga, uint8_t v);

void chip_intreq(uint16_t bits) { intreq |= bits & 0x7FFF; g_cpu.exit_req = 1; }

static uint8_t peek_custom(uint32_t ga) { uint16_t w = chip_read16((ga - CHIP_REGS) & ~1u); return (ga & 1) ? (uint8_t)w : (uint8_t)(w >> 8); }

static uint8_t peek(uint32_t ga)
{
    if (ga < CHIP_REGS && g_cia_rd) { g_chip_polls += (uint32_t)g_in_insn; return g_cia_rd(ga); }
    return peek_custom(ga);
}

static void poke(uint32_t ga, const uint8_t *b, int n)
{
    if (ga < CHIP_REGS && g_cia_wr) {               /* the CIAs: byte registers */
        for (int i = 0; i < n; i++) g_cia_wr(ga + (uint32_t)i, b[i]);
        return;
    }
    /* each word touched: the bytes written over what the register holds */
    for (uint32_t w = ga & ~1u; w < ga + (uint32_t)n; w += 2) {
        uint32_t reg = (w - CHIP_REGS) & 0x1FE;
        uint16_t v = latch[reg / 2];
        for (int k = 0; k < 2; k++) {
            uint32_t a = w + (uint32_t)k;
            if (a >= ga && a < ga + (uint32_t)n) {
                uint8_t byte = b[a - ga];
                v = k ? (uint16_t)((v & 0xFF00) | byte) : (uint16_t)((v & 0x00FF) | byte << 8);
            }
        }
        if (g_chip_log) warn("chip: write $%06x = $%04x", w, v);
        chip_write16(reg, v);
    }
}

int x86_mem_access(const uint8_t *p, int *width)
{
    int osz16 = 0, rex = 0;
    for (;; p++) {
        if (*p == 0x66) osz16 = 1;
        else if (*p == 0x2E || *p == 0x3E || *p == 0x26 || *p == 0x36 || *p == 0x64 || *p == 0x65 || *p == 0xF2 || *p == 0xF3) continue;
        else break;
    }
    if ((*p & 0xF0) == 0x40) rex = *p++;
    int w = (rex & 8) ? 8 : osz16 ? 2 : 4;
    uint8_t op = *p++;
    if (op == 0x0F) {
        op = *p++;
        if (op == 0xB6 || op == 0xBE) { *width = 1; return 0; }
        if (op == 0xB7 || op == 0xBF) { *width = 2; return 0; }
        if (op == 0x38 && (*p == 0xF0 || *p == 0xF1)) { *width = w; return *p == 0xF1; }   /* MOVBE */
        return -1;
    }
    switch (op) {
    case 0x8A: *width = 1; return 0;
    case 0x8B: *width = w; return 0;
    case 0x88: case 0xC6: *width = 1; return 1;
    case 0x89: case 0xC7: *width = w; return 1;
    case 0x80: case 0x83: case 0x81: case 0x38: case 0x39: case 0x3A: case 0x3B: case 0x84: case 0x85:   /* compares, tests */
        *width = (op == 0x80 || op == 0x38 || op == 0x3A || op == 0x84) ? 1 : w; return 0;
    }
    return -1;
}

static int chip_acc(uint32_t ga, uint8_t *b, int width, int write)
{
    if (write) poke(ga, b, width);
    else {
        for (int i = 0; i < width; i++) b[i] = (uint8_t)peek(ga + (uint32_t)i);
        if (g_chip_log) warn("chip: read $%06x (%d bytes)", ga, width);
    }
    return 1;
}

void chip_access(uint32_t ga, uint8_t *b, int n, int write) { chip_acc(ga, b, n, write); }

int chip_mmio_x86(uint64_t *rip, uint64_t *const regs[16], uint32_t ga)
{
    return x86_emul_access(rip, regs, ga, chip_acc);
}

/* The x86 load or store at *rip that faulted on guest address ga, done by
 * acc() on the bytes in memory order (as x86 stores them: the lowest byte
 * of a register at ga); then *rip moves past it. 0 = not an instruction
 * this knows (only mov, movzx and movsx): nothing done. */
int x86_emul_access(uint64_t *rip, uint64_t *const regs[16], uint32_t ga,
                    int (*acc)(uint32_t ga, uint8_t *b, int width, int write))
{
    const uint8_t *p = (const uint8_t *)(uintptr_t)*rip, *start = p;
    int osz16 = 0, rex = 0;
    for (;; p++) {                              /* prefixes */
        if (*p == 0x66) osz16 = 1;
        else if (*p == 0x2E || *p == 0x3E || *p == 0x26 || *p == 0x36 || *p == 0x64 || *p == 0x65) continue;
        else break;
    }
    if ((*p & 0xF0) == 0x40) rex = *p++;
    int two = 0;
    uint8_t op = *p++;
    if (op == 0x0F) { two = 1; op = *p++; }
    /* which instructions: loads and stores only */
    enum { LD, LDZX, LDSX, ST, STI } kind;
    int width;
    if (!two && op == 0x8B) { kind = LD; width = (rex & 8) ? 8 : osz16 ? 2 : 4; }
    else if (!two && op == 0x8A) { kind = LD; width = 1; }
    else if (!two && op == 0x89) { kind = ST; width = (rex & 8) ? 8 : osz16 ? 2 : 4; }
    else if (!two && op == 0x88) { kind = ST; width = 1; }
    else if (!two && op == 0xC7) { kind = STI; width = (rex & 8) ? 8 : osz16 ? 2 : 4; }
    else if (!two && op == 0xC6) { kind = STI; width = 1; }
    else if (two && (op == 0xB6 || op == 0xB7)) { kind = LDZX; width = op == 0xB6 ? 1 : 2; }
    else if (two && (op == 0xBE || op == 0xBF)) { kind = LDSX; width = op == 0xBE ? 1 : 2; }
    else return 0;
    if (width == 8) return 0;
    /* ModRM, SIB and displacement: only their length matters, the address is ga */
    uint8_t modrm = *p++;
    int mod = modrm >> 6, rm = modrm & 7, reg = ((modrm >> 3) & 7) | ((rex & 4) ? 8 : 0);
    if (mod == 3) return 0;
    if (rm == 4) { uint8_t sib = *p++; if (mod == 0 && (sib & 7) == 5) p += 4; }
    else if (mod == 0 && rm == 5) p += 4;       /* rip-relative: never guest memory */
    if (mod == 1) p += 1;
    else if (mod == 2) p += 4;
    uint32_t imm = 0;
    if (kind == STI) {
        if (width == 1) imm = *p++;
        else if (width == 2) { imm = (uint32_t)(p[0] | p[1] << 8); p += 2; }
        else { imm = (uint32_t)(p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24); p += 4; }
    }
    /* a byte register without REX: 4..7 are AH, CH, DH, BH (movzx/movsx
       name a whole register there: only mov has a byte register) */
    int high8 = width == 1 && !rex && reg >= 4 && reg <= 7 && (kind == LD || kind == ST);
    uint64_t *r = regs[high8 ? reg - 4 : reg];

    if (kind == ST || kind == STI) {
        uint64_t v = kind == STI ? imm : high8 ? (*r >> 8) : *r;
        uint8_t b[4];
        for (int i = 0; i < width; i++) b[i] = (uint8_t)(v >> (8 * i));     /* little-endian, as x86 stores it */
        if (!acc(ga, b, width, 1)) return 0;
    } else {
        uint8_t b[4];
        uint32_t v = 0;
        if (!acc(ga, b, width, 0)) return 0;
        for (int i = 0; i < width; i++) v |= (uint32_t)b[i] << (8 * i);
        if (kind == LDSX) v = width == 1 ? (uint32_t)(int32_t)(int8_t)v : (uint32_t)(int32_t)(int16_t)v;
        if (kind == LD && width == 1) {
            if (high8) *r = (*r & ~0xFF00ull) | (uint64_t)(v & 0xFF) << 8;
            else *r = (*r & ~0xFFull) | (v & 0xFF);
        } else if (kind == LD && width == 2) *r = (*r & ~0xFFFFull) | (v & 0xFFFF);
        else *r = v;                            /* 32-bit results clear the upper half */
    }
    *rip += (uint64_t)(p - start);
    return 1;
}

/* a state of the WHDLoad mode (whd_state.c): the registers */
void chip_whd_state(whd_sio_t *s)
{
    WHD_SIO(s, latch); WHD_SIO(s, dmacon); WHD_SIO(s, intena); WHD_SIO(s, intreq); WHD_SIO(s, adkcon);
    WHD_SIO(s, bzero_flag); WHD_SIO(s, g_beam_lof);
}
