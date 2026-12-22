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
#include <dirent.h>
#include <strings.h>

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

static uint32_t *rgb_new(int w, int h, uint32_t fill)
{
    uint32_t *p = malloc((size_t)w * h * 4);
    for (size_t i = 0; i < (size_t)w * h; i++) p[i] = fill;
    return p;
}

canvas_t *canvas_new(int w, int h, gscreen_t *scr)
{
    canvas_t *cv = calloc(1, sizeof *cv);
    cv->w = w > 0 ? w : 1;
    cv->h = h > 0 ? h : 1;
    cv->pix = calloc((size_t)cv->w * cv->h, 1);
    if (scr && scr->truecolor) cv->rgb = rgb_new(cv->w, cv->h, scr->pal[0]);
    cv->scr = scr;
    cv->dirty = 1;
    for (int i = 0; i < MAXCV; i++) if (!canvases[i]) { canvases[i] = cv; break; }
    return cv;
}

void canvas_free(canvas_t *cv)
{
    for (int i = 0; i < MAXCV; i++) if (canvases[i] == cv) canvases[i] = NULL;
    free(cv->pix);
    free(cv->rgb);
    free(cv);
}

static const uint32_t *default_pal(void);

void canvas_resize(canvas_t *cv, int w, int h)
{
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    uint8_t *n = calloc((size_t)w * h, 1);
    int cw = w < cv->w ? w : cv->w;
    for (int y = 0; y < h && y < cv->h; y++)
        memcpy(n + (size_t)y * w, cv->pix + (size_t)y * cv->w, (size_t)cw);
    free(cv->pix);
    cv->pix = n;
    if (cv->rgb) {
        uint32_t *r = rgb_new(w, h, (cv->scr ? cv->scr->pal : default_pal())[0]);   /* pen 0, as pix */
        for (int y = 0; y < h && y < cv->h; y++)
            memcpy(r + (size_t)y * w, cv->rgb + (size_t)y * cv->w, (size_t)cw * 4);
        free(cv->rgb);
        cv->rgb = r;
    }
    cv->w = w;
    cv->h = h;
    cv->dirty = 1;
}

/* copy a rectangle between canvases of the same kind (no clipping beyond the bounds) */
void cv_copy(canvas_t *dst, int dx, int dy, const canvas_t *src, int sx, int sy, int w, int h)
{
    if (sx < 0) { w += sx; dx -= sx; sx = 0; }
    if (sy < 0) { h += sy; dy -= sy; sy = 0; }
    if (dx < 0) { w += dx; sx -= dx; dx = 0; }
    if (dy < 0) { h += dy; sy -= dy; dy = 0; }
    if (sx + w > src->w) w = src->w - sx;
    if (sy + h > src->h) h = src->h - sy;
    if (dx + w > dst->w) w = dst->w - dx;
    if (dy + h > dst->h) h = dst->h - dy;
    if (w <= 0 || h <= 0) return;
    for (int y = 0; y < h; y++) {
        memcpy(dst->pix + (size_t)(dy + y) * dst->w + dx, src->pix + (size_t)(sy + y) * src->w + sx, (size_t)w);
        if (dst->rgb && src->rgb)
            memcpy(dst->rgb + (size_t)(dy + y) * dst->w + dx, src->rgb + (size_t)(sy + y) * src->w + sx, (size_t)w * 4);
    }
    dst->dirty = 1;
}

/* a chipset screen of 6 planes in Extra Halfbrite: colours 32-63 are 0-31 at
   half brightness, and no program sets them */
static int scr_ehb(const gscreen_t *s)
{
    return s->depth == 6 && !s->truecolor && (s->modeid & 0x8880) == 0x80 && !rtg_mode_depth(s->modeid);
}

void gfx_halfbrite(gscreen_t *s)
{
    if (scr_ehb(s)) for (int i = 0; i < 32; i++) s->pal[i + 32] = (s->pal[i] >> 1) & 0x7F7F7F;
}

/* a Hold-And-Modify screen (6 or 8 planes) as colours: the two high bits of a
   pixel say a palette's colour (0), or the one at the left with its blue (1),
   red (2) or green (3) changed. NULL on any other screen */
static uint32_t *cv_ham(const canvas_t *cv)
{
    static uint32_t *buf;
    static size_t cap;
    const gscreen_t *s = cv->scr;
    if (cv->rgb || !s || s->truecolor || !(s->modeid & 0x800) || (s->depth != 6 && s->depth != 8) || rtg_mode_depth(s->modeid)) return NULL;
    size_t n = (size_t)cv->w * cv->h;
    if (n > cap) {
        uint32_t *b = realloc(buf, n * 4);
        if (!b) return NULL;
        buf = b; cap = n;
    }
    int bits = s->depth - 2;
    static const int shift[4] = { 0, 0, 16, 8 };
    for (int y = 0; y < cv->h; y++) {
        const uint8_t *p = cv->pix + (size_t)y * cv->w;
        uint32_t *o = buf + (size_t)y * cv->w, c = s->pal[0] & 0xFFFFFF;
        for (int x = 0; x < cv->w; x++) {
            uint32_t v = p[x] & ((1u << bits) - 1);
            int k = p[x] >> bits & 3;
            if (!k) c = s->pal[v] & 0xFFFFFF;
            else {
                uint32_t old = c >> shift[k] & 0xFF;
                v = bits == 4 ? v * 17 : v << 2 | (old & 3);         /* HAM8 keeps the two low bits */
                c = (c & ~(0xFFu << shift[k])) | v << shift[k];
            }
            o[x] = c;
        }
    }
    return buf;
}

int cv_present(canvas_t *cv)
{
    if (!cv->disp || !cv->scr) return 1;
    if (cv->rgb) return disp_present_rgb(cv->disp, cv->rgb, cv->w, cv->h);
    uint32_t *ham = cv_ham(cv);
    if (ham) return disp_present_rgb(cv->disp, ham, cv->w, cv->h);
    return disp_present(cv->disp, cv->pix, cv->w, cv->h, cv->scr->pal);
}

int cv_save_bmp(canvas_t *cv, const char *path)
{
    if (cv->rgb) return disp_save_bmp_rgb(path, cv->rgb, cv->w, cv->h);
    uint32_t *ham = cv_ham(cv);
    if (ham) return disp_save_bmp_rgb(path, ham, cv->w, cv->h);
    return cv->scr ? disp_save_bmp(path, cv->pix, cv->w, cv->h, cv->scr->pal) : 0;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

void (*g_compose_hook)(void);

void gfx_present_all(void)
{
    if (g_compose_hook) g_compose_hook();
    for (int i = 0; i < MAXCV; i++) {
        canvas_t *cv = canvases[i];
        if (cv && cv->dirty && cv->disp && cv->scr)
            cv->dirty = !cv_present(cv);          /* not yet at its new size: again later */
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

/* from every library call: while a program works without waiting or drawing
   (a Workbench window reading its drawer), the host still gets to show and
   repaint the windows, as a new window must show its frame at once */
void gfx_keepalive(void)
{
    static uint64_t last;
    uint64_t t = now_ms();
    if (t - last < 30) return;
    last = t;
    if (disp_keepalive())
        for (int i = 0; i < MAXCV; i++) if (canvases[i]) canvases[i]->dirty = 1;
    if (t - last_present >= 30) { last_present = t; gfx_present_all(); }
}

void cv_fill(canvas_t *cv, int x0, int y0, int x1, int y1, int pen)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= cv->w) x1 = cv->w - 1;
    if (y1 >= cv->h) y1 = cv->h - 1;
    for (int y = y0; y <= y1; y++)
        if (x1 >= x0) {
            memset(cv->pix + (size_t)y * cv->w + x0, pen, (size_t)(x1 - x0 + 1));
            if (cv->rgb) {
                uint32_t c = cv->scr->pal[pen & 255], *r = cv->rgb + (size_t)y * cv->w;
                for (int x = x0; x <= x1; x++) r[x] = c;
            }
        }
    cv->dirty = 1;
}

void cv_xor_rect(canvas_t *cv, int x0, int y0, int x1, int y1, int mask)
{
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < cv->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < cv->w; x++)
        {
            cv->pix[(size_t)y * cv->w + x] ^= (uint8_t)mask;
            if (cv->rgb) cv->rgb[(size_t)y * cv->w + x] ^= 0xFFFFFF;
        }
    cv->dirty = 1;
}

static inline void cv_plot(canvas_t *cv, int x, int y, int pen)
{
    if (x >= 0 && y >= 0 && x < cv->w && y < cv->h) {
        cv->pix[(size_t)y * cv->w + x] = (uint8_t)pen;
        if (cv->rgb) cv->rgb[(size_t)y * cv->w + x] = cv->scr->pal[pen & 255];
    }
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

/* Latin-1 symbols (0xA0-0xBF) the 8x8 font has no glyph for, drawn here */
static const struct { uint8_t ch, rows[8]; } latin1_sym[] = {
    { 0xA1, { 0x10, 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x00 } },
    { 0xA2, { 0x10, 0x3C, 0x50, 0x50, 0x50, 0x3C, 0x10, 0x00 } },
    { 0xA3, { 0x1C, 0x22, 0x20, 0x78, 0x20, 0x22, 0x7C, 0x00 } },
    { 0xA4, { 0x00, 0x82, 0x7C, 0x44, 0x44, 0x7C, 0x82, 0x00 } },
    { 0xA5, { 0x82, 0x44, 0x28, 0x7C, 0x10, 0x7C, 0x10, 0x00 } },
    { 0xA7, { 0x3C, 0x40, 0x38, 0x44, 0x38, 0x04, 0x78, 0x00 } },
    { 0xA9, { 0x3C, 0x42, 0x99, 0xA1, 0xA1, 0x99, 0x42, 0x3C } },
    { 0xAA, { 0x38, 0x08, 0x38, 0x48, 0x3C, 0x00, 0x78, 0x00 } },
    { 0xAB, { 0x00, 0x24, 0x48, 0x90, 0x48, 0x24, 0x00, 0x00 } },
    { 0xAC, { 0x00, 0x00, 0x00, 0xFC, 0x04, 0x04, 0x00, 0x00 } },
    { 0xAE, { 0x3C, 0x42, 0xB9, 0xA5, 0xB9, 0xA9, 0x42, 0x3C } },
    { 0xB0, { 0x30, 0x48, 0x48, 0x30, 0x00, 0x00, 0x00, 0x00 } },
    { 0xB1, { 0x00, 0x10, 0x10, 0x7C, 0x10, 0x10, 0x7C, 0x00 } },
    { 0xB2, { 0x70, 0x08, 0x30, 0x40, 0x78, 0x00, 0x00, 0x00 } },
    { 0xB3, { 0x70, 0x08, 0x30, 0x08, 0x70, 0x00, 0x00, 0x00 } },
    { 0xB5, { 0x00, 0x00, 0x84, 0x84, 0x84, 0xCC, 0xB4, 0x80 } },
    { 0xB7, { 0x00, 0x00, 0x00, 0x18, 0x18, 0x00, 0x00, 0x00 } },
    { 0xBA, { 0x30, 0x48, 0x30, 0x00, 0x78, 0x00, 0x00, 0x00 } },
    { 0xBB, { 0x00, 0x90, 0x48, 0x24, 0x48, 0x90, 0x00, 0x00 } },
    { 0xBF, { 0x10, 0x00, 0x10, 0x20, 0x40, 0x44, 0x38, 0x00 } },
};

/* Latin-1 letters drawn as their base letter plus a small accent */
static void glyph_rows(int ch, uint8_t rows[8])
{
    ch &= 0xFF;
    if (ch >= 32 && ch < 127) { memcpy(rows, font8x8[ch - 32], 8); return; }
    static const char base[] =
        "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPs"    /* 0xC0 - 0xDF */
        "aaaaaaaceeeeiiiidnooooo/ouuuuypy";   /* 0xE0 - 0xFF */
    if (ch < 0xC0) {
        for (unsigned i = 0; i < sizeof latin1_sym / sizeof *latin1_sym; i++)
            if (latin1_sym[i].ch == ch) { memcpy(rows, latin1_sym[i].rows, 8); return; }
        memcpy(rows, font8x8['?' - 32], 8);
        if (ch == 0xA0) memset(rows, 0, 8);
        return;
    }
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
    int nclip;                       /* InstallClipRegion(): visible rectangles */
    const int (*clip)[4];
    int tc;                          /* truecolor: canvas with rgb, or a chunky RTG bitmap */
    uint32_t cbuf, cbpr;             /* chunky RTG bitmap: ARGB32 pixels in guest memory */
    const uint32_t *pal;             /* pen -> RGB for truecolor targets */
    gscreen_t *view;                 /* a screen's BitMap without a layer: each pixel where the screen shows it */
} tgt_t;

/* intuition: the canvas that shows a screen's pixel (a window's, or the
   screen's own layer); x, y become its coordinates */
canvas_t *(*g_screen_at)(gscreen_t *s, int *x, int *y);

/* RTG bitmaps (AllocBitMap deeper than 8 bits): one ARGB32 buffer each */
typedef struct { uint32_t bm, buf, w, h, bpr, depth; gscreen_t *scr; } rtgbm_t;
#define MAXRTGBM 256
static rtgbm_t rtgbms[MAXRTGBM];
static gscreen_t *screens[16];

static rtgbm_t *rtg_bm(uint32_t bm)
{
    if (!bm) return NULL;
    for (int i = 0; i < MAXRTGBM; i++) if (rtgbms[i].bm == bm) return &rtgbms[i];
    return NULL;
}

/* the screen whose struct Screen embeds this BitMap */
static gscreen_t *screen_of_bm(uint32_t bm)
{
    for (int i = 0; i < 16; i++) if (screens[i] && screens[i]->guest + 184 == bm) return screens[i];
    return NULL;
}

static const uint32_t *default_pal(void)
{
    static uint32_t p[256];
    if (!p[1]) for (int i = 0; i < 256; i++) p[i] = g_wb_palette[i & 7];
    return p;
}

static int nearest_pen(const uint32_t *pal, int npens, uint32_t c)
{
    int best = 0;
    int64_t bd = (int64_t)1 << 30;
    for (int i = 0; i < npens; i++) {
        int64_t dr = (int64_t)((pal[i] >> 16) & 255) - ((c >> 16) & 255);
        int64_t dg = (int64_t)((pal[i] >> 8) & 255) - ((c >> 8) & 255);
        int64_t db = (int64_t)(pal[i] & 255) - (c & 255);
        int64_t d = dr * dr + dg * dg + db * db;
        if (d < bd) { bd = d; best = i; if (!d) break; }
    }
    return best;
}

/* ------------------------------------------------------------------ */
/* Regions: struct Region { Rectangle bounds; RegionRectangle *rr }   */
/* with the rectangles relative to bounds.MinX/MinY, kept disjoint.   */

typedef struct { int x0, y0, x1, y1; } rect_t;
#define MAXRR 4096

static int region_read(uint32_t rg, rect_t *out, int max)
{
    int n = 0;
    if (!rg || !mem_valid(rg, 12)) return 0;
    int bx = (int16_t)rd16(rg), by = (int16_t)rd16(rg + 2);
    for (uint32_t r = rd32(rg + 8); r && n < max && mem_valid(r, 16); r = rd32(r)) {
        out[n].x0 = bx + (int16_t)rd16(r + 8); out[n].y0 = by + (int16_t)rd16(r + 10);
        out[n].x1 = bx + (int16_t)rd16(r + 12); out[n].y1 = by + (int16_t)rd16(r + 14);
        n++;
    }
    return n;
}

static void region_clear_list(uint32_t rg)
{
    for (uint32_t r = rd32(rg + 8), next; r; r = next) { next = rd32(r); mem_free(r, 16); }
    wr32(rg + 8, 0);
    for (int i = 0; i < 8; i += 2) wr16(rg + (uint32_t)i, 0);
}

static void region_write(uint32_t rg, const rect_t *r, int n)
{
    region_clear_list(rg);
    if (!n) return;
    int bx0 = r[0].x0, by0 = r[0].y0, bx1 = r[0].x1, by1 = r[0].y1;
    for (int i = 1; i < n; i++) {
        if (r[i].x0 < bx0) bx0 = r[i].x0;
        if (r[i].y0 < by0) by0 = r[i].y0;
        if (r[i].x1 > bx1) bx1 = r[i].x1;
        if (r[i].y1 > by1) by1 = r[i].y1;
    }
    wr16(rg, (uint32_t)bx0); wr16(rg + 2, (uint32_t)by0); wr16(rg + 4, (uint32_t)bx1); wr16(rg + 6, (uint32_t)by1);
    uint32_t prev = 0;
    for (int i = 0; i < n; i++) {
        uint32_t node = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
        wr32(node + 4, prev);
        wr16(node + 8, (uint32_t)(r[i].x0 - bx0)); wr16(node + 10, (uint32_t)(r[i].y0 - by0));
        wr16(node + 12, (uint32_t)(r[i].x1 - bx0)); wr16(node + 14, (uint32_t)(r[i].y1 - by0));
        if (prev) wr32(prev, node); else wr32(rg + 8, node);
        prev = node;
    }
}

/* a minus b, appended to out: up to four pieces */
static int rect_sub(rect_t a, rect_t b, rect_t *out)
{
    int n = 0;
    if (b.x1 < a.x0 || b.x0 > a.x1 || b.y1 < a.y0 || b.y0 > a.y1) { out[n++] = a; return n; }
    if (b.y0 > a.y0) { out[n++] = (rect_t){ a.x0, a.y0, a.x1, b.y0 - 1 }; a.y0 = b.y0; }
    if (b.y1 < a.y1) { out[n++] = (rect_t){ a.x0, b.y1 + 1, a.x1, a.y1 }; a.y1 = b.y1; }
    if (b.x0 > a.x0) out[n++] = (rect_t){ a.x0, a.y0, b.x0 - 1, a.y1 };
    if (b.x1 < a.x1) out[n++] = (rect_t){ b.x1 + 1, a.y0, a.x1, a.y1 };
    return n;
}

static int rects_sub(const rect_t *a, int na, rect_t b, rect_t *out, int max)
{
    int n = 0;
    for (int i = 0; i < na && n + 4 <= max; i++) n += rect_sub(a[i], b, out + n);
    return n;
}

static int rects_and(const rect_t *a, int na, rect_t b, rect_t *out)
{
    int n = 0;
    for (int i = 0; i < na; i++) {
        rect_t r = { a[i].x0 > b.x0 ? a[i].x0 : b.x0, a[i].y0 > b.y0 ? a[i].y0 : b.y0,
                     a[i].x1 < b.x1 ? a[i].x1 : b.x1, a[i].y1 < b.y1 ? a[i].y1 : b.y1 };
        if (r.x0 <= r.x1 && r.y0 <= r.y1) out[n++] = r;
    }
    return n;
}

static rect_t rect_of(uint32_t r)
{
    return (rect_t){ (int16_t)rd16(r), (int16_t)rd16(r + 2), (int16_t)rd16(r + 4), (int16_t)rd16(r + 6) };
}

/* op: 0 or, 1 and, 2 xor, 3 clear (minus) */
static void region_rect_op(uint32_t rg, rect_t b, int op)
{
    static rect_t a[MAXRR], o[MAXRR];
    int na = region_read(rg, a, MAXRR), n = 0;
    if (b.x1 < b.x0 || b.y1 < b.y0) { if (op == 1) region_write(rg, NULL, 0); return; }
    switch (op) {
    case 0: n = rects_sub(a, na, b, o, MAXRR - 1); o[n++] = b; break;
    case 1: n = rects_and(a, na, b, o); break;
    case 3: n = rects_sub(a, na, b, o, MAXRR); break;
    case 2: {
        n = rects_sub(a, na, b, o, MAXRR);                  /* a - b */
        static rect_t piece[MAXRR], tmp[MAXRR];
        int np = 1;
        piece[0] = b;                                       /* b - a */
        for (int i = 0; i < na; i++) { int k = rects_sub(piece, np, a[i], tmp, MAXRR); memcpy(piece, tmp, sizeof *tmp * (size_t)k); np = k; }
        for (int i = 0; i < np && n < MAXRR; i++) o[n++] = piece[i];
        break;
    }
    }
    region_write(rg, o, n);
}

NATIVE(g_NewRegion) { D(0) = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR); return 0; }
NATIVE(g_DisposeRegion) { if (A(0)) { region_clear_list(A(0)); mem_free(A(0), 12); } return 0; }
NATIVE(g_ClearRegion) { if (A(0)) region_clear_list(A(0)); return 0; }
NATIVE(g_OrRectRegion) { region_rect_op(A(0), rect_of(A(1)), 0); D(0) = DOSTRUE; return 0; }
NATIVE(g_AndRectRegion) { region_rect_op(A(0), rect_of(A(1)), 1); return 0; }
NATIVE(g_XorRectRegion) { region_rect_op(A(0), rect_of(A(1)), 2); D(0) = DOSTRUE; return 0; }
NATIVE(g_ClearRectRegion) { region_rect_op(A(0), rect_of(A(1)), 3); D(0) = DOSTRUE; return 0; }

