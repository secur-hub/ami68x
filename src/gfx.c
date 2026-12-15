/* graphics.library, implemented natively.
 *
 * Drawing goes either to a canvas (a window or screen shown on the host)
 * or, for RastPorts the program set up itself, straight into the planar
 * Amiga BitMap in guest memory, so off-screen rendering + blitting works. */
#include "os.h"
#include "gfx.h"
#include <stdlib.h>
#include <time.h>
#include <math.h>

extern const uint8_t font8x8[95][8];

void (*g_gui_pump)(int timeout_ms);

/* Workbench-like default palette (grey, black, white, blue, ...) */
const uint32_t g_wb_palette[8] = {
    0xAAAAAA, 0x000000, 0xFFFFFF, 0x6688BB, 0xEE4444, 0x55DD55, 0x0044DD, 0xEE9900
};

/* ------------------------------------------------------------------ */
/* Canvases                                                            */

#define MAXCV 64
static canvas_t *canvases[MAXCV];

canvas_t *canvas_new(int w, int h, gscreen_t *scr)
{
    canvas_t *cv = calloc(1, sizeof *cv);
    cv->w = w > 0 ? w : 1;
    cv->h = h > 0 ? h : 1;
    cv->pix = calloc((size_t)cv->w * cv->h, 1);
    cv->scr = scr;
    cv->dirty = 1;
    for (int i = 0; i < MAXCV; i++) if (!canvases[i]) { canvases[i] = cv; break; }
    return cv;
}

void canvas_free(canvas_t *cv)
{
    for (int i = 0; i < MAXCV; i++) if (canvases[i] == cv) canvases[i] = NULL;
    free(cv->pix);
    free(cv);
}

void canvas_resize(canvas_t *cv, int w, int h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    uint8_t *n = calloc((size_t)w * h, 1);
    for (int y = 0; y < h && y < cv->h; y++)
        memcpy(n + (size_t)y * w, cv->pix + (size_t)y * cv->w, (size_t)(w < cv->w ? w : cv->w));
    free(cv->pix);
    cv->pix = n;
    cv->w = w;
    cv->h = h;
    cv->dirty = 1;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

void gfx_present_all(void)
{
    for (int i = 0; i < MAXCV; i++) {
        canvas_t *cv = canvases[i];
        if (cv && cv->dirty && cv->disp && cv->scr) {
            disp_present(cv->disp, cv->pix, cv->w, cv->h, cv->scr->pal);
            cv->dirty = 0;
        }
    }
}

static uint64_t last_present;

void gfx_after_draw(void)
{
    uint64_t t = now_ms();
    if (t - last_present < 20) return;
    last_present = t;
    if (g_gui_pump) g_gui_pump(0);
    else gfx_present_all();
}

void cv_fill(canvas_t *cv, int x0, int y0, int x1, int y1, int pen)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= cv->w) x1 = cv->w - 1;
    if (y1 >= cv->h) y1 = cv->h - 1;
    for (int y = y0; y <= y1; y++)
        if (x1 >= x0) memset(cv->pix + (size_t)y * cv->w + x0, pen, (size_t)(x1 - x0 + 1));
    cv->dirty = 1;
}

void cv_xor_rect(canvas_t *cv, int x0, int y0, int x1, int y1, int mask)
{
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < cv->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < cv->w; x++)
            cv->pix[(size_t)y * cv->w + x] ^= (uint8_t)mask;
    cv->dirty = 1;
}

static inline void cv_plot(canvas_t *cv, int x, int y, int pen)
{
    if (x >= 0 && y >= 0 && x < cv->w && y < cv->h) cv->pix[(size_t)y * cv->w + x] = (uint8_t)pen;
}

void cv_line(canvas_t *cv, int x0, int y0, int x1, int y1, int pen)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        cv_plot(cv, x0, y0, pen);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    cv->dirty = 1;
}

/* Latin-1 letters drawn as their base letter plus a small accent */
static void glyph_rows(int ch, uint8_t rows[8])
{
    ch &= 0xFF;
    if (ch >= 32 && ch < 127) { memcpy(rows, font8x8[ch - 32], 8); return; }
    static const char base[] =
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"    /* 0xC0 - 0xDF */
        "aaaaaaaceeeeiiiidnooooo/ouuuuypy";   /* 0xE0 - 0xFF */
    if (ch < 0xC0) { memcpy(rows, font8x8['?' - 32], 8); if (ch == 0xA0) memset(rows, 0, 8); return; }
    char b = base[ch - 0xC0];
    memcpy(rows, font8x8[b - 32], 8);
    if (ch < 0xE0) return;   /* no room above capitals */
    int k = (ch - 0xE0) & 0x1F, acc = -1;
    /* accent kind: 0 grave, 1 acute, 2 circumflex, 3 tilde, 4 diaeresis */
    static const signed char kind[32] = { 0,1,2,3,4,-1,-1,-1, 0,1,2,4, 0,1,2,4, -1,3, 0,1,2,3,4,-1, -1,0,1,2,4, 1,-1,4 };
    acc = kind[k];
    switch (acc) {
    case 0: rows[0] |= 0x10; rows[1] |= 0x08; break;
    case 1: rows[0] |= 0x08; rows[1] |= 0x10; break;
    case 2: rows[0] |= 0x08; rows[1] |= 0x14; break;
    case 3: rows[0] |= 0x14; rows[1] |= 0x28; break;
    case 4: rows[1] |= 0x24; break;
    }
}

void cv_text(canvas_t *cv, int x, int ytop, const char *s, int n, int fg, int bg, int jam2)
{
    for (int i = 0; i < n; i++, x += 8) {
        uint8_t rows[8];
        glyph_rows((unsigned char)s[i], rows);
        for (int r = 0; r < 8; r++)
            for (int c = 0; c < 8; c++) {
                if (rows[r] & (0x80 >> c)) cv_plot(cv, x + c, ytop + r, fg);
                else if (jam2) cv_plot(cv, x + c, ytop + r, bg);
            }
    }
    cv->dirty = 1;
}

/* ------------------------------------------------------------------ */
/* RastPort targets                                                    */

typedef struct { uint32_t rp; canvas_t *cv; int ox, oy, x0, y0, x1, y1; } bind_t;
#define MAXBIND 128
static bind_t binds[MAXBIND];

