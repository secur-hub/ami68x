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
#include <math.h>
#include <time.h>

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

/* the game's picture in the frame: where the display window shows
 * bitplanes, this frame, in the last 100 frames so far and in the 100
 * before. Fit=Zoom and Stretch show their union: it grows at once, and
 * shrinks only when a smaller picture has stayed for 100 to 200 frames, or
 * at once where nobody can see it move (box_scene) */
typedef struct { int x0, y0, x1, y1; } box_t;
static box_t bb_now = { 1 << 30, 1 << 30, 0, 0 }, bb_win = { 1 << 30, 1 << 30, 0, 0 }, bb_prev = { 1 << 30, 1 << 30, 0, 0 };
static int fb_rpl = 2;                /* the frame's rows a line: 1 interlaced */

static void box_add(box_t *b, const box_t *a)
{
    if (a->x0 < b->x0) b->x0 = a->x0;
    if (a->y0 < b->y0) b->y0 = a->y0;
    if (a->x1 > b->x1) b->x1 = a->x1;
    if (a->y1 > b->y1) b->y1 = a->y1;
}

static void box_clear(box_t *b) { b->x0 = b->y0 = 1 << 30; b->x1 = b->y1 = 0; }

/* A new scene: the pictures before it no longer count, so the next one fits
 * from its first frame and does not settle a few seconds later. It is one
 * when the frame is a single colour (between two screens, before a fade in),
 * or when a picture that had kept its size for a while gets another one and
 * most of what it shows is different too. 1: a single colour, whose size
 * does not count for the next frames. */
static int box_scene(void)
{
    enum { NX = 32, NY = 24 };
    static uint32_t was[NX * NY];
    static box_t last;
    static int still;                              /* frames the picture has kept its size */
    int diff = 0, one = 1;
    for (int y = 0; y < NY; y++)
        for (int x = 0; x < NX; x++) {
            uint32_t c = fb[(size_t)((2 * y + 1) * FH / (2 * NY)) * (size_t)FW + (size_t)((2 * x + 1) * FW / (2 * NX))], *w = &was[y * NX + x];
            if (c != *w) diff++;
            if (c != fb[0]) one = 0;
            *w = c;
        }
    for (int i = 1; one && i < FW * FH; i++) if (fb[i] != fb[0]) one = 0;
    int same = !memcmp(&last, &bb_now, sizeof last);
    int by = same || !bb_now.x1 || !last.x1 ? 0 : abs(last.x0 - bb_now.x0) + abs(last.y0 - bb_now.y0) + abs(last.x1 - bb_now.x1) + abs(last.y1 - bb_now.y1);
    if (one || (by >= 16 && still >= 10 && diff > NX * NY / 3)) { box_clear(&bb_win); box_clear(&bb_prev); }
    still = same ? still + 1 : 0;
    last = bb_now;
    return one;
}

static box_t box_shown(void)
{
    box_t c = bb_prev;
    box_add(&c, &bb_win);
    box_add(&c, &bb_now);
    return c;
}

/* the filter and the part shown, before each present */
static void video_set(void)
{
    if (!win) return;
    box_t c = box_shown();
    int cw = c.x1 - c.x0, ch = c.y1 - c.y0;
    if (!g_whd.fit || cw < 64 || ch < 32) disp_video(win, g_whd.filter, 0, 0, 0, 0, 0, fb_rpl);
    else disp_video(win, g_whd.filter, g_whd.fit == 2, c.x0, c.y0, cw, ch, fb_rpl);
}

/* that picture made smaller, to fit in mw x mh (a saved state's): each pixel
 * the average of the ones it stands for */
uint32_t *whd_display_thumb(int mw, int mh, int *tw, int *th)
{
    box_t c = box_shown();
    if (c.x0 < 0) c.x0 = 0;
    if (c.y0 < 0) c.y0 = 0;
    if (c.x1 > FW) c.x1 = FW;
    if (c.y1 > FH) c.y1 = FH;
    if (!g_whd.fit || c.x1 - c.x0 < 64 || c.y1 - c.y0 < 32) { c.x0 = c.y0 = 0; c.x1 = FW; c.y1 = FH; }
    int w = c.x1 - c.x0, h = c.y1 - c.y0;
    *tw = mw; *th = h * mw / w;
    if (*th > mh) { *th = mh; *tw = w * mh / h; }
    if (*tw < 1) *tw = 1;
    if (*th < 1) *th = 1;
    uint32_t *o = malloc((size_t)*tw * (size_t)*th * 4);
    for (int y = 0; o && y < *th; y++)
        for (int x = 0; x < *tw; x++) {
            int x0 = x * w / *tw, x1 = (x + 1) * w / *tw, y0 = y * h / *th, y1 = (y + 1) * h / *th;
            uint32_t r = 0, g = 0, b = 0, n = 0;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            for (int j = y0; j < y1; j++)
                for (int i = x0; i < x1; i++, n++) {
                    uint32_t p = fb[(size_t)(c.y0 + j) * (size_t)FW + (size_t)(c.x0 + i)];
                    r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255;
                }
            o[y * *tw + x] = (r / n) << 16 | (g / n) << 8 | b / n;
        }
    return o;
}

/* the pace of the picture. The window waits for the vertical blank; its
 * refresh is measured (measure). When it is the game's frame rate, or two to
 * four times it (within 0.8%: 50 Hz for PAL, 60 Hz for NTSC, 100 Hz...), the
 * display keeps time: each frame is shown lock_k times and the emulation
 * follows the refresh, so every frame stays on the screen as long as the
 * others and scrolling is smooth (the sound follows on its own, whd_paula.c).
 * At another rate (a PAL game on a 60 Hz display) the clock keeps time and a
 * frame goes to the next refresh: one in six is shown twice. With Blend, the
 * two last frames are blended at each refresh by where it falls between them.
 * Full screen (FullScreen, F12, Alt+Return) takes a display mode at the
 * game's rate if the display has one: the real cure on a 60 Hz display. */
static int vs_ok;                     /* the presents wait for the vertical blank */
static double disp_hz;                /* the refresh, measured (0: unknown) */
static int lock_k;                    /* the display keeps time, each frame shown lock_k times (0: the clock) */
static double plan_emu;               /* the frame rate the plan was made for */
static int nolock;                    /* AMI68X_WHDVSYNC=0, or the presents stopped waiting */
static int nolock_auto;               /* the latter: measured again when the window comes back */
static int quick;                     /* presents in a row that did not wait */
static int64_t last_pres;
static uint64_t vb_missed;            /* locked: refreshes the emulation was too slow for */
static uint32_t *bl_prev, *bl_cur;    /* Blend: the two last frames */
static int bl_w, bl_h;
static uint32_t *bl_out;
static int64_t waited;                /* ns spent in presents (the vertical blank), for AMI68X_WHDSTATS */

int64_t whd_display_waited(void) { int64_t w = waited; waited = 0; return w; }

/* tests: AMI68X_WHDFAKEVSYNC=hz, a display of that refresh without one (each
 * present waits for its next refresh); AMI68X_WHDPRESLOG=file, a line a
 * present: the host ms and the frame shown (with Blend, the newer frame and
 * its weight) */
static double fake_hz;
static int64_t fake_t0;
static FILE *pres_log;
static int64_t pres_t0;

static void show(const uint32_t *p, int w, int h, uint64_t frame, int weight)
{
    if (win) { video_set(); disp_present_rgb(win, p, w, h); }
    if (fake_hz > 0) {
        int64_t per = (int64_t)(1e9 / fake_hz), now = whd_host_ns();
        whd_sleep_until(fake_t0 + ((now - fake_t0) / per + 1) * per);
    }
    if (pres_log) fprintf(pres_log, "%.3f %llu %d\n", (whd_host_ns() - pres_t0) / 1e6, (unsigned long long)frame, weight);
}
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
static uint32_t ev_src[MAXEV];                 /* the address of each one's copper MOVE (SteadyColors) */
static uint32_t cur_src;                       /* the copper MOVE being applied now, 0 the CPU */
/* the bitplane registers the copper writes after the line's fetch is over:
 * for the next line (the line's own fetch and modulos do not see them) */