/* region with region: dst = dst op src */
static void region_region_op(uint32_t src, uint32_t dst, int op)
{
    static rect_t sr[MAXRR], d[MAXRR], o[MAXRR];
    int ns = region_read(src, sr, MAXRR), nd = region_read(dst, d, MAXRR), n = 0;
    if (op == 0) {                                          /* or */
        n = nd; memcpy(o, d, sizeof *d * (size_t)nd);
        for (int i = 0; i < ns; i++) {
            static rect_t t[MAXRR];
            int k = rects_sub(o, n, sr[i], t, MAXRR - 1);
            memcpy(o, t, sizeof *t * (size_t)k);
            n = k;
            o[n++] = sr[i];
        }
    } else if (op == 1) {                                   /* and */
        for (int i = 0; i < ns && n < MAXRR - nd; i++) n += rects_and(d, nd, sr[i], o + n);
    } else {                                                /* xor */
        static rect_t a[MAXRR], b[MAXRR], t[MAXRR];
        int na = nd, nb = ns;
        memcpy(a, d, sizeof *d * (size_t)nd);
        memcpy(b, sr, sizeof *sr * (size_t)ns);
        for (int i = 0; i < ns; i++) { int k = rects_sub(a, na, sr[i], t, MAXRR); memcpy(a, t, sizeof *t * (size_t)k); na = k; }
        for (int i = 0; i < nd; i++) { int k = rects_sub(b, nb, d[i], t, MAXRR); memcpy(b, t, sizeof *t * (size_t)k); nb = k; }
        memcpy(o, a, sizeof *a * (size_t)na);
        n = na;
        for (int i = 0; i < nb && n < MAXRR; i++) o[n++] = b[i];
    }
    region_write(dst, o, n);
}

NATIVE(g_OrRegionRegion) { region_region_op(A(0), A(1), 0); D(0) = DOSTRUE; return 0; }
NATIVE(g_AndRegionRegion) { region_region_op(A(0), A(1), 1); D(0) = DOSTRUE; return 0; }
NATIVE(g_XorRegionRegion) { region_region_op(A(0), A(1), 2); D(0) = DOSTRUE; return 0; }

/* layers.library InstallClipRegion: per layer, read back at every drawing call */
#define MAXCLIPL 64
static struct { uint32_t layer, region; } clipl[MAXCLIPL];

static uint32_t layer_region(uint32_t layer)
{
    if (!layer) return 0;
    for (int i = 0; i < MAXCLIPL; i++) if (clipl[i].layer == layer) return clipl[i].region;
    return 0;
}

NATIVE(ly_InstallClipRegion)
{
    uint32_t layer = A(0), rg = A(1), old = layer_region(layer);
    int slot = -1;
    for (int i = 0; i < MAXCLIPL; i++) if (clipl[i].layer == layer) slot = i;
    if (slot < 0) for (int i = 0; i < MAXCLIPL; i++) if (!clipl[i].layer) { slot = i; break; }
    if (slot >= 0) { clipl[slot].layer = rg ? layer : 0; clipl[slot].region = rg; }
    D(0) = old;
    return 0;
}

/* layers.library BeginUpdate/EndUpdate: between them drawing in the layer stays
 * inside its DamageList (the Workbench puts its own region there to scroll) */
#define L_DAMAGELIST 156
static struct { uint32_t layer, region; } updl[MAXCLIPL];

static uint32_t layer_update(uint32_t layer)
{
    if (!layer) return 0;
    for (int i = 0; i < MAXCLIPL; i++) if (updl[i].layer == layer) return updl[i].region;
    return 0;
}

#define L_FLAGS 30
#define LAYERREFRESH 0x80

/* the DamageList Intuition keeps for a window's layer (see gfx_damage): it only
 * clips while the layer has LAYERREFRESH; a region the program put there always does */
static struct { uint32_t layer, region; } ownd[MAXCLIPL];

static uint32_t own_damage(uint32_t layer)
{
    for (int i = 0; i < MAXCLIPL; i++) if (ownd[i].layer == layer) return ownd[i].region;
    return 0;
}

void gfx_damage(uint32_t layer, int x0, int y0, int x1, int y1)
{
    if (!layer || !mem_valid(layer, L_DAMAGELIST + 4)) return;
    uint32_t r = rd32(layer + L_DAMAGELIST);            /* the Workbench may have put its own there */
    if (!r || !mem_valid(r, 12)) {
        r = own_damage(layer);
        if (!r) {
            int i = 0;
            while (i < MAXCLIPL && ownd[i].layer) i++;
            if (i == MAXCLIPL) return;
            r = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR);
            ownd[i].layer = layer; ownd[i].region = r;
        }
        wr32(layer + L_DAMAGELIST, r);
    }
    if (!(rd16(layer + L_FLAGS) & LAYERREFRESH)) region_clear_list(r);   /* the old damage was repaired */
    region_rect_op(r, (rect_t){ x0, y0, x1, y1 }, 0);
    wr16(layer + L_FLAGS, rd16(layer + L_FLAGS) | LAYERREFRESH);
}

void gfx_forget_layer(uint32_t layer)
{
    for (int i = 0; i < MAXCLIPL; i++) {
        if (ownd[i].layer == layer) { region_clear_list(ownd[i].region); mem_free(ownd[i].region, 12); ownd[i].layer = 0; }
        if (updl[i].layer == layer) updl[i].layer = 0;
    }
}

int gfx_begin_update(uint32_t layer)
{
    uint32_t dl = layer && mem_valid(layer + L_DAMAGELIST, 4) ? rd32(layer + L_DAMAGELIST) : 0;
    if (!dl || !mem_valid(dl, 12)) return 1;              /* no damage known: everything may be drawn */
    if (dl == own_damage(layer) && !(rd16(layer + L_FLAGS) & LAYERREFRESH)) return 1;
    for (int i = 0; i < MAXCLIPL; i++) if (updl[i].layer == layer || !updl[i].layer) { updl[i].layer = layer; updl[i].region = dl; break; }
    return 1;
}

void gfx_end_update(uint32_t layer, int complete)
{
    for (int i = 0; i < MAXCLIPL; i++) if (updl[i].layer == layer) updl[i].layer = 0;
    if (complete && layer && mem_valid(layer + L_DAMAGELIST, 4)) {   /* EndUpdate(l, TRUE): repaired */
        uint32_t dl = rd32(layer + L_DAMAGELIST);
        if (dl && mem_valid(dl, 12)) region_clear_list(dl);
        wr16(layer + L_FLAGS, rd16(layer + L_FLAGS) & ~LAYERREFRESH);
    }
}

NATIVE(ly_BeginUpdate) { D(0) = (uint32_t)(gfx_begin_update(A(0)) ? DOSTRUE : 0); return 0; }
NATIVE(ly_EndUpdate) { gfx_end_update(A(0), (int)D(0)); return 0; }

static int clipbuf[MAXRR][4];

static int layer_box(uint32_t layer, int *ox, int *oy, int *x0, int *y0, int *x1, int *y1, int bw, int bh);

/* A screen's BitMap drawn into or read without a layer: each pixel where
   the screen shows it, windows and all, as on the Amiga, where they are the
   same memory. A screen on the program's own BitMap (SA_BitMap) gets the
   pixels into its planes too: they are what it shows. any = 0: only such a
   screen (the others have their own way, screen_tgt()). */
static int view_tgt(uint32_t bm, tgt_t *t, uint8_t mask, int any)
{
    gscreen_t *sc = NULL;
    for (int i = 0; i < 16 && g_screen_at && !sc; i++) {
        gscreen_t *c = screens[i];
        if (!c || !(c->bg || c->cv) || c->truecolor) continue;
        if (c->view_bm) continue;                    /* showing a View: its BitMap is only memory now */
        if ((c->custom_bm && (c->custom_bm == bm || c->guest + 184 == bm)) || (any && c->guest + 184 == bm)) sc = c;
    }
    if (!sc) return 0;
    t->view = sc;
    t->x0 = t->y0 = 0;
    t->x1 = sc->w - 1; t->y1 = sc->h - 1;
    t->mask = (uint8_t)(mask & ((1u << (sc->depth > 8 ? 8 : sc->depth)) - 1));
    t->pal = sc->pal;
    t->depth = 0;
    if (sc->custom_bm) {
        t->bpr = rd16(bm);
        t->depth = rd8(bm + 5) > 8 ? 8 : rd8(bm + 5);
        for (int i = 0; i < t->depth; i++) t->planes[i] = rd32(bm + 8 + 4 * (uint32_t)i);
    }
    return 1;
}

/* a BitMap that stands for part of a canvas: what a backfill hook draws or
   blits to its RastPort's BitMap (the screen's, on the Amiga) lands in the
   window */
typedef struct { uint32_t bm; canvas_t *cv; int ox, oy, x0, y0, x1, y1; } proxy_t;
static proxy_t proxies[4];

static int proxy_tgt(uint32_t bm, tgt_t *t)
{
    for (int i = 0; i < 4; i++)
        if (proxies[i].bm && proxies[i].bm == bm) {
            proxy_t *p = &proxies[i];
            t->cv = p->cv;
            t->ox = p->ox; t->oy = p->oy;
            t->x0 = p->x0 < 0 ? 0 : p->x0;
            t->y0 = p->y0 < 0 ? 0 : p->y0;
            t->x1 = p->x1 >= p->cv->w ? p->cv->w - 1 : p->x1;
            t->y1 = p->y1 >= p->cv->h ? p->cv->h - 1 : p->y1;
            t->mask = 0xFF;
            t->depth = p->cv->scr ? p->cv->scr->depth : 8;
            t->tc = p->cv->rgb != NULL;
            t->pal = p->cv->scr ? p->cv->scr->pal : default_pal();
            return 1;
        }
    return 0;
}

static int tgt_get(uint32_t rp, tgt_t *t)
{
    memset(t, 0, sizeof *t);
    if (!rp) return 0;
    /* a copy of a window's RastPort (programs do that) draws where the original does:
     * same Layer */
    uint32_t lay = mem_valid(rp, RP_SIZE) ? rd32(rp + RP_LAYER) : 0;
    int bi = -1;
    for (int i = 0; i < MAXBIND && bi < 0; i++) if (binds[i].rp == rp) bi = i;
    for (int i = 0; i < MAXBIND && bi < 0 && lay; i++)
        if (binds[i].rp && rd32(binds[i].rp + RP_LAYER) == lay && rd32(binds[i].rp + RP_BITMAP) == rd32(rp + RP_BITMAP)) bi = i;
    for (int i = (bi < 0 ? MAXBIND : bi); i < MAXBIND; i++) {
        if (i != bi) continue;
        bind_t *b = &binds[i];
        t->cv = b->cv;
        t->ox = b->ox; t->oy = b->oy;
        t->x0 = b->x0 < 0 ? 0 : b->x0;
        t->y0 = b->y0 < 0 ? 0 : b->y0;
        t->x1 = b->x1 >= b->cv->w ? b->cv->w - 1 : b->x1;
        t->y1 = b->y1 >= b->cv->h ? b->cv->h - 1 : b->y1;
        int d = b->cv->scr ? b->cv->scr->depth : 8;
        t->mask = (uint8_t)(rd8(rp + RP_MASK) & ((1u << d) - 1));
        t->tc = b->cv->rgb != NULL;
        t->pal = b->cv->scr ? b->cv->scr->pal : default_pal();
        uint32_t rg = layer_region(rd32(rp + RP_LAYER)), ug = layer_update(rd32(rp + RP_LAYER));
        if (rg || ug) {                                 /* region coordinates are the layer's */
            static rect_t rr[MAXRR], ur[MAXRR], cr[MAXRR];
            int n = region_read(rg ? rg : ug, rr, MAXRR);
            if (rg && ug) {                             /* both: their intersection */
                int nu = region_read(ug, ur, MAXRR), m = 0;
                for (int k = 0; k < nu && m + n <= MAXRR; k++) m += rects_and(rr, n, ur[k], cr + m);
                memcpy(rr, cr, sizeof *cr * (size_t)m);
                n = m;
            }
            for (int k = 0; k < n; k++) {
                clipbuf[k][0] = rr[k].x0 + b->ox; clipbuf[k][1] = rr[k].y0 + b->oy;
                clipbuf[k][2] = rr[k].x1 + b->ox; clipbuf[k][3] = rr[k].y1 + b->oy;
            }
            t->nclip = n ? n : -1;                      /* an empty region hides everything */
            t->clip = (const int (*)[4])clipbuf;
        }
        return 1;
    }
    uint32_t bm = rd32(rp + RP_BITMAP);
    if (!bm || !mem_valid(bm, 40)) return 0;
    if (!lay && proxy_tgt(bm, t)) {                     /* a backfill hook's own copy of the RastPort it got (MUI) */
        t->mask = (uint8_t)(rd8(rp + RP_MASK) & ((1u << (t->depth > 8 ? 8 : t->depth)) - 1));
        return 1;
    }
    rtgbm_t *rb = rtg_bm(bm);
    if (rb) {
        t->tc = 1;
        t->cbuf = rb->buf; t->cbpr = rb->bpr;
        t->x1 = (int)rb->w - 1; t->y1 = (int)rb->h - 1;
        t->mask = rd8(rp + RP_MASK);
        t->depth = 8;
        t->pal = rb->scr ? rb->scr->pal : default_pal();
        return 1;
    }
    t->bpr = rd16(bm);
    t->depth = rd8(bm + 5);
    if (t->depth > 8) t->depth = 8;
    if (!lay && view_tgt(bm, t, rd8(rp + RP_MASK), 1)) return 1;   /* a RastPort of the program's own on a screen's BitMap */
    for (int i = 0; i < t->depth; i++) t->planes[i] = rd32(bm + 8 + 4 * i);
    t->x0 = 0; t->y0 = 0;
    t->x1 = (int)t->bpr * 8 - 1;
    t->y1 = (int)rd16(bm + 2) - 1;
    t->mask = (uint8_t)(rd8(rp + RP_MASK) & ((1u << t->depth) - 1));
    if (lay && layer_box(lay, &t->ox, &t->oy, &t->x0, &t->y0, &t->x1, &t->y1, t->x1, t->y1)) {}
    return t->depth > 0;
}

static inline int in_clip(const tgt_t *t, int x, int y)
{
    if (t->nclip < 0) return 0;
    for (int i = 0; i < t->nclip; i++)
        if (x >= t->clip[i][0] && y >= t->clip[i][1] && x <= t->clip[i][2] && y <= t->clip[i][3]) return 1;
    return 0;
}

static inline int tread(tgt_t *t, int x, int y)
{
    if (t->view) {
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return 0;
        canvas_t *cv = g_screen_at(t->view, &x, &y);
        return cv ? cv->pix[(size_t)y * cv->w + x] : 0;
    }
    if (t->cv) {
        x += t->ox; y += t->oy;
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return 0;
        return t->cv->pix[(size_t)y * t->cv->w + x];
    }
    x += t->ox; y += t->oy;                      /* a program's layer on a bitmap: its origin */
    if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return 0;
    if (t->cbuf) return nearest_pen(t->pal, 256, rd32(t->cbuf + (uint32_t)y * t->cbpr + (uint32_t)x * 4) & 0xFFFFFF);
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
    if (t->view) {
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return;
        int lx = x, ly = y;
        canvas_t *cv = g_screen_at(t->view, &lx, &ly);
        if (cv) {
            size_t o = (size_t)ly * cv->w + lx;
            uint8_t *p = &cv->pix[o];
            *p = compl ? (uint8_t)(*p ^ t->mask) : (uint8_t)((*p & ~t->mask) | (pen & t->mask));
            if (cv->rgb) cv->rgb[o] = t->pal[*p];
            cv->dirty = 1;
            t->view->zdirty = 1;
        }
        if (!t->depth) return;          /* and on into the planes */
    } else if (t->cv) {
        x += t->ox; y += t->oy;
        if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return;
        if (t->nclip && !in_clip(t, x, y)) return;
        size_t o = (size_t)y * t->cv->w + x;
        uint8_t *p = &t->cv->pix[o];
        *p = compl ? (uint8_t)(*p ^ t->mask) : (uint8_t)((*p & ~t->mask) | (pen & t->mask));
        if (t->tc) t->cv->rgb[o] = compl ? t->cv->rgb[o] ^ 0xFFFFFF : t->pal[*p];
        t->cv->dirty = 1;
        return;
    }
    x += t->ox; y += t->oy;
    if (x < t->x0 || y < t->y0 || x > t->x1 || y > t->y1) return;
    if (t->cbuf) {
        uint32_t a = t->cbuf + (uint32_t)y * t->cbpr + (uint32_t)x * 4;
        wr32(a, compl ? rd32(a) ^ 0xFFFFFF : 0xFF000000u | t->pal[pen & 255]);
        return;
    }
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

/* truecolor pixel access: every kind of target, colours as 0x00RRGGBB */
static inline uint32_t tget_rgb(tgt_t *t, int x, int y)
{
    if (t->cv) {
        int ax = x + t->ox, ay = y + t->oy;
        if (ax < t->x0 || ay < t->y0 || ax > t->x1 || ay > t->y1) return 0;
        size_t o = (size_t)ay * t->cv->w + ax;
        return t->cv->rgb ? t->cv->rgb[o] : (t->pal ? t->pal : default_pal())[t->cv->pix[o]];
    }
    int ax = x + t->ox, ay = y + t->oy;
    if (ax < t->x0 || ay < t->y0 || ax > t->x1 || ay > t->y1) return 0;
    if (t->cbuf) return rd32(t->cbuf + (uint32_t)ay * t->cbpr + (uint32_t)ax * 4) & 0xFFFFFF;
    return (t->pal ? t->pal : default_pal())[tread(t, x, y)];
}

static inline void tput_rgb(tgt_t *t, int x, int y, uint32_t c)
{
    c &= 0xFFFFFF;
    if (t->cv) {
        int ax = x + t->ox, ay = y + t->oy;
        if (ax < t->x0 || ay < t->y0 || ax > t->x1 || ay > t->y1) return;
        if (t->nclip && !in_clip(t, ax, ay)) return;
        size_t o = (size_t)ay * t->cv->w + ax;
        if (t->cv->rgb) t->cv->rgb[o] = c;
        else {
            int d = t->cv->scr ? t->cv->scr->depth : 8;
            t->cv->pix[o] = (uint8_t)nearest_pen(t->pal ? t->pal : default_pal(), 1 << d, c);
        }
        t->cv->dirty = 1;
        return;
    }
    int ax = x + t->ox, ay = y + t->oy;
    if (ax < t->x0 || ay < t->y0 || ax > t->x1 || ay > t->y1) return;
    if (t->cbuf) { wr32(t->cbuf + (uint32_t)ay * t->cbpr + (uint32_t)ax * 4, 0xFF000000u | c); return; }
    tput(t, x, y, nearest_pen(t->pal ? t->pal : default_pal(), 1 << t->depth, c), 0);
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
    if (t->cv && !compl && !t->nclip && t->mask == 0xFF >> (8 - (t->cv->scr ? t->cv->scr->depth : 8))) {
        /* fast path: whole bytes into the canvas */
        int ax0 = x0 + t->ox, ay0 = y0 + t->oy, ax1 = x1 + t->ox, ay1 = y1 + t->oy;
        if (ax0 < t->x0) ax0 = t->x0;
        if (ay0 < t->y0) ay0 = t->y0;
        if (ax1 > t->x1) ax1 = t->x1;
        if (ay1 > t->y1) ay1 = t->y1;
        for (int y = ay0; y <= ay1; y++)
            if (ax1 >= ax0) {
                memset(t->cv->pix + (size_t)y * t->cv->w + ax0, pen & t->mask, (size_t)(ax1 - ax0 + 1));
                if (t->tc) {
                    uint32_t c = t->pal[pen & t->mask], *r = t->cv->rgb + (size_t)y * t->cv->w;
                    for (int x = ax0; x <= ax1; x++) r[x] = c;
                }
            }
        t->cv->dirty = 1;
        return;
    }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) tput(t, x, y, pen, compl);
}

