/* WHDLoad mode, M6: the picture (WHDLOAD.md): Agnus' copper and DMA,
 * Denise's bitplanes and sprites, a frame in an SDL window.
 *
 * Line by line, as the emulated clock passes each one (whd_chips.c):
 *  - the copper runs through the line: MOVE (4 colour clocks each; the
 *    registers below $40 never, $40-$7E only with COPCON's CDANG), WAIT and
 *    SKIP on the beam position with their masks (the vertical position is
 *    compared on 8 bits, as on the chip), COPJMP1/2; it starts again from
 *    COP1LC at every frame;
 *  - the bitplane DMA between the display window's first and last line:
 *    from DDFSTRT to DDFSTOP, lores or hires, 1-6 planes, then the modulos
 *    (BPL1MOD odd planes, BPL2MOD even ones);
 *  - the sprite DMA from line $19: control words, then two data words a
 *    line from VSTART to VSTOP, the next control words after; manual
 *    sprites (SPRxDATA written by the CPU, DMA off) too;
 *  - Denise: BPLCON1 scrolling (each playfield), the display window
 *    (DIWSTRT/DIWSTOP), single playfield with 32 colours, extra half-brite
 *    (6 planes), HAM (6 planes), dual playfield (PF2PRI), sprites in pairs
 *    (16+4n colours) or attached (15 colours), with BPLCON2's priorities;
 *    colour register writes from the copper in the middle of a line take
 *    effect from their position; interlace (LACE) with long and short
 *    frames.
 * The beam (whd_chips.c): PAL 313 lines, NTSC 263, or HTOTAL and VTOTAL
 * with BEAMCON0 VARBEAMEN. At 15 kHz the frame shown covers lines from $1C
 * and lores positions $70-$1CF (352 x 284 PAL, a little overscan around the
 * standard 320 x 256), in hires pixels and two rows a line: 704 x 568, NTSC
 * 704 x 470. At 31 kHz (productivity, VGA) the line between the horizontal
 * blanking (HBSTOP-HBSTRT) and the lines between the vertical one (with
 * VARVBEN), in super hires pixels and a row a line: 640 x 480 or so.
 *
 * No window with AMI68X_WHDNODISP=1 or without a display;
 * AMI68X_WHDSHOT="frame:file.bmp,..." saves frames (tests). */
#include "whd.h"
#include "cpu.h"
#include "chip.h"
#include "display.h"
#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FWMAX 1216
#define FHMAX 1152

/* the view: what part of the frame the picture shows, and how big. At
 * 15 kHz lores positions $70-$1CF and lines from $1C, in hires pixels, two
 * rows a line (704 x 568 PAL, 704 x 470 NTSC); at 31 kHz (BEAMCON0
 * VARBEAMEN, lines under 150 colour clocks) the whole line between the
 * horizontal blanking, in super hires pixels, a row a line. */
static int vx0 = 0x70;                /* first lores position shown */
static int vy0 = 0x1C;                /* first line shown */
static int lpx = 2;                   /* picture pixels a lores pixel: 2 or 4 */
static int rpl = 2;                   /* picture rows a line: 2 or 1 */
static int FW = 704, FH = 568;        /* the picture */

static uint32_t fb[FWMAX * FHMAX];
static disp_t *win;
static int headless;
static uint64_t frame_no;
static int field;                     /* interlace: 0 long frame, 1 short */
#define MAXSHOT 32
static uint64_t shot_frame[MAXSHOT];
static char shot_path[MAXSHOT][256];
static int nshot;

static uint16_t *R;                   /* chip_latch() */
#define REG(o) R[(o) / 2]

enum { DMACON_EN = 0x200, BPLEN = 0x100, COPEN = 0x80, SPREN = 0x20 };

/* ---- the copper ---- */

static void spr_written(int n, int which);
static void pal_write(int n, uint16_t v);
static int diwhigh_on;
static uint32_t cop_pc;
static int cop_run, cop_wait;
static uint16_t cop_ir1, cop_ir2;

/* register writes during the current line, with their position */
#define MAXEV 512
static struct { int h; uint16_t reg, val; } ev[MAXEV];
static int nev;

static uint16_t dmacon(void) { return chip_dmacon() & 0x07FF; }