#define MAXLATE 64
static struct { uint16_t reg, val; uint32_t src; } late[MAXLATE];
static int nlate;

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

/* the colour clock at which the line's bitplane fetch is over: the block
 * DDFSTOP falls in and one more (as render_line fetches) */
static int fetch_end(void)
{
    int ddfstrt = REG(0x092) & 0xFC, ddfstop = REG(0x094) & 0xFC;
    if (ddfstop < ddfstrt) ddfstop = ddfstrt;
    uint16_t con0 = REG(0x100);
    int res = (con0 & 0x40) ? 2 : (con0 >> 15) & 1;
    int fm = g_whd.aga ? REG(0x1FC) & 3 : 0, fw = fm == 0 ? 1 : fm == 3 ? 4 : 2;
    int blk = 8 * fw >> res; if (blk < 8) blk = 8;
    return ddfstrt + ((ddfstop - ddfstrt + blk - 1) / blk + 1) * blk;
}

static int bitplane_reg(uint16_t reg)
{
    return (reg >= 0x0E0 && reg < 0x100) || reg == 0x100 || reg == 0x102 || reg == 0x104 ||
           reg == 0x108 || reg == 0x10A || reg == 0x092 || reg == 0x094;
}

/* The colour clocks the bitplanes take from the copper on this line: the
 * copper reads on odd clocks, and inside the fetch (from DDFSTRT's odd
 * clock to its end, on the lines of the window, with BPLEN) the planes
 * have some of them. The fetch goes in units of 8 clocks (lores: planes 8
 * 4 6 2 7 3 5 1), 4 (hires: 4 2 3 1) or 2 (super hires: 2 1); the copper's
 * clocks are the unit's 0, 2, 4, 6: lores planes 8, 6, 7 and 5, hires 4
 * and 3, super hires 2 (the HRM's DMA time slot allocation). AGA's wider
 * fetches (FMODE) have the unit at the start of a block 2 or 4 times as
 * long. So with 5 lores planes a MOVE takes 5.3 clocks instead of 4 on
 * average: a copper list that counts on it (Superfrog: its WAIT for a line
 * past 255 is read when line 256 has started, and the picture does not
 * wrap on the screen) does what it does on the chip. */
static struct { int on, strt, end, blk, seq, mask; } cop_bpl;

static void cop_bpl_setup(int line)
{
    uint16_t con0 = REG(0x100), diwstrt = REG(0x08E), diwstop = REG(0x090), dh = REG(0x1E4);
    int vstart = diwstrt >> 8, vstop = (diwstop >> 8) | ((diwstop & 0x8000) ? 0 : 0x100);
    if (diwhigh_on) { vstart = (diwstrt >> 8) | (dh & 7) << 8; vstop = (diwstop >> 8) | ((dh >> 8) & 7) << 8; }
    int bpu = (con0 >> 12) & 7;
    if (g_whd.aga && (con0 & 0x10)) bpu = 8;
    int res = (con0 & 0x40) ? 2 : (con0 >> 15) & 1;
    int fm = g_whd.aga ? REG(0x1FC) & 3 : 0, fw = fm == 0 ? 1 : fm == 3 ? 4 : 2;
    cop_bpl.on = line >= vstart && line < vstop && bpu && (dmacon() & (DMACON_EN | BPLEN)) == (DMACON_EN | BPLEN);
    cop_bpl.strt = (REG(0x092) & 0xFC) | 1;
    cop_bpl.end = fetch_end();
    cop_bpl.seq = res == 0 ? 8 : res == 1 ? 4 : 2;
    cop_bpl.blk = cop_bpl.seq * fw;
    int m = 0;                                     /* the unit's clocks taken from the copper */
    if (res == 0) { if (bpu >= 8) m |= 1 << 0; if (bpu >= 6) m |= 1 << 2; if (bpu >= 7) m |= 1 << 4; if (bpu >= 5) m |= 1 << 6; }
    else if (res == 1) { if (bpu >= 4) m |= 1 << 0; if (bpu >= 3) m |= 1 << 2; }
    else if (bpu >= 2) m |= 1 << 0;
    cop_bpl.mask = m;
}

/* the bus the bitplanes take, for the blitter's time (whd_chips.c): with the
 * registers as they are now */
void whd_display_bus(whd_bplbus_t *b)
{
    uint16_t con0 = REG(0x100), diwstrt = REG(0x08E), diwstop = REG(0x090), dh = REG(0x1E4);
    int res = (con0 & 0x40) ? 2 : (con0 >> 15) & 1;
    int fm = g_whd.aga ? REG(0x1FC) & 3 : 0, fw = fm == 0 ? 1 : fm == 3 ? 4 : 2;
    b->v0 = diwstrt >> 8; b->v1 = (diwstop >> 8) | ((diwstop & 0x8000) ? 0 : 0x100);
    if (diwhigh_on) { b->v0 = (diwstrt >> 8) | (dh & 7) << 8; b->v1 = (diwstop >> 8) | ((dh >> 8) & 7) << 8; }
    int bpu = (con0 >> 12) & 7;
    if (g_whd.aga && (con0 & 0x10)) bpu = 8;
    if (!g_whd.aga && bpu > 6) bpu = 6;
    if ((dmacon() & (DMACON_EN | BPLEN)) != (DMACON_EN | BPLEN)) bpu = 0;
    b->h0 = REG(0x092) & 0xFC; b->h1 = fetch_end();
    if (b->h0 < 0x18) b->h0 = 0x18;                    /* the chip's limits: some of each line is always free */
    if (b->h1 > 0xE0) b->h1 = 0xE0;
    b->num = bpu; b->den = (8 >> res) * fw;            /* each plane once in a unit of 8, 4 or 2 clocks, more with FMODE */
    if (b->num > b->den) b->num = b->den;
}

/* the first odd colour clock from h the copper can use */
static int cop_slot(int h)
{
    if (!(h & 1)) h++;
    if (!cop_bpl.on || !cop_bpl.mask) return h;
    for (int k = 0; k < 64 && h >= cop_bpl.strt && h < cop_bpl.end; k++) {
        int o = (h - cop_bpl.strt) % cop_bpl.blk;
        if (o >= cop_bpl.seq || !(cop_bpl.mask >> o & 1)) break;
        h += 2;
    }
    return h;
}