void gfx_bind(uint32_t rp, canvas_t *cv, int ox, int oy, int cx0, int cy0, int cx1, int cy1)
{
    int free_i = -1;
    for (int i = 0; i < MAXBIND; i++) {
        if (binds[i].rp == rp) { free_i = i; break; }
        if (!binds[i].rp && free_i < 0) free_i = i;
    }
    if (free_i < 0) { warn("too many RastPorts bound"); return; }
    binds[free_i] = (bind_t){ rp, cv, ox, oy, cx0, cy0, cx1, cy1 };
}

void gfx_unbind(uint32_t rp)
{
    for (int i = 0; i < MAXBIND; i++) if (binds[i].rp == rp) binds[i].rp = 0;
}

typedef struct {
    canvas_t *cv;
    int ox, oy, x0, y0, x1, y1;      /* clip in canvas (or bitmap) coordinates */
    uint32_t planes[8], bpr;
    int depth;
    uint8_t mask;
} tgt_t;

static int tgt_get(uint32_t rp, tgt_t *t)
{
    memset(t, 0, sizeof *t);
    if (!rp) return 0;
    for (int i = 0; i < MAXBIND; i++) {
        if (binds[i].rp != rp) continue;
        bind_t *b = &binds[i];
        t->cv = b->cv;
        t->ox = b->ox; t->oy = b->oy;
        t->x0 = b->x0 < 0 ? 0 : b->x0;
        t->y0 = b->y0 < 0 ? 0 : b->y0;
        t->x1 = b->x1 >= b->cv->w ? b->cv->w - 1 : b->x1;
        t->y1 = b->y1 >= b->cv->h ? b->cv->h - 1 : b->y1;
        int d = b->cv->scr ? b->cv->scr->depth : 8;
        t->mask = (uint8_t)(rd8(rp + RP_MASK) & ((1u << d) - 1));
        return 1;
    }
    uint32_t bm = rd32(rp + RP_BITMAP);
    if (!bm || !mem_valid(bm, 40)) return 0;
    t->bpr = rd16(bm);
    t->depth = rd8(bm + 5);
    if (t->depth > 8) t->depth = 8;
    for (int i = 0; i < t->depth; i++) t->planes[i] = rd32(bm + 8 + 4 * i);
    t->x0 = 0; t->y0 = 0;
    t->x1 = (int)t->bpr * 8 - 1;
    t->y1 = (int)rd16(bm + 2) - 1;
    t->mask = (uint8_t)(rd8(rp + RP_MASK) & ((1u << t->depth) - 1));
    return t->depth > 0;
}

static inline int tread(tgt_t *t, int x, int y)
{
    if (t->cv) {
        x += t->ox; y += t->oy;
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return 0;
        return t->cv->pix[(size_t)y * t->cv->w + x];
    }
    if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return 0;
    int pen = 0;
    for (int i = 0; i < t->depth; i++) {
        uint32_t pl = t->planes[i];
        if (!pl) continue;
        if (pl == 0xFFFFFFFFu) { pen |= 1 << i; continue; }
        uint32_t a = pl + (uint32_t)y * t->bpr + (uint32_t)(x >> 3);
        if (mem_valid(a, 1) && (rd8(a) & (0x80 >> (x & 7)))) pen |= 1 << i;
    }
    return pen;
}

/* mode: JAM1/JAM2 write pen; COMPLEMENT inverts the masked bits */
static inline void tput(tgt_t *t, int x, int y, int pen, int compl)
{
    if (t->cv) {
        x += t->ox; y += t->oy;
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return;
        uint8_t *p = &t->cv->pix[(size_t)y * t->cv->w + x];
        *p = compl ? (uint8_t)(*p ^ t->mask) : (uint8_t)((*p & ~t->mask) | (pen & t->mask));
        t->cv->dirty = 1;
        return;
    }
    if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return;
    for (int i = 0; i < t->depth; i++) {
        uint32_t pl = t->planes[i];
        if (!pl || pl == 0xFFFFFFFFu || !(t->mask & (1 << i))) continue;
        uint32_t a = pl + (uint32_t)y * t->bpr + (uint32_t)(x >> 3);
        if (!mem_valid(a, 1)) continue;
        uint32_t bit = 0x80u >> (x & 7), v = rd8(a);
        if (compl) v ^= bit;
        else if (pen & (1 << i)) v |= bit;
        else v &= ~bit;
        wr8(a, v);
    }
}

static void t_line(tgt_t *t, int x0, int y0, int x1, int y1, int pen, int compl, uint16_t pat)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1, dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1, err = dx + dy;
    int k = 0;
    for (;;) {
        if (pat == 0xFFFF || (pat & (0x8000 >> (k & 15)))) tput(t, x0, y0, pen, compl);
        k++;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void t_fill(tgt_t *t, int x0, int y0, int x1, int y1, int pen, int compl)
{
    if (t->cv && !compl && t->mask == 0xFF >> (8 - (t->cv->scr ? t->cv->scr->depth : 8))) {
        /* fast path: whole bytes into the canvas */
        int ax0 = x0 + t->ox, ay0 = y0 + t->oy, ax1 = x1 + t->ox, ay1 = y1 + t->oy;
        if (ax0 < t->x0) ax0 = t->x0;
        if (ay0 < t->y0) ay0 = t->y0;
        if (ax1 > t->x1) ax1 = t->x1;
        if (ay1 > t->y1) ay1 = t->y1;
        for (int y = ay0; y <= ay1; y++)
            if (ax1 >= ax0) memset(t->cv->pix + (size_t)y * t->cv->w + ax0, pen & t->mask, (size_t)(ax1 - ax0 + 1));
        t->cv->dirty = 1;
        return;
    }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) tput(t, x, y, pen, compl);
}

static void t_text(tgt_t *t, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode, int style)
{
    int jam2 = mode & JAM2, compl = mode & COMPLEMENT, inv = mode & INVERSVID;
    for (int i = 0; i < n; i++, x += 8) {
        uint8_t rows[8];
        glyph_rows(s[i], rows);
        if (style & 1) rows[7] = 0xFF;                  /* FSF_UNDERLINED */
        for (int r = 0; r < 8; r++) {
            uint8_t bits = rows[r];
            if (style & 2) bits |= bits >> 1;           /* FSF_BOLD */
            if (inv) bits = (uint8_t)~bits;
            for (int c = 0; c < 8; c++) {
                int on = bits & (0x80 >> c);
                if (compl) { if (on) tput(t, x + c, ytop + r, 0, 1); }
                else if (on) tput(t, x + c, ytop + r, fg, 0);
                else if (jam2) tput(t, x + c, ytop + r, bg, 0);
            }
        }
    }
}