/* ------------------------------------------------------------------ */
/* Text through a TextFont: any font, fixed or proportional            */

#define TF_YSIZE 20
#define TF_STYLE 22
#define TF_FLAGS 23
#define TF_XSIZE 24
#define TF_BASELINE 26
#define TF_BOLDSMEAR 28
#define TF_ACCESSORS 30
#define TF_LOCHAR 32
#define TF_HICHAR 33
#define TF_CHARDATA 34
#define TF_MODULO 38
#define TF_CHARLOC 40
#define TF_CHARSPACE 44
#define TF_CHARKERN 48
#define FPF_DISKFONT 0x02
#define FPF_PROPORTIONAL 0x20

static uint32_t default_font;

typedef struct {
    uint32_t tf, loc, space, kern;
    const uint8_t *data;
    int lo, hi, ysize, xsize, base, mod, smear;
} fontinfo_t;

static uint32_t make_font(void);

static int font_info(uint32_t tf, fontinfo_t *f)
{
    if (!default_font) default_font = make_font();   /* nobody opened graphics.library yet */
    if (!tf || !mem_valid(tf, 52)) tf = default_font;
    if (!tf) return 0;
    f->tf = tf;
    f->ysize = rd16(tf + TF_YSIZE);
    f->xsize = rd16(tf + TF_XSIZE);
    f->base = rd16(tf + TF_BASELINE);
    f->smear = rd16(tf + TF_BOLDSMEAR) ? rd16(tf + TF_BOLDSMEAR) : 1;
    f->lo = rd8(tf + TF_LOCHAR);
    f->hi = rd8(tf + TF_HICHAR);
    f->mod = rd16(tf + TF_MODULO);
    f->loc = rd32(tf + TF_CHARLOC);
    f->space = rd32(tf + TF_CHARSPACE);
    f->kern = rd32(tf + TF_CHARKERN);
    uint32_t data = rd32(tf + TF_CHARDATA);
    if (!f->loc || !data || f->hi < f->lo || f->ysize <= 0 || f->ysize > 256 ||
        !mem_valid(data, (uint32_t)(f->mod * f->ysize)) || !mem_valid(f->loc, 4u * (uint32_t)(f->hi - f->lo + 2))) {
        if (tf != default_font) return font_info(default_font, f);
        return 0;
    }
    f->data = H(data);
    return 1;
}

/* glyph of ch: bit offset and width in the strike, advance and kerning */
static void font_glyph(const fontinfo_t *f, int ch, int *off, int *w, int *adv, int *kern)
{
    int idx = ch < f->lo || ch > f->hi ? f->hi - f->lo + 1 : ch - f->lo;
    uint32_t l = rd32(f->loc + 4 * (uint32_t)idx);
    *off = (int)(l >> 16);
    *w = (int)(l & 0xFFFF);
    *kern = f->kern ? (int16_t)rd16(f->kern + 2 * (uint32_t)idx) : 0;
    *adv = f->space ? (int16_t)rd16(f->space + 2 * (uint32_t)idx) : f->xsize;
}

/* width of a string as Text() would advance; style: FSF_ bits */
static int font_width(const fontinfo_t *f, const uint8_t *s, int n, int style, int spacing, int *minx, int *maxx)
{
    int x = 0, lo = 0, hi = 0;
    for (int i = 0; i < n; i++) {
        int off, w, adv, kern;
        font_glyph(f, s[i], &off, &w, &adv, &kern);
        int gx = x + kern;
        if (gx < lo) lo = gx;
        int right = gx + w - 1 + ((style & 2) ? f->smear : 0) + ((style & 4) ? f->ysize / 2 : 0);
        if (right > hi) hi = right;
        x += kern + adv + spacing;                      /* bold widens the ink, not the advance */
    }
    if (minx) *minx = lo;
    if (maxx) *maxx = n ? hi : 0;
    return x;
}

static int t_text_font(tgt_t *t, const fontinfo_t *f, int x, int ytop, const uint8_t *s, int n,
                       int fg, int bg, int mode, int style, int spacing)
{
    int jam2 = mode & JAM2, compl = mode & COMPLEMENT, inv = mode & INVERSVID;
    int bold = (style & 2) != 0, ital = (style & 4) != 0, under = (style & 1) != 0;
    if ((jam2 || inv) && !compl) {                        /* the background first: bold ink overhangs the next cell */
        int x0 = x;
        for (int i = 0; i < n; i++) {
            int off, w, adv, kern;
            font_glyph(f, s[i], &off, &w, &adv, &kern);
            int cell = kern + adv + spacing + (bold && i == n - 1 ? f->smear : 0);
            for (int r = 0; r < f->ysize; r++)
                for (int c = 0; c < cell; c++) tput(t, x0 + c, ytop + r, inv ? fg : bg, 0);
            x0 += cell;
        }
    }
    for (int i = 0; i < n; i++) {
        int off, w, adv, kern;
        font_glyph(f, s[i], &off, &w, &adv, &kern);
        int cell = kern + adv + spacing;
        for (int r = 0; r < f->ysize; r++) {
            const uint8_t *row = f->data + r * f->mod;
            int sh = ital ? (f->base - r) / 2 : 0;
            for (int c = 0; c < w; c++) {
                int bit = off + c;
                if (!(row[bit >> 3] & (0x80 >> (bit & 7)))) continue;
                for (int k = 0; k <= (bold ? f->smear : 0); k++) {
                    int px = x + kern + c + sh + k, py = ytop + r;
                    if (compl) tput(t, px, py, 0, 1);
                    else tput(t, px, py, inv ? bg : fg, 0);
                }
            }
        }
        if (under && f->base + 1 < f->ysize + 1)
            for (int c = 0; c < cell; c++) {
                if (compl) tput(t, x + c, ytop + f->base + 1, 0, 1);
                else tput(t, x + c, ytop + f->base + 1, inv ? bg : fg, 0);
            }
        x += cell;
    }
    return x;
}

static void t_text(tgt_t *t, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode, int style)
{
    fontinfo_t f;
    if (font_info(default_font, &f)) t_text_font(t, &f, x, ytop, s, n, fg, bg, mode, style, 0);
}

void gfx_rp_text_font(uint32_t rp, uint32_t tf, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode, int style)
{
    tgt_t t;
    fontinfo_t f;
    int ok1 = tgt_get(rp, &t), ok2 = ok1 && font_info(tf, &f);
    if (getenv("CONDBG")) fprintf(stderr, "rp_text_font tgt %d font %d cv %p clip %d,%d-%d,%d ox %d oy %d nclip %d x %d y %d ys %d\n", ok1, ok2, (void*)t.cv, t.x0, t.y0, t.x1, t.y1, t.ox, t.oy, t.nclip, x, ytop, ok2 ? f.ysize : -1);
    if (ok2) t_text_font(&t, &f, x, ytop, s, n, fg, bg, mode, style, 0);
}

int gfx_text_width(uint32_t tf, const uint8_t *s, int n)
{
    fontinfo_t f;
    return font_info(tf, &f) ? font_width(&f, s, n, 0, 0, NULL, NULL) : 8 * n;
}

int gfx_font_height(uint32_t tf, int *baseline)
{
    fontinfo_t f;
    if (!font_info(tf, &f)) { if (baseline) *baseline = 6; return 8; }
    if (baseline) *baseline = f.base;
    return f.ysize;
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

/* RectFill through an area pattern (SetAfPt): rows of 16-bit words, 2^|size|
   rows, aligned to the RastPort's coordinates.  JAM1 draws the set bits in
   fg, JAM2 also the clear ones in bg, COMPLEMENT inverts the set bits. */
void gfx_rp_fill_pat(uint32_t rp, int x0, int y0, int x1, int y1, int fg, int bg, int mode, uint32_t pat, int size)
{
    tgt_t t;
    if (x1 < x0 || y1 < y0 || !tgt_get(rp, &t)) return;
    if (size < 0) size = -size;
    if (size > 8) size = 8;
    int rows = 1 << size, cmp = mode & COMPLEMENT, jam2 = (mode & JAM2) != 0;
    if (mode & 4) { int tmp = fg; fg = bg; bg = tmp; }   /* INVERSVID */
    for (int y = y0; y <= y1; y++) {
        uint16_t w = rd16(pat + 2u * (uint32_t)(y & (rows - 1)));
        if (w == 0xFFFF || w == 0) {
            if (w) t_fill(&t, x0, y, x1, y, fg, cmp);
            else if (jam2 && !cmp) t_fill(&t, x0, y, x1, y, bg, 0);
            continue;
        }
        for (int x = x0; x <= x1;) {
            int bit = (w >> (15 - (x & 15))) & 1, e = x;
            while (e < x1 && ((w >> (15 - ((e + 1) & 15))) & 1) == bit) e++;
            if (bit) t_fill(&t, x, y, e, y, fg, cmp);
            else if (jam2 && !cmp) t_fill(&t, x, y, e, y, bg, 0);
            x = e + 1;
        }
    }
}

void gfx_rp_text(uint32_t rp, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode)
{
    tgt_t t;
    if (tgt_get(rp, &t)) t_text(&t, x, ytop, s, n, fg, bg, mode, 0);
}

void gfx_rp_rgb_pixels(uint32_t rp, int x, int y, int w, int h, const uint32_t *px)
{
    static const int bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    tgt_t t;
    if (!tgt_get(rp, &t)) return;
    int depth = t.cv ? (t.cv->scr ? t.cv->scr->depth : 8) : t.depth;
    int step = t.tc ? 0 : depth <= 3 ? 96 : depth <= 5 ? 48 : 16;   /* dither amplitude for few colours */
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint32_t c = px[(size_t)yy * w + xx];
            if (!(c >> 24)) continue;
            if (step) {
                int d = (bayer[(y + yy) & 3][(x + xx) & 3] - 8) * step / 16, ch[3];
                for (int k = 0; k < 3; k++) {
                    int v = (int)((c >> (16 - 8 * k)) & 0xFF) + d;
                    ch[k] = v < 0 ? 0 : v > 255 ? 255 : v;
                }
                c = (uint32_t)ch[0] << 16 | (uint32_t)ch[1] << 8 | (uint32_t)ch[2];
            }
            tput_rgb(&t, x + xx, y + yy, c);
        }
}

static int blit_color(tgt_t *s, int xs, int ys, tgt_t *d, int xd, int yd, int w, int h, uint8_t m);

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
        if (data && depth > 0 && (pick & ((1 << depth) - 1)) == (1 << depth) - 1 && !onoff) {   /* a colour icon's image */
            tgt_t s;
            memset(&s, 0, sizeof s);
            s.bpr = wpr; s.depth = depth; s.mask = 0xFF;
            for (int i = 0; i < depth; i++) s.planes[i] = data + (uint32_t)i * plane_size;
            s.x1 = w - 1; s.y1 = h - 1;
            if (blit_color(&s, 0, 0, &t, ix, iy, w, h, 0xC0)) continue;
        }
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

static void set_color(gscreen_t *s, int i, uint32_t rgb);
void gfx_set_color(gscreen_t *s, int i, uint32_t rgb) { set_color(s, i, rgb); }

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
    if (i < 32 || !scr_ehb(s)) s->pal[i] = rgb & 0xFFFFFF;
    if (i < 32) gfx_halfbrite(s);
    if (s->cmap) {   /* mirror into the ColorMap table (12-bit) */
        uint32_t tab = rd32(s->cmap + 4), cnt = rd16(s->cmap + 2);
        if (tab && (uint32_t)i < cnt)
            wr16(tab + 2 * (uint32_t)i, ((rgb >> 12) & 0xF00) | ((rgb >> 8) & 0xF0) | ((rgb >> 4) & 0xF));
        uint32_t low = rd32(s->cmap + 12);
        if (low && (uint32_t)i < cnt)
            wr16(low + 2 * (uint32_t)i, ((rgb >> 8) & 0xF00) | ((rgb >> 4) & 0xF0) | (rgb & 0xF));
    }
}

/* a ColorMap of no screen (GetColorMap): 12-bit ColorTable + LowColorBits, as V39 keeps it */
static uint32_t cm_get(uint32_t cm, uint32_t i)
{
    gscreen_t *s = screen_by_cm(cm);
    if (s) return i < 256 ? s->pal[i] : 0;
    if (!cm || i >= rd16(cm + 2) || !rd32(cm + 4)) return 0;
    uint32_t hi = rd16(rd32(cm + 4) + 2 * i), lo = rd32(cm + 12) ? rd16(rd32(cm + 12) + 2 * i) : hi;
    return ((hi >> 8 & 15) << 4 | (lo >> 8 & 15)) << 16 | ((hi >> 4 & 15) << 4 | (lo >> 4 & 15)) << 8 | ((hi & 15) << 4 | (lo & 15));
}

static void cm_set(uint32_t cm, uint32_t i, uint32_t rgb)
{
    gscreen_t *s = screen_by_cm(cm);
    if (s) { set_color(s, (int)i, rgb); gfx_screen_changed(s); return; }
    if (!cm || i >= rd16(cm + 2) || !rd32(cm + 4)) return;
    wr16(rd32(cm + 4) + 2 * i, ((rgb >> 12) & 0xF00) | ((rgb >> 8) & 0xF0) | ((rgb >> 4) & 0xF));
    if (rd32(cm + 12)) wr16(rd32(cm + 12) + 2 * i, ((rgb >> 8) & 0xF00) | ((rgb >> 4) & 0xF0) | (rgb & 0xF));
}

NATIVE(g_GetColorMap)
{
    uint32_t n = D(0) & 0xFFFF;
    if (!n) n = 1;
    uint32_t cm = mem_alloc(52, MEMF_PUBLIC | MEMF_CLEAR), tab = mem_alloc(4 * n, MEMF_PUBLIC | MEMF_CLEAR);
    D(0) = 0;
    if (!cm || !tab) return 0;
    wr8(cm + 1, 1);                                     /* COLORMAP_TYPE_V39 */
    wr16(cm + 2, n);
    wr32(cm + 4, tab);
    wr32(cm + 12, tab + 2 * n);                         /* LowColorBits */
    wr8(cm + 18, 1); wr8(cm + 19, 1);                   /* SpriteResolution/Default: SPRITERESN_140NS */
    wr16(cm + 44, 1); wr16(cm + 46, 1);                 /* SpriteBase_Even/Odd */
    for (uint32_t i = 0; i < n; i++) cm_set(cm, i, g_wb_palette[i & 7]);
    D(0) = cm;
    return 0;
}

NATIVE(g_FreeColorMap)
{
    uint32_t cm = A(0);
    if (!cm || screen_by_cm(cm)) return 0;
    if (rd32(cm + 4)) mem_free(rd32(cm + 4), 4 * (uint32_t)rd16(cm + 2));
    mem_free(cm, 52);
    return 0;
}

NATIVE(g_SetRGB32CM) { cm_set(A(0), D(0), (D(1) >> 24) << 16 | (D(2) >> 24) << 8 | (D(3) >> 24)); return 0; }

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
    cm_set(A(0), D(0), rgb4((int)D(1), (int)D(2), (int)D(3)));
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
    uint32_t col = cm_get(A(0), D(0));
    D(0) = ((col >> 12) & 0xF00) | ((col >> 8) & 0xF0) | ((col >> 4) & 0xF);
    return 0;
}

NATIVE(g_GetRGB32)
{
    for (uint32_t i = 0; i < D(1); i++) {
        uint32_t col = cm_get(A(0), D(0) + i);
        wr32(A(1) + 12 * i, ((col >> 16) & 0xFF) * 0x01010101u);
        wr32(A(1) + 12 * i + 4, ((col >> 8) & 0xFF) * 0x01010101u);
        wr32(A(1) + 12 * i + 8, (col & 0xFF) * 0x01010101u);
    }
    return 0;
}

static int nearest(gscreen_t *s, uint32_t r, uint32_t g, uint32_t b, int maxpen)
{
    int best = 0;
    int64_t bd = -1;
    int n = s ? (1 << s->depth) : 8;
    if (maxpen >= 0 && maxpen + 1 < n) n = maxpen + 1;
    for (int i = 0; i < n; i++) {
        uint32_t col = s ? s->pal[i] : g_wb_palette[i & 7];
        int64_t dr = (int64_t)((col >> 16) & 0xFF) - (int64_t)r, dg = (int64_t)((col >> 8) & 0xFF) - (int64_t)g, db = (int64_t)(col & 0xFF) - (int64_t)b;
        int64_t d = dr * dr + dg * dg + db * db;
        if (bd < 0 || d < bd) { bd = d; best = i; }
    }
    return best;
}