static void cop_line(int line)
{
    int h = 0;
    nev = 0;
    nlate = 0;
    int fend = fetch_end();
    int hend = (int)g_whd_line_cc - 1;
    cop_bpl_setup(line);
    while (cop_run && h < hend) {
        if (!(dmacon() & DMACON_EN) || !(dmacon() & COPEN)) break;
        if (cop_wait) {
            int ve = ((cop_ir2 >> 8) & 0x7F) | 0x80;
            if ((line & ve) < ((cop_ir1 >> 8) & ve)) break;   /* a line further down: not on this one, wherever the beam is */
            int t = cop_slot(h);
            while (t < hend && !beam_ge(line, t, cop_ir1, cop_ir2)) t = cop_slot(t + 2);
            if (t >= hend) break;                      /* on the next line */
            h = t + 2;
            cop_wait = 0;
            continue;
        }
        if (cop_pc >= CHIP_SIZE - 4) { cop_run = 0; break; }
        int h1 = cop_slot(h), h2 = cop_slot(h1 + 2);   /* the instruction's two words */
        if (h2 > hend) break;                          /* not read on this line: on the next */
        cop_ir1 = (uint16_t)rd16(cop_pc);
        cop_ir2 = (uint16_t)rd16(cop_pc + 2);
        cop_pc += 4;
        if (!(cop_ir1 & 1)) {                          /* MOVE */
            uint16_t reg = cop_ir1 & 0x1FE;
            if (reg < 0x40 || (reg < 0x80 && !(REG(0x02E) & 2))) { cop_run = 0; break; }   /* not allowed: it stops */
            h = h1;
            if (reg == 0x088) { cop_jump(1); h = h2 + 2; continue; }
            if (reg == 0x08A) { cop_jump(2); h = h2 + 2; continue; }
            if (nev < MAXEV && ((reg >= 0x180 && reg < 0x1C0) || (reg == 0x106 && g_whd.aga))) {   /* colours (and AGA's bank): at their place */
                ev[nev].h = h; ev[nev].reg = reg; ev[nev].val = cop_ir2; ev_src[nev] = cop_pc - 4; nev++;
            } else if (h >= fend && nlate < MAXLATE && bitplane_reg(reg)) {   /* after the fetch: for the next line */
                late[nlate].reg = reg; late[nlate].val = cop_ir2; late[nlate].src = cop_pc - 4; nlate++;
            } else { cur_src = cop_pc - 4; chip_write16(reg, cop_ir2); cur_src = 0; }
            h = h2 + 2;
        } else if (!(cop_ir2 & 1)) {                   /* WAIT */
            if ((cop_ir1 == 0xFFFF && cop_ir2 == 0xFFFE)) { cop_run = 0; break; }   /* the end of the list */
            cop_wait = 1;
            h = h2 + 4;
        } else {                                       /* SKIP */
            if (beam_ge(line, h1, cop_ir1, cop_ir2)) cop_pc += 4;
            h = h2 + 4;
        }
    }
}