void gfx_rp_line(uint32_t rp, int x0, int y0, int x1, int y1, int pen, int mode)
{
    tgt_t t;
    if (tgt_get(rp, &t)) t_line(&t, x0, y0, x1, y1, pen, mode & COMPLEMENT, 0xFFFF);
}

void gfx_rp_fill(uint32_t rp, int x0, int y0, int x1, int y1, int pen, int mode)
{
    tgt_t t;
    if (tgt_get(rp, &t)) t_fill(&t, x0, y0, x1, y1, pen, mode & COMPLEMENT);
}

void gfx_rp_text(uint32_t rp, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode)
{
    tgt_t t;
    if (tgt_get(rp, &t)) t_text(&t, x, ytop, s, n, fg, bg, mode, 0);
}

/* Intuition Image: planar data with PlanePick / PlaneOnOff */
void gfx_rp_image(uint32_t rp, uint32_t img, int x, int y)
{
    tgt_t t;
    if (!tgt_get(rp, &t)) return;
    for (int guard = 0; img && guard < 64; guard++, img = rd32(img + 16)) {
        int ix = x + (int16_t)rd16(img), iy = y + (int16_t)rd16(img + 2);
        int w = (int16_t)rd16(img + 4), h = (int16_t)rd16(img + 6), depth = (int16_t)rd16(img + 8);
        uint32_t data = rd32(img + 10);
        int pick = rd8(img + 14), onoff = rd8(img + 15);
        if (w <= 0 || h <= 0 || depth < 0 || depth > 8) continue;
        uint32_t wpr = (uint32_t)(w + 15) / 16 * 2, plane_size = wpr * (uint32_t)h;
        for (int py = 0; py < h; py++)
            for (int px = 0; px < w; px++) {
                int pen = 0, plane = 0;
                for (int b = 0; b < 8; b++) {
                    if (pick & (1 << b)) {
                        if (plane < depth && data) {
                            uint32_t a = data + (uint32_t)plane * plane_size + (uint32_t)py * wpr + (uint32_t)(px >> 3);
                            if (mem_valid(a, 1) && (rd8(a) & (0x80 >> (px & 7)))) pen |= 1 << b;
                        }
                        plane++;
                    } else if (onoff & (1 << b)) pen |= 1 << b;
                }
                tput(&t, ix + px, iy + py, pen, 0);
            }
    }
}

/* ------------------------------------------------------------------ */
/* Screens and palettes                                                */

static gscreen_t *screens[16];

void gfx_register_screen(gscreen_t *s)
{
    for (int i = 0; i < 16; i++) if (!screens[i]) { screens[i] = s; return; }
}

void gfx_unregister_screen(gscreen_t *s)
{
    for (int i = 0; i < 16; i++) if (screens[i] == s) screens[i] = NULL;
}

void gfx_screen_changed(gscreen_t *s)
{
    for (int i = 0; i < MAXCV; i++) if (canvases[i] && canvases[i]->scr == s) canvases[i]->dirty = 1;
    gfx_after_draw();
}

static gscreen_t *screen_by_vp(uint32_t vp)
{
    for (int i = 0; i < 16; i++) if (screens[i] && screens[i]->guest + 44 == vp) return screens[i];
    return NULL;
}

static gscreen_t *screen_by_cm(uint32_t cm)
{
    for (int i = 0; i < 16; i++) if (screens[i] && screens[i]->cmap == cm) return screens[i];
    return NULL;
}

static void set_color(gscreen_t *s, int i, uint32_t rgb)
{
    if (!s || i < 0 || i > 255) return;
    s->pal[i] = rgb & 0xFFFFFF;
    if (s->cmap) {   /* mirror into the ColorMap table (12-bit) */
        uint32_t tab = rd32(s->cmap + 4), cnt = rd16(s->cmap + 2);
        if (tab && (uint32_t)i < cnt)
            wr16(tab + 2 * (uint32_t)i, ((rgb >> 12) & 0xF00) | ((rgb >> 8) & 0xF0) | ((rgb >> 4) & 0xF));
    }
}

static uint32_t rgb4(int r, int g, int b) { return (uint32_t)((r & 15) * 17) << 16 | (uint32_t)((g & 15) * 17) << 8 | (uint32_t)((b & 15) * 17); }

NATIVE(g_SetRGB4)
{
    gscreen_t *s = screen_by_vp(A(0));
    set_color(s, (int)D(0), rgb4((int)D(1), (int)D(2), (int)D(3)));
    if (s) gfx_screen_changed(s);
    return 0;
}

NATIVE(g_SetRGB4CM)
{
    gscreen_t *s = screen_by_cm(A(0));
    set_color(s, (int)D(0), rgb4((int)D(1), (int)D(2), (int)D(3)));
    if (s) gfx_screen_changed(s);
    return 0;
}

NATIVE(g_LoadRGB4)
{
    gscreen_t *s = screen_by_vp(A(0));
    for (uint32_t i = 0; i < D(0) && i < 256; i++) {
        uint32_t v = rd16(A(1) + 2 * i);
        set_color(s, (int)i, rgb4((int)(v >> 8), (int)(v >> 4), (int)v));
    }
    if (s) gfx_screen_changed(s);
    return 0;
}

NATIVE(g_SetRGB32)
{
    gscreen_t *s = screen_by_vp(A(0));
    set_color(s, (int)D(0), (D(1) >> 24) << 16 | (D(2) >> 24) << 8 | (D(3) >> 24));
    if (s) gfx_screen_changed(s);
    return 0;
}

static void load_rgb32(gscreen_t *s, uint32_t t)
{
    for (int guard = 0; guard < 64; guard++) {
        uint32_t hdr = rd32(t), n = hdr >> 16, first = hdr & 0xFFFF;
        if (!n) break;
        t += 4;
        for (uint32_t i = 0; i < n; i++, t += 12)
            set_color(s, (int)(first + i), (rd32(t) >> 24) << 16 | (rd32(t + 4) >> 24) << 8 | (rd32(t + 8) >> 24));
    }
}

NATIVE(g_LoadRGB32)
{
    gscreen_t *s = screen_by_vp(A(0));
    if (s && A(1)) { load_rgb32(s, A(1)); gfx_screen_changed(s); }
    return 0;
}