/* Pens on the Workbench screen are shared as on AmigaOS: the first 8 are
 * the system's, the others free until ObtainPen or ObtainBestPen takes
 * them (with their colour) and ReleasePen gives them back. Custom screens
 * belong to their program: there every pen is its own and ObtainBestPen
 * gives the nearest. */
static int pens_managed(gscreen_t *s) { return s && s->is_wb && !s->truecolor; }
#define SYS_PENS 8

static uint32_t gfx_tagval(uint32_t tags, uint32_t tag, uint32_t def)
{
    for (int guard = 0; tags && guard < 256; guard++) {
        uint32_t t = rd32(tags), v = rd32(tags + 4);
        if (t == 0) break;
        if (t == 1) { tags += 8; continue; }
        if (t == 2) { tags = v; continue; }
        if (t == 3) { tags += 8 * (v + 1); continue; }
        if (t == tag) return v;
        tags += 8;
    }
    return def;
}

static int free_pen(gscreen_t *s)
{
    int n = 1 << s->depth;
    for (int i = n - 1; i >= SYS_PENS; i--)
        if (!s->penref[i]) return i;
    return -1;
}

NATIVE(g_ObtainBestPenA)
{
    gscreen_t *s = screen_by_cm(A(0));
    uint32_t r = D(1) >> 24, g = D(2) >> 24, b = D(3) >> 24;
    if (!pens_managed(s)) { D(0) = (uint32_t)nearest(s, r, g, b, -1); return 0; }
    int32_t prec = (int32_t)gfx_tagval(A(1), 0x84000000u, 0);       /* OBP_Precision: PRECISION_IMAGE */
    int failbad = gfx_tagval(A(1), 0x84000001u, 0) != 0;             /* OBP_FailIfBad */
    int64_t tol = prec < 0 ? 0 : 6 + 2 * (int64_t)prec;               /* EXACT 0, IMAGE 6, ICON 38, GUI 70 */
    int best = -1, n = 1 << s->depth;
    int64_t bd = -1;
    for (int i = 0; i < n; i++) {
        if (i >= SYS_PENS && (!s->penref[i] || s->penexcl[i])) continue;
        uint32_t col = s->pal[i];
        int64_t dr = (int64_t)((col >> 16) & 0xFF) - r, dg = (int64_t)((col >> 8) & 0xFF) - g, db = (int64_t)(col & 0xFF) - b;
        int64_t d = dr * dr + dg * dg + db * db;
        if (bd < 0 || d < bd) { bd = d; best = i; }
    }
    if (best < 0 || bd > tol * tol) {
        int f = free_pen(s);
        if (f >= 0) {
            set_color(s, f, r << 16 | g << 8 | b);
            s->penref[f] = 1;
            s->penexcl[f] = 0;
            D(0) = (uint32_t)f;
            return 0;
        }
        if (failbad || best < 0) { D(0) = (uint32_t)-1; return 0; }
    }
    if (best >= SYS_PENS && s->penref[best] < 0xFFFF) s->penref[best]++;
    D(0) = (uint32_t)best;
    return 0;
}

NATIVE(g_ReleasePen)
{
    gscreen_t *s = screen_by_cm(A(0));
    int n = (int)(int32_t)D(0);
    if (pens_managed(s) && n >= SYS_PENS && n < 256 && s->penref[n] && !--s->penref[n]) s->penexcl[n] = 0;
    return 0;
}
NATIVE(g_FindColor) { D(0) = (uint32_t)nearest(screen_by_cm(A(3)), D(1) >> 24, D(2) >> 24, D(3) >> 24, (int)D(4)); return 0; }

NATIVE(g_ObtainPen)
{
    gscreen_t *s = screen_by_cm(A(0));
    int n = (int)(int32_t)D(0);
    if (!s) { D(0) = (uint32_t)-1; return 0; }
    if (pens_managed(s)) {                 /* the Workbench: a free pen, or that one if free */
        if (n < 0) n = free_pen(s);
        else if (n < SYS_PENS || n >= (1 << s->depth) || s->penref[n]) n = -1;
        if (n < 0) { D(0) = (uint32_t)-1; return 0; }
        s->penref[n] = 1;
        s->penexcl[n] = (D(4) & 1) != 0;   /* PENF_EXCLUSIVE */
        if (!(D(4) & 2))                   /* PENF_NO_SETCOLOR */
            set_color(s, n, (D(1) >> 24) << 16 | (D(2) >> 24) << 8 | (D(3) >> 24));
        D(0) = (uint32_t)n;
        return 0;
    }
    if (n < 0) n = (1 << s->depth) - 1;    /* take the highest pen */
    set_color(s, n, (D(1) >> 24) << 16 | (D(2) >> 24) << 8 | (D(3) >> 24));
    gfx_screen_changed(s);
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(g_Nop)  { return 0; }
NATIVE(g_Zero) { D(0) = 0; return 0; }

NATIVE(g_GetVPModeID)
{
    gscreen_t *s = screen_by_vp(A(0));
    D(0) = s && s->modeid && rtg_mode_depth(s->modeid) ? s->modeid : 0x00029004;   /* else PAL hires interlaced */
    return 0;
}

/* ------------------------------------------------------------------ */
/* RastPort state                                                      */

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
/* The RastPort's minterms (one a plane, as the blitter draws a line) are
   ours to keep: zero, pens and mode say it all. A program that writes them
   itself (Deluxe Paint: its cross-hair inverts one plane only) gets them used
   by Draw() and PolyDraw(); a pen or a mode set again forgets them. */
static void mt_reset(uint32_t rp) { wr32(rp + RP_MINTERMS, 0); wr32(rp + RP_MINTERMS + 4, 0); }
NATIVE(g_SetAPen) { wr8(A(1) + RP_FGPEN, D(0)); mt_reset(A(1)); return 0; }
NATIVE(g_SetBPen) { wr8(A(1) + RP_BGPEN, D(0)); mt_reset(A(1)); return 0; }
NATIVE(g_SetDrMd) { wr8(A(1) + RP_DRAWMODE, D(0)); mt_reset(A(1)); return 0; }
NATIVE(g_SetABPenDrMd) { wr8(A(1) + RP_FGPEN, D(0)); wr8(A(1) + RP_BGPEN, D(1)); wr8(A(1) + RP_DRAWMODE, D(2)); mt_reset(A(1)); return 0; }
NATIVE(g_SetOutlinePen) { uint32_t o = rd8(A(0) + RP_AOLPEN); wr8(A(0) + RP_AOLPEN, D(0)); wr16(A(0) + RP_FLAGS, rd16(A(0) + RP_FLAGS) | 0x8); D(0) = o; return 0; }
NATIVE(g_SetWriteMask) { wr8(A(0) + RP_MASK, D(0)); D(0) = 1; return 0; }
NATIVE(g_GetAPen) { D(0) = rd8(A(0) + RP_FGPEN); return 0; }
NATIVE(g_GetBPen) { D(0) = rd8(A(0) + RP_BGPEN); return 0; }
NATIVE(g_GetDrMd) { D(0) = rd8(A(0) + RP_DRAWMODE); return 0; }
NATIVE(g_Move) { wr16(A(1) + RP_CPX, D(0)); wr16(A(1) + RP_CPY, D(1)); return 0; }

NATIVE(g_SetSoftStyle)
{
    uint32_t st = (rd8(A(1) + RP_ALGOSTYLE) & ~D(1)) | (D(0) & D(1) & 7);
    wr8(A(1) + RP_ALGOSTYLE, st);
    D(0) = st;
    return 0;
}
NATIVE(g_AskSoftStyle) { D(0) = 7; return 0; }   /* underline, bold and italic can be synthesized */

static int rp_mode(uint32_t rp) { return rd8(rp + RP_DRAWMODE); }

/* the minterms a program wrote, if it did: on a line or a RectFill() the
   blitter's A and B are 1, so bits 7 and 6 of each plane's minterm say what
   becomes of the plane's bit there (C, 1 or 0): set, cleared, kept or
   inverted */
static int rp_minterms(uint32_t rp, uint8_t *put, uint8_t *set, uint8_t *inv)
{
    if (!rd32(rp + RP_MINTERMS) && !rd32(rp + RP_MINTERMS + 4)) return 0;
    *put = *set = *inv = 0;
    for (int i = 0; i < 8; i++) {
        uint8_t m = rd8(rp + RP_MINTERMS + (uint32_t)i), on = (m >> 7) & 1, off = (m >> 6) & 1;
        if (on && off) { *put |= (uint8_t)(1 << i); *set |= (uint8_t)(1 << i); }
        else if (!on && !off) *put |= (uint8_t)(1 << i);
        else if (!on && off) *inv |= (uint8_t)(1 << i);
    }
    return 1;
}

/* a line of the RastPort: its pen and mode, or its minterms */
static void rp_line(uint32_t rp, tgt_t *t, int x0, int y0, int x1, int y1)
{
    uint16_t pat = (uint16_t)rd16(rp + RP_LINEPTRN);
    uint8_t set, put, inv, keep = t->mask;
    if (!rp_minterms(rp, &put, &set, &inv)) { t_line(t, x0, y0, x1, y1, rd8(rp + RP_FGPEN), rp_mode(rp) & COMPLEMENT, pat); return; }
    if ((t->mask = keep & put)) t_line(t, x0, y0, x1, y1, set, 0, pat);
    if ((t->mask = keep & inv)) t_line(t, x0, y0, x1, y1, 0, 1, pat);
    t->mask = keep;
}

NATIVE(g_Draw)
{
    uint32_t rp = A(1);
    tgt_t t;
    int x0 = (int16_t)rd16(rp + RP_CPX), y0 = (int16_t)rd16(rp + RP_CPY);
    if (tgt_get(rp, &t)) rp_line(rp, &t, x0, y0, (int16_t)D(0), (int16_t)D(1));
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
        if (ok) rp_line(rp, &t, x, y, nx, ny);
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
    uint8_t set, put, inv;
    tgt_t t;
    int x0 = (int16_t)D(0), y0 = (int16_t)D(1), x1 = (int16_t)D(2), y1 = (int16_t)D(3);
    if (rp_minterms(rp, &put, &set, &inv)) {
        /* the minterms a program wrote: A is 1 in the box, B the area pattern
           (1 without one), so bits 4 to 7 of each plane's minterm say what
           becomes of the plane's bit, C */
        if (tgt_get(rp, &t)) {
            uint32_t pat = rd32(rp + RP_AREAPTRN);
            int sz = (int8_t)rd8(rp + RP_AREAPTSZ), rows = 1 << (sz < 0 ? 0 : sz > 8 ? 8 : sz);
            uint8_t mt[8];
            for (int i = 0; i < 8; i++) mt[i] = rd8(rp + RP_MINTERMS + (uint32_t)i);
            for (int y = y0; y <= y1; y++) {
                uint16_t prow = pat ? (uint16_t)rd16(pat + 2u * (uint32_t)(y & (rows - 1))) : 0xFFFF;
                for (int x = x0; x <= x1; x++) {
                    int b = (prow >> (15 - (x & 15))) & 1, pen = tread(&t, x, y), np = 0;
                    for (int i = 0; i < 8; i++)
                        np |= ((mt[i] >> (4 + 2 * b + ((pen >> i) & 1))) & 1) << i;
                    tput(&t, x, y, np, 0);
                }
            }
        }
    } else if (rd32(rp + RP_AREAPTRN))
        gfx_rp_fill_pat(rp, x0, y0, x1, y1, rd8(rp + RP_FGPEN), rd8(rp + RP_BGPEN),
                        rp_mode(rp), rd32(rp + RP_AREAPTRN), (int8_t)rd8(rp + RP_AREAPTSZ));
    else
        gfx_rp_fill(rp, x0, y0, x1, y1, rd8(rp + RP_FGPEN), rp_mode(rp));
    gfx_after_draw();
    return 0;
}

/* set by intuition: clear a part of a canvas (its coordinates) through the
   backfill hook of the window whose RastPort this is; 0 if it has none */
int (*g_backfill_fn)(uint32_t rp, int cx0, int cy0, int cx1, int cy1);

/* EraseRect: the layer's backfill (the Workbench's pattern), else pen 0;
   only what the RastPort's clipping lets through */
NATIVE(g_EraseRect)
{
    uint32_t rp = A(1);
    tgt_t t;
    if (g_backfill_fn && tgt_get(rp, &t) && t.cv) {
        int x0 = (int16_t)D(0) + t.ox, y0 = (int16_t)D(1) + t.oy, x1 = (int16_t)D(2) + t.ox, y1 = (int16_t)D(3) + t.oy;
        if (x0 < t.x0) x0 = t.x0;
        if (y0 < t.y0) y0 = t.y0;
        if (x1 > t.x1) x1 = t.x1;
        if (y1 > t.y1) y1 = t.y1;
        int done = -1;
        if (x1 < x0 || y1 < y0 || t.nclip < 0) done = 1;
        else if (!t.nclip) done = g_backfill_fn(rp, x0, y0, x1, y1);
        else {
            int (*cl)[4] = malloc(sizeof *cl * (size_t)t.nclip), n = t.nclip;   /* the hook may draw: copy */
            memcpy(cl, t.clip, sizeof *cl * (size_t)n);
            for (int k = 0; k < n && done != 0; k++) {
                int a0 = cl[k][0] > x0 ? cl[k][0] : x0, b0 = cl[k][1] > y0 ? cl[k][1] : y0;
                int a1 = cl[k][2] < x1 ? cl[k][2] : x1, b1 = cl[k][3] < y1 ? cl[k][3] : y1;
                if (a1 >= a0 && b1 >= b0) done = g_backfill_fn(rp, a0, b0, a1, b1);
            }
            free(cl);
            if (done < 0) done = 1;                     /* nothing of it visible */
        }
        if (done) { gfx_after_draw(); return 0; }
    }
    gfx_rp_fill(rp, (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), 0, JAM2);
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

/* the colours of a RastPort's pixels, through a ColorMap: what
 * printer.device's PRD_DUMPRPORT prints */
int gfx_rp_rgb(uint32_t rp, uint32_t cm, int x0, int y0, int w, int h, uint32_t *out)
{
    tgt_t t;
    if (!tgt_get(rp, &t)) return 0;
    uint32_t pal[256];
    for (uint32_t i = 0; i < 256; i++) pal[i] = cm ? cm_get(cm, i) : g_wb_palette[i & 7];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) out[(size_t)y * w + x] = pal[tread(&t, x0 + x, y0 + y) & 255];
    return 1;
}

/* Flood(rp, mode, x, y): mode 0 fills up to the outline pen, mode 1 the
 * area of the colour at (x, y); with the foreground pen */
NATIVE(g_Flood)
{
    tgt_t t;
    uint32_t rp = A(1);
    D(0) = 0;
    if (!tgt_get(rp, &t)) return 0;
    int mode = (int)D(2), sx = (int16_t)D(0), sy = (int16_t)D(1);
    int bx0 = t.x0 - t.ox, by0 = t.y0 - t.oy, bx1 = t.x1 - t.ox, by1 = t.y1 - t.oy;
    if (sx < bx0 || sx > bx1 || sy < by0 || sy > by1) return 0;
    int w = bx1 - bx0 + 1, h = by1 - by0 + 1, pen = rd8(rp + RP_FGPEN), ol = rd8(rp + RP_AOLPEN);
    int ref = tread(&t, sx, sy);
    uint8_t *seen = calloc((size_t)w * (size_t)h, 1);
    int *stk = malloc(sizeof(int) * 2 * 65536), n = 0;
    if (!seen || !stk) { free(seen); free(stk); return 0; }
#define FLOOD_IN(x, y) ((x) >= bx0 && (x) <= bx1 && (y) >= by0 && (y) <= by1 && !seen[((y) - by0) * w + (x) - bx0] && \
                        (mode ? tread(&t, x, y) == ref : tread(&t, x, y) != ol))
    stk[n++] = sx; stk[n++] = sy;
    while (n) {
        int y = stk[--n], x = stk[--n];
        if (!FLOOD_IN(x, y)) continue;
        int l = x, r = x;
        while (FLOOD_IN(l - 1, y)) l--;
        while (r + 1 <= bx1 && !seen[(y - by0) * w + r + 1 - bx0] && (mode ? tread(&t, r + 1, y) == ref : tread(&t, r + 1, y) != ol)) r++;
        for (int i = l; i <= r; i++) { seen[(y - by0) * w + i - bx0] = 1; tput(&t, i, y, pen, 0); }
        for (int i = l; i <= r && n < 2 * 65536 - 4; i++) {
            if (FLOOD_IN(i, y - 1)) { stk[n++] = i; stk[n++] = y - 1; }
            if (FLOOD_IN(i, y + 1)) { stk[n++] = i; stk[n++] = y + 1; }
        }
    }
#undef FLOOD_IN
    free(seen);
    free(stk);
    gfx_after_draw();
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(g_Text)
{
    uint32_t rp = A(1), s = A(0), n = D(0) & 0xFFFF;
    tgt_t t;
    fontinfo_t f;
    if (!font_info(rd32(rp + RP_FONT), &f)) return 0;
    int x = (int16_t)rd16(rp + RP_CPX), y = (int16_t)rd16(rp + RP_CPY) - f.base;
    int style = rd8(rp + RP_ALGOSTYLE), spacing = (int16_t)rd16(rp + RP_TXSPACING);
    if (n && mem_valid(s, n)) {
        if (tgt_get(rp, &t))
            x = t_text_font(&t, &f, x, y, H(s), (int)n, rd8(rp + RP_FGPEN), rd8(rp + RP_BGPEN), rp_mode(rp), style, spacing);
        else x += font_width(&f, H(s), (int)n, style, spacing, NULL, NULL);
    }
    wr16(rp + RP_CPX, (uint32_t)x);
    D(0) = 0;
    gfx_after_draw();
    return 0;
}

static int rp_text_width(uint32_t rp, uint32_t s, int n, fontinfo_t *f, int *minx, int *maxx)
{
    if (!font_info(rd32(rp + RP_FONT), f)) return 8 * n;
    if (!n || !mem_valid(s, (uint32_t)n)) { if (minx) *minx = 0; if (maxx) *maxx = 0; return 0; }
    return font_width(f, H(s), n, rd8(rp + RP_ALGOSTYLE), (int16_t)rd16(rp + RP_TXSPACING), minx, maxx);
}

NATIVE(g_TextLength)
{
    fontinfo_t f;
    D(0) = (uint32_t)rp_text_width(A(1), A(0), (int)(D(0) & 0xFFFF), &f, NULL, NULL);
    return 0;
}

static void fill_extent(uint32_t te, const fontinfo_t *f, int width, int minx, int maxx)
{
    wr16(te, (uint32_t)width);
    wr16(te + 2, (uint32_t)f->ysize);
    wr16(te + 4, (uint32_t)minx);
    wr16(te + 6, (uint32_t)-f->base);
    wr16(te + 8, (uint32_t)maxx);
    wr16(te + 10, (uint32_t)(f->ysize - f->base - 1));
}

NATIVE(g_TextExtent)
{
    fontinfo_t f;
    int minx = 0, maxx = 0;
    int w = rp_text_width(A(1), A(0), (int)(D(0) & 0xFFFF), &f, &minx, &maxx);
    fill_extent(A(2), &f, w, minx, maxx);
    return 0;
}

/* TextFit(rp, string, len, extent, constraint, direction, width, height) */
NATIVE(g_TextFit)
{
    uint32_t rp = A(1), s = A(0), te = A(2);
    int n = (int)(D(0) & 0xFFFF), dir = (int16_t)D(1), maxw = (int)(D(2) & 0xFFFF), maxh = (int)(D(3) & 0xFFFF);
    fontinfo_t f;
    if (!font_info(rd32(rp + RP_FONT), &f) || f.ysize > maxh) { D(0) = 0; return 0; }
    int fit = 0, w = 0, minx = 0, maxx = 0;
    for (int k = 1; k <= n; k++) {
        uint32_t start = dir < 0 ? s - (uint32_t)(k - 1) : s;
        int mn, mx, ww = rp_text_width(rp, start, k, &f, &mn, &mx);
        if (mx - mn + 1 > maxw || ww > maxw) break;
        fit = k; w = ww; minx = mn; maxx = mx;
    }
    if (te) fill_extent(te, &f, w, minx, maxx);
    D(0) = (uint32_t)fit;
    return 0;
}

/* fonts in memory: GfxBase->TextFonts */
static uint32_t gfx_base;

static int font_name_eq(uint32_t tf, const char *name)
{
    uint32_t nm = rd32(tf + LN_NAME);
    if (!nm) return 0;
    char *h = host_str(nm);
    int eq = !strcasecmp(h, name);
    free(h);
    return eq;
}

/* best size of a font already in memory (exact = only that size) */
static uint32_t find_font_mem(const char *name, int ysize, int exact)
{
    uint32_t best = 0;
    int bd = 1 << 30;
    if (gfx_base)
        for (uint32_t n = rd32(gfx_base + 140); n && rd32(n); n = rd32(n)) {
            if (!font_name_eq(n, name)) continue;
            int d = abs((int)rd16(n + TF_YSIZE) - ysize);
            if (exact && d) continue;
            if (d < bd) { bd = d; best = n; }
        }
    if (!best && !strcasecmp(name, "topaz.font") && (!exact || ysize == 8)) best = default_font;
    return best;
}

uint32_t gfx_open_font(const char *name, int ysize)
{
    uint32_t tf = find_font_mem(name, ysize, 0);
    if (tf) wr16(tf + TF_ACCESSORS, rd16(tf + TF_ACCESSORS) + 1);
    return tf;
}

NATIVE(g_OpenFont)
{
    uint32_t ta = A(0);
    D(0) = 0;
    if (!ta || !rd32(ta)) return 0;
    char *name = host_str(rd32(ta));
    D(0) = gfx_open_font(name, rd16(ta + 4));
    free(name);
    return 0;
}

NATIVE(g_CloseFont)
{
    uint32_t tf = A(1);
    if (tf && mem_valid(tf, 52) && rd16(tf + TF_ACCESSORS)) wr16(tf + TF_ACCESSORS, rd16(tf + TF_ACCESSORS) - 1);
    return 0;
}

NATIVE(g_AddFont) { if (gfx_base && A(1)) list_addtail(gfx_base + 140, A(1)); return 0; }
NATIVE(g_RemFont) { if (A(1)) list_remove(A(1)); return 0; }

NATIVE(g_SetFont)
{
    uint32_t rp = A(1);
    fontinfo_t f;
    if (!font_info(A(0), &f)) return 0;
    wr32(rp + RP_FONT, f.tf);
    wr16(rp + RP_TXHEIGHT, (uint32_t)f.ysize);
    wr16(rp + RP_TXWIDTH, (uint32_t)f.xsize);
    wr16(rp + RP_TXBASELINE, (uint32_t)f.base);
    D(0) = 0;
    return 0;
}

NATIVE(g_AskFont)
{
    uint32_t ta = A(0), tf = rd32(A(1) + RP_FONT);
    if (!tf || !mem_valid(tf, 52)) tf = default_font;
    wr32(ta, rd32(tf + LN_NAME));
    wr16(ta + 4, rd16(tf + TF_YSIZE));
    wr8(ta + 6, rd8(tf + TF_STYLE));
    wr8(ta + 7, rd8(tf + TF_FLAGS));
    return 0;
}

/* ------------------------------------------------------------------ */
/* diskfont.library: bitmap fonts from FONTS:                          */

/* sizes listed in FONTS:<name>.font (FontContentsHeader) or found in the drawer */
static int font_sizes(const char *dir, const char *base, int *sizes, int max)
{
    int n = 0;
    char p[600];
    snprintf(p, sizeof p, "%s%s.font", dir, base);
    size_t len = 0;
    int err = 0;
    uint8_t *fc = dos_read_file(p, &len, &err);      /* the FontContentsHeader */
    if (fc && len >= 4 && (((fc[0] << 8) | fc[1]) == 0x0F00 || ((fc[0] << 8) | fc[1]) == 0x0F02)) {
        int cnt = (fc[2] << 8) | fc[3];
        for (int i = 0; i < cnt && n < max && 4 + (size_t)(i + 1) * 260 <= len; i++) {
            char e[257];
            const uint8_t *ent = fc + 4 + (size_t)i * 260;
            memcpy(e, ent, 256);
            e[256] = 0;
            int ys = (ent[256] << 8) | ent[257];
            const char *sl = strrchr(e, '/');
            if (sl && atoi(sl + 1) > 0) ys = atoi(sl + 1);
            sizes[n++] = ys;
        }
    }
    free(fc);
    if (!n) {                                        /* no contents file: the size files */
        snprintf(p, sizeof p, "%s%s", dir, base);
        char *h = dos_to_host(p);
        DIR *d = h ? opendir(h) : NULL;
        struct dirent *de;
        while (d && (de = readdir(d)) && n < max) if (atoi(de->d_name) > 0) sizes[n++] = atoi(de->d_name);
        if (d) closedir(d);
        free(h);
    }
    return n;
}

static void split_font_name(const char *name, char *dir, size_t dmax, char *base, size_t bmax)
{
    const char *cut = strrchr(name, '/');
    if (!cut) cut = strrchr(name, ':');
    if (cut) snprintf(dir, dmax, "%.*s", (int)(cut - name + 1), name);
    else snprintf(dir, dmax, "FONTS:");
    snprintf(base, bmax, "%s", cut ? cut + 1 : name);
    size_t l = strlen(base);
    if (l > 5 && !strcasecmp(base + l - 5, ".font")) base[l - 5] = 0;
}

uint32_t gfx_open_disk_font(const char *name, int ysize)
{
    char dir[300], base[128], fname[160];
    split_font_name(name, dir, sizeof dir, base, sizeof base);
    snprintf(fname, sizeof fname, "%s.font", base);
    uint32_t tf = find_font_mem(fname, ysize, 1);
    if (tf) { wr16(tf + TF_ACCESSORS, rd16(tf + TF_ACCESSORS) + 1); return tf; }
    int sizes[64], n = font_sizes(dir, base, sizes, 64), best = -1;
    for (int i = 0; i < n; i++)
        if (best < 0 || abs(sizes[i] - ysize) < abs(sizes[best] - ysize)) best = i;
    if (best < 0) return gfx_open_font(fname, ysize);  /* only what is in memory */
    tf = find_font_mem(fname, sizes[best], 1);
    if (tf) { wr16(tf + TF_ACCESSORS, rd16(tf + TF_ACCESSORS) + 1); return tf; }
    char p[600];
    snprintf(p, sizeof p, "%s%s/%d", dir, base, sizes[best]);
    int err = 0;
    uint32_t seg = dos_load_seg_any(p, &err);
    if (!seg) return 0;
    uint32_t dfh = BADDR(seg) + 4 + 4;               /* after "moveq #-1,d0; rts" */
    if (rd16(dfh + 14) != 0x0F80) { unload_seg(seg); return 0; }
    wr32(dfh + 18, seg);                             /* dfh_Segment */
    tf = dfh + 54;
    wr32(tf + LN_NAME, guest_strdup(fname));
    wr8(tf + LN_TYPE, 12);
    wr8(tf + TF_FLAGS, rd8(tf + TF_FLAGS) | FPF_DISKFONT);
    wr16(tf + TF_ACCESSORS, 1);
    if (gfx_base) list_addtail(gfx_base + 140, tf);
    return tf;
}

NATIVE(df_OpenDiskFont)
{
    uint32_t ta = A(0);
    D(0) = 0;
    if (!ta || !rd32(ta)) return 0;
    char *name = host_str(rd32(ta));
    D(0) = gfx_open_disk_font(name, rd16(ta + 4));
    if (!D(0) && g_verbose) warn("OpenDiskFont(\"%s\", %u): not found", name, rd16(ta + 4));
    free(name);
    return 0;
}

/* AvailFonts(buffer, size, flags): AFF_MEMORY 1, AFF_DISK 2, AFF_TAGGED 0x10000 */
NATIVE(df_AvailFonts)
{
    uint32_t buf = A(0), size = D(0), flags = D(1);
    int tagged = (flags & 0x10000) != 0, esz = tagged ? 14 : 10;
    struct { char name[128]; int ysize, style, fl, type; } ent[256];
    int n = 0;
    if (flags & 1) {
        if (gfx_base)
            for (uint32_t nd = rd32(gfx_base + 140); nd && rd32(nd) && n < 256; nd = rd32(nd)) {
                char *h = rd32(nd + LN_NAME) ? host_str(rd32(nd + LN_NAME)) : strdup("");
                snprintf(ent[n].name, sizeof ent[n].name, "%s", h);
                free(h);
                ent[n].ysize = rd16(nd + TF_YSIZE); ent[n].style = rd8(nd + TF_STYLE); ent[n].fl = rd8(nd + TF_FLAGS);
                ent[n].type = 1;
                n++;
            }
    }
    if (flags & 2) {
        char *h = dos_to_host("FONTS:");
        DIR *d = h ? opendir(h) : NULL;
        struct dirent *de;
        while (d && (de = readdir(d)) && n < 256) {
            size_t l = strlen(de->d_name);
            if (l < 6 || l > 100 || strcasecmp(de->d_name + l - 5, ".font")) continue;
            char base[128];
            snprintf(base, sizeof base, "%.*s", (int)(l - 5), de->d_name);
            int sizes[32], k = font_sizes("FONTS:", base, sizes, 32);
            for (int i = 0; i < k && n < 256; i++) {
                snprintf(ent[n].name, sizeof ent[n].name, "%s", de->d_name);
                ent[n].ysize = sizes[i]; ent[n].style = 0; ent[n].fl = FPF_DISKFONT; ent[n].type = 2;
                n++;
            }
        }
        if (d) closedir(d);
        free(h);
    }
    uint32_t need = 2 + (uint32_t)(esz * n);
    for (int i = 0; i < n; i++) need += (uint32_t)strlen(ent[i].name) + 1;
    if (need > size) { D(0) = need - size; return 0; }
    wr16(buf, (uint32_t)n);
    uint32_t str = buf + 2 + (uint32_t)(esz * n);
    for (int i = 0; i < n; i++) {
        uint32_t e = buf + 2 + (uint32_t)(esz * i);
        wr16(e, (uint32_t)(ent[i].type | (tagged ? 0x10000 >> 16 : 0)));
        wr32(e + 2, str);
        wr16(e + 6, (uint32_t)ent[i].ysize);
        wr8(e + 8, (uint32_t)ent[i].style);
        wr8(e + 9, (uint32_t)ent[i].fl);
        if (tagged) wr32(e + 10, 0);
        guest_strncpy(str, ent[i].name, (uint32_t)strlen(ent[i].name) + 1);
        str += (uint32_t)strlen(ent[i].name) + 1;
    }
    D(0) = 0;
    return 0;
}

static const native_def_t diskfont_natives[] = {
    { "OpenDiskFont", df_OpenDiskFont }, { "AvailFonts", df_AvailFonts },
    { "NewFontContents", g_Zero }, { "DisposeFontContents", g_Nop }, { "NewScaledDiskFont", g_Zero },
    { 0, 0 }
};

/* ellipse outline (midpoint algorithm) */
static void ellipse_points(tgt_t *t, int cx, int cy, int a, int b, int pen, int compl)
{
    if (a < 0) a = -a;
    if (b < 0) b = -b;
    if (!a || !b) {                /* flat: a line (or one point), each pixel once */
        for (int y = -b; y <= b; y++)
            for (int x = -a; x <= a; x++) tput(t, cx + x, cy + y, pen, compl);
        return;
    }
    int64_t a2 = (int64_t)a * a, b2 = (int64_t)b * b;
    int x = 0, y = b;
    int64_t d = b2 - a2 * b + a2 / 4;
    while (b2 * x <= a2 * y) {
        tput(t, cx + x, cy + y, pen, compl); tput(t, cx - x, cy + y, pen, compl);
        tput(t, cx + x, cy - y, pen, compl); tput(t, cx - x, cy - y, pen, compl);
        if (d < 0) d += b2 * (2 * x + 3);
        else { d += b2 * (2 * x + 3) + a2 * (-2 * y + 2); y--; }
        x++;
    }
    d = b2 * (2 * x + 1) * (2 * x + 1) / 4 + a2 * (int64_t)(y - 1) * (y - 1) - a2 * b2;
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
                if (nx < MAXAREA) xs[nx++] = x0 + (int)((int64_t)(y - y0) * (x1 - x0) / (y1 - y0));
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
    if (t.tc) {
        uint32_t *cb = malloc((size_t)w * h * 4), bgc = t.pal[rd8(rp + RP_BGPEN)];
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sx = x + dx, sy = y + dy;
                cb[(size_t)y * w + x] = (sx >= 0 && sy >= 0 && sx < w && sy < h) ? tget_rgb(&t, x0 + sx, y0 + sy) : bgc;
            }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) tput_rgb(&t, x0 + x, y0 + y, cb[(size_t)y * w + x]);
        free(cb);
        gfx_after_draw();
        return 0;
    }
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

