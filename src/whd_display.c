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
 * The frame shown covers lines $1C-$137 and lores positions $70-$1CF
 * (352 x 284, a little overscan around the standard 320 x 256), in hires
 * pixels and two rows a line: 704 x 568.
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

#define FW 704
#define FH 568
#define X0 0x70                       /* first lores position shown */
#define Y0 0x1C                       /* first line shown */
#define LINES 313

static uint32_t fb[FW * FH];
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
    while (cop_run && h < 226) {
        if (!(dmacon() & DMACON_EN) || !(dmacon() & COPEN)) break;
        if (cop_wait) {
            int t = h;
            while (t < 226 && !beam_ge(line, t, cop_ir1, cop_ir2)) t += 2;
            if (t >= 226) break;                       /* on the next line */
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
            if (nev < MAXEV && (reg >= 0x180 && reg < 0x1C0)) {   /* colours: at their place in the line */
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
    if (reg == 0x088) cop_jump(1);
    else if (reg == 0x08A) cop_jump(2);
    else if (reg >= 0x140 && reg < 0x180) {            /* sprites written by hand */
        spr_written((int)(reg - 0x140) / 8, (int)((reg - 0x140) / 2) & 3);
    }
}

/* ---- sprites ---- */
static void spr_written(int n, int which);

typedef struct {
    int vstart, vstop, hstart, attach;
    uint16_t da, db;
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
    s->attach = (ctl >> 7) & 1;
}

static void spr_written(int n, int which)
{
    if (n < 0 || n > 7) return;
    uint16_t pos = REG(0x140 + n * 8), ctl = REG(0x142 + n * 8);
    spr_ctl(n, pos, ctl);
    if (which == 1) spr[n].armed = 0;                  /* CTL: off */
    else if (which == 2) { spr[n].armed = 1; spr[n].da = REG(0x144 + n * 8); spr[n].db = REG(0x146 + n * 8); }
    else if (which == 3) spr[n].db = REG(0x146 + n * 8);
}

static uint32_t sprpt(int n) { return (uint32_t)REG(0x120 + n * 4) << 16 | (REG(0x122 + n * 4) & 0xFFFE); }
static void set_sprpt(int n, uint32_t p) { R[(0x120 + n * 4) / 2] = (uint16_t)(p >> 16); R[(0x122 + n * 4) / 2] = (uint16_t)p; }

static void spr_dma(int line)
{
    int on = (dmacon() & (DMACON_EN | SPREN)) == (DMACON_EN | SPREN);
    for (int n = 0; n < 8; n++) {
        spr_t *s = &spr[n];
        s->shown = 0;
        if (!on) { if (s->armed) s->shown = 1; continue; }
        if (line < 0x19 || s->state == 3) continue;
        uint32_t p = sprpt(n);
        if (s->state == 0) {                           /* control words */
            if (p >= CHIP_SIZE - 4) { s->state = 3; continue; }
            uint16_t pos = (uint16_t)rd16(p), ctl = (uint16_t)rd16(p + 2);
            set_sprpt(n, p + 4);
            R[(0x140 + n * 8) / 2] = pos; R[(0x142 + n * 8) / 2] = ctl;
            spr_ctl(n, pos, ctl);
            s->state = (pos == 0 && ctl == 0) ? 3 : 1;
            continue;                                  /* the control words take this line */
        }
        if (s->state == 1 && line == s->vstart) s->state = 2;
        if (s->state == 2) {
            if (line >= s->vstop) { s->state = 0; continue; }   /* the next control words, next line */
            p = sprpt(n);
            if (p >= CHIP_SIZE - 4) { s->state = 3; continue; }
            s->da = (uint16_t)rd16(p); s->db = (uint16_t)rd16(p + 2);
            set_sprpt(n, p + 4);
            s->shown = 1;
        }
    }
}

/* ---- Denise ---- */

static inline uint32_t rgb12(uint16_t c)
{
    uint32_t r = (c >> 8) & 15, g = (c >> 4) & 15, b = c & 15;
    return (r * 0x11) << 16 | (g * 0x11) << 8 | (b * 0x11);
}

static uint8_t pix[FW];                        /* playfield colour index by hires position */
static uint8_t pf1v[FW], pf2v[FW];             /* dual playfield: each one's index */
static uint8_t sp[FW];                         /* sprite colour (0: none), sprite pair << 5 */

static void render_line(int line)
{
    uint16_t con0 = REG(0x100), con1 = REG(0x102), con2 = REG(0x104);
    int bpu = (con0 >> 12) & 7, hires = (con0 >> 15) & 1, ham = (con0 >> 11) & 1, dpf = (con0 >> 10) & 1;
    if (bpu > 6) bpu = 6;
    uint16_t diwstrt = REG(0x08E), diwstop = REG(0x090);
    int vstart = diwstrt >> 8, vstop = (diwstop >> 8) | ((diwstop & 0x8000) ? 0 : 0x100);
    int hstart = diwstrt & 0xFF, hstop = (diwstop & 0xFF) | 0x100;
    int inwin = line >= vstart && line < vstop;
    memset(pix, 0, sizeof pix);
    memset(pf1v, 0, sizeof pf1v);
    memset(pf2v, 0, sizeof pf2v);
    /* bitplane DMA */
    if (inwin && bpu && (dmacon() & (DMACON_EN | BPLEN)) == (DMACON_EN | BPLEN)) {
        int ddfstrt = REG(0x092) & 0xFC, ddfstop = REG(0x094) & 0xFC;
        if (ddfstop < ddfstrt) ddfstop = ddfstrt;
        int words = hires ? (ddfstop - ddfstrt) / 4 + 2 : (ddfstop - ddfstrt) / 8 + 1;
        if (words > 64) words = 64;
        int first = hires ? ddfstrt * 2 + 9 : ddfstrt * 2 + 17;          /* lores position of the first pixel */
        for (int p = 0; p < bpu; p++) {
            uint32_t pt = (uint32_t)REG(0x0E0 + p * 4) << 16 | (REG(0x0E2 + p * 4) & 0xFFFE);
            int scroll = (p & 1) ? (con1 >> 4) & 15 : con1 & 15;           /* odd planes (1, 3, 5): PF1 */
            int x = (first + scroll - X0) * 2;                              /* hires position */
            for (int w = 0; w < words; w++) {
                uint16_t d = pt + (uint32_t)w * 2 < CHIP_SIZE ? (uint16_t)rd16(pt + (uint32_t)w * 2) : 0;
                for (int b = 0; b < 16; b++) {
                    if (d & (0x8000 >> b)) {
                        if (hires) { int hx = x + w * 16 + b; if (hx >= 0 && hx < FW) pix[hx] |= (uint8_t)(1 << p); }
                        else { int hx = x + (w * 16 + b) * 2; if (hx >= 0 && hx + 1 < FW) { pix[hx] |= (uint8_t)(1 << p); pix[hx + 1] |= (uint8_t)(1 << p); } }
                    }
                }
            }
            int16_t mod = (int16_t)REG((p & 1) ? 0x10A : 0x108);
            pt += (uint32_t)words * 2 + (uint32_t)(int32_t)mod;
            R[(0x0E0 + p * 4) / 2] = (uint16_t)(pt >> 16);
            R[(0x0E2 + p * 4) / 2] = (uint16_t)pt;
        }
    }
    /* the window: outside it, the background */
    int wl = (hstart - X0) * 2, wr = (hstop - X0) * 2;
    if (!inwin) { wl = 0; wr = 0; }
    for (int x = 0; x < FW; x++) if (x < wl || x >= wr) pix[x] = 0;
    if (dpf) for (int x = 0; x < FW; x++) {
        uint8_t v = pix[x];
        pf1v[x] = (uint8_t)((v & 1) | ((v >> 1) & 2) | ((v >> 2) & 4));
        pf2v[x] = (uint8_t)(((v >> 1) & 1) | ((v >> 2) & 2) | ((v >> 3) & 4));
    }
    /* sprites */
    memset(sp, 0, sizeof sp);
    int pf1p = con2 & 7, pf2p = (con2 >> 3) & 7;
    for (int n = 7; n >= 0; n--) {                     /* sprite 0 in front: drawn last */
        spr_t *s = &spr[n];
        if (!s->shown || (n & 1)) continue;
        spr_t *o = &spr[n + 1];
        int att = o->attach && o->shown;
        for (int b = 0; b < 16; b++) {
            int bit = 15 - b;
            int c = ((s->da >> bit) & 1) | (((s->db >> bit) & 1) << 1);
            int c2 = att ? ((o->da >> bit) & 1) | (((o->db >> bit) & 1) << 1) : 0;
            int col = att ? (c | c2 << 2) : c;
            if (!col && !att) {                         /* the odd sprite of the pair, on its own */
                int cc = o->shown ? ((o->da >> bit) & 1) | (((o->db >> bit) & 1) << 1) : 0;
                if (!cc) continue;
                col = 16 + (n / 2) * 4 + cc;
            } else if (!col) continue;
            else col = att ? 16 + col : 16 + (n / 2) * 4 + col;
            int hx = (s->hstart + 1 + b - X0) * 2;
            for (int k = 0; k < 2; k++)
                if (hx + k >= 0 && hx + k < FW && hx + k >= wl && hx + k < wr) sp[hx + k] = (uint8_t)(col | (n / 2) << 6);
        }
        if (!att && o->shown) {                         /* the odd sprite where the even one has nothing */
            for (int b = 0; b < 16; b++) {
                int bit = 15 - b;
                int cc = ((o->da >> bit) & 1) | (((o->db >> bit) & 1) << 1);
                int hx = (o->hstart + 1 + b - X0) * 2;
                for (int k = 0; k < 2 && cc; k++)
                    if (hx + k >= 0 && hx + k < FW && hx + k >= wl && hx + k < wr && !(sp[hx + k] & 0x3F))
                        sp[hx + k] = (uint8_t)((16 + (n / 2) * 4 + cc) | (n / 2) << 6);
            }
        }
    }
    /* colours, with the copper's writes at their place */
    uint32_t pal[64];
    uint16_t pal12[32];
    for (int i = 0; i < 32; i++) { pal12[i] = REG(0x180 + i * 2); pal[i] = rgb12(pal12[i]); }
    int e = 0;
    int rows = 2, row0 = (line - Y0) * 2;
    if (con0 & 4) { rows = 1; row0 = (line - Y0) * 2 + field; }   /* interlace */
    uint32_t *out = row0 >= 0 && row0 < FH ? fb + (size_t)row0 * FW : NULL;
    uint32_t hold = pal[0];
    for (int x = 0; x < FW; x++) {
        int hpos = (X0 * 2 + x) / 4;                    /* colour clock of this hires pixel */
        while (e < nev && ev[e].h <= hpos) { chip_write16(ev[e].reg, ev[e].val); pal12[(ev[e].reg - 0x180) / 2] = ev[e].val; pal[(ev[e].reg - 0x180) / 2] = rgb12(ev[e].val); e++; }
        if (!out) continue;
        uint8_t v = pix[x];
        uint32_t c;
        int front_pf = 0;                              /* the playfield's priority code (where sprites go) */
        if (dpf) {
            int a = pf1v[x], b = pf2v[x];
            int pf2first = (con2 >> 6) & 1;
            if (a && (!b || !pf2first)) { c = pal[a]; front_pf = pf1p; }
            else if (b) { c = pal[8 + b]; front_pf = pf2p; }
            else c = pal[0];
            if (!a && !b) front_pf = 8;
        } else if (ham && bpu >= 5) {
            int ctl = (v >> 4) & 3, d = v & 15;
            if (x < wl || x >= wr) hold = pal[0];
            if (ctl == 0) hold = pal[d];
            else if (ctl == 1) hold = (hold & 0xFFFF00) | (uint32_t)(d * 0x11);
            else if (ctl == 2) hold = (hold & 0x00FFFF) | (uint32_t)(d * 0x11) << 16;
            else hold = (hold & 0xFF00FF) | (uint32_t)(d * 0x11) << 8;
            c = hold;
            front_pf = v ? pf2p : 8;
        } else if (bpu == 6 && v >= 32) {
            c = rgb12((uint16_t)((pal12[v - 32] >> 1) & 0x777));   /* extra half-brite: each 4-bit level halved */
            front_pf = pf2p;
        } else {
            c = pal[v & 31];
            front_pf = v ? pf2p : 8;
        }
        uint8_t s = sp[x];
        if (s & 0x3F) {
            int pair = s >> 6;
            if (front_pf == 8 || pair < front_pf) c = pal[s & 0x3F];
        }
        out[x] = c;
        if (rows == 2) out[x + FW] = c;
    }
    while (e < nev) { chip_write16(ev[e].reg, ev[e].val); e++; }
}

/* ---- the frame ---- */

void whd_display_line(int line)
{
    if (line == 0) {                                   /* a new frame: the copper from COP1LC, sprites again */
        cop_jump(1);
        for (int n = 0; n < 8; n++) spr[n].state = 0;
    }
    cop_line(line);
    spr_dma(line);
    if (line >= Y0 && line < Y0 + FH / 2) render_line(line);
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