NATIVE(g_GetRGB4)
{
    gscreen_t *s = screen_by_cm(A(0));
    uint32_t col = s && D(0) < 256 ? s->pal[D(0)] : 0;
    D(0) = ((col >> 12) & 0xF00) | ((col >> 8) & 0xF0) | ((col >> 4) & 0xF);
    return 0;
}

NATIVE(g_GetRGB32)
{
    gscreen_t *s = screen_by_cm(A(0));
    for (uint32_t i = 0; i < D(1); i++) {
        uint32_t col = s && D(0) + i < 256 ? s->pal[D(0) + i] : 0;
        wr32(A(1) + 12 * i, ((col >> 16) & 0xFF) * 0x01010101u);
        wr32(A(1) + 12 * i + 4, ((col >> 8) & 0xFF) * 0x01010101u);
        wr32(A(1) + 12 * i + 8, (col & 0xFF) * 0x01010101u);
    }
    return 0;
}

static int nearest(gscreen_t *s, uint32_t r, uint32_t g, uint32_t b, int maxpen)
{
    int best = 0;
    long bd = -1;
    int n = s ? (1 << s->depth) : 8;
    if (maxpen >= 0 && maxpen + 1 < n) n = maxpen + 1;
    for (int i = 0; i < n; i++) {
        uint32_t col = s ? s->pal[i] : g_wb_palette[i & 7];
        long dr = (long)((col >> 16) & 0xFF) - (long)r, dg = (long)((col >> 8) & 0xFF) - (long)g, db = (long)(col & 0xFF) - (long)b;
        long d = dr * dr + dg * dg + db * db;
        if (bd < 0 || d < bd) { bd = d; best = i; }
    }
    return best;
}

NATIVE(g_ObtainBestPenA) { D(0) = (uint32_t)nearest(screen_by_cm(A(0)), D(1) >> 24, D(2) >> 24, D(3) >> 24, -1); return 0; }
NATIVE(g_FindColor) { D(0) = (uint32_t)nearest(screen_by_cm(A(3)), D(1) >> 24, D(2) >> 24, D(3) >> 24, (int)D(4)); return 0; }

NATIVE(g_ObtainPen)
{
    gscreen_t *s = screen_by_cm(A(0));
    int n = (int)(int32_t)D(0);
    if (!s) { D(0) = (uint32_t)-1; return 0; }
    if (n < 0) n = (1 << s->depth) - 1;    /* take the highest pen */
    set_color(s, n, (D(1) >> 24) << 16 | (D(2) >> 24) << 8 | (D(3) >> 24));
    gfx_screen_changed(s);
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(g_Nop)  { return 0; }
NATIVE(g_Zero) { D(0) = 0; return 0; }

NATIVE(g_GetVPModeID) { D(0) = 0x00029004; return 0; }   /* PAL hires interlaced */

/* ------------------------------------------------------------------ */
/* RastPort state                                                      */

static uint32_t default_font;

uint32_t gfx_default_font(void) { return default_font; }

void gfx_init_rastport(uint32_t rp)
{
    memset(H(rp), 0, RP_SIZE);
    wr8(rp + RP_MASK, 0xFF);
    wr8(rp + RP_FGPEN, 1);
    wr8(rp + RP_BGPEN, 0);
    wr8(rp + RP_AOLPEN, 1);
    wr8(rp + RP_DRAWMODE, JAM2);
    wr16(rp + RP_LINEPTRN, 0xFFFF);
    wr32(rp + RP_FONT, default_font);
    wr16(rp + RP_TXHEIGHT, 8);
    wr16(rp + RP_TXWIDTH, 8);
    wr16(rp + RP_TXBASELINE, 6);
}

NATIVE(g_InitRastPort) { gfx_init_rastport(A(1)); return 0; }
NATIVE(g_SetAPen) { wr8(A(1) + RP_FGPEN, D(0)); return 0; }
NATIVE(g_SetBPen) { wr8(A(1) + RP_BGPEN, D(0)); return 0; }
NATIVE(g_SetDrMd) { wr8(A(1) + RP_DRAWMODE, D(0)); return 0; }
NATIVE(g_SetABPenDrMd) { wr8(A(1) + RP_FGPEN, D(0)); wr8(A(1) + RP_BGPEN, D(1)); wr8(A(1) + RP_DRAWMODE, D(2)); return 0; }
NATIVE(g_SetOutlinePen) { uint32_t o = rd8(A(0) + RP_AOLPEN); wr8(A(0) + RP_AOLPEN, D(0)); wr16(A(0) + RP_FLAGS, rd16(A(0) + RP_FLAGS) | 0x8); D(0) = o; return 0; }
NATIVE(g_SetWriteMask) { wr8(A(0) + RP_MASK, D(0)); D(0) = 1; return 0; }
NATIVE(g_GetAPen) { D(0) = rd8(A(0) + RP_FGPEN); return 0; }
NATIVE(g_GetBPen) { D(0) = rd8(A(0) + RP_BGPEN); return 0; }
NATIVE(g_GetDrMd) { D(0) = rd8(A(0) + RP_DRAWMODE); return 0; }
NATIVE(g_Move) { wr16(A(1) + RP_CPX, D(0)); wr16(A(1) + RP_CPY, D(1)); return 0; }

NATIVE(g_SetSoftStyle)
{
    uint32_t st = (rd8(A(1) + RP_ALGOSTYLE) & ~D(1)) | (D(0) & D(1) & 3);
    wr8(A(1) + RP_ALGOSTYLE, st);
    D(0) = st;
    return 0;
}
NATIVE(g_AskSoftStyle) { D(0) = 3; return 0; }   /* underline and bold can be synthesized */

static int rp_mode(uint32_t rp) { return rd8(rp + RP_DRAWMODE); }

NATIVE(g_Draw)
{
    uint32_t rp = A(1);
    tgt_t t;
    int x0 = (int16_t)rd16(rp + RP_CPX), y0 = (int16_t)rd16(rp + RP_CPY);
    if (tgt_get(rp, &t))
        t_line(&t, x0, y0, (int16_t)D(0), (int16_t)D(1), rd8(rp + RP_FGPEN), rp_mode(rp) & COMPLEMENT, (uint16_t)rd16(rp + RP_LINEPTRN));
    wr16(rp + RP_CPX, D(0));
    wr16(rp + RP_CPY, D(1));
    gfx_after_draw();
    return 0;
}

NATIVE(g_PolyDraw)
{
    uint32_t rp = A(1), tab = A(0);
    tgt_t t;
    int x = (int16_t)rd16(rp + RP_CPX), y = (int16_t)rd16(rp + RP_CPY);
    int ok = tgt_get(rp, &t);
    for (uint32_t i = 0; i < (D(0) & 0xFFFF); i++) {
        int nx = (int16_t)rd16(tab + 4 * i), ny = (int16_t)rd16(tab + 4 * i + 2);
        if (ok) t_line(&t, x, y, nx, ny, rd8(rp + RP_FGPEN), rp_mode(rp) & COMPLEMENT, (uint16_t)rd16(rp + RP_LINEPTRN));
        x = nx; y = ny;
    }
    wr16(rp + RP_CPX, x);
    wr16(rp + RP_CPY, y);
    gfx_after_draw();
    return 0;
}

NATIVE(g_RectFill)
{
    uint32_t rp = A(1);
    gfx_rp_fill(rp, (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), rd8(rp + RP_FGPEN), rp_mode(rp));
    gfx_after_draw();
    return 0;
}

NATIVE(g_EraseRect)
{
    gfx_rp_fill(A(1), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), 0, JAM2);
    gfx_after_draw();
    return 0;
}