/* an ARGB32 chunky bitmap, as cybergraphics allocates them for deep or RTG-friend bitmaps */
static uint32_t rtg_alloc_bitmap(uint32_t w, uint32_t h, uint32_t depth, gscreen_t *scr)
{
    int slot = -1;
    for (int i = 0; i < MAXRTGBM; i++) if (!rtgbms[i].bm) { slot = i; break; }
    if (slot < 0 || !w || !h || w > 16383) return 0;
    uint32_t bpr = w * 4;
    uint32_t buf = mem_alloc(bpr * h, MEMF_PUBLIC);
    uint32_t bm = mem_alloc(40, MEMF_PUBLIC | MEMF_CLEAR);
    if (!buf || !bm) { if (buf) mem_free(buf, bpr * h); if (bm) mem_free(bm, 40); return 0; }
    uint32_t fill = 0xFF000000u | (scr ? scr->pal[0] : 0);
    for (uint32_t i = 0; i < w * h; i++) wr32(buf + 4 * i, fill);
    wr16(bm, bpr);
    wr16(bm + 2, h);
    wr8(bm + 5, depth);
    wr32(bm + 8, buf);
    rtgbms[slot] = (rtgbm_t){ bm, buf, w, h, bpr, depth, scr };
    return bm;
}

uint32_t gfx_alloc_bitmap(uint32_t w, uint32_t h, uint32_t req_depth, uint32_t flags, uint32_t friend_bm)
{
    uint32_t depth = req_depth > 8 ? 8 : req_depth;
    gscreen_t *fs = friend_bm ? screen_of_bm(friend_bm) : NULL;
    rtgbm_t *fr = rtg_bm(friend_bm);
    int rtg_depth = req_depth > 8 ? (int)req_depth : (flags & 0x80) ? 24 : fr ? (int)fr->depth : (fs && fs->truecolor) ? fs->truecolor : 0;
    if (rtg_depth) return rtg_alloc_bitmap(w, h, rtg_depth > 24 ? 32 : 24, fs ? fs : fr ? fr->scr : NULL);
    uint32_t bpr = (w + 15) / 16 * 2;
    uint32_t bm = mem_alloc(40, MEMF_PUBLIC | MEMF_CLEAR);
    if (!bm) return 0;
    wr16(bm, bpr);
    wr16(bm + 2, h);
    wr8(bm + 5, depth);
    for (uint32_t i = 0; i < depth; i++) {
        uint32_t p = mem_alloc(bpr * h > 0 ? bpr * h : 2, MEMF_CHIP | ((flags & 1) ? MEMF_CLEAR : 0));
        if (!p) p = mem_alloc(bpr * h > 0 ? bpr * h : 2, MEMF_PUBLIC | ((flags & 1) ? MEMF_CLEAR : 0));   /* no DMA here: any RAM will do */
        if (!p) return 0;
        wr32(bm + 8 + 4 * i, p);
    }
    return bm;
}

/* host pixels through a RastPort: colours (0x00RRGGBB) or pens (through penmap if given),
 * clipped to cx0..cx1 / cy0..cy1 in RastPort coordinates */
void gfx_rp_pixels(uint32_t rp, int dx, int dy, int w, int h, const uint32_t *rgb, const uint8_t *pens,
                   const uint8_t *penmap, int stride, int cx0, int cy0, int cx1, int cy1)
{
    tgt_t t;
    if (!tgt_get(rp, &t)) return;
    for (int y = 0; y < h; y++) {
        int ry = dy + y;
        if (ry < cy0 || ry > cy1) continue;
        for (int x = 0; x < w; x++) {
            int rx = dx + x;
            if (rx < cx0 || rx > cx1) continue;
            size_t o = (size_t)y * stride + x;
            if (rgb) tput_rgb(&t, rx, ry, rgb[o]);
            else tput(&t, rx, ry, penmap ? penmap[pens[o]] : pens[o], 0);
        }
    }
}

int gfx_rp_truecolor(uint32_t rp)
{
    tgt_t t;
    return tgt_get(rp, &t) && t.tc;
}

NATIVE(g_AllocBitMap)
{
    uint32_t w = D(0), h = D(1), depth = D(2) > 8 ? 8 : D(2), flags = D(3), friend_bm = A(0);
    gscreen_t *fs = friend_bm ? screen_of_bm(friend_bm) : NULL;
    rtgbm_t *fr = rtg_bm(friend_bm);
    int rtg_depth = D(2) > 8 ? (int)D(2) : (flags & 0x80) ? 24 : fr ? (int)fr->depth : (fs && fs->truecolor) ? fs->truecolor : 0;
    if (rtg_depth) {
        D(0) = rtg_alloc_bitmap(w, h, rtg_depth > 24 ? 32 : 24, fs ? fs : fr ? fr->scr : NULL);
        return 0;
    }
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
    rtgbm_t *rb = rtg_bm(bm);
    if (rb) {
        mem_free(rb->buf, rb->bpr * rb->h);
        mem_free(bm, 40);
        memset(rb, 0, sizeof *rb);
        return 0;
    }
    uint32_t sz = rd16(bm) * rd16(bm + 2);
    if (rd32(bm + 8) && rd32(bm + 8) != 0xFFFFFFFFu) gfx_color_image_forget(rd32(bm + 8), rd32(bm + 8) + 1);
    for (uint32_t i = 0; i < rd8(bm + 5); i++) {
        uint32_t p = rd32(bm + 8 + 4 * i);
        if (p && p != 0xFFFFFFFFu) mem_free(p, sz ? sz : 2);
    }
    mem_free(bm, 40);
    return 0;
}