/* a copper write at its place in the line: the colours know which MOVE */
static void ev_apply(int e)
{
    cur_src = ev_src[e];
    chip_write16(ev[e].reg, ev[e].val);
    cur_src = 0;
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
    /* POS/CTL written (the copper reusing a sprite lower down, Superfrog):
     * the DMA compares the new vertical start, from the pointer as it is */
    if (which <= 1) spr[n].state = 1;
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

/* SteadyColors (an option, a button on the bar). On an Amiga the sprites'
 * colours are the registers 16-31, the same as the playfield's colours
 * 16-31 with five bitplanes. A game can cycle one of them for its pointer
 * and use it in the pictures too: The Secret of Monkey Island writes
 * COLOR17 at each frame with its crosshair's colour (white, white, grey,
 * dark grey), over the room's colour 1 (black or dark blue), so in every
 * room the pixels of that colour pulse with the pointer, as on an Amiga.
 * With SteadyColors the picture keeps, for such a register, its last value
 * that is not of the cycle, the sprites still see the cycle. A value is of
 * the cycle once the register went back to it twice, each time within 100
 * frames of leaving it. The register is followed apart for each copper
 * MOVE that writes it (a list can write it more than once a frame, as
 * Monkey Island's do) and for the CPU. Not with AGA. */
#define STEADY_SLOTS 64
#define STEADY_VALS 8
static struct steady_slot {
    uint32_t src;                              /* the copper MOVE's address, 0 the CPU */
    int n;                                     /* the register, 16-31 (0: free) */
    uint16_t last, pf;                         /* what it holds, what the picture shows */
    int nv;
    struct { uint16_t v; uint64_t left; int back; } val[STEADY_VALS];
} steady[STEADY_SLOTS];
static int steady_next;                        /* the slot taken next when all are used */
static int steady_seen;                        /* a register cycled: the bar shows the button */
static uint32_t pfpal[32];                     /* the playfield's colours (16-31 may differ from the sprites') */
static uint16_t pf12[32];
static void toolbar(void);

static int steady_val(struct steady_slot *s, uint16_t v)
{
    for (int i = 0; i < s->nv; i++) if (s->val[i].v == v) return i;
    int i = s->nv;
    if (i == STEADY_VALS) {                    /* full: the value that came back least */
        i = 0;
        for (int k = 1; k < STEADY_VALS; k++) if (s->val[k].back < s->val[i].back) i = k;
    } else s->nv++;
    s->val[i].v = v; s->val[i].left = 0; s->val[i].back = 0;
    return i;
}

static uint16_t steady_write(int n, uint16_t v)
{
    struct steady_slot *s = NULL;
    for (int i = 0; i < STEADY_SLOTS && !s; i++) if (steady[i].n == n && steady[i].src == cur_src) s = &steady[i];
    if (!s) {
        for (int i = 0; i < STEADY_SLOTS && !s; i++) if (!steady[i].n) s = &steady[i];
        if (!s) { s = &steady[steady_next]; steady_next = (steady_next + 1) % STEADY_SLOTS; }
        memset(s, 0, sizeof *s);
        s->src = cur_src; s->n = n; s->last = s->pf = v;
        steady_val(s, v);
    } else if (v != s->last) {
        s->val[steady_val(s, s->last)].left = frame_no;
        int k = steady_val(s, v);
        if (s->val[k].left && frame_no - s->val[k].left <= 100 && ++s->val[k].back == 2 && !steady_seen) {
            steady_seen = 1;                   /* the first cycle: the bar shows the button */
            if (g_whd.trace) fprintf(stderr, "[whd] frame %llu: COLOR%02d cycles (SteadyColors)\n", (unsigned long long)frame_no, n);
            toolbar();
        }
        s->last = v;
    }
    if (s->val[steady_val(s, v)].back < 2) s->pf = v;
    else {                                     /* of the cycle: the picture keeps the last value that is not */
        int pk = -1, best = -1;
        for (int i = 0; i < s->nv; i++) if (s->val[i].v == s->pf) pk = i;
        if (pk < 0 || s->val[pk].back >= 2) {
            for (int i = 0; i < s->nv; i++)
                if (s->val[i].back < 2 && s->val[i].left && (best < 0 || s->val[i].left > s->val[best].left)) best = i;
            if (best >= 0) s->pf = s->val[best].v;
        }
    }
    return g_whd.steady ? s->pf : v;
}

static void pal_write(int n, uint16_t v)
{
    if (!g_whd.aga) {
        pal12[n] = v; cpal[n] = rgb12(v);
        uint16_t p = n >= 16 ? steady_write(n, v) : v;
        pf12[n] = p; pfpal[n] = rgb12(p);
        return;
    }
    uint16_t c3 = REG(0x106);
    int i = ((c3 >> 13) & 7) * 32 + n;
    uint32_t r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15;
    if (c3 & 0x200) cpal[i] = (cpal[i] & 0xF0F0F0) | r << 16 | g << 8 | b;
    else cpal[i] = rgb12(v);
    if (i < 32 && !(c3 & 0x200)) pal12[i] = v;
}

#define PIXM 64                                /* room for a word of a plane across either edge (64 pixels at most) */
static uint8_t pixbuf[PIXM + FWMAX + PIXM];
static uint8_t *const pix = pixbuf + PIXM;     /* playfield colour index by picture pixel */
static uint8_t pf1v[FWMAX], pf2v[FWMAX];       /* dual playfield: each one's index */
static uint8_t spc[FWMAX];                     /* sprite colour index (0: none) */
static int8_t spp[FWMAX];                      /* its pair (priority), -1: none */

/* eight pixels of a plane as bytes 0 or 1, in the picture's order: each one
 * picture pixel wide, 2 or 4, or (super hires at 15 kHz) every other one */
static uint64_t px1[256], px2[256][2], px4[256][4];
static uint32_t px0[256];
static uint8_t dpf1[256], dpf2[256];           /* dual playfield: a pixel's index in each playfield */

static void px_tables(void)
{
    for (int d = 0; d < 256; d++) {
        uint8_t b[32];
        for (int w = 0; w < 3; w++) {
            for (int i = 0; i < 8 << w; i++) b[i] = (uint8_t)((d >> (7 - (i >> w))) & 1);
            memcpy(w == 0 ? (void *)&px1[d] : w == 1 ? (void *)px2[d] : (void *)px4[d], b, (size_t)8 << w);
        }
        for (int i = 0; i < 4; i++) b[i] = (uint8_t)((d >> (7 - 2 * i)) & 1);
        memcpy(&px0[d], b, 4);
        dpf1[d] = (uint8_t)((d & 1) | ((d >> 1) & 2) | ((d >> 2) & 4) | ((d >> 3) & 8));
        dpf2[d] = (uint8_t)(((d >> 1) & 1) | ((d >> 2) & 2) | ((d >> 3) & 4) | ((d >> 4) & 8));
    }
}

static inline void or64(uint8_t *at, uint64_t v) { uint64_t o; memcpy(&o, at, 8); o |= v; memcpy(at, &o, 8); }

/* a word of plane p at picture pixel 'at': its set pixels' bit p */
static inline void plane_word(uint8_t *at, uint16_t d, int p, int pw)
{
    int hi = d >> 8, lo = d & 0xFF;                /* the bytes are 0 or 1: << p stays inside each */
    if (pw == 2) {
        or64(at, px2[hi][0] << p); or64(at + 8, px2[hi][1] << p);
        or64(at + 16, px2[lo][0] << p); or64(at + 24, px2[lo][1] << p);
    } else if (pw == 1) {
        or64(at, px1[hi] << p); or64(at + 8, px1[lo] << p);
    } else if (pw == 4) {
        for (int k = 0; k < 4; k++) { or64(at + 8 * k, px4[hi][k] << p); or64(at + 32 + 8 * k, px4[lo][k] << p); }
    } else or64(at, ((uint64_t)px0[lo] << 32 | px0[hi]) << p);
}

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
    int data0 = 0, data1 = FW;                         /* the picture positions the bitplanes' data reach */
    memset(pixbuf, 0, sizeof pixbuf);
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
        /* AGA: with fetches of 2 or 4 words the data come out only at every
         * whole fetch (32 or 64 lores pixels), counted from DDFSTRT $38's
         * place: a fetch from $30 with FMODE 1 shows 16 pixels later than it
         * could, at $38's place (the panel of Oscar) */
        int unit = 16 * fw >> res;                      /* lores pixels a fetch */
        int late = fw > 1 ? (129 - first) & (unit - 1) : 0;
        data0 = (first + late - vx0) * lpx;
        data1 = data0 + (words * 16 * lpx >> res) + ((con1 & 0xFF) ? 15 * lpx : 0);
        int blitting = whd_blit_line(line, ddfstrt, fetch_end());     /* a blit going on: the words it has not got to yet */
        for (int p = 0; p < bpu; p++) {
            uint32_t pt = (uint32_t)REG(0x0E0 + p * 4) << 16 | (REG(0x0E2 + p * 4) & 0xFFFE);
            int scroll = (p & 1) ? (con1 >> 4) & 15 : con1 & 15;           /* odd planes (1, 3, 5, 7): PF1 */
            if (aga) {                                  /* AGA: up to 64 pixels, but no more than a fetch unit */
                scroll |= ((p & 1) ? (con1 >> 14) & 3 : (con1 >> 10) & 3) << 4;
                scroll = (scroll + late) & ((unit < 16 ? 16 : unit) - 1);   /* FMODE 1 lores is 32, so 47 is 15 */
            }
            int x = (first + scroll - vx0) * lpx;                           /* picture position */
            int pw = lpx >> res;                       /* picture pixels a pixel: 0 = one in two (super hires at 15 kHz) */
            int wpx = pw ? 16 * pw : 8;                /* picture pixels a word; only the words that touch the picture */
            for (int w = x <= -wpx ? -x / wpx : 0; w < words && x + w * wpx < FW; w++) {
                uint16_t d = pt + (uint32_t)w * 2 < CHIP_SIZE ? (uint16_t)rd16(pt + (uint32_t)w * 2) : 0;
                if (blitting) d = whd_blit_seen(pt + (uint32_t)w * 2, d, w, words);
                if (d) plane_word(pix + x + w * wpx, d, p, pw);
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
    int il = wl < 0 ? 0 : wl > FW ? FW : wl, ir = wr < il ? il : wr > FW ? FW : wr;   /* the same, in the picture: [il, ir) */
    memset(pix, 0, (size_t)il);
    memset(pix + ir, 0, (size_t)(FW - ir));
    if (dpf) for (int x = 0; x < FW; x++) { pf1v[x] = dpf1[pix[x]]; pf2v[x] = dpf2[pix[x]]; }
    /* sprites: even ones' colours from BPLCON4 ESPRM, odd and attached ones' from OSPRM (16 and 16 but on AGA) */
    int sa = FW, sb = 0;                               /* where there are sprites */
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
                    if (hx + q >= 0 && hx + q < FW) {
                        spc[hx + q] = (uint8_t)col; spp[hx + q] = (int8_t)pair;
                        if (hx + q < sa) sa = hx + q;
                        if (hx + q >= sb) sb = hx + q + 1;
                    }
            }
        }
    }
    /* colours, with the copper's writes at their place */
    int e = 0;
    int rows = rpl, row0 = (line - vy0) * rpl;
    if ((con0 & 4) && rpl == 2) { rows = 1; row0 += field; }   /* interlace */
    uint32_t *out = row0 >= 0 && row0 < FH ? fb + (size_t)row0 * FW : NULL;
    fb_rpl = rows;
    if (out && inwin && bpu && wl < wr && (dmacon() & (DMACON_EN | BPLEN)) == (DMACON_EN | BPLEN)) {
        /* the window, but only where there are data: Toki's is 32 pixels wider than its picture, at the left */
        int bl = data0 > wl ? data0 : wl, br = data1 < wr ? data1 : wr;
        box_t b = { bl < 0 ? 0 : bl, row0 & ~1, br > FW ? FW : br, (row0 & ~1) + 2 };
        if (rpl == 1) { b.y0 = row0; b.y1 = row0 + 1; }
        if (b.y1 > FH) b.y1 = FH;
        if (b.x0 < b.x1) box_add(&bb_now, &b);
    }
    uint32_t hold = cpal[0];
    int pf2of = 8, bplam = 0, killehb = 0;
    if (aga) {
        static const int off[8] = { 0, 2, 4, 8, 16, 32, 64, 128 };
        pf2of = off[(con3 >> 10) & 7]; bplam = con4 >> 8; killehb = (con2 >> 9) & 1;
    }
    /* a stretch at a time: up to the next copper write or the window's edge
     * nothing changes but the pixels */
    int pf2first = (con2 >> 6) & 1;
    enum { M_DPF, M_HAM8, M_HAM6, M_EHB, M_PLAIN } mode =
        dpf ? M_DPF : ham && bpu == 8 && aga ? M_HAM8 : ham && bpu >= 5 ? M_HAM6 : bpu == 6 && !killehb ? M_EHB : M_PLAIN;
    for (int x = 0, end; out && x < FW; x = end) {
        /* the writes up to this pixel's colour clock, (vx0 * lpx + x) / (2 * lpx) */
        while (e < nev && (2 * ev[e].h - vx0) * lpx <= x) { ev_apply(e); e++; }
        end = FW;
        if (e < nev && (2 * ev[e].h - vx0) * lpx < end) end = (2 * ev[e].h - vx0) * lpx;
        int border = x < il || x >= ir;
        if (x < il) { if (end > il) end = il; }
        else if (x < ir && end > ir) end = ir;
        if (border) {                                  /* COLOR00 (no BPLAM there, but with HAM and under 5 planes) */
            uint32_t c = mode == M_PLAIN && ham && aga ? cpal[bplam] : cpal[0];
            hold = cpal[0];
            if (ecsena && (con3 & 0x20)) c = 0;        /* BRDRBLNK: the border black */
            for (int i = x; i < end; i++) out[i] = c;
        } else switch (mode) {
        case M_DPF: {
            const uint32_t *pal = aga ? cpal : pfpal;
            int m = aga ? 255 : 31;
            for (int i = x; i < end; i++) {
                int a = pf1v[i], b = pf2v[i];
                out[i] = a && (!b || !pf2first) ? pal[a] : b ? pal[(b + pf2of) & m] : cpal[0];
            }
            break;
        }
        case M_HAM8:                                   /* planes 1-2 the control, 3-8 six bits */
            for (int i = x; i < end; i++) {
                int ctl = pix[i] & 3, d = pix[i] >> 2;
                if (ctl == 0) hold = cpal[d];
                else if (ctl == 1) hold = (hold & 0xFFFF03) | (uint32_t)(d << 2);
                else if (ctl == 2) hold = (hold & 0x03FFFF) | (uint32_t)(d << 2) << 16;
                else hold = (hold & 0xFF03FF) | (uint32_t)(d << 2) << 8;
                out[i] = hold;
            }
            break;
        case M_HAM6:
            for (int i = x; i < end; i++) {
                int ctl = (pix[i] >> 4) & 3, d = pix[i] & 15;
                if (ctl == 0) hold = cpal[d];
                else if (ctl == 1) hold = (hold & 0xFFFF00) | (uint32_t)(d * 0x11);
                else if (ctl == 2) hold = (hold & 0x00FFFF) | (uint32_t)(d * 0x11) << 16;
                else hold = (hold & 0xFF00FF) | (uint32_t)(d * 0x11) << 8;
                out[i] = hold;
            }
            break;
        case M_EHB:                                    /* extra half-brite: each level halved */
            for (int i = x; i < end; i++) {
                int v = pix[i];
                if (v < 32) out[i] = aga ? cpal[v ^ bplam] : pfpal[v];
                else out[i] = aga ? (cpal[(v ^ bplam) & 31] >> 1) & 0x7F7F7F : (pfpal[v - 32] >> 1) & 0x777777;
            }
            break;
        case M_PLAIN:
            if (aga) for (int i = x; i < end; i++) out[i] = cpal[pix[i] ^ bplam];
            else for (int i = x; i < end; i++) out[i] = pfpal[pix[i] & 31];
            break;
        }
        /* sprites: in the border only with BRDSPRT (and ECSENA), as the copper has them now */
        if (sa < sb && (!border || ((R[0x100 / 2] & 1) && (R[0x106 / 2] & 2))))
            for (int i = x > sa ? x : sa; i < end && i < sb; i++) {
                if (spp[i] < 0) continue;
                int pf;                                /* the playfield's priority code (where sprites go) */
                if (dpf) pf = pf1v[i] && (!pf2v[i] || !pf2first) ? pf1p : pf2v[i] ? pf2p : 8;
                else pf = pix[i] ? pf2p : 8;
                if (pf == 8 || spp[i] < pf) out[i] = cpal[spc[i]];
            }
    }
    if (out && rows == 2) memcpy(out + FW, out, (size_t)FW * 4);
    while (e < nev) { ev_apply(e); e++; }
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
        box_clear(&bb_now); box_clear(&bb_win); box_clear(&bb_prev);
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
    else for (int i = 0; i < nev; i++) ev_apply(i);   /* off the picture: the colours all the same */
    for (int i = 0; i < nlate; i++) { cur_src = late[i].src; chip_write16(late[i].reg, late[i].val); cur_src = 0; }
    nlate = 0;
}