NATIVE(g_SetRast)
{
    tgt_t t;
    if (tgt_get(A(1), &t)) t_fill(&t, -t.ox + t.x0, -t.oy + t.y0, -t.ox + t.x1, -t.oy + t.y1, (int)D(0), 0);
    gfx_after_draw();
    return 0;
}

NATIVE(g_WritePixel)
{
    tgt_t t;
    uint32_t rp = A(1);
    if (tgt_get(rp, &t)) tput(&t, (int16_t)D(0), (int16_t)D(1), rd8(rp + RP_FGPEN), rp_mode(rp) & COMPLEMENT);
    D(0) = 0;
    gfx_after_draw();
    return 0;
}

NATIVE(g_ReadPixel)
{
    tgt_t t;
    D(0) = tgt_get(A(1), &t) ? (uint32_t)tread(&t, (int16_t)D(0), (int16_t)D(1)) : (uint32_t)-1;
    return 0;
}

NATIVE(g_Text)
{
    uint32_t rp = A(1), s = A(0), n = D(0) & 0xFFFF;
    tgt_t t;
    int x = (int16_t)rd16(rp + RP_CPX), y = (int16_t)rd16(rp + RP_CPY) - 6;
    if (n && tgt_get(rp, &t) && mem_valid(s, n))
        t_text(&t, x, y, H(s), (int)n, rd8(rp + RP_FGPEN), rd8(rp + RP_BGPEN), rp_mode(rp), rd8(rp + RP_ALGOSTYLE));
    wr16(rp + RP_CPX, (uint32_t)(x + 8 * (int)n));
    D(0) = 0;
    gfx_after_draw();
    return 0;
}

NATIVE(g_TextLength) { D(0) = (D(0) & 0xFFFF) * 8; return 0; }

NATIVE(g_TextExtent)
{
    uint32_t te = A(2), n = D(0) & 0xFFFF;
    wr16(te, n * 8);
    wr16(te + 2, 8);
    wr16(te + 4, 0);
    wr16(te + 6, (uint32_t)-6);
    wr16(te + 8, n ? n * 8 - 1 : 0);
    wr16(te + 10, 1);
    return 0;
}

NATIVE(g_TextFit)
{
    uint32_t n = D(0) & 0xFFFF, maxw = D(2) & 0xFFFF;
    uint32_t fit = maxw / 8;
    if (fit > n) fit = n;
    if (A(2)) { wr16(A(2), fit * 8); wr16(A(2) + 2, 8); wr16(A(2) + 4, 0); wr16(A(2) + 6, (uint32_t)-6); wr16(A(2) + 8, fit ? fit * 8 - 1 : 0); wr16(A(2) + 10, 1); }
    D(0) = fit;
    return 0;
}

NATIVE(g_OpenFont) { D(0) = default_font; return 0; }   /* every font request gets the 8x8 font */
NATIVE(g_CloseFont) { return 0; }

NATIVE(g_SetFont)
{
    uint32_t rp = A(1);
    wr32(rp + RP_FONT, A(0) ? A(0) : default_font);
    wr16(rp + RP_TXHEIGHT, 8);
    wr16(rp + RP_TXWIDTH, 8);
    wr16(rp + RP_TXBASELINE, 6);
    D(0) = 0;
    return 0;
}

NATIVE(g_AskFont)
{
    uint32_t ta = A(0);
    wr32(ta, rd32(default_font + LN_NAME));
    wr16(ta + 4, 8);
    wr8(ta + 6, 0);
    wr8(ta + 7, 0x41);
    return 0;
}

/* ellipse outline (midpoint algorithm) */
static void ellipse_points(tgt_t *t, int cx, int cy, int a, int b, int pen, int compl)
{
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    long a2 = (long)a * a, b2 = (long)b * b;
    int x = 0, y = b;
    long d = b2 - a2 * b + a2 / 4;
    while (b2 * x <= a2 * y) {
        tput(t, cx + x, cy + y, pen, compl); tput(t, cx - x, cy + y, pen, compl);
        tput(t, cx + x, cy - y, pen, compl); tput(t, cx - x, cy - y, pen, compl);
        if (d < 0) d += b2 * (2 * x + 3);
        else { d += b2 * (2 * x + 3) + a2 * (-2 * y + 2); y--; }
        x++;
    }
    d = b2 * (2 * x + 1) * (2 * x + 1) / 4 + a2 * (long)(y - 1) * (y - 1) - a2 * b2;
    while (y >= 0) {
        tput(t, cx + x, cy + y, pen, compl); tput(t, cx - x, cy + y, pen, compl);
        tput(t, cx + x, cy - y, pen, compl); tput(t, cx - x, cy - y, pen, compl);
        if (d > 0) d += a2 * (-2 * y + 3);
        else { d += b2 * (2 * x + 2) + a2 * (-2 * y + 3); x++; }
        y--;
    }
}

NATIVE(g_DrawEllipse)
{
    tgt_t t;
    uint32_t rp = A(1);
    if (tgt_get(rp, &t)) ellipse_points(&t, (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), rd8(rp + RP_FGPEN), rp_mode(rp) & COMPLEMENT);
    gfx_after_draw();
    return 0;
}

/* Area fill: vertices are collected per RastPort on the host side */
#define MAXAREA 1024
typedef struct { uint32_t rp; int n; int16_t x[MAXAREA], y[MAXAREA]; int16_t start[MAXAREA]; } area_t;
static area_t areas[4];