static void bm_tgt(uint32_t bm, tgt_t *t);
static void blit(tgt_t *s, int xs, int ys, tgt_t *d, int xd, int yd, int w, int h, uint32_t minterm);

void gfx_bitmap_to_canvas(uint32_t bm, canvas_t *cv, int dx, int dy, int maxw, int maxh)
{
    tgt_t s, d;
    bm_tgt(bm, &s);
    memset(&d, 0, sizeof d);
    d.cv = cv;
    d.x1 = cv->w - 1; d.y1 = cv->h - 1;
    d.mask = 0xFF;
    d.tc = cv->rgb != NULL;
    d.pal = cv->scr ? cv->scr->pal : default_pal();
    int w = s.x1 + 1, h = s.y1 + 1;
    if (w > maxw) w = maxw;
    if (h > maxh) h = maxh;
    if (w > cv->w - dx) w = cv->w - dx;
    if (h > cv->h - dy) h = cv->h - dy;
    if (w <= 0 || h <= 0) return;
    if (!s.tc && !d.tc && s.depth > 0) {             /* planar to pens: straight */
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) cv->pix[(size_t)(dy + y) * cv->w + dx + x] = (uint8_t)tread(&s, x, y);
        cv->dirty = 1;
        return;
    }
    blit(&s, 0, 0, &d, dx, dy, w, h, 0xC0);
}

int gfx_bitmap_depth(uint32_t bm, int *w, int *h)
{
    rtgbm_t *rb = rtg_bm(bm);
    if (rb) { *w = (int)rb->w; *h = (int)rb->h; return (int)rb->depth; }
    *w = (int)rd16(bm) * 8; *h = (int)rd16(bm + 2);
    return rd8(bm + 5);
}

void gfx_free_bitmap(uint32_t bm)
{
    cpu_t *c = &g_cpu;
    uint32_t sa = A(0);
    A(0) = bm;
    g_FreeBitMap(c);
    A(0) = sa;
}

NATIVE(g_GetBitMapAttr)
{
    uint32_t bm = A(0);
    rtgbm_t *rb = rtg_bm(bm);
    if (rb) {
        switch (D(1)) {
        case 0: D(0) = rb->h; break;
        case 4: D(0) = rb->depth; break;
        case 8: D(0) = rb->w; break;
        case 12: D(0) = 0; break;                /* BMA_FLAGS: not interleaved, not standard */
        default: D(0) = 0;
        }
        return 0;
    }
    switch (D(1)) {
    case 0: D(0) = rd16(bm + 2); break;          /* BMA_HEIGHT */
    case 4: D(0) = rd8(bm + 5); break;           /* BMA_DEPTH */
    case 8: D(0) = rd16(bm) * 8; break;          /* BMA_WIDTH */
    case 12: D(0) = 8; break;                    /* BMA_FLAGS: BMF_STANDARD */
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
void gfx_proxy_bitmap(uint32_t bm, canvas_t *cv, int ox, int oy, int cx0, int cy0, int cx1, int cy1)
{
    proxy_t *p = NULL;
    for (int i = 0; i < 4 && !p; i++) if (proxies[i].bm == bm || !proxies[i].bm) p = &proxies[i];
    if (p) *p = (proxy_t){ bm, cv, ox, oy, cx0, cy0, cx1, cy1 };
}

void gfx_proxy_end(uint32_t bm)
{
    for (int i = 0; i < 4; i++) if (proxies[i].bm == bm) proxies[i].bm = 0;
}

static void bm_tgt(uint32_t bm, tgt_t *t)
{
    memset(t, 0, sizeof *t);
    if (view_tgt(bm, t, 0xFF, 0)) return;
    if (proxy_tgt(bm, t)) return;
    rtgbm_t *rb = rtg_bm(bm);
    if (rb) {
        t->tc = 1;
        t->cbuf = rb->buf; t->cbpr = rb->bpr;
        t->x1 = (int)rb->w - 1; t->y1 = (int)rb->h - 1;
        t->mask = 0xFF;
        t->depth = 8;
        t->pal = rb->scr ? rb->scr->pal : default_pal();
        return;
    }
    gscreen_t *sc = screen_of_bm(bm);
    if (sc && (sc->bg || sc->cv)) {                  /* a screen's own BitMap: its layer */
        canvas_t *cv = sc->bg ? sc->bg : sc->cv;
        t->cv = cv;
        t->x1 = cv->w - 1; t->y1 = cv->h - 1;
        t->mask = 0xFF;
        t->tc = cv->rgb != NULL;
        t->pal = sc->pal;
        return;
    }
    t->bpr = rd16(bm);
    t->depth = rd8(bm + 5) > 8 ? 8 : rd8(bm + 5);
    for (int i = 0; i < t->depth; i++) t->planes[i] = rd32(bm + 8 + 4 * i);
    t->x1 = (int)t->bpr * 8 - 1;
    t->y1 = (int)rd16(bm + 2) - 1;
    t->mask = 0xFF;
}

/* A BitMap to copy from. The blitter knows no width: BytesPerRow is only the
   step from a line to the next, and with 0 there every line is the first one
   again. Programs do that to stretch a picture downwards (Deluxe Paint IV's
   buttons on a screen denser than Lo-Res), moving the plane pointers on. */
static void bm_src(uint32_t bm, tgt_t *t)
{
    bm_tgt(bm, t);
    if (!t->view && !t->cv && !t->cbuf && t->bpr == 0) t->x1 = t->y1 = 0x7FFF;
}

/* The blitter of the custom chips (chip_custom.c) on a screen's BitMap: its
   planes are the screen as shown. A screen is a canvas of pens here, so a
   word of a plane is gathered from 16 pixels of the screen's layer (with the
   windows over it pulled in, as BltBitMap() does) and written back into them;
   the planes in memory get the word too. */
static struct { gscreen_t *sc; canvas_t *cv; uint32_t pl[8]; int depth, bpr, rows, pulled; } chipv;

int gfx_chip_begin(const uint32_t *lo, const uint32_t *hi, int n)
{
    chipv.sc = NULL;
    if (!g_screen_sync) return 0;
    for (int s = 0; s < 16 && !chipv.sc; s++) {
        gscreen_t *sc = screens[s];
        if (!sc || !(sc->bg || sc->cv) || sc->truecolor) continue;
        uint32_t bm = sc->guest + 184;
        int bpr = rd16(bm), rows = rd16(bm + 2), depth = rd8(bm + 5) > 8 ? 8 : rd8(bm + 5);
        int y0 = rows, y1 = -1;
        for (int p = 0; p < depth; p++) {
            uint32_t pl = rd32(bm + 8 + 4 * (uint32_t)p), pe = pl + (uint32_t)(bpr * rows);
            if (!pl || pl == 0xFFFFFFFFu) continue;
            for (int k = 0; k < n; k++) {
                if (hi[k] <= pl || lo[k] >= pe) continue;
                uint32_t a = lo[k] > pl ? lo[k] : pl, b = hi[k] < pe ? hi[k] : pe;
                int ya = (int)((a - pl) / (uint32_t)bpr), yb = (int)((b - 1 - pl) / (uint32_t)bpr);
                if (ya < y0) y0 = ya;
                if (yb > y1) y1 = yb;
            }
        }
        if (y1 < 0) continue;
        chipv.sc = sc;
        chipv.cv = sc->bg ? sc->bg : sc->cv;
        chipv.bpr = bpr; chipv.rows = rows; chipv.depth = depth;
        for (int p = 0; p < depth; p++) chipv.pl[p] = rd32(bm + 8 + 4 * (uint32_t)p);
        chipv.pulled = 1;
        g_screen_sync(sc, 0, y0, chipv.cv->w - 1, y1, SS_PULL);
    }
    return chipv.sc != NULL;
}

static int chip_where(uint32_t a, int *x, int *y)
{
    for (int p = 0; p < chipv.depth; p++) {
        uint32_t pl = chipv.pl[p];
        if (!pl || pl == 0xFFFFFFFFu || a < pl || a >= pl + (uint32_t)(chipv.bpr * chipv.rows)) continue;
        *y = (int)((a - pl) / (uint32_t)chipv.bpr);
        *x = (int)((a - pl) % (uint32_t)chipv.bpr) * 8;
        return *y < chipv.cv->h ? p : -1;
    }
    return -1;
}

int gfx_chip_rd(uint32_t a, uint16_t *v)
{
    int x, y, p;
    if (!chipv.sc || (p = chip_where(a, &x, &y)) < 0) return 0;
    uint16_t w = mem_valid(a, 2) ? (uint16_t)rd16(a) : 0;
    const uint8_t *row = chipv.cv->pix + (size_t)y * chipv.cv->w;
    for (int k = 0; k < 16 && x + k < chipv.cv->w; k++) {
        uint16_t bit = (uint16_t)(0x8000u >> k);
        w = (uint16_t)((row[x + k] >> p) & 1 ? (w | bit) : (w & ~bit));
    }
    *v = w;
    return 1;
}

int gfx_chip_wr(uint32_t a, uint16_t v)
{
    int x, y, p;
    if (!chipv.sc || (p = chip_where(a, &x, &y)) < 0) return 0;
    if (mem_valid(a, 2)) wr16(a, v);
    canvas_t *cv = chipv.cv;
    for (int k = 0; k < 16 && x + k < cv->w; k++) {
        size_t o = (size_t)y * cv->w + (size_t)(x + k);
        uint8_t pen = (uint8_t)((v & (0x8000u >> k)) ? (cv->pix[o] | 1u << p) : (cv->pix[o] & ~(1u << p)));
        cv->pix[o] = pen;
        if (cv->rgb) cv->rgb[o] = chipv.sc->pal[pen];
    }
    cv->dirty = 1;
    return 1;
}

void gfx_chip_end(void)
{
    if (!chipv.sc) return;
    if (chipv.pulled) g_screen_sync(chipv.sc, 0, 0, 0, 0, SS_PUSH);
    chipv.sc->zdirty = 1;
    chipv.sc = NULL;
}

/* minterm: result bit = minterm bit (4 + 2*src + dst) */
static uint32_t minterm_op(uint32_t m, uint32_t sv, uint32_t dv)
{
    uint32_t r = 0;
    if (m & 0x10) r |= ~sv & ~dv;
    if (m & 0x20) r |= ~sv & dv;
    if (m & 0x40) r |= sv & ~dv;
    if (m & 0x80) r |= sv & dv;
    return r;
}

/* ------------------------------------------------------------------ */
/* Colour pictures behind planar images (colour icons): icon.library
 * registers the true-colour picture of an image whose planes it made; a
 * copy of those planes to a window draws the picture instead, with its
 * transparency. The planes are checked (a hash) before each use, so memory
 * used again for something else is never mistaken for the icon. */

/* composite: a BitMap a picture was copied into. It is not checked as a
   whole: each pixel keeps its colour while it still holds the pen it had
   when the colour came (what is drawn over it later shows its pen). */
typedef struct {
    uint32_t plane0, planes[8], bpr;
    int w, h, depth;
    uint32_t hash;
    uint32_t *argb;
    uint8_t *pens;              /* composite: the pen of each pixel then */
    int composite;
} cimg_t;
#define MAXCIMG 2048
static cimg_t cimgs[MAXCIMG];
static int ncimg;

static uint32_t planes_hash(uint32_t plane0, int w, int h, int depth)
{
    uint32_t n = (uint32_t)((w + 15) / 16 * 2 * h * depth), x = 2166136261u;
    if (!mem_valid(plane0, n)) return 0;
    for (uint32_t i = 0; i < n; i++) x = (x ^ rd8(plane0 + i)) * 16777619u;
    return x | 1;
}

static void cimg_drop(cimg_t *c)
{
    free(c->argb); free(c->pens);
    memset(c, 0, sizeof *c);
}

static cimg_t *cimg_slot(uint32_t plane0)
{
    cimg_t *c = NULL;
    for (int i = 0; i < ncimg && !c; i++) if (cimgs[i].plane0 == plane0) c = &cimgs[i];
    for (int i = 0; i < ncimg && !c; i++) if (!cimgs[i].plane0) c = &cimgs[i];
    if (!c && ncimg < MAXCIMG) c = &cimgs[ncimg++];
    return c;
}

void gfx_color_image_add(uint32_t plane0, int w, int h, int depth, const uint32_t *argb)
{
    if (!plane0 || w <= 0 || h <= 0) return;
    cimg_t *c = cimg_slot(plane0);
    if (!c) return;
    cimg_drop(c);
    c->plane0 = plane0; c->w = w; c->h = h; c->depth = depth;
    c->bpr = (uint32_t)((w + 15) / 16 * 2);
    for (int i = 0; i < depth && i < 8; i++) c->planes[i] = plane0 + (uint32_t)i * c->bpr * (uint32_t)h;
    c->hash = planes_hash(plane0, w, h, depth);
    c->argb = malloc((size_t)w * h * 4);
    memcpy(c->argb, argb, (size_t)w * h * 4);
}

void gfx_color_image_forget(uint32_t lo, uint32_t hi)
{
    for (int i = 0; i < ncimg; i++)
        if (cimgs[i].plane0 && cimgs[i].plane0 >= lo && cimgs[i].plane0 < hi) cimg_drop(&cimgs[i]);
}

static cimg_t *cimg_find(uint32_t plane0, int depth)
{
    if (!plane0 || !ncimg) return NULL;
    for (int i = 0; i < ncimg; i++)
        if (cimgs[i].plane0 == plane0) {
            cimg_t *c = &cimgs[i];
            if (c->composite) return c->depth <= depth ? c : NULL;
            if (c->depth > depth) return NULL;
            if (planes_hash(plane0, c->w, c->h, c->depth) == c->hash) return c;
            cimg_drop(c);                       /* the memory holds something else now */
            return NULL;
        }
    return NULL;
}

/* the pen at x, y of an entry's planes */
static int cimg_pen(const cimg_t *c, int x, int y)
{
    int pen = 0;
    for (int p = 0; p < c->depth; p++) {
        uint32_t a = c->planes[p] + (uint32_t)y * c->bpr + (uint32_t)(x >> 3);
        if (mem_valid(a, 1) && (rd8(a) & (0x80 >> (x & 7)))) pen |= 1 << p;
    }
    return pen;
}

/* the colour of pixel x, y that holds pen: 0 when it shows its pen (or, in
   an icon's picture, is transparent: alpha 0) */
static uint32_t cimg_at(const cimg_t *c, int x, int y, int pen)
{
    if (x < 0 || y < 0 || x >= c->w || y >= c->h) return 0;
    size_t o = (size_t)y * c->w + x;
    if (c->composite && c->pens[o] != (uint8_t)pen) return 0;
    return c->argb[o];
}

/* the composite entry of a planar target, made when first needed */
static cimg_t *cimg_composite(const tgt_t *d)
{
    if (!d->planes[0] || d->bpr == 0 || d->bpr > 512 || d->y1 < 0 || d->y1 >= 2048 || d->depth < 1) return NULL;
    int w = (int)d->bpr * 8, h = d->y1 + 1;
    cimg_t *c = NULL;
    for (int i = 0; i < ncimg && !c; i++) if (cimgs[i].plane0 == d->planes[0]) c = &cimgs[i];
    if (c && (!c->composite || c->w != w || c->h != h || c->depth != d->depth)) { cimg_drop(c); c = NULL; }
    if (!c) {
        c = cimg_slot(d->planes[0]);
        if (!c) return NULL;
        cimg_drop(c);
        c->plane0 = d->planes[0]; c->bpr = d->bpr; c->w = w; c->h = h; c->depth = d->depth;
        for (int i = 0; i < d->depth && i < 8; i++) c->planes[i] = d->planes[i];
        c->argb = calloc((size_t)w * h, 4);
        c->pens = calloc((size_t)w * h, 1);
        c->composite = 1;
    }
    return c;
}

/* a planar BitMap made from a true-colour picture (datatypes remapped it to
   the screen's pens): copies of it to a window show the picture's colours */
void gfx_color_bitmap(uint32_t bm, const uint32_t *rgb, int w, int h)
{
    if (!bm || !mem_valid(bm, 40) || rtg_bm(bm)) return;
    tgt_t t;
    bm_tgt(bm, &t);
    cimg_t *c = cimg_composite(&t);
    if (!c) return;
    for (int y = 0; y < h && y < c->h; y++)
        for (int x = 0; x < w && x < c->w; x++) {
            size_t o = (size_t)y * c->w + x;
            c->argb[o] = 0xFF000000u | (rgb[(size_t)y * w + x] & 0xFFFFFF);
            c->pens[o] = (uint8_t)cimg_pen(c, x, y);
        }
}

/* the picture behind planes, for a Bob: a handle for gfx_color_at */
const void *gfx_color_image(uint32_t plane0, int depth)
{
    return cimg_find(plane0, depth);
}

uint32_t gfx_color_at(const void *h, int x, int y, int pen)
{
    return h ? cimg_at((const cimg_t *)h, x, y, pen) : 0;
}

/* a palette canvas that is to show true colour gets its colour layer */
void canvas_want_rgb(canvas_t *cv)
{
    if (cv->rgb) return;
    const uint32_t *pal = cv->scr ? cv->scr->pal : default_pal();
    cv->rgb = malloc((size_t)cv->w * cv->h * 4);
    for (size_t i = 0; i < (size_t)cv->w * cv->h; i++) cv->rgb[i] = pal[cv->pix[i]];
}

/* the picture of a colour image, where its planes are copied to a canvas */
static int blit_color(tgt_t *s, int xs, int ys, tgt_t *d, int xd, int yd, int w, int h, uint8_t m)
{
    if (s->cv || s->cbuf || d->cbuf || s->view || d->view || m != 0xC0) return 0;
    cimg_t *c = cimg_find(s->planes[0], s->depth);
    if (!c || s->bpr != c->bpr) return 0;
    if (!d->cv) {
        /* into planes (a Bob's, a picture's tile): the planes are copied as
           ever, and the colours go along with them */
        cimg_t *o = cimg_composite(d);
        if (!o) return 0;
        int x0 = d->x0 > xd ? d->x0 : xd, y0 = d->y0 > yd ? d->y0 : yd;
        int x1 = d->x1 < xd + w - 1 ? d->x1 : xd + w - 1, y1 = d->y1 < yd + h - 1 ? d->y1 : yd + h - 1;
        tgt_t dd = *d;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                int sx = xs + x - xd, sy = ys + y - yd, pen = tread(s, sx, sy);
                tput(&dd, x, y, pen, 0);
                if (x < o->w && y < o->h) {
                    size_t k = (size_t)y * o->w + x;
                    o->argb[k] = cimg_at(c, sx, sy, pen);
                    o->pens[k] = (uint8_t)tread(&dd, x, y);
                }
            }
        return 1;
    }
    canvas_want_rgb(d->cv);
    d->tc = 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sx = xs + x, sy = ys + y, pen = tread(s, sx, sy);
            uint32_t a = cimg_at(c, sx, sy, pen), al = a >> 24;
            if (al == 0) {
                if (c->composite || sx >= c->w || sy >= c->h) tput(d, xd + x, yd + y, pen, 0);   /* its pen shows */
                continue;                                                   /* transparent: what is there stays */
            }
            tput(d, xd + x, yd + y, pen, 0);                               /* the pens below, for programs */
            uint32_t r = a & 0xFFFFFF;
            if (al < 255) {
                uint32_t b = tget_rgb(d, xd + x, yd + y), o = 0;
                for (int k = 0; k < 24; k += 8)
                    o |= ((((r >> k) & 0xFF) * al + ((b >> k) & 0xFF) * (255 - al)) / 255) << k;
                r = o;
            }
            tput_rgb(d, xd + x, yd + y, r);
        }
    return 1;
}