static double emu_rate(void) { return (double)whd_cpu_hz() / ((double)g_whd_line_cc * 2 * g_whd_lines); }

static void plan(void)
{
    plan_emu = emu_rate();
    lock_k = 0;
    if (nolock || disp_hz <= 0) return;
    int k = (int)(disp_hz / plan_emu + 0.5);
    if (k >= 1 && k <= 4 && fabs(disp_hz - k * plan_emu) <= 0.008 * k * plan_emu) lock_k = k;
}

static int cmp64(const void *a, const void *b)
{
    int64_t x = *(const int64_t *)a, y = *(const int64_t *)b;
    return x < y ? -1 : x > y;
}

/* the refresh: 24 presents, the first 8 left out (a new mode settles), the
 * average of the intervals near the median */
static void measure(void)
{
    disp_hz = 0;
    quick = 0;
    if (vs_ok && !nolock) {
        int64_t t[24], d[16], s[16];
        for (int i = 0; i < 24; i++) { show(fb, FW, FH, 0, 256); t[i] = whd_host_ns(); }
        for (int i = 0; i < 16; i++) d[i] = s[i] = t[i + 8] - t[i + 7];
        qsort(s, 16, sizeof s[0], cmp64);
        int64_t med = s[8], sum = 0;
        int n = 0;
        for (int i = 0; i < 16; i++) if (d[i] > med * 3 / 4 && d[i] < med * 5 / 4) { sum += d[i]; n++; }
        if (med > 2000000 && n >= 8) disp_hz = 1e9 * n / (double)sum;   /* under 2 ms: not waiting */
    }
    plan();
    last_pres = whd_host_ns();
    if (g_whd.trace)
        fprintf(stderr, "[whd] display: %s, refresh %.3f Hz (the host says %d), the game %.3f Hz: %s\n",
                vs_ok ? "vertical blank" : "no vertical blank", disp_hz, disp_refresh(win), plan_emu,
                lock_k ? "the display keeps time" : "the clock keeps time");
}

/* each frame: how late it is (whd_chips.c). Two seconds never on time, with
 * the emulation itself quick enough: the presents hold it back, and the
 * ultra filter does less (a stop of a moment is made up for in one) */
void whd_display_late(int64_t by, int64_t work)
{
    static int n;
    if (by < 40000000 || work > 14000000) { n = 0; return; }
    if (++n >= 100) { n = 0; disp_filter_less(win); }
}

int64_t whd_display_paced(void)
{
    if (!lock_k || disp_hz <= 0) return 0;
    return (int64_t)(lock_k * 1e9 / disp_hz);
}

/* the toolbar: save, load, full screen, the filter, the format, the CPU's
 * speed; the colours (SteadyColors) once the game cycles a colour of the
 * sprites, or with the option on */
static const char *const filter_it[DISP_FILTERS] = { "morbido", "nitido", "CRT", "liscio", "super", "HD", "ultra" };
static const char *const filter_en[DISP_FILTERS] = { "soft", "sharp", "CRT", "smooth", "super", "HD", "ultra" };
static const char *const fit_it[3] = { "originale", "zoom", "pieno" };
static const char *const fit_en[3] = { "frame", "zoom", "stretch" };