static area_t *area_for(uint32_t rp, int create)
{
    for (int i = 0; i < 4; i++) if (areas[i].rp == rp) return &areas[i];
    if (!create) return NULL;
    for (int i = 0; i < 4; i++) if (!areas[i].rp) { areas[i].rp = rp; areas[i].n = 0; return &areas[i]; }
    areas[0].rp = rp; areas[0].n = 0;
    return &areas[0];
}

static void area_add(area_t *ar, int x, int y, int start)
{
    if (ar->n >= MAXAREA) return;
    ar->x[ar->n] = (int16_t)x; ar->y[ar->n] = (int16_t)y; ar->start[ar->n] = (int16_t)start;
    ar->n++;
}

NATIVE(g_InitArea) { D(0) = 0; return 0; }
NATIVE(g_AreaMove) { area_t *a = area_for(A(1), 1); area_add(a, (int16_t)D(0), (int16_t)D(1), 1); wr16(A(1) + RP_CPX, D(0)); wr16(A(1) + RP_CPY, D(1)); D(0) = 0; return 0; }
NATIVE(g_AreaDraw) { area_t *a = area_for(A(1), 1); area_add(a, (int16_t)D(0), (int16_t)D(1), 0); D(0) = 0; return 0; }

NATIVE(g_AreaEllipse)
{
    area_t *a = area_for(A(1), 1);
    int cx = (int16_t)D(0), cy = (int16_t)D(1), ra = (int16_t)D(2), rb = (int16_t)D(3);
    for (int i = 0; i < 64; i++) {
        double ang = i * 6.283185307179586 / 64;
        area_add(a, cx + (int)lround(ra * cos(ang)), cy + (int)lround(rb * sin(ang)), i == 0);
    }
    D(0) = 0;
    return 0;
}