static int beam_ge(int line, int h, uint16_t ir1, uint16_t ir2)
{
    int ve = ((ir2 >> 8) & 0x7F) | 0x80, he = ir2 & 0xFE;
    int vp = ir1 >> 8, hp = ir1 & 0xFE;
    int v = line & 0xFF;
    int a = ((v & ve) << 8) | (h & he), b = ((vp & ve) << 8) | (hp & he);
    return a >= b;
}

static void cop_jump(int n)
{
    cop_pc = (uint32_t)REG(n == 1 ? 0x080 : 0x084) << 16 | REG(n == 1 ? 0x082 : 0x086);
    cop_run = 1;
    cop_wait = 0;
}

static void cop_line(int line)
{
    int h = 0;
    nev = 0;
    int hend = (int)g_whd_line_cc - 1;
    while (cop_run && h < hend) {
        if (!(dmacon() & DMACON_EN) || !(dmacon() & COPEN)) break;
        if (cop_wait) {
            int t = h;
            while (t < hend && !beam_ge(line, t, cop_ir1, cop_ir2)) t += 2;
            if (t >= hend) break;                      /* on the next line */
            h = t + 2;
            cop_wait = 0;
            continue;
        }
        if (cop_pc >= CHIP_SIZE - 4) { cop_run = 0; break; }
        cop_ir1 = (uint16_t)rd16(cop_pc);
        cop_ir2 = (uint16_t)rd16(cop_pc + 2);
        cop_pc += 4;
        if (!(cop_ir1 & 1)) {                          /* MOVE */
            uint16_t reg = cop_ir1 & 0x1FE;
            if (reg < 0x40 || (reg < 0x80 && !(REG(0x02E) & 2))) { cop_run = 0; break; }   /* not allowed: it stops */
            if (reg == 0x088) { cop_jump(1); h += 4; continue; }
            if (reg == 0x08A) { cop_jump(2); h += 4; continue; }
            if (nev < MAXEV && ((reg >= 0x180 && reg < 0x1C0) || (reg == 0x106 && g_whd.aga))) {   /* colours (and AGA's bank): at their place */
                ev[nev].h = h; ev[nev].reg = reg; ev[nev].val = cop_ir2; nev++;
            } else chip_write16(reg, cop_ir2);
            h += 4;
        } else if (!(cop_ir2 & 1)) {                   /* WAIT */
            if ((cop_ir1 == 0xFFFF && cop_ir2 == 0xFFFE)) { cop_run = 0; break; }   /* the end of the list */
            cop_wait = 1;
            h += 6;
        } else {                                       /* SKIP */
            if (beam_ge(line, h, cop_ir1, cop_ir2)) cop_pc += 4;
            h += 6;
        }
    }
}

/* the CPU strobes COPJMP1/2; COP1LC written while the copper is idle */
static void on_write(uint32_t reg, uint16_t v)
{
    whd_paula_write(reg, v);
    if (reg == 0x034) whd_input_potgo(v);
    if (reg >= 0x180 && reg < 0x1C0) pal_write((int)(reg - 0x180) / 2, v);
    else if (reg == 0x1E4) diwhigh_on = 1;
    else if (reg == 0x08E || reg == 0x090) diwhigh_on = 0;
    if (reg == 0x088) cop_jump(1);
    else if (reg == 0x08A) cop_jump(2);
    else if (reg >= 0x140 && reg < 0x180) {            /* sprites written by hand */
        spr_written((int)(reg - 0x140) / 8, (int)((reg - 0x140) / 2) & 3);
    }
}

/* ---- sprites ---- */
static void spr_written(int n, int which);

typedef struct {
    int vstart, vstop, hstart, attach, hfine;
    uint64_t da, db;                   /* the line's data, its width's bits (16, 32 or 64) */
    int width;
    int state;                 /* 0: control words next, 1: waiting for vstart, 2: showing, 3: done */
    int armed;                 /* manual: SPRxDATA written */
    int shown;                 /* data for this line */
} spr_t;
static spr_t spr[8];

static void spr_ctl(int n, uint16_t pos, uint16_t ctl)
{
    spr_t *s = &spr[n];
    s->vstart = (pos >> 8) | ((ctl & 4) << 6);
    s->vstop = (ctl >> 8) | ((ctl & 2) << 7);
    s->hstart = ((pos & 0xFF) << 1) | (ctl & 1);
    s->hfine = g_whd.aga ? (ctl >> 4) & 1 : 0;        /* AGA: SH1, a hires pixel more */
    s->attach = (ctl >> 7) & 1;
}