static void toolbar(void)
{
    if (!win) return;
    char cpu[32], flt[32], fit[32];
    snprintf(flt, sizeof flt, g_whd.it ? "Filtro: %s" : "Filter: %s", (g_whd.it ? filter_it : filter_en)[g_whd.filter % DISP_FILTERS]);
    snprintf(fit, sizeof fit, g_whd.it ? "Formato: %s" : "Fit: %s", (g_whd.it ? fit_it : fit_en)[g_whd.fit % 3]);
    int now = whd_turbo_now();
    if (g_whd.turbo == 0) snprintf(cpu, sizeof cpu, now > 1 ? "CPU: Auto (x%d)" : "CPU: Auto (A500)", now);
    else if (g_whd.turbo > 1) snprintf(cpu, sizeof cpu, "CPU: x%d (Turbo)", g_whd.turbo);
    else snprintf(cpu, sizeof cpu, "CPU: A500");
    const char *it[7] = { "Salva stato", "Carica stato", "Schermo intero (F12)", flt, fit, cpu,
                          g_whd.steady ? "Colori: fermi" : "Colori: originali" };
    const char *en[7] = { "Save state", "Load state", "Full screen (F12)", flt, fit, cpu,
                          g_whd.steady ? "Colours: steady" : "Colours: original" };
    disp_toolbar(win, g_whd.it ? it : en, !g_whd.aga && (steady_seen || g_whd.steady) ? 7 : 6);
}

/* the automatic Turbo switched (whd_chips.c): the button says it */
void whd_display_turbo(void)
{
    if (win) toolbar();
}

/* the CPU button: an A500's, then automatic, then always Turbo (the
 * option's speed, else 4), then an A500's again; from the next frame, and
 * remembered in the game's .ami68x file */
static void toggle_turbo(void)
{
    char t[120];
    int fast = g_whd.turbo_fast > 1 ? g_whd.turbo_fast : 4;
    g_whd.turbo = g_whd.turbo == 1 ? 0 : g_whd.turbo == 0 ? fast : 1;
    toolbar();
    g_whd.turbo_own = 1;
    whd_game_prefs_save();
    if (g_whd.turbo == 0)
        snprintf(t, sizeof t, g_whd.it ? "CPU automatica: più veloce quando il gioco è in ritardo" : "automatic CPU: faster when the game is late");
    else if (g_whd.turbo > 1)
        snprintf(t, sizeof t, g_whd.it ? "CPU %d volte più veloce di un A500" : "CPU %d times as fast as an A500's", g_whd.turbo);
    else snprintf(t, sizeof t, g_whd.it ? "CPU di un A500 (7 MHz)" : "an A500's CPU (7 MHz)");
    whd_display_msg(t);
}

/* the colours button: SteadyColors on and off, from the next line, and
 * remembered in the game's .ami68x file */
static void toggle_steady(void)
{
    g_whd.steady = !g_whd.steady;
    for (int i = 0; i < STEADY_SLOTS; i++)     /* the registers as they are now */
        if (steady[i].n) {
            uint16_t p = g_whd.steady ? steady[i].pf : steady[i].last;
            pf12[steady[i].n] = p; pfpal[steady[i].n] = rgb12(p);
        }
    toolbar();
    g_whd.steady_own = 1;
    whd_game_prefs_save();
    whd_display_msg(g_whd.steady
        ? (g_whd.it ? "Colori fermi: lo sfondo non lampeggia con il puntatore" : "steady colours: the picture does not pulse with the pointer")
        : (g_whd.it ? "Colori originali, come su un Amiga" : "original colours, as on an Amiga"));
}

/* the filter button: HD (the default), ultra (where the graphics card can), CRT, sharp, smooth, soft, super, HD again;
 * the format button: stretched (the default), the whole frame, zoomed. From the next frame, for
 * this game only, which remembers its filter (whd_game_filter): the default for every game is the settings window's (~/.ami68x/whdload.prefs) */
static void toggle_filter(void)
{
    static const char *const say_it[DISP_FILTERS] = {
        "Filtro morbido: l'immagine scalata e sfumata",
        "Filtro nitido: pixel quadrati e netti",
        "Filtro CRT: le righe e la morbidezza di un televisore",
        "Filtro liscio: i bordi dei pixel arrotondati (Scale2x)",
        "Filtro super: il dithering fuso, i bordi ammorbiditi, i pixel nitidi",
        "Filtro HD: i contorni ricostruiti, lisci alla risoluzione dello schermo",
        "Filtro ultra: contorni, colori e luce ridisegnati dalla scheda grafica" };
    static const char *const say_en[DISP_FILTERS] = {
        "soft filter: the picture scaled and blurred",
        "sharp filter: square pixels with clean edges",
        "CRT filter: a television's lines and softness",
        "smooth filter: the pixels' stairs rounded (Scale2x)",
        "super filter: the dithering melted, the stairs softened, the pixels clean",
        "HD filter: the edges rebuilt, smooth at the screen's resolution",
        "ultra filter: the contours, the colours and the light redrawn by the graphics card" };
    static const int next[DISP_FILTERS] = { DISP_SUPER, DISP_SMOOTH, DISP_SHARP, DISP_SOFT, DISP_HD, DISP_ULTRA, DISP_CRT };
    g_whd.filter = next[g_whd.filter % DISP_FILTERS];
    if (!disp_filter_ready(win, g_whd.filter)) g_whd.filter = next[g_whd.filter];
    whd_game_filter(g_whd.filter);
    toolbar();
    whd_display_msg((g_whd.it ? say_it : say_en)[g_whd.filter]);
}

static void toggle_fit(void)
{
    static const char *const say_it[3] = {
        "Formato originale: tutto il quadro, con il bordo",
        "Zoom: solo l'immagine del gioco, con le sue proporzioni",
        "Pieno: l'immagine del gioco su tutta la finestra o lo schermo" };
    static const char *const say_en[3] = {
        "frame: the whole picture, with the border",
        "zoom: only the game's picture, with its proportions",
        "stretch: the game's picture over the whole window or screen" };
    g_whd.fit = (g_whd.fit + 1) % 3;
    toolbar();
    whd_display_msg((g_whd.it ? say_it : say_en)[g_whd.fit]);
}

static void toggle_fullscreen(void)
{
    if (disp_is_fullscreen(win)) disp_fullscreen(win, 0, 0);
    else disp_fullscreen(win, 1, (int)(emu_rate() + 0.5));
    nolock = nolock_auto = 0;
    { const char *v = getenv("AMI68X_WHDVSYNC"); if (v && *v == '0') nolock = 1; }
    measure();
}

/* Blend: a mix of the two last frames, w of 256 the newer one */
static void blend_present(int w)
{
    size_t n = (size_t)bl_w * bl_h;
    uint32_t a = (uint32_t)(256 - w), b = (uint32_t)w;
    for (size_t i = 0; i < n; i++) {
        uint32_t p = bl_prev[i], q = bl_cur[i];
        if (p == q) { bl_out[i] = p; continue; }
        uint32_t rb = ((p & 0xFF00FF) * a + (q & 0xFF00FF) * b) >> 8 & 0xFF00FF;
        uint32_t g = ((p & 0xFF00) * a + (q & 0xFF00) * b) >> 8 & 0xFF00;
        bl_out[i] = rb | g;
    }
    show(bl_out, bl_w, bl_h, frame_no, w);
}

/* Blend, from host_sync, until the next frame is due: a present at each
 * refresh, the two last frames mixed by where the refresh falls in the
 * newer one's time (one frame later than without Blend). The next frame is
 * started just after the last refresh before its time, a little early, so
 * that it is made between two refreshes and none is missed */
static int64_t vgrid;                 /* when a present last came back: a refresh */
int whd_display_wait(int64_t until)
{
    if (!g_whd.blend || (!win && fake_hz <= 0) || !vs_ok || lock_k || disp_hz <= 0 || !bl_cur) return 0;
    int64_t per = (int64_t)(1e9 / disp_hz), fr = (int64_t)(1e9 / emu_rate()), start = until - fr;
    for (;;) {
        int64_t now = whd_host_ns();
        int64_t nv = vgrid && now - vgrid < 4 * per ? vgrid + ((now - vgrid) / per + 1) * per : now + per;
        if (nv > until) break;                             /* that refresh is the next frame's */
        int64_t at = nv - start;
        int w = at <= 0 ? 0 : at >= fr ? 256 : (int)(at * 256 / fr);
        blend_present(w);
        vgrid = whd_host_ns();
    }
    return 1;
}