/* the screen whose own layer bm_tgt() gave for its BitMap (not a backfill proxy) */
static gscreen_t *screen_tgt(uint32_t bm, const tgt_t *t)
{
    gscreen_t *sc = t->cv && g_screen_sync ? screen_of_bm(bm) : NULL;
    return sc && t->cv == (sc->bg ? sc->bg : sc->cv) ? sc : NULL;
}

static void blit(tgt_t *s, int xs, int ys, tgt_t *d, int xd, int yd, int w, int h, uint32_t minterm)
{
    if (w <= 0 || h <= 0) return;
    uint8_t m = (uint8_t)minterm;
    if (blit_color(s, xs, ys, d, xd, yd, w, h, m)) return;
    if (s->cbuf && d->cv && !d->tc && m == 0xC0) {  /* a true-colour picture into a window: it keeps its colours */
        canvas_want_rgb(d->cv);
        d->tc = 1;
    }
    if (!s->cv && !s->cbuf && !s->pal && d->pal) s->pal = d->pal;   /* planes hold the screen's pens */
    /* a palette screen's window that shows true-colour pictures: a minterm
       other than a copy (a clear, an inversion) works on its pens */
    int pens = m != 0xC0 && d->cv && d->cv->scr && !d->cv->scr->truecolor;
    if ((s->tc || d->tc) && !pens) {            /* RTG: copy colours, not pens */
        uint32_t *cb = malloc((size_t)w * h * 4);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) cb[(size_t)y * w + x] = tget_rgb(s, xs + x, ys + y);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t c = cb[(size_t)y * w + x];
                if (m != 0xC0) c = minterm_op(m, c, tget_rgb(d, xd + x, yd + y));
                tput_rgb(d, xd + x, yd + y, c);
            }
        free(cb);
        return;
    }
    uint8_t *buf = malloc((size_t)w * h);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) buf[(size_t)y * w + x] = (uint8_t)tread(s, xs + x, ys + y);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int sp = buf[(size_t)y * w + x];
            int pen = m == 0xC0 ? sp : (int)minterm_op(m, (uint32_t)sp, (uint32_t)tread(d, xd + x, yd + y)) & 0xFF;
            tput(d, xd + x, yd + y, pen, 0);
        }
    free(buf);
}

NATIVE(g_BltBitMapRastPort)
{
    tgt_t s, d;
    bm_src(A(0), &s);
    int xs = (int16_t)D(0), ys = (int16_t)D(1), w = (int16_t)D(4), h = (int16_t)D(5);
    gscreen_t *ss = w > 0 && h > 0 ? screen_tgt(A(0), &s) : NULL;   /* what the screen shows */
    if (ss) g_screen_sync(ss, xs, ys, xs + w - 1, ys + h - 1, SS_PULL);
    if (tgt_get(A(1), &d)) blit(&s, xs, ys, &d, (int16_t)D(2), (int16_t)D(3), w, h, D(6));
    if (ss) g_screen_sync(ss, 0, 0, 0, 0, SS_RESTORE);
    gfx_after_draw();
    return 0;
}

NATIVE(g_BltBitMap)
{
    tgt_t s, d;
    bm_src(A(0), &s);
    bm_tgt(A(1), &d);
    d.mask = (uint8_t)D(7);
    int xs = (int16_t)D(0), ys = (int16_t)D(1), xd = (int16_t)D(2), yd = (int16_t)D(3), w = (int16_t)D(4), h = (int16_t)D(5);
    /* a screen's BitMap is what the screen shows, windows and all */
    gscreen_t *ss = w > 0 && h > 0 ? screen_tgt(A(0), &s) : NULL;
    gscreen_t *ds = w > 0 && h > 0 ? screen_tgt(A(1), &d) : NULL;
    if (ss) g_screen_sync(ss, xs, ys, xs + w - 1, ys + h - 1, SS_PULL);
    if (ds) g_screen_sync(ds, xd, yd, xd + w - 1, yd + h - 1, SS_PULL);
    blit(&s, xs, ys, &d, xd, yd, w, h, D(6));
    if (ds) g_screen_sync(ds, 0, 0, 0, 0, SS_PUSH);
    if (ss) g_screen_sync(ss, 0, 0, 0, 0, SS_RESTORE);
    D(0) = (uint32_t)d.depth;
    return 0;
}

/* BltMaskBitMapRastPort: the source only where the mask plane has a 1 (the usual minterm $E0) */
NATIVE(g_BltMaskBitMapRastPort)
{
    tgt_t s, d;
    uint32_t mask = A(2), bpr = rd16(A(0));
    int xs = (int16_t)D(0), ys = (int16_t)D(1), xd = (int16_t)D(2), yd = (int16_t)D(3), w = (int16_t)D(4), h = (int16_t)D(5);
    bm_src(A(0), &s);
    if (tgt_get(A(1), &d) && w > 0 && h > 0) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int mx = xs + x, my = ys + y;
                if (mask) {
                    uint32_t a = mask + (uint32_t)my * bpr + (uint32_t)(mx >> 3);
                    if (!mem_valid(a, 1) || !(rd8(a) & (0x80 >> (mx & 7)))) continue;
                }
                if (s.tc || d.tc) tput_rgb(&d, xd + x, yd + y, tget_rgb(&s, mx, my));
                else tput(&d, xd + x, yd + y, tread(&s, mx, my), 0);
            }
    }
    gfx_after_draw();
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

/* WriteChunkyPixels(rp, xstart, ystart, xstop, ystop, array, bytesperrow) */
NATIVE(g_WriteChunkyPixels)
{
    tgt_t t;
    int x0 = (int)(D(0) & 0xFFFF), y0 = (int)(D(1) & 0xFFFF), x1 = (int)(D(2) & 0xFFFF), y1 = (int)(D(3) & 0xFFFF);
    uint32_t arr = A(2), bpr = D(4);
    if (x1 >= x0 && y1 >= y0 && tgt_get(A(0), &t))
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) tput(&t, x, y, rd8(arr + (uint32_t)(y - y0) * bpr + (uint32_t)(x - x0)), 0);
    gfx_after_draw();
    return 0;
}

/* ScalerDiv(factor, numerator, denominator): factor * numerator / denominator, rounded */
NATIVE(g_ScalerDiv)
{
    uint32_t f = D(0) & 0xFFFF, n = D(1) & 0xFFFF, d = D(2) & 0xFFFF;
    D(0) = d ? (f * n + d / 2) / d : 0;
    if (!D(0) && f && n) D(0) = 1;
    return 0;
}

/* Get/SetRPAttrsA: RPTAG_Font, APen, BPen, DrMd, OutlinePen, WriteMask, MaxPen, DrawBounds */
NATIVE(g_GetRPAttrsA)
{
    uint32_t rp = A(0), tl = A(1);
    for (int g = 0; tl && g < 64; g++, tl += 8) {
        uint32_t tag = rd32(tl), dst = rd32(tl + 4), v;
        if (tag == 0) break;
        if (tag == 2) { tl = dst - 8; continue; }      /* TAG_MORE */
        if (tag < 0x80000000u || !dst) continue;
        switch (tag & 0xFF) {
        case 0: v = rd32(rp + RP_FONT); break;
        case 2: v = rd8(rp + RP_FGPEN); break;
        case 3: v = rd8(rp + RP_BGPEN); break;
        case 4: v = rd8(rp + RP_DRAWMODE); break;
        case 5: v = rd8(rp + RP_AOLPEN); break;
        case 6: v = rd8(rp + RP_MASK); break;
        case 7: { tgt_t t; v = tgt_get(rp, &t) && !t.tc && t.depth ? (1u << t.depth) - 1 : 255; break; }
        case 8: {
            tgt_t t;
            if (tgt_get(rp, &t)) {
                wr16(dst, (uint32_t)(t.x0 - t.ox)); wr16(dst + 2, (uint32_t)(t.y0 - t.oy));
                wr16(dst + 4, (uint32_t)(t.x1 - t.ox)); wr16(dst + 6, (uint32_t)(t.y1 - t.oy));
            } else { wr16(dst, 0); wr16(dst + 2, 0); wr16(dst + 4, 0xFFFF); wr16(dst + 6, 0xFFFF); }
            continue;
        }
        default: continue;
        }
        wr32(dst, v);
    }
    return 0;
}

NATIVE(g_SetRPAttrsA)
{
    uint32_t rp = A(0), tl = A(1);
    for (int g = 0; tl && g < 64; g++, tl += 8) {
        uint32_t tag = rd32(tl), v = rd32(tl + 4);
        if (tag == 0) break;
        if (tag == 2) { tl = v - 8; continue; }
        if (tag < 0x80000000u) continue;
        switch (tag & 0xFF) {
        case 0: { fontinfo_t f; if (font_info(v, &f)) {
            wr32(rp + RP_FONT, f.tf); wr16(rp + RP_TXHEIGHT, (uint32_t)f.ysize);
            wr16(rp + RP_TXWIDTH, (uint32_t)f.xsize); wr16(rp + RP_TXBASELINE, (uint32_t)f.base); } break; }
        case 2: wr8(rp + RP_FGPEN, v); mt_reset(rp); break;
        case 3: wr8(rp + RP_BGPEN, v); mt_reset(rp); break;
        case 4: wr8(rp + RP_DRAWMODE, v); mt_reset(rp); break;
        case 5: wr8(rp + RP_AOLPEN, v); wr16(rp + RP_FLAGS, rd16(rp + RP_FLAGS) | 0x8); break;
        case 6: wr8(rp + RP_MASK, v); break;
        }
    }
    return 0;
}

NATIVE(g_ReadPixelLine8)
{
    tgt_t t;
    int x0 = (int)(D(0) & 0xFFFF), y = (int)(D(1) & 0xFFFF), w = (int)(D(2) & 0xFFFF);
    if (tgt_get(A(0), &t))
        for (int x = 0; x < w; x++) wr8(A(2) + (uint32_t)x, (uint32_t)tread(&t, x0 + x, y));
    D(0) = (uint32_t)w;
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

static int g_BltTemplate(cpu_t *c);
static int g_ExtendFont(cpu_t *c);
static int g_StripFont(cpu_t *c);

/* ------------------------------------------------------------------ */
/* A program's own View (InitView, MakeVPort, MrgCop, LoadView): Deluxe
 * Paint plays an animation so, with one copper list per BitMap, swapped in
 * View.LOFCprList before each LoadView. Each copper list MrgCop makes here
 * remembers the BitMap of the View's ViewPort; LoadView shows that BitMap
 * on the screen in front, until LoadView of Intuition's View (ActiView) or
 * of none gives the screen back. */

static uint32_t actiview;
typedef struct { uint32_t cpr, bm, cm; int rx, ry; } cop_t;
static cop_t cops[16];
static gscreen_t *view_scr;

NATIVE(g_InitView)
{
    uint32_t v = A(1);
    if (v && mem_valid(v, 18)) for (uint32_t i = 0; i < 18; i++) wr8(v + i, 0);
    return 0;
}

NATIVE(g_InitVPort)
{
    uint32_t vp = A(0);
    if (vp && mem_valid(vp, 40)) for (uint32_t i = 0; i < 40; i++) wr8(vp + i, 0);
    return 0;
}

NATIVE(g_MrgCop)
{
    uint32_t v = A(1), vp = v ? rd32(v) : 0, ri = vp ? rd32(vp + 36) : 0;
    D(0) = 0;
    if (!v || !vp || !ri || !mem_valid(ri, 12)) return 0;
    uint32_t cpr = rd32(v + 4);
    int k = -1, fr = -1;
    for (int i = 0; i < 16; i++) {
        if (cpr && cops[i].cpr == cpr) k = i;
        if (!cops[i].cpr && fr < 0) fr = i;
    }
    if (k < 0) {
        if (fr < 0) fr = 0;                       /* full: the oldest goes */
        k = fr;
        cops[k].cpr = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR);   /* struct cprlist */
        wr32(v + 4, cops[k].cpr);                 /* LOFCprList */
    }
    cops[k].bm = rd32(ri + 4);
    cops[k].rx = (int16_t)rd16(ri + 8);
    cops[k].ry = (int16_t)rd16(ri + 10);
    cops[k].cm = rd32(vp + 4);
    return 0;
}

/* FreeCprList */
NATIVE(g_FreeCprList)
{
    for (int i = 0; i < 16; i++)
        if (A(0) && cops[i].cpr == A(0)) { mem_free(cops[i].cpr, 12); memset(&cops[i], 0, sizeof cops[i]); }
    return 0;
}

static void view_end(void)
{
    if (!view_scr) return;
    view_scr->view_bm = 0;
    view_scr->zdirty = 1;
    view_scr->cbm_last = 0;                       /* its own BitMap again, at once */
    view_scr = NULL;
}

NATIVE(g_LoadView)
{
    uint32_t v = A(1);
    if (!v || v == actiview) { view_end(); return 0; }
    uint32_t cpr = rd32(v + 4);
    cop_t *cp = NULL;
    for (int i = 0; i < 16; i++) if (cpr && cops[i].cpr == cpr) cp = &cops[i];
    if (!cp || !cp->bm || !mem_valid(cp->bm, 8)) return 0;
    gscreen_t *s = NULL;
    for (int i = 0; i < 16 && !s; i++)            /* the screen showing one of these BitMaps */
        if (screens[i] && screens[i]->cv)
            for (int k = 0; k < 16; k++)
                if (cops[k].bm && (screens[i]->custom_bm == cops[k].bm || screens[i]->guest + 184 == cops[k].bm)) { s = screens[i]; break; }
    for (int i = 0; i < 16 && !s; i++) if (screens[i] && screens[i]->cv && !screens[i]->is_wb) s = screens[i];
    if (!s) return 0;
    if (view_scr && view_scr != s) view_end();
    view_scr = s;
    s->view_bm = cp->bm;
    canvas_t *cv = s->cv;
    uint32_t bm = cp->bm;
    int bpr = rd16(bm), rows = rd16(bm + 2), depth = rd8(bm + 5);
    if (depth > 8) depth = 8;
    for (int y = 0; y < cv->h; y++)
        for (int x = 0; x < cv->w; x++) {
            int bx = x + cp->rx, by = y + cp->ry, pen = 0;
            if (bx >= 0 && by >= 0 && bx < bpr * 8 && by < rows)
                for (int p = 0; p < depth; p++) {
                    uint32_t pl = rd32(bm + 8 + 4 * (uint32_t)p);
                    if (!pl || pl == 0xFFFFFFFFu) { if (pl) pen |= 1 << p; continue; }
                    uint32_t a = pl + (uint32_t)by * (uint32_t)bpr + (uint32_t)(bx >> 3);
                    if (mem_valid(a, 1) && (rd8(a) & (0x80 >> (bx & 7)))) pen |= 1 << p;
                }
            cv->pix[(size_t)y * cv->w + x] = (uint8_t)pen;
            if (cv->rgb) cv->rgb[(size_t)y * cv->w + x] = cp->cm ? cm_get(cp->cm, (uint32_t)pen) : s->pal[pen];
        }
    cv->dirty = 1;
    gfx_after_draw();
    return 0;
}

static const native_def_t gfx_natives[] = {
    { "SetAPen", g_SetAPen }, { "SetBPen", g_SetBPen }, { "SetDrMd", g_SetDrMd }, { "SetABPenDrMd", g_SetABPenDrMd },
    { "SetOutlinePen", g_SetOutlinePen }, { "SetWriteMask", g_SetWriteMask }, { "SetMaxPen", g_Nop },
    { "GetAPen", g_GetAPen }, { "GetBPen", g_GetBPen }, { "GetDrMd", g_GetDrMd },
    { "Move", g_Move }, { "Draw", g_Draw }, { "PolyDraw", g_PolyDraw }, { "RectFill", g_RectFill },
    { "EraseRect", g_EraseRect }, { "SetRast", g_SetRast }, { "WritePixel", g_WritePixel }, { "ReadPixel", g_ReadPixel }, { "Flood", g_Flood },
    { "LockLayerRom", g_Nop }, { "UnlockLayerRom", g_Nop },
    { "BltTemplate", g_BltTemplate }, { "ExtendFont", g_ExtendFont }, { "StripFont", g_StripFont },
    { "Text", g_Text }, { "TextLength", g_TextLength }, { "TextExtent", g_TextExtent }, { "TextFit", g_TextFit },
    { "OpenFont", g_OpenFont }, { "CloseFont", g_CloseFont }, { "SetFont", g_SetFont }, { "AskFont", g_AskFont },
    { "AddFont", g_AddFont }, { "RemFont", g_RemFont },
    { "NewRegion", g_NewRegion }, { "DisposeRegion", g_DisposeRegion }, { "ClearRegion", g_ClearRegion },
    { "OrRectRegion", g_OrRectRegion }, { "AndRectRegion", g_AndRectRegion }, { "XorRectRegion", g_XorRectRegion },
    { "ClearRectRegion", g_ClearRectRegion }, { "OrRegionRegion", g_OrRegionRegion },
    { "AndRegionRegion", g_AndRegionRegion }, { "XorRegionRegion", g_XorRegionRegion },
    { "SetSoftStyle", g_SetSoftStyle }, { "AskSoftStyle", g_AskSoftStyle },
    { "DrawEllipse", g_DrawEllipse }, { "InitArea", g_InitArea }, { "AreaMove", g_AreaMove },
    { "AreaDraw", g_AreaDraw }, { "AreaEnd", g_AreaEnd }, { "AreaEllipse", g_AreaEllipse },
    { "InitTmpRas", g_Zero }, { "ScrollRaster", g_ScrollRaster }, { "InitRastPort", g_InitRastPort },
    { "SetRGB4", g_SetRGB4 }, { "SetRGB4CM", g_SetRGB4CM }, { "LoadRGB4", g_LoadRGB4 }, { "SetRGB32", g_SetRGB32 },
    { "LoadRGB32", g_LoadRGB32 }, { "GetRGB4", g_GetRGB4 }, { "GetRGB32", g_GetRGB32 },
    { "GetColorMap", g_GetColorMap }, { "FreeColorMap", g_FreeColorMap }, { "SetRGB32CM", g_SetRGB32CM },
    { "ObtainBestPenA", g_ObtainBestPenA }, { "ObtainPen", g_ObtainPen }, { "ReleasePen", g_ReleasePen }, { "FindColor", g_FindColor },
    { "GetVPModeID", g_GetVPModeID },
    { "InitBitMap", g_InitBitMap }, { "AllocBitMap", g_AllocBitMap }, { "FreeBitMap", g_FreeBitMap },
    { "GetBitMapAttr", g_GetBitMapAttr }, { "AllocRaster", g_AllocRaster }, { "FreeRaster", g_FreeRaster },
    { "BltClear", g_BltClear }, { "BltBitMapRastPort", g_BltBitMapRastPort }, { "BltBitMap", g_BltBitMap },
    { "ClipBlit", g_ClipBlit }, { "BltMaskBitMapRastPort", g_BltMaskBitMapRastPort }, { "WritePixelArray8", g_WritePixelArray8 }, { "WritePixelLine8", g_WritePixelLine8 },
    { "ReadPixelArray8", g_ReadPixelArray8 }, { "ReadPixelLine8", g_ReadPixelLine8 },
    { "WriteChunkyPixels", g_WriteChunkyPixels }, { "ScalerDiv", g_ScalerDiv }, { "GetRPAttrsA", g_GetRPAttrsA }, { "SetRPAttrsA", g_SetRPAttrsA },
    { "WaitTOF", g_WaitTOF }, { "WaitBlit", g_Nop }, { "OwnBlitter", g_Nop }, { "DisownBlitter", g_Nop },
    { "VBeamPos", g_VBeamPos }, { "LoadView", g_LoadView }, { "MakeVPort", g_Zero }, { "MrgCop", g_MrgCop },
    { "InitView", g_InitView }, { "InitVPort", g_InitVPort }, { "FreeCprList", g_FreeCprList },
    { "FreeVPortCopLists", g_Nop },
    { 0, 0 }
};