static void spr_written(int n, int which)
{
    if (n < 0 || n > 7) return;
    uint16_t pos = REG(0x140 + n * 8), ctl = REG(0x142 + n * 8);
    spr_ctl(n, pos, ctl);
    if (which == 1) spr[n].armed = 0;                  /* CTL: off */
    else if (which == 2) { spr[n].armed = 1; spr[n].width = 16; spr[n].da = REG(0x144 + n * 8); spr[n].db = REG(0x146 + n * 8); }
    else if (which == 3) spr[n].db = REG(0x146 + n * 8);
}

static uint32_t sprpt(int n) { return (uint32_t)REG(0x120 + n * 4) << 16 | (REG(0x122 + n * 4) & 0xFFFE); }
static void set_sprpt(int n, uint32_t p) { R[(0x120 + n * 4) / 2] = (uint16_t)(p >> 16); R[(0x122 + n * 4) / 2] = (uint16_t)p; }

static uint64_t rdw(uint32_t a, int bytes)
{
    uint64_t v = 0;
    for (int i = 0; i < bytes; i += 2) v = v << 16 | (uint16_t)rd16(a + (uint32_t)i);
    return v;
}

static void spr_dma(int line)
{
    int on = (dmacon() & (DMACON_EN | SPREN)) == (DMACON_EN | SPREN);
    int fm = g_whd.aga ? (REG(0x1FC) >> 2) & 3 : 0;    /* AGA FMODE: sprites 16, 32 or 64 pixels wide */
    int bytes = fm == 0 ? 2 : fm == 3 ? 8 : 4;          /* a fetch */
    int sscan2 = g_whd.aga && (REG(0x1FC) & 0x8000);  /* FMODE SSCAN2: each line of data on two lines */
    for (int n = 0; n < 8; n++) {
        spr_t *s = &spr[n];
        s->shown = 0;
        if (!on) { if (s->armed) s->shown = 1; continue; }
        if (line < 0x19 || s->state == 3) continue;
        uint32_t p = sprpt(n);
        if (s->state == 0) {                           /* control words: the first word of each fetch */
            if (p >= CHIP_SIZE - 2 * (uint32_t)bytes) { s->state = 3; continue; }
            uint16_t pos = (uint16_t)rd16(p), ctl = (uint16_t)rd16(p + (uint32_t)bytes);
            set_sprpt(n, p + 2 * (uint32_t)bytes);
            R[(0x140 + n * 8) / 2] = pos; R[(0x142 + n * 8) / 2] = ctl;
            spr_ctl(n, pos, ctl);
            s->state = (pos == 0 && ctl == 0) ? 3 : 1;
            continue;                                  /* the control words take this line */
        }
        if (s->state == 1 && line == s->vstart) s->state = 2;
        if (s->state == 2) {
            if (line >= s->vstop) { s->state = 0; continue; }   /* the next control words, next line */
            if (sscan2 && ((line - s->vstart) & 1)) { s->shown = 1; continue; }   /* AGA: the same data again */
            p = sprpt(n);
            if (p >= CHIP_SIZE - 2 * (uint32_t)bytes) { s->state = 3; continue; }
            s->da = rdw(p, bytes); s->db = rdw(p + (uint32_t)bytes, bytes);
            s->width = bytes * 8;
            set_sprpt(n, p + 2 * (uint32_t)bytes);
            s->shown = 1;
        }
    }
}

/* ---- Denise (Lisa with AGA) ---- */

static inline uint32_t rgb12(uint16_t c)
{
    uint32_t r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return (r * 0x11) << 16 | (g * 0x11) << 8 | (b * 0x11);
}

/* the palette, as the colour registers are written (on_write): 32 colours
 * of 12 bits; with AGA 256 of 24 bits, in eight banks of 32 (BPLCON3
 * BANK), LOCT writing the low four bits of each component */
static uint32_t cpal[256];
static uint16_t pal12[32];

static void pal_write(int n, uint16_t v)
{
    if (!g_whd.aga) { pal12[n] = v; cpal[n] = rgb12(v); return; }
    uint16_t c3 = REG(0x106);
    int i = ((c3 >> 13) & 7) * 32 + n;
    uint32_t r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15;
    if (c3 & 0x200) cpal[i] = (cpal[i] & 0xF0F0F0) | r << 16 | g << 8 | b;
    else cpal[i] = rgb12(v);
    if (i < 32 && !(c3 & 0x200)) pal12[i] = v;
}