void whd_display_stats(FILE *o)
{
    if (!win && fake_hz <= 0) { fprintf(o, "  display: none\n"); return; }
    fprintf(o, "  display: %s, refresh %.2f Hz, the game %.2f Hz: %s%s\n", vs_ok ? "vertical blank" : "no vertical blank",
            disp_hz, emu_rate(), lock_k ? "the display keeps time" : "the clock keeps time",
            !lock_k && g_whd.blend && vs_ok && disp_hz > 0 ? ", frames blended" : "");
    if (lock_k) fprintf(o, "  display: each frame shown %d time%s, %llu refreshes missed\n", lock_k, lock_k > 1 ? "s" : "",
                        (unsigned long long)vb_missed);
}

static void present(void)
{
    if (fabs(emu_rate() - plan_emu) > 0.01 * plan_emu) plan();   /* NTSC/PAL or another beam: plan again */
    if (g_whd.blend && vs_ok && !lock_k && disp_hz > 0) {     /* whd_display_wait presents */
        size_t n = (size_t)FW * FH;
        if (!bl_cur || bl_w != FW || bl_h != FH) {
            free(bl_prev); free(bl_cur); free(bl_out);
            bl_prev = malloc(n * 4); bl_cur = malloc(n * 4); bl_out = malloc(n * 4);
            if (!bl_prev || !bl_cur || !bl_out) { g_whd.blend = 0; show(fb, FW, FH, frame_no, 256); return; }
            memcpy(bl_prev, fb, n * 4);
            bl_w = FW; bl_h = FH;
        } else { uint32_t *t = bl_prev; bl_prev = bl_cur; bl_cur = t; }
        memcpy(bl_cur, fb, n * 4);
        return;
    }
    int k = lock_k ? lock_k : 1;
    int64_t t0 = whd_host_ns();
    for (int i = 0; i < k; i++) show(i ? NULL : fb, FW, FH, frame_no, 256);
    int64_t now = whd_host_ns(), pf = whd_display_paced();
    waited += now - t0;
    if (pf) {
        if (last_pres && now - last_pres > pf * 3 / 2) vb_missed += (uint64_t)((now - last_pres + pf / 2) / pf - 1);
        if (now - last_pres < pf / 2) {                         /* not waiting (a hidden window...): the clock */
            if (++quick >= 10) { nolock = nolock_auto = 1; plan(); }
        } else quick = 0;
    }
    last_pres = now;
}

/* the mouse: a game moves its own pointer by the counts of JOY0DAT, as
 * far and as fast as it likes, so the host's pointer cannot stay over it.
 * A click in the window takes the mouse, as emulators do: the host pointer
 * disappears and only the game's is left; F11 frees it (and takes it again) */
static void set_grab(int on)
{
    static char base[200];
    char t[300];
    if (!*base) snprintf(base, sizeof base, "%s", g_whd.s.name && *g_whd.s.name ? g_whd.s.name : "WHDLoad");
    g_whd.grab = on;
    disp_grab(win, on);
    if (on) snprintf(t, sizeof t, "%s - %s", base, g_whd.it ? "F11 libera il mouse" : "F11 frees the mouse");
    else snprintf(t, sizeof t, "%s", base);
    disp_title(win, t);
}

/* a message on the toolbar for a few seconds, and on stderr */
void whd_display_msg(const char *text)
{
    fprintf(stderr, "ami68x: WHDLoad: %s\n", text);
    if (win) disp_toolbar_msg(win, text, 4000);
}

/* AMI68X_WHDSTATE=frame:s,frame:l... (tests): a state saved or loaded at
 * those frames, each once (a state loaded takes the frame count back); s2,
 * l2: the slot (1 to 6) */
static struct { uint64_t frame; int op, slot, done; } st_script[16];
static int nst_script;

/* AMI68X_WHDUI=[frame:]step,... (tests, also with SDL_VIDEODRIVER=dummy): the
 * steps of disp_test, one after the other, one a frame (from that frame
 * on), or one a picture while a panel is open; what a step with a frame
 * would wait for never comes then, so the panel is cancelled, as at the end
 * of the steps */
static struct { uint64_t frame; char s[256]; } ui_script[64];
static int nui, iui;

static void ui_setup(void)
{
    for (const char *p = getenv("AMI68X_WHDUI"); p && *p && nui < 64; ) {
        char *end;
        uint64_t f = strtoull(p, &end, 10);
        if (end != p && *end == ':') { ui_script[nui].frame = f; p = end + 1; }
        size_t n = strcspn(p, ",");
        snprintf(ui_script[nui++].s, sizeof ui_script[0].s, "%.*s", (int)n, p);
        p += n;
        if (*p == ',') p++;
    }
}

/* 1 = a step done, 0 = nothing to do now, -1 = the panel would wait for ever */
static int ui_step(int panel)
{
    if (iui >= nui) return panel && (nui || disp_dummy()) ? -1 : 0;
    if (frame_no < ui_script[iui].frame) return panel ? -1 : 0;
    disp_test(win, ui_script[iui++].s);
    return 1;
}

/* the keys the game knows are down (1), and the ones pressed over a panel (2),
 * which are not the game's until they go up */
static uint8_t key_st[128];

static void game_key(const disp_event_t *e)
{
    int r = e->rawkey;
    if (r >= 0 && r < 128) {
        if (e->down) {
            if (key_st[r] == 2 && (e->qual & 0x0200)) return;   /* repeating */
            key_st[r] = 1;
        } else {
            int was = key_st[r];
            key_st[r] = 0;
            if (was != 1) return;
        }
    }
    if (whd_input_event(e)) return;
    if (r >= 0) whd_key(r, e->down);
}

/* The slots' panel, or the question at the start (whd_panel.c), already
 * open: the game waits here, between two frames, until it closes. The sound
 * goes quiet by itself (nothing more comes), the picture stays with the
 * panel over it, and the keys and the clicks are the panel's; only what the
 * game knows is down is told to it when it goes up. A game controller works
 * it too. The time spent here is not the emulation's */
static int panel_run(int *always)
{
    static const struct { int bit, raw; } pad[] = { { DJ_UP, 0x4C }, { DJ_DOWN, 0x4D }, { DJ_RIGHT, 0x4E }, { DJ_LEFT, 0x4F },
                                                    { DJ_FIRE, 0x44 }, { DJ_FIRE2, 0x45 }, { DJ_YELLOW, 0x40 } };
    int grab = g_whd.grab, joy = disp_joy(), idle = 0;
    int64_t t0 = whd_host_ns();
    const uint32_t *p = fb;
    if (grab) set_grab(0);
    disp_ui(win, whd_panel_draw, NULL);
    while (!whd_panel_done()) {
        show(p, FW, FH, frame_no, 256);
        p = NULL;
        int st = ui_step(1);
        idle = st < 0 ? idle + 1 : 0;
        if (idle > 2) { whd_panel_cancel(); break; }        /* (SDL may give a simulated event a turn later) */
        disp_event_t e;
        for (int wait = st > 0 ? 0 : 30; !whd_panel_done() && disp_poll(&e, wait); wait = 0) {
            if (e.type == DE_CLOSE) whd_finish(0);
            if (e.type == DE_FULLSCREEN && !e.button) { toggle_fullscreen(); p = fb; }
            else if (e.type == DE_EXPOSE || e.type == DE_RESIZE) p = fb;
            else if (e.type == DE_KEY && e.rawkey >= 0 && e.rawkey < 128) {
                if (!e.down) { if (key_st[e.rawkey] == 1) game_key(&e); key_st[e.rawkey] = 0; }
                else if (!(e.qual & 0x0200)) { key_st[e.rawkey] = 2; whd_panel_event(win, &e); }
            } else {
                if (e.type == DE_BUTTON && !e.down) whd_input_event(&e);
                whd_panel_event(win, &e);
            }
        }
        int now = disp_joy();
        for (size_t i = 0; i < sizeof pad / sizeof pad[0] && !whd_panel_done(); i++)
            if ((now & ~joy) & pad[i].bit) {
                disp_event_t k = { .type = DE_KEY, .down = 1, .rawkey = pad[i].raw };
                whd_panel_event(win, &k);
            }
        joy = now;
    }
    disp_ui(win, NULL, NULL);
    if (grab) set_grab(1);
    whd_input_hold();
    last_pres = whd_host_ns();
    waited += last_pres - t0;
    return whd_panel_close(always);
}