static int cmp_int(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* index of the vertex following i in its (implicitly closed) polygon */
static int area_next(const area_t *a, int i)
{
    if (i + 1 < a->n && !a->start[i + 1]) return i + 1;
    int s = i;
    while (s > 0 && !a->start[s]) s--;
    return s;
}

NATIVE(g_AreaEnd)
{
    uint32_t rp = A(1);
    area_t *a = area_for(rp, 0);
    tgt_t t;
    if (!a || a->n < 2 || !tgt_get(rp, &t)) { if (a) a->rp = 0; D(0) = 0; return 0; }
    int ymin = 32767, ymax = -32768;
    for (int i = 0; i < a->n; i++) { if (a->y[i] < ymin) ymin = a->y[i]; if (a->y[i] > ymax) ymax = a->y[i]; }
    int pen = rd8(rp + RP_FGPEN), compl = rp_mode(rp) & COMPLEMENT;
    static int xs[MAXAREA];
    for (int y = ymin; y <= ymax; y++) {          /* even-odd scanline fill */
        int nx = 0;
        for (int i = 0; i < a->n; i++) {
            int j = area_next(a, i);
            int y0 = a->y[i], y1 = a->y[j], x0 = a->x[i], x1 = a->x[j];
            if (y0 == y1) continue;
            if ((y >= y0 && y < y1) || (y >= y1 && y < y0))
                if (nx < MAXAREA) xs[nx++] = x0 + (int)((long)(y - y0) * (x1 - x0) / (y1 - y0));
        }
        qsort(xs, (size_t)nx, sizeof(int), cmp_int);
        for (int k = 0; k + 1 < nx; k += 2)
            for (int x = xs[k]; x <= xs[k + 1]; x++) tput(&t, x, y, pen, compl);
    }
    if (rd16(rp + RP_FLAGS) & 0x8)                /* AREAOUTLINE */
        for (int i = 0; i < a->n; i++) {
            int j = area_next(a, i);
            t_line(&t, a->x[i], a->y[i], a->x[j], a->y[j], rd8(rp + RP_AOLPEN), 0, 0xFFFF);
        }
    a->rp = 0;
    D(0) = 0;
    gfx_after_draw();
    return 0;
}

NATIVE(g_ScrollRaster)
{
    uint32_t rp = A(1);
    int dx = (int16_t)D(0), dy = (int16_t)D(1), x0 = (int16_t)D(2), y0 = (int16_t)D(3), x1 = (int16_t)D(4), y1 = (int16_t)D(5);
    tgt_t t;
    if (x1 < x0 || y1 < y0 || !tgt_get(rp, &t)) return 0;
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    uint8_t *buf = malloc((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sx = x + dx, sy = y + dy;
            buf[(size_t)y * w + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? (uint8_t)tread(&t, x0 + sx, y0 + sy) : rd8(rp + RP_BGPEN);
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) tput(&t, x0 + x, y0 + y, buf[(size_t)y * w + x], 0);
    free(buf);
    gfx_after_draw();
    return 0;
}

/* ------------------------------------------------------------------ */
/* Bitmaps and blits                                                   */

NATIVE(g_InitBitMap)
{
    uint32_t bm = A(0);
    wr16(bm, ((D(1) & 0xFFFF) + 15) / 16 * 2);
    wr16(bm + 2, D(2));
    wr8(bm + 4, 0);
    wr8(bm + 5, D(0));
    wr16(bm + 6, 0);
    return 0;
}

NATIVE(g_AllocBitMap)
{
    uint32_t w = D(0), h = D(1), depth = D(2) > 8 ? 8 : D(2), flags = D(3);
    uint32_t bpr = (w + 15) / 16 * 2;
    uint32_t bm = mem_alloc(40, MEMF_PUBLIC | MEMF_CLEAR);
    if (!bm) { D(0) = 0; return 0; }
    wr16(bm, bpr);
    wr16(bm + 2, h);
    wr8(bm + 5, depth);
    for (uint32_t i = 0; i < depth; i++) {
        uint32_t p = mem_alloc(bpr * h > 0 ? bpr * h : 2, MEMF_CHIP | ((flags & 1) ? MEMF_CLEAR : 0));
        if (!p) { D(0) = 0; return 0; }
        wr32(bm + 8 + 4 * i, p);
    }
    D(0) = bm;
    return 0;
}

NATIVE(g_FreeBitMap)
{
    uint32_t bm = A(0);
    if (!bm) return 0;
    uint32_t sz = rd16(bm) * rd16(bm + 2);
    for (uint32_t i = 0; i < rd8(bm + 5); i++) {
        uint32_t p = rd32(bm + 8 + 4 * i);
        if (p && p != 0xFFFFFFFFu) mem_free(p, sz ? sz : 2);
    }
    mem_free(bm, 40);
    return 0;
}

NATIVE(g_GetBitMapAttr)
{
    uint32_t bm = A(0);
    switch (D(1)) {
    case 0: D(0) = rd16(bm + 2); break;          /* BMA_HEIGHT */
    case 4: D(0) = rd8(bm + 5); break;           /* BMA_DEPTH */
    case 8: D(0) = rd16(bm) * 8; break;          /* BMA_WIDTH */
    default: D(0) = 0;
    }
    return 0;
}

NATIVE(g_AllocRaster) { D(0) = mem_alloc((D(0) + 15) / 16 * 2 * D(1), MEMF_CHIP); return 0; }
NATIVE(g_FreeRaster)  { if (A(0)) mem_free(A(0), (D(0) + 15) / 16 * 2 * D(1)); return 0; }

NATIVE(g_BltClear)
{
    uint32_t n = D(0);
    if (D(1) & 2) n = (n >> 16) * (n & 0xFFFF);
    if (A(1) && mem_valid(A(1), n)) memset(H(A(1)), 0, n);
    D(0) = 0;
    return 0;
}

/* a planar BitMap as a read source */
static void bm_tgt(uint32_t bm, tgt_t *t)
{
    memset(t, 0, sizeof *t);
    t->bpr = rd16(bm);
    t->depth = rd8(bm + 5) > 8 ? 8 : rd8(bm + 5);
    for (int i = 0; i < t->depth; i++) t->planes[i] = rd32(bm + 8 + 4 * i);
    t->x1 = (int)t->bpr * 8 - 1;
    t->y1 = (int)rd16(bm + 2) - 1;
    t->mask = 0xFF;
}

/* minterm: result bit = minterm bit (4 + 2*src + dst) */
static void blit(tgt_t *s, int xs, int ys, tgt_t *d, int xd, int yd, int w, int h, uint32_t minterm)
{
    if (w <= 0 || h <= 0) return;
    uint8_t *buf = malloc((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) buf[(size_t)y * w + x] = (uint8_t)tread(s, xs + x, ys + y);
    uint8_t m = (uint8_t)minterm;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sp = buf[(size_t)y * w + x], pen;
            if (m == 0xC0) pen = sp;
            else {
                int dp = tread(d, xd + x, yd + y);
                pen = 0;
                for (int b = 0; b < 8; b++) {
                    int sb = (sp >> b) & 1, db = (dp >> b) & 1;
                    if ((m >> (4 + 2 * sb + db)) & 1) pen |= 1 << b;
                }
            }
            tput(d, xd + x, yd + y, pen, 0);
        }
    free(buf);
}

NATIVE(g_BltBitMapRastPort)
{
    tgt_t s, d;
    bm_tgt(A(0), &s);
    if (tgt_get(A(1), &d)) blit(&s, (int16_t)D(0), (int16_t)D(1), &d, (int16_t)D(2), (int16_t)D(3), (int16_t)D(4), (int16_t)D(5), D(6));
    gfx_after_draw();
    return 0;
}

NATIVE(g_BltBitMap)
{
    tgt_t s, d;
    bm_tgt(A(0), &s);
    bm_tgt(A(1), &d);
    d.mask = (uint8_t)D(7);
    blit(&s, (int16_t)D(0), (int16_t)D(1), &d, (int16_t)D(2), (int16_t)D(3), (int16_t)D(4), (int16_t)D(5), D(6));
    D(0) = (uint32_t)d.depth;
    return 0;
}

NATIVE(g_ClipBlit)
{
    tgt_t s, d;
    if (tgt_get(A(0), &s) && tgt_get(A(1), &d))
        blit(&s, (int16_t)D(0), (int16_t)D(1), &d, (int16_t)D(2), (int16_t)D(3), (int16_t)D(4), (int16_t)D(5), D(6));
    gfx_after_draw();
    return 0;
}

/* chunky pixel arrays (V36+) */
NATIVE(g_WritePixelArray8)
{
    tgt_t t;
    int x0 = (int)(D(0) & 0xFFFF), y0 = (int)(D(1) & 0xFFFF), x1 = (int)(D(2) & 0xFFFF), y1 = (int)(D(3) & 0xFFFF);
    uint32_t arr = A(2), w = (uint32_t)(x1 - x0 + 1);
    if (x1 >= x0 && y1 >= y0 && tgt_get(A(0), &t))
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) tput(&t, x, y, rd8(arr + (uint32_t)(y - y0) * ((w + 15) & ~15u) + (uint32_t)(x - x0)), 0);
    D(0) = (uint32_t)((x1 - x0 + 1) * (y1 - y0 + 1));
    gfx_after_draw();
    return 0;
}

NATIVE(g_WritePixelLine8)
{
    tgt_t t;
    int x0 = (int)(D(0) & 0xFFFF), y = (int)(D(1) & 0xFFFF), w = (int)(D(2) & 0xFFFF);
    if (tgt_get(A(0), &t))
        for (int x = 0; x < w; x++) tput(&t, x0 + x, y, rd8(A(2) + (uint32_t)x), 0);
    D(0) = (uint32_t)w;
    gfx_after_draw();
    return 0;
}

NATIVE(g_ReadPixelArray8)
{
    tgt_t t;
    int x0 = (int)(D(0) & 0xFFFF), y0 = (int)(D(1) & 0xFFFF), x1 = (int)(D(2) & 0xFFFF), y1 = (int)(D(3) & 0xFFFF);
    uint32_t arr = A(2), w = (uint32_t)(x1 - x0 + 1);
    if (x1 >= x0 && y1 >= y0 && tgt_get(A(0), &t))
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) wr8(arr + (uint32_t)(y - y0) * ((w + 15) & ~15u) + (uint32_t)(x - x0), (uint32_t)tread(&t, x, y));
    D(0) = (uint32_t)((x1 - x0 + 1) * (y1 - y0 + 1));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Frame pacing                                                        */

static uint64_t next_tof;

NATIVE(g_WaitTOF)
{
    uint64_t t = now_ms();
    if (next_tof < t) next_tof = t;
    next_tof += 20;   /* 50 Hz, like PAL */
    last_present = 0;
    if (g_gui_pump) g_gui_pump(0); else gfx_present_all();
    uint64_t t2 = now_ms();
    if (next_tof > t2) {
        struct timespec ts = { 0, (long)(next_tof - t2) * 1000000L };
        nanosleep(&ts, NULL);
    }
    return 0;
}

NATIVE(g_VBeamPos) { D(0) = (uint32_t)((now_ms() * 15625 / 1000) % 312); return 0; }

static const native_def_t gfx_natives[] = {
    { "SetAPen", g_SetAPen }, { "SetBPen", g_SetBPen }, { "SetDrMd", g_SetDrMd }, { "SetABPenDrMd", g_SetABPenDrMd },
    { "SetOutlinePen", g_SetOutlinePen }, { "SetWriteMask", g_SetWriteMask }, { "SetMaxPen", g_Nop },
    { "GetAPen", g_GetAPen }, { "GetBPen", g_GetBPen }, { "GetDrMd", g_GetDrMd },
    { "Move", g_Move }, { "Draw", g_Draw }, { "PolyDraw", g_PolyDraw }, { "RectFill", g_RectFill },
    { "EraseRect", g_EraseRect }, { "SetRast", g_SetRast }, { "WritePixel", g_WritePixel }, { "ReadPixel", g_ReadPixel },
    { "Text", g_Text }, { "TextLength", g_TextLength }, { "TextExtent", g_TextExtent }, { "TextFit", g_TextFit },
    { "OpenFont", g_OpenFont }, { "CloseFont", g_CloseFont }, { "SetFont", g_SetFont }, { "AskFont", g_AskFont },
    { "SetSoftStyle", g_SetSoftStyle }, { "AskSoftStyle", g_AskSoftStyle },
    { "DrawEllipse", g_DrawEllipse }, { "InitArea", g_InitArea }, { "AreaMove", g_AreaMove },
    { "AreaDraw", g_AreaDraw }, { "AreaEnd", g_AreaEnd }, { "AreaEllipse", g_AreaEllipse },
    { "InitTmpRas", g_Zero }, { "ScrollRaster", g_ScrollRaster }, { "InitRastPort", g_InitRastPort },
    { "SetRGB4", g_SetRGB4 }, { "SetRGB4CM", g_SetRGB4CM }, { "LoadRGB4", g_LoadRGB4 }, { "SetRGB32", g_SetRGB32 },
    { "LoadRGB32", g_LoadRGB32 }, { "GetRGB4", g_GetRGB4 }, { "GetRGB32", g_GetRGB32 },
    { "ObtainBestPenA", g_ObtainBestPenA }, { "ObtainPen", g_ObtainPen }, { "ReleasePen", g_Nop }, { "FindColor", g_FindColor },
    { "GetVPModeID", g_GetVPModeID }, { "ModeNotAvailable", g_Zero },
    { "InitBitMap", g_InitBitMap }, { "AllocBitMap", g_AllocBitMap }, { "FreeBitMap", g_FreeBitMap },
    { "GetBitMapAttr", g_GetBitMapAttr }, { "AllocRaster", g_AllocRaster }, { "FreeRaster", g_FreeRaster },
    { "BltClear", g_BltClear }, { "BltBitMapRastPort", g_BltBitMapRastPort }, { "BltBitMap", g_BltBitMap },
    { "ClipBlit", g_ClipBlit }, { "WritePixelArray8", g_WritePixelArray8 }, { "WritePixelLine8", g_WritePixelLine8 },
    { "ReadPixelArray8", g_ReadPixelArray8 },
    { "WaitTOF", g_WaitTOF }, { "WaitBlit", g_Nop }, { "OwnBlitter", g_Nop }, { "DisownBlitter", g_Nop },
    { "VBeamPos", g_VBeamPos }, { "LoadView", g_Nop }, { "MakeVPort", g_Zero }, { "MrgCop", g_Zero },
    { 0, 0 }
};

/* default font: a real TextFont with a font strike, like topaz/8 */
static uint32_t make_font(void)
{
    uint32_t tf = mem_alloc(52, MEMF_PUBLIC | MEMF_CLEAR);
    const int nch = 95, mod = nch;          /* one byte per glyph per row */
    uint32_t data = mem_alloc(8 * mod, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t loc = mem_alloc(4 * (nch + 1), MEMF_PUBLIC | MEMF_CLEAR);
    for (int c = 0; c < nch; c++) {
        for (int r = 0; r < 8; r++) wr8(data + (uint32_t)(r * mod + c), font8x8[c][r]);
        wr32(loc + 4 * (uint32_t)c, ((uint32_t)c * 8) << 16 | 8);
    }
    wr32(loc + 4 * nch, ((uint32_t)('?' - 32) * 8) << 16 | 8);   /* glyph for missing chars */
    wr8(tf + LN_TYPE, 12);                    /* NT_FONT */
    wr32(tf + LN_NAME, guest_strdup("topaz.font"));
    wr16(tf + 20, 8);                         /* tf_YSize */
    wr8(tf + 22, 0);                          /* tf_Style */
    wr8(tf + 23, 0x41);                       /* FPF_ROMFONT | FPF_DESIGNED */
    wr16(tf + 24, 8);                         /* tf_XSize */
    wr16(tf + 26, 6);                         /* tf_Baseline */
    wr16(tf + 28, 1);                         /* tf_BoldSmear */
    wr8(tf + 32, 32);                         /* tf_LoChar */
    wr8(tf + 33, 126);                        /* tf_HiChar */
    wr32(tf + 34, data);
    wr16(tf + 38, (uint32_t)mod);
    wr32(tf + 40, loc);
    return tf;
}

void gfx_lib_init(uint32_t gb)
{
    if (!default_font) default_font = make_font();
    list_init(gb + 140);                      /* TextFonts */
    list_addtail(gb + 140, default_font);
    wr32(gb + 154, default_font);             /* DefaultFont */
    wr16(gb + 206, 4);                        /* DisplayFlags = PAL */
    wr16(gb + 212, 312);                      /* MaxDisplayRow */
    wr16(gb + 216, 256);                      /* NormalDisplayRows */
    wr16(gb + 218, 640);                      /* NormalDisplayColumns */
    wr8(gb + 236, 0x0F);                      /* ChipRevBits0: AGA */
}

void gfx_init(void)
{
    hle_register("graphics.library", gfx_natives);
    if (!default_font) default_font = 0;      /* created when graphics.library opens */
}

uint32_t gfx_ensure_font(void)
{
    if (!default_font) default_font = make_font();
    return default_font;
}