static uint8_t pix[FWMAX];                     /* playfield colour index by picture pixel */
static uint8_t pf1v[FWMAX], pf2v[FWMAX];       /* dual playfield: each one's index */
static uint8_t spc[FWMAX];                     /* sprite colour index (0: none) */
static int8_t spp[FWMAX];                      /* its pair (priority), -1: none */

static void render_line(int line)
{
    int aga = g_whd.aga;
    uint16_t con0 = REG(0x100), con1 = REG(0x102), con2 = REG(0x104);
    uint16_t con3 = REG(0x106), con4 = aga ? REG(0x10C) : 0x0011;   /* BPLCON3: ECS Denise has it too */
    int ecsena = con0 & 1;                              /* BPLCON3's border bits count with ECSENA */
    int bpu = (con0 >> 12) & 7, hires = (con0 >> 15) & 1, ham = (con0 >> 11) & 1, dpf = (con0 >> 10) & 1;
    int shres = (con0 & 0x40) != 0;                     /* super hires: ECS Denise has it too */
    if (aga && (con0 & 0x10)) bpu = 8;                  /* BPU3 */
    if (!aga && bpu > 6) bpu = 6;
    if (bpu > 8) bpu = 8;
    uint16_t diwstrt = REG(0x08E), diwstop = REG(0x090), dh = REG(0x1E4);
    int vstart = diwstrt >> 8, vstop = (diwstop >> 8) | ((diwstop & 0x8000) ? 0 : 0x100);
    int hstart = diwstrt & 0xFF, hstop = (diwstop & 0xFF) | 0x100;
    if (diwhigh_on) {                                  /* ECS/AGA: the high bits from DIWHIGH */
        vstart = (diwstrt >> 8) | (dh & 7) << 8; vstop = (diwstop >> 8) | ((dh >> 8) & 7) << 8;
        hstart = (diwstrt & 0xFF) | ((dh >> 5) & 1) << 8; hstop = (diwstop & 0xFF) | ((dh >> 13) & 1) << 8;
    }
    int inwin = line >= vstart && line < vstop;
    memset(pix, 0, sizeof pix);
    memset(pf1v, 0, sizeof pf1v);
    memset(pf2v, 0, sizeof pf2v);
    /* bitplane DMA: from DDFSTRT, a block at a time; a fetch is 1, 2 or 4
     * words a plane (AGA FMODE) */
    if (inwin && bpu && (dmacon() & (DMACON_EN | BPLEN)) == (DMACON_EN | BPLEN)) {
        int ddfstrt = REG(0x092) & 0xFC, ddfstop = REG(0x094) & 0xFC;
        if (ddfstop < ddfstrt) ddfstop = ddfstrt;
        int fm = aga ? REG(0x1FC) & 3 : 0, fw = fm == 0 ? 1 : fm == 3 ? 4 : 2;
        int bscan2 = aga && (REG(0x1FC) & 0x4000);      /* FMODE BSCAN2: BPL1MOD and BPL2MOD by line, all planes */
        int res = shres ? 2 : hires;                    /* pixels a colour clock: 2, 4, 8 */
        /* a fetch block lasts 8 colour clocks a fetch word (lores 1, 2, 4), at
         * least 8, and the fetch runs a block past the one in which DDFSTOP
         * falls: FMODE 3 lores from $38 to $D0 is 6 blocks of 64 pixels, so the
         * programs use a modulo of -8 for 320 pixels */
        int blk = 8 * fw >> res; if (blk < 8) blk = 8;
        int words = ((ddfstop - ddfstrt + blk - 1) / blk + 1) * (blk * (2 << res) / 16);
        if (words > 128) words = 128;
        int first = res ? ddfstrt * 2 + 9 : ddfstrt * 2 + 17;          /* lores position of the first pixel */
        for (int p = 0; p < bpu; p++) {
            uint32_t pt = (uint32_t)REG(0x0E0 + p * 4) << 16 | (REG(0x0E2 + p * 4) & 0xFFFE);
            int scroll = (p & 1) ? (con1 >> 4) & 15 : con1 & 15;           /* odd planes (1, 3, 5, 7): PF1 */
            if (aga) scroll |= ((p & 1) ? (con1 >> 14) & 3 : (con1 >> 10) & 3) << 4;   /* AGA: 64 pixels */
            int x = (first + scroll - vx0) * lpx;                           /* picture position */
            int pw = lpx >> res;                       /* picture pixels a pixel: 0 = one in two (super hires at 15 kHz) */
            for (int w = 0; w < words; w++) {
                uint16_t d = pt + (uint32_t)w * 2 < CHIP_SIZE ? (uint16_t)rd16(pt + (uint32_t)w * 2) : 0;
                if (!d) continue;
                for (int b = 0; b < 16; b++) {
                    if (!(d & (0x8000 >> b))) continue;
                    int i = w * 16 + b;
                    if (!pw && (i & 1)) continue;
                    int hx = x + ((i * lpx) >> res);
                    for (int q = 0; q < (pw ? pw : 1); q++)
                        if (hx + q >= 0 && hx + q < FW) pix[hx + q] |= (uint8_t)(1 << p);
                }
            }
            int16_t mod = (int16_t)REG((p & 1) ? 0x10A : 0x108);
            if (bscan2) mod = (int16_t)REG(((diwstrt >> 8) ^ line) & 1 ? 0x10A : 0x108);   /* scan doubling: by line */
            pt += (uint32_t)words * 2 + (uint32_t)(int32_t)mod;
            R[(0x0E0 + p * 4) / 2] = (uint16_t)(pt >> 16);
            R[(0x0E2 + p * 4) / 2] = (uint16_t)pt;
        }
    }
    /* the window: outside it, the background */
    int wl = (hstart - vx0) * lpx, wr = (hstop - vx0) * lpx;
    if (!inwin) { wl = 0; wr = 0; }
    for (int x = 0; x < FW; x++) if (x < wl || x >= wr) pix[x] = 0;
    if (dpf) for (int x = 0; x < FW; x++) {
        uint8_t v = pix[x];
        pf1v[x] = (uint8_t)((v & 1) | ((v >> 1) & 2) | ((v >> 2) & 4) | ((v >> 3) & 8));
        pf2v[x] = (uint8_t)(((v >> 1) & 1) | ((v >> 2) & 2) | ((v >> 3) & 4) | ((v >> 4) & 8));
    }
    /* sprites: even ones' colours from BPLCON4 ESPRM, odd and attached ones' from OSPRM (16 and 16 but on AGA) */
    memset(spc, 0, sizeof spc);
    memset(spp, -1, sizeof spp);
    int pf1p = con2 & 7, pf2p = (con2 >> 3) & 7;
    int ebank = ((con4 >> 4) & 15) * 16, obank = (con4 & 15) * 16;
    int spres = aga ? (con3 >> 6) & 3 : 0, sw = (spres >= 2 ? 1 : 2) * lpx / 2;   /* picture pixels a sprite pixel */
    for (int n = 6; n >= 0; n -= 2) {                  /* sprite 0 in front: drawn last */
        spr_t *s = &spr[n], *o = &spr[n + 1];
        int pair = n / 2;
        int att = o->attach && o->shown && s->shown;
        for (int k = 1; k >= 0; k--) {                 /* the odd sprite behind the even one */
            spr_t *t = k ? o : s;
            if (!t->shown || (att && k)) continue;
            int wid = t->width ? t->width : 16;
            for (int b = 0; b < wid; b++) {
                int bit = wid - 1 - b;
                int c = (int)((t->da >> bit) & 1) | (int)((t->db >> bit) & 1) << 1, col;
                if (att) {
                    int c2 = (int)((o->da >> bit) & 1) | (int)((o->db >> bit) & 1) << 1;
                    if (!(c | c2 << 2)) continue;
                    col = obank + (c | c2 << 2);
                } else {
                    if (!c) continue;
                    col = (k ? obank : ebank) + pair * 4 + c;
                }
                int hx = (t->hstart + 1 - vx0) * lpx + t->hfine * lpx / 2 + b * sw;
                for (int q = 0; q < sw; q++)
                    if (hx + q >= 0 && hx + q < FW) { spc[hx + q] = (uint8_t)col; spp[hx + q] = (int8_t)pair; }
            }
        }
    }
    /* colours, with the copper's writes at their place */
    int e = 0;
    int rows = rpl, row0 = (line - vy0) * rpl;
    if ((con0 & 4) && rpl == 2) { rows = 1; row0 += field; }   /* interlace */
    uint32_t *out = row0 >= 0 && row0 < FH ? fb + (size_t)row0 * FW : NULL;
    uint32_t hold = cpal[0];
    int pf2of = 8, bplam = 0, killehb = 0;
    if (aga) {
        static const int off[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        pf2of = off[(con3 >> 10) & 7]; bplam = con4 >> 8; killehb = (con2 >> 9) & 1;
    }
    for (int x = 0; x < FW; x++) {
        int hpos = (vx0 * lpx + x) / (2 * lpx);         /* colour clock of this pixel */
        while (e < nev && ev[e].h <= hpos) { chip_write16(ev[e].reg, ev[e].val); e++; }
        if (!out) continue;
        uint8_t v = pix[x];
        uint32_t c;
        int front_pf = 0;                              /* the playfield's priority code (where sprites go) */
        int border = x < wl || x >= wr;
        if (dpf) {
            int a = pf1v[x], b = pf2v[x];
            int pf2first = (con2 >> 6) & 1;
            if (a && (!b || !pf2first)) { c = cpal[a]; front_pf = pf1p; }
            else if (b) { c = cpal[(b + pf2of) & 255]; front_pf = pf2p; }
            else c = cpal[0];
            if (!a && !b) front_pf = 8;
        } else if (ham && bpu == 8 && aga) {           /* HAM8: planes 1-2 the control, 3-8 six bits */
            int ctl = v & 3, d = v >> 2;
            if (border) hold = cpal[0];
            if (ctl == 0) hold = cpal[d];
            else if (ctl == 1) hold = (hold & 0xFFFF03) | (uint32_t)(d << 2);
            else if (ctl == 2) hold = (hold & 0x03FFFF) | (uint32_t)(d << 2) << 16;
            else hold = (hold & 0xFF03FF) | (uint32_t)(d << 2) << 8;
            c = hold;
            front_pf = v ? pf2p : 8;
        } else if (ham && bpu >= 5) {
            int ctl = (v >> 4) & 3, d = v & 15;
            if (border) hold = cpal[0];
            if (ctl == 0) hold = cpal[d];
            else if (ctl == 1) hold = (hold & 0xFFFF00) | (uint32_t)(d * 0x11);
            else if (ctl == 2) hold = (hold & 0x00FFFF) | (uint32_t)(d * 0x11) << 16;
            else hold = (hold & 0xFF00FF) | (uint32_t)(d * 0x11) << 8;
            c = hold;
            front_pf = v ? pf2p : 8;
        } else if (bpu == 6 && v >= 32 && !killehb) {
            c = aga ? (cpal[(v ^ bplam) & 31] >> 1) & 0x7F7F7F
                    : rgb12((uint16_t)((pal12[v - 32] >> 1) & 0x777));   /* extra half-brite: each level halved */
            front_pf = pf2p;
        } else {
            c = aga ? cpal[(v ^ bplam) & 255] : cpal[v & 31];
            front_pf = v ? pf2p : 8;
        }
        if (border && !ham) c = cpal[0];               /* the border: COLOR00 (no BPLAM there) */
        if (border && ecsena && (con3 & 0x20)) c = 0;  /* BRDRBLNK: the border black */
        /* sprites: in the border only with BRDSPRT (and ECSENA), as the copper has them now */
        if (spp[x] >= 0 && (!border || ((R[0x100 / 2] & 1) && (R[0x106 / 2] & 2))) && (front_pf == 8 || spp[x] < front_pf))
            c = cpal[spc[x]];
        out[x] = c;
        if (rows == 2) out[x + FW] = c;
    }
    while (e < nev) { chip_write16(ev[e].reg, ev[e].val); e++; }
}

/* ---- the frame ---- */

/* the view of the frame about to start, from the beam's geometry; the
 * window follows its size */
static void view(void)
{
    uint16_t bc = REG(0x1DC);
    int lines = (int)g_whd_lines + (g_beam_lof ? 0 : 1);   /* a long frame's */
    int nx0, ny0, nl, nr, nw, nh;
    if (g_whd_line_cc < 150) {                         /* 31 kHz */
        /* the blanking goes from HBSTRT to HBSTOP (around the line's end
         * when HBSTRT is the larger), from VBSTRT to VBSTOP with VARVBEN */
        int cc0 = 0, cc1 = (int)g_whd_line_cc;
        int hbs = REG(0x1C4) & 0xFF, hbe = REG(0x1C6) & 0xFF;
        if (hbe < cc1 && hbs != hbe) { cc0 = hbe; if (hbs > hbe && hbs < cc1) cc1 = hbs; }
        int l0 = 0, l1 = lines;
        int vbs = REG(0x1CC) & 0x7FF, vbe = REG(0x1CE) & 0x7FF;
        if ((bc & 0x1000) && vbe < lines && vbs != vbe) { l0 = vbe; if (vbs > vbe && vbs < lines) l1 = vbs; }
        nx0 = cc0 * 2; ny0 = l0; nl = 4; nr = 1;
        nw = (cc1 - cc0) * 8; nh = l1 - l0;
    } else {
        nx0 = 0x70; ny0 = 0x1C; nl = 2; nr = 2;
        nw = 704; nh = (lines - ny0) * 2;
        if (nh > 568) nh = 568;
    }
    if (nw > FWMAX) nw = FWMAX;
    if (nh > FHMAX) nh = FHMAX;
    if (nw < 64) nw = 64;
    if (nh < 32) nh = 32;
    vx0 = nx0; vy0 = ny0; lpx = nl; rpl = nr;
    if (nw != FW || nh != FH) {
        FW = nw; FH = nh;
        memset(fb, 0, sizeof fb);
        if (win) disp_resize(win, FW, FH);
    }
}

void whd_display_line(int line)
{
    if (line == 0) {                                   /* a new frame: the copper from COP1LC, sprites again */
        view();
        cop_jump(1);
        for (int n = 0; n < 8; n++) spr[n].state = 0;
    }
    cop_line(line);
    spr_dma(line);
    if (line >= vy0 && (line - vy0) * rpl < FH) render_line(line);
    else for (int i = 0; i < nev; i++) chip_write16(ev[i].reg, ev[i].val);   /* off the picture: the colours all the same */
}

static void poll_host(void)
{
    disp_event_t e;
    while (disp_poll(&e, 0)) {
        if (e.type == DE_CLOSE) whd_finish(0);
        if (whd_input_event(&e)) continue;
        if (e.type == DE_KEY && e.rawkey >= 0) whd_key(e.rawkey, e.down);
    }
}

void whd_display_frame(void)
{
    frame_no++;
    if (REG(0x100) & 4) { field ^= 1; g_beam_lof = !field; } else { field = 0; g_beam_lof = 1; }
    for (int i = 0; i < nshot; i++)
        if (frame_no == shot_frame[i] && !disp_save_bmp_rgb(shot_path[i], fb, FW, FH))
            fprintf(stderr, "ami68x: cannot write %s\n", shot_path[i]);
    if (win) {
        disp_present_rgb(win, fb, FW, FH);
        poll_host();
    }
    whd_input_frame(frame_no);
}

void whd_display_setup(void)
{
    R = chip_latch();
    g_chip_wr_hook = on_write;
    view();
    const char *s = getenv("AMI68X_WHDSHOT");
    while (s && *s && nshot < MAXSHOT) {                /* "frame:file.bmp,frame:file.bmp..." */
        char *end;
        shot_frame[nshot] = strtoull(s, &end, 10);
        if (*end != ':') break;
        const char *p = end + 1, *c = strchr(p, ',');
        size_t n = c ? (size_t)(c - p) : strlen(p);
        if (n >= sizeof shot_path[0]) n = sizeof shot_path[0] - 1;
        memcpy(shot_path[nshot], p, n);
        shot_path[nshot][n] = 0;
        nshot++;
        s = c ? c + 1 : p + n;
    }
    const char *nd = getenv("AMI68X_WHDNODISP");
    g_disp_scale = 1;                                  /* the frame is already in hires pixels and doubled lines */
    headless = (nd && *nd == '1') || !disp_init();
    if (!headless) {
        char title[256];
        snprintf(title, sizeof title, "%s", g_whd.s.name && *g_whd.s.name ? g_whd.s.name : "WHDLoad");
        win = disp_open(title, -1, -1, FW, FH, 0);
    }
}