/* default font: a real TextFont with a font strike, 8x8 like topaz/8,
 * characters 32..255 (Latin-1 letters drawn with their accent) */
static uint32_t make_font(void)
{
    uint32_t tf = mem_alloc(52, MEMF_PUBLIC | MEMF_CLEAR);
    const int lo = 32, hi = 255, nch = hi - lo + 2, mod = (nch + 1) & ~1;   /* one byte per glyph per row */
    uint32_t data = mem_alloc(8 * (uint32_t)mod, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t loc = mem_alloc(4 * (uint32_t)nch, MEMF_PUBLIC | MEMF_CLEAR);
    for (int c = 0; c < nch; c++) {
        uint8_t rows[8];
        int ch = c < nch - 1 ? lo + c : '?';
        if (ch >= 127 && ch < 160) ch = '?';
        glyph_rows(ch, rows);
        for (int r = 0; r < 8; r++) wr8(data + (uint32_t)(r * mod + c), rows[r]);
        wr32(loc + 4 * (uint32_t)c, ((uint32_t)c * 8) << 16 | 8);
    }
    wr8(tf + LN_TYPE, 12);                    /* NT_FONT */
    wr32(tf + LN_NAME, guest_strdup("topaz.font"));
    wr16(tf + 20, 8);                         /* tf_YSize */
    wr8(tf + 22, 0);                          /* tf_Style */
    wr8(tf + 23, 0x41);                       /* FPF_ROMFONT | FPF_DESIGNED */
    wr16(tf + 24, 8);                         /* tf_XSize */
    wr16(tf + 26, 6);                         /* tf_Baseline */
    wr16(tf + 28, 1);                         /* tf_BoldSmear */
    wr16(tf + 30, 1);                         /* tf_Accessors */
    wr8(tf + 32, (uint32_t)lo);               /* tf_LoChar */
    wr8(tf + 33, (uint32_t)hi);               /* tf_HiChar */
    wr32(tf + 34, data);
    wr16(tf + 38, (uint32_t)mod);
    wr32(tf + 40, loc);
    return tf;
}

void gfx_lib_init(uint32_t gb)
{
    gfx_base = gb;
    if (!default_font) default_font = make_font();
    list_init(gb + 140);                      /* TextFonts */
    list_addtail(gb + 140, default_font);
    wr32(gb + 154, default_font);             /* DefaultFont */
    wr16(gb + 206, 4);                        /* DisplayFlags = PAL */
    wr16(gb + 212, 312);                      /* MaxDisplayRow */
    wr16(gb + 216, 256);                      /* NormalDisplayRows */
    wr16(gb + 218, 640);                      /* NormalDisplayColumns */
    wr8(gb + 236, 0x0F);                      /* ChipRevBits0: AGA */
    actiview = mem_alloc(18, MEMF_PUBLIC | MEMF_CLEAR);   /* Intuition's View */
    wr32(gb + 34, actiview);                  /* ActiView */
}

/* ------------------------------------------------------------------ */
/* Layers a program makes itself (CreateUpfrontLayer and the rest): on a
 * screen's BitMap they draw on the screen's canvas, on any other BitMap into
 * its planes, at their own origin and clipped to their bounds.  An upfront
 * layer on a screen keeps what it covered and gives it back when deleted. */

#define LY_FRONT 0
#define LY_BACK 4
#define LY_RP 12
#define LY_BOUNDS 16
#define LY_FLAGS 30
#define LY_SUPERBM 32
#define LY_LAYERINFO 68
#define LY_BACKFILL 118
#define LY_WIDTH 134
#define LY_HEIGHT 136
#define LAYERS_NOBACKFILL 1

typedef struct {
    uint32_t layer, rp, bm, li;
    canvas_t *cv;
    int x0, y0, x1, y1;
    uint8_t *spix;
    uint32_t *srgb;
} ulayer_t;
#define MAXUL 64
static ulayer_t uls[MAXUL];

static ulayer_t *ul_find(uint32_t layer)
{
    if (!layer) return NULL;
    for (int i = 0; i < MAXUL; i++) if (uls[i].layer == layer) return &uls[i];
    return NULL;
}

static int layer_box(uint32_t layer, int *ox, int *oy, int *x0, int *y0, int *x1, int *y1, int bw, int bh)
{
    ulayer_t *u = ul_find(layer);
    if (!u) return 0;
    *ox = u->x0; *oy = u->y0;
    *x0 = u->x0 < 0 ? 0 : u->x0; *y0 = u->y0 < 0 ? 0 : u->y0;
    *x1 = u->x1 > bw ? bw : u->x1; *y1 = u->y1 > bh ? bh : u->y1;
    return 1;
}

static void ul_save(ulayer_t *u, int restore)
{
    canvas_t *cv = u->cv;
    if (!cv) return;
    int x0 = u->x0 < 0 ? 0 : u->x0, y0 = u->y0 < 0 ? 0 : u->y0;
    int x1 = u->x1 >= cv->w ? cv->w - 1 : u->x1, y1 = u->y1 >= cv->h ? cv->h - 1 : u->y1;
    if (x1 < x0 || y1 < y0) return;
    size_t w = (size_t)(x1 - x0 + 1), n = w * (size_t)(y1 - y0 + 1);
    if (!restore) {
        free(u->spix); free(u->srgb);
        u->spix = malloc(n);
        u->srgb = cv->rgb ? malloc(n * 4) : NULL;
    }
    if (!u->spix) return;
    for (int y = y0; y <= y1; y++) {
        size_t o = (size_t)y * cv->w + x0, k = (size_t)(y - y0) * w;
        if (restore) {
            memcpy(cv->pix + o, u->spix + k, w);
            if (cv->rgb && u->srgb) memcpy(cv->rgb + o, u->srgb + k, w * 4);
        } else {
            memcpy(u->spix + k, cv->pix + o, w);
            if (u->srgb) memcpy(u->srgb + k, cv->rgb + o, w * 4);
        }
    }
    cv->dirty = 1;
}

static void ul_bind(ulayer_t *u)
{
    gscreen_t *sc = screen_of_bm(u->bm);
    u->cv = sc ? (sc->bg ? sc->bg : sc->cv) : NULL;
    if (u->cv) gfx_bind(u->rp, u->cv, u->x0, u->y0, u->x0, u->y0, u->x1, u->y1);
    wr16(u->layer + LY_BOUNDS, (uint32_t)u->x0); wr16(u->layer + LY_BOUNDS + 2, (uint32_t)u->y0);
    wr16(u->layer + LY_BOUNDS + 4, (uint32_t)u->x1); wr16(u->layer + LY_BOUNDS + 6, (uint32_t)u->y1);
    wr16(u->layer + LY_WIDTH, (uint32_t)(u->x1 - u->x0 + 1)); wr16(u->layer + LY_HEIGHT, (uint32_t)(u->y1 - u->y0 + 1));
}

/* the layer's new area: its backfill hook, else pen 0 (LAYERS_NOBACKFILL: nothing) */
static void ul_fill(ulayer_t *u, int x0, int y0, int x1, int y1)
{
    uint32_t hook = rd32(u->layer + LY_BACKFILL);
    if (hook == LAYERS_NOBACKFILL || x1 < x0 || y1 < y0) return;
    tgt_t t;
    if (hook && mem_valid(hook, 16) && rd32(hook + 8)) {
        static uint32_t msg;
        if (!msg) msg = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
        wr32(msg, u->layer);
        wr16(msg + 4, (uint32_t)(u->x0 + x0)); wr16(msg + 6, (uint32_t)(u->y0 + y0));
        wr16(msg + 8, (uint32_t)(u->x0 + x1)); wr16(msg + 10, (uint32_t)(u->y0 + y1));
        wr32(msg + 12, (uint32_t)x0); wr32(msg + 16, (uint32_t)y0);
        cpu_t *c = &g_cpu;
        uint32_t sd[8], sa[8];
        memcpy(sd, c->d, sizeof sd); memcpy(sa, c->a, sizeof sa);
        c->a[0] = hook; c->a[1] = msg; c->a[2] = u->rp;
        cpu_call(c, rd32(hook + 8));
        memcpy(c->d, sd, sizeof sd); memcpy(c->a, sa, sizeof sa);
        return;
    }
    if (tgt_get(u->rp, &t)) t_fill(&t, x0, y0, x1, y1, 0, 0);
}

static uint32_t ul_create(uint32_t li, uint32_t bm, int x0, int y0, int x1, int y1, uint32_t flags,
                          uint32_t hook, uint32_t sbm, int front)
{
    int i = 0;
    while (i < MAXUL && uls[i].layer) i++;
    if (i == MAXUL || !bm || !mem_valid(bm, 40) || x1 < x0 || y1 < y0) return 0;
    ulayer_t *u = &uls[i];
    memset(u, 0, sizeof *u);
    u->layer = mem_alloc(160, MEMF_PUBLIC | MEMF_CLEAR);
    u->rp = mem_alloc(RP_SIZE, MEMF_PUBLIC);
    if (!u->layer || !u->rp) return 0;
    gfx_init_rastport(u->rp);
    wr32(u->rp + RP_LAYER, u->layer);
    wr32(u->rp + RP_BITMAP, sbm ? sbm : bm);
    u->bm = bm; u->li = li;
    u->x0 = x0; u->y0 = y0; u->x1 = x1; u->y1 = y1;
    wr32(u->layer + LY_RP, u->rp);
    wr16(u->layer + LY_FLAGS, flags);
    wr32(u->layer + LY_SUPERBM, sbm);
    wr32(u->layer + LY_LAYERINFO, li);
    wr32(u->layer + LY_BACKFILL, hook);
    if (li && mem_valid(li, 4)) {                   /* Layer_Info.top_layer: front to back */
        uint32_t top = rd32(li);
        if (front || !top) {
            wr32(u->layer + LY_BACK, top);
            if (top) wr32(top + LY_FRONT, u->layer);
            wr32(li, u->layer);
        } else {
            uint32_t l = top;
            while (rd32(l + LY_BACK)) l = rd32(l + LY_BACK);
            wr32(l + LY_BACK, u->layer);
            wr32(u->layer + LY_FRONT, l);
        }
    }
    ul_bind(u);
    if (front) ul_save(u, 0);
    ul_fill(u, 0, 0, x1 - x0, y1 - y0);
    gfx_after_draw();
    return u->layer;
}

static void ul_delete(ulayer_t *u)
{
    if (u->spix) ul_save(u, 1);
    gfx_unbind(u->rp);
    if (u->li && mem_valid(u->li, 4)) {
        uint32_t f = rd32(u->layer + LY_FRONT), b = rd32(u->layer + LY_BACK);
        if (f) wr32(f + LY_BACK, b); else if (rd32(u->li) == u->layer) wr32(u->li, b);
        if (b) wr32(b + LY_FRONT, f);
    }
    gfx_forget_layer(u->layer);
    mem_free(u->rp, RP_SIZE);
    mem_free(u->layer, 160);
    free(u->spix); free(u->srgb);
    memset(u, 0, sizeof *u);
    gfx_after_draw();
}

NATIVE(ly_CreateUpfrontLayer) { D(0) = ul_create(A(0), A(1), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), D(4), 0, A(2), 1); return 0; }
NATIVE(ly_CreateBehindLayer) { D(0) = ul_create(A(0), A(1), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), D(4), 0, A(2), 0); return 0; }
NATIVE(ly_CreateUpfrontHookLayer) { D(0) = ul_create(A(0), A(1), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), D(4), A(3), A(2), 1); return 0; }
NATIVE(ly_CreateBehindHookLayer) { D(0) = ul_create(A(0), A(1), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3), D(4), A(3), A(2), 0); return 0; }

NATIVE(ly_DeleteLayer)
{
    ulayer_t *u = ul_find(A(1));
    if (u) ul_delete(u);
    D(0) = u ? DOSTRUE : 0;
    return 0;
}

/* MoveLayer / SizeLayer / MoveSizeLayer: the new place is filled again */
static int ul_movesize(uint32_t layer, int dx, int dy, int dw, int dh)
{
    ulayer_t *u = ul_find(layer);
    if (!u) return 0;
    if (u->x1 + dw < u->x0 || u->y1 + dh < u->y0) return 0;
    int front = u->spix != NULL, ow = u->x1 - u->x0 + 1, oh = u->y1 - u->y0 + 1;
    if (front) ul_save(u, 1);
    u->x0 += dx; u->y0 += dy; u->x1 += dx + dw; u->y1 += dy + dh;
    ul_bind(u);
    if (front) ul_save(u, 0);
    int w = u->x1 - u->x0 + 1, h = u->y1 - u->y0 + 1;
    if (dx || dy) ul_fill(u, 0, 0, w - 1, h - 1);      /* moved: the program redraws it */
    else {
        if (w > ow) ul_fill(u, ow, 0, w - 1, h - 1);
        if (h > oh) ul_fill(u, 0, oh, w - 1, h - 1);
    }
    gfx_after_draw();
    return 1;
}

NATIVE(ly_MoveLayer) { D(0) = ul_movesize(A(1), (int16_t)D(0), (int16_t)D(1), 0, 0) ? DOSTRUE : 0; return 0; }
NATIVE(ly_SizeLayer) { D(0) = ul_movesize(A(1), 0, 0, (int16_t)D(0), (int16_t)D(1)) ? DOSTRUE : 0; return 0; }
NATIVE(ly_MoveSizeLayer) { D(0) = ul_movesize(A(0), (int16_t)D(0), (int16_t)D(1), (int16_t)D(2), (int16_t)D(3)) ? DOSTRUE : 0; return 0; }
NATIVE(ly_UpfrontLayer) { D(0) = ul_find(A(1)) ? DOSTRUE : 0; return 0; }
NATIVE(ly_BehindLayer) { D(0) = ul_find(A(1)) ? DOSTRUE : 0; return 0; }

/* BltTemplate: a one-bit template drawn with the RastPort's pens and mode,
   as Text draws a glyph */
NATIVE(g_BltTemplate)
{
    uint32_t src = A(0), rp = A(1);
    int sx = (int16_t)D(0), mod = (int16_t)D(1), dx = (int16_t)D(2), dy = (int16_t)D(3);
    int w = (int16_t)D(4), h = (int16_t)D(5);
    tgt_t t;
    if (w > 0 && h > 0 && w <= 4096 && h <= 4096 && tgt_get(rp, &t)) {
        int fg = rd8(rp + RP_FGPEN), bg = rd8(rp + RP_BGPEN), mode = rp_mode(rp);
        int jam2 = mode & JAM2, compl = mode & COMPLEMENT, inv = (mode & INVERSVID) != 0;
        for (int r = 0; r < h; r++) {
            uint32_t row = src + (uint32_t)(r * mod);
            for (int c = 0; c < w; c++) {
                int bit = sx + c;
                uint32_t a = row + (uint32_t)(bit >> 3);
                int on = mem_valid(a, 1) && (rd8(a) & (0x80 >> (bit & 7)));
                if (inv) on = !on;
                if (on) tput(&t, dx + c, dy + r, compl ? 0 : fg, compl);
                else if (jam2 && !compl) tput(&t, dx + c, dy + r, bg, 0);
            }
        }
    }
    gfx_after_draw();
    return 0;
}

/* ExtendFont: give the font a TextFontExtension (in tf_Message.mn_ReplyPort) */
NATIVE(g_ExtendFont)
{
    uint32_t tf = A(0);
    D(0) = 0;
    if (!tf || !mem_valid(tf, 52)) return 0;
    uint32_t ext = rd32(tf + 14);
    if (ext && mem_valid(ext, 24) && rd16(ext) == 0xF00D && rd32(ext + 4) == tf) { D(0) = DOSTRUE; return 0; }
    ext = mem_alloc(24, MEMF_PUBLIC | MEMF_CLEAR);
    if (!ext) return 0;
    wr16(ext, 0xF00D);                               /* tfe_MatchWord */
    wr32(ext + 4, tf);                               /* tfe_BackPtr */
    wr32(ext + 8, rd32(tf + 14));                    /* tfe_OrigReplyPort */
    wr32(ext + 12, A(1));                            /* tfe_Tags */
    wr32(tf + 14, ext);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(g_StripFont)
{
    uint32_t tf = A(0), ext = tf && mem_valid(tf, 52) ? rd32(tf + 14) : 0;
    if (ext && mem_valid(ext, 24) && rd16(ext) == 0xF00D && rd32(ext + 4) == tf) {
        wr32(tf + 14, rd32(ext + 8));
        mem_free(ext, 24);
    }
    return 0;
}

void gfx_init(void)
{
    hle_register("graphics.library", gfx_natives);
    hle_register("diskfont.library", diskfont_natives);
    static const native_def_t gfx_layers_natives[] = { { "InstallClipRegion", ly_InstallClipRegion },
        { "BeginUpdate", ly_BeginUpdate }, { "EndUpdate", ly_EndUpdate },
        { "CreateUpfrontLayer", ly_CreateUpfrontLayer }, { "CreateBehindLayer", ly_CreateBehindLayer },
        { "CreateUpfrontHookLayer", ly_CreateUpfrontHookLayer }, { "CreateBehindHookLayer", ly_CreateBehindHookLayer },
        { "DeleteLayer", ly_DeleteLayer }, { "MoveLayer", ly_MoveLayer }, { "SizeLayer", ly_SizeLayer },
        { "MoveSizeLayer", ly_MoveSizeLayer }, { "UpfrontLayer", ly_UpfrontLayer }, { "BehindLayer", ly_BehindLayer },
        { 0, 0 } };
    hle_register("layers.library", gfx_layers_natives);
    rtg_init();
    if (!default_font) default_font = 0;      /* created when graphics.library opens */
}

uint32_t gfx_ensure_font(void)
{
    if (!default_font) default_font = make_font();
    return default_font;
}

#include "rtg.inc"

/* a display mode's size (IPrefs' ScreenMode with "Default" width or height) */
int gfx_mode_size(uint32_t id, int *w, int *h)
{
    int d;
    return mode_info(id, w, h, &d);
}