static void panel(int op)
{
    const char *no = op == WHD_PANEL_SAVE ? whd_state_refused() : NULL;
    if (no) { whd_display_msg(no); return; }
    whd_panel_open(op);
    int slot = panel_run(NULL);
    if (slot) whd_state_request(op == WHD_PANEL_SAVE ? 1 : 2, slot);
}

int whd_display_asks(void) { return win && (nui || !disp_dummy()); }

int whd_display_ask(int n, whd_slot_t *s, int *always)
{
    whd_panel_ask(n, s);
    return panel_run(always) != 0;
}

static void poll_host(void)
{
    static int eaten;                                   /* the button whose press took the mouse: its release too */
    disp_event_t e;
    while (disp_poll(&e, 0)) {
        if (e.type == DE_CLOSE) whd_finish(0);
        if (e.type == DE_FULLSCREEN || e.type == DE_GRAB) {   /* with Shift: the slots, also in full screen, where there is no toolbar */
            if (e.button) panel(e.type == DE_FULLSCREEN ? WHD_PANEL_SAVE : WHD_PANEL_LOAD);
            else if (e.type == DE_FULLSCREEN) toggle_fullscreen();
            else set_grab(!g_whd.grab);
            continue;
        }
        if (e.type == DE_TOOL) {                        /* the toolbar: save, load, full screen */
            if (e.button == 0 || e.button == 1) panel(e.button ? WHD_PANEL_LOAD : WHD_PANEL_SAVE);
            else if (e.button == 2) toggle_fullscreen();
            else if (e.button == 3) toggle_filter();
            else if (e.button == 4) toggle_fit();
            else if (e.button == 5) toggle_turbo();
            else if (e.button == 6) toggle_steady();
            continue;
        }
        if (e.type == DE_BUTTON && e.down && !g_whd.grab) { set_grab(1); eaten = e.button; continue; }
        if (e.type == DE_BUTTON && !e.down && e.button == eaten) { eaten = 0; continue; }
        if (nolock_auto && ((e.type == DE_FOCUS && e.gained) || e.type == DE_EXPOSE)) {   /* back from hidden */
            nolock = nolock_auto = 0;
            measure();
        }
        if (e.type == DE_KEY) game_key(&e);
        else whd_input_event(&e);
    }
}

/* AMI68X_WHDBOX=1 (tests): the game's picture, each time it changes */
static void box_print(void)
{
    static int on = -1;
    static box_t last;
    if (on < 0) { const char *s = getenv("AMI68X_WHDBOX"); on = s && *s == '1'; }
    if (!on) return;
    box_t c = box_shown();
    if (c.x0 >= c.x1 || !memcmp(&c, &last, sizeof c)) return;
    fprintf(stderr, "box frame %llu: %d,%d %dx%d\n", (unsigned long long)frame_no, c.x0, c.y0, c.x1 - c.x0, c.y1 - c.y0);
    last = c;
}

void whd_display_frame(void)
{
    frame_no++;
    if (REG(0x100) & 4) { field ^= 1; g_beam_lof = !field; } else { field = 0; g_beam_lof = 1; }
    for (int i = 0; i < nshot; i++)
        if (frame_no == shot_frame[i] && !disp_save_bmp_rgb(shot_path[i], fb, FW, FH))
            fprintf(stderr, "ami68x: cannot write %s\n", shot_path[i]);
    int one = box_scene();
    box_print();
    if (win || fake_hz > 0) present();
    if (!one) box_add(&bb_win, &bb_now);
    box_clear(&bb_now);
    if (frame_no % 100 == 0) { bb_prev = bb_win; box_clear(&bb_win); }
    if (win) { if (nui) ui_step(0); poll_host(); }
    for (int i = 0; i < nst_script; i++)
        if (!st_script[i].done && frame_no == st_script[i].frame) { st_script[i].done = 1; whd_state_request(st_script[i].op, st_script[i].slot); }
    whd_input_frame(frame_no);
}

void whd_display_setup(void)
{
    R = chip_latch();
    px_tables();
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
    for (const char *p = getenv("AMI68X_WHDSTATE"); p && *p && nst_script < 16; ) {
        char *end;
        st_script[nst_script].frame = strtoull(p, &end, 10);
        if (*end != ':' || (end[1] != 's' && end[1] != 'l')) break;
        st_script[nst_script].op = end[1] == 's' ? 1 : 2;
        p = end + 2;
        st_script[nst_script++].slot = *p >= '1' && *p < '1' + WHD_SLOTS ? *p++ - '0' : 1;
        if (*p == ',') p++;
    }
    ui_setup();
    const char *nd = getenv("AMI68X_WHDNODISP");
    g_disp_scale = 1;                                  /* the frame is already in hires pixels and doubled lines */
    headless = (nd && *nd == '1') || !disp_init();
    if (!headless) {
        char title[256];
        snprintf(title, sizeof title, "%s", g_whd.s.name && *g_whd.s.name ? g_whd.s.name : "WHDLoad");
        win = disp_open(title, -1, -1, FW, FH, 0);
    }
    const char *fv = getenv("AMI68X_WHDFAKEVSYNC"), *pl = getenv("AMI68X_WHDPRESLOG");
    if (fv && *fv) { fake_hz = atof(fv); fake_t0 = whd_host_ns(); }
    pres_t0 = whd_host_ns();
    if (pl && *pl && !(pres_log = fopen(pl, "w"))) fprintf(stderr, "ami68x: cannot write %s\n", pl);
    if (win || fake_hz > 0) {
        const char *v = getenv("AMI68X_WHDVSYNC");
        nolock = v && *v == '0';
        vs_ok = win ? disp_vsync(win) : 0;
        if (win) disp_filter_ready(win, g_whd.filter);       /* now, not at the first frame */
        if (win) toolbar();
        if (fake_hz > 0) vs_ok = 1;
        if (g_whd.fullscreen) disp_fullscreen(win, 1, (int)(emu_rate() + 0.5));
        measure();
    }
}

/* a state (whd_state.c): the copper, the sprites, the palette, the frame */
void whd_display_state(whd_sio_t *s)
{
    WHD_SIO(s, frame_no); WHD_SIO(s, field); WHD_SIO(s, diwhigh_on);
    WHD_SIO(s, cop_pc); WHD_SIO(s, cop_run); WHD_SIO(s, cop_wait); WHD_SIO(s, cop_ir1); WHD_SIO(s, cop_ir2);
    WHD_SIO(s, nev); WHD_SIO(s, ev); WHD_SIO(s, spr); WHD_SIO(s, cpal); WHD_SIO(s, pal12);
    if (whd_sio_loading(s)) {
        memset(ev_src, 0, sizeof ev_src);
        memset(steady, 0, sizeof steady);      /* SteadyColors learns the cycles again */
        for (int n = 0; n < 32; n++) { pf12[n] = pal12[n]; pfpal[n] = rgb12(pal12[n]); }
        view();
    }
}
