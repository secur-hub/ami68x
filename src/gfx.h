/* graphics.library model shared with intuition.library.
 *
 * A canvas is an 8-bit pen framebuffer (one per Workbench window, one per
 * custom screen) shown through display.h.  A guest RastPort is "bound" to a
 * canvas with an origin and a clip rectangle; RastPorts that are not bound
 * but have a BitMap draw into the planar Amiga bitmap in guest memory. */
#ifndef AMI_GFX_H
#define AMI_GFX_H

#include <stdint.h>
#include "display.h"

typedef struct gscreen gscreen_t;

typedef struct canvas {
    int w, h;
    uint8_t *pix;
    uint32_t *rgb;      /* truecolor (RTG) screens: 0x00RRGGBB per pixel, what is shown; pix keeps the pens */
    int dirty;
    gscreen_t *scr;     /* palette */
    disp_t *disp;       /* native window, or NULL */
} canvas_t;

struct gscreen {
    uint32_t pal[256];  /* 0x00RRGGBB */
    int depth, w, h;
    uint32_t guest;     /* struct Screen */
    uint32_t cmap;      /* struct ColorMap */
    canvas_t *cv;       /* custom screen: what is shown (composed); NULL for Workbench */
    canvas_t *bg;       /* custom screen: the screen's own layer (title bar, Screen RastPort) */
    int zdirty;         /* custom screen: windows moved or restacked */
    uint32_t drawinfo;
    uint16_t pens[13];
    int is_wb;
    int truecolor;      /* RTG screen: 15, 16, 24 or 32 bits (0 = palette-mapped) */
    uint32_t custom_bm; /* SA_BitMap: the program's own BitMap is what the screen shows */
    uint32_t view_bm;   /* LoadView of a program's own View: this BitMap is shown instead */
    uint64_t cbm_last;  /* when it was last copied to the screen's layer (ms) */
    int no_title;       /* SA_ShowTitle FALSE */
    uint32_t modeid;    /* display mode ID */
    uint16_t penref[256];  /* Workbench: users of each pen above the 8 system ones (ObtainPen/ObtainBestPen) */
    uint8_t penexcl[256];  /* ... taken with PENF_EXCLUSIVE */
};

/* RastPort / BitMap / font field offsets (NDK 3.2) */
#define RP_LAYER 0
#define RP_BITMAP 4
#define RP_AREAPTRN 8
#define RP_MASK 24
#define RP_AREAPTSZ 29
#define RP_FGPEN 25
#define RP_BGPEN 26
#define RP_AOLPEN 27
#define RP_DRAWMODE 28
#define RP_FLAGS 32
#define RP_LINEPTRN 34
#define RP_CPX 36
#define RP_CPY 38
#define RP_MINTERMS 40
#define RP_FONT 52
#define RP_ALGOSTYLE 56
#define RP_TXHEIGHT 58
#define RP_TXWIDTH 60
#define RP_TXBASELINE 62
#define RP_TXSPACING 64
#define RP_SIZE 100

#define JAM1 0
#define JAM2 1
#define COMPLEMENT 2
#define INVERSVID 4

canvas_t *canvas_new(int w, int h, gscreen_t *scr);
void      canvas_free(canvas_t *cv);
void      canvas_resize(canvas_t *cv, int w, int h);
void      gfx_halfbrite(gscreen_t *s);                       /* an EHB screen's colours 32-63 from 0-31 */
void      gfx_set_color(gscreen_t *s, int i, uint32_t rgb);   /* a screen's pen i (ColorMap too) */
void      cv_fill(canvas_t *cv, int x0, int y0, int x1, int y1, int pen);
void      cv_line(canvas_t *cv, int x0, int y0, int x1, int y1, int pen);
void      cv_text(canvas_t *cv, int x, int ytop, const char *s, int n, int fg, int bg, int jam2);
void      cv_xor_rect(canvas_t *cv, int x0, int y0, int x1, int y1, int mask);
void      cv_copy(canvas_t *dst, int dx, int dy, const canvas_t *src, int sx, int sy, int w, int h);
void      canvas_want_rgb(canvas_t *cv);          /* give it truecolor pixels */
int       cv_present(canvas_t *cv);   /* 0: present again later */
int       cv_save_bmp(canvas_t *cv, const char *path);

/* RTG (cybergraphics.library): rtg.c */
void      rtg_init(void);
int       rtg_mode_depth(uint32_t modeid);     /* 0 = not an RTG mode */
void      rtg_mode_size(uint32_t modeid, int *w, int *h);

void      gfx_bind(uint32_t rp, canvas_t *cv, int ox, int oy, int cx0, int cy0, int cx1, int cy1);
void      gfx_unbind(uint32_t rp);
void      gfx_init_rastport(uint32_t rp);
uint32_t  gfx_default_font(void);

/* drawing through a RastPort with explicit pens (for intuition) */
void      gfx_rp_line(uint32_t rp, int x0, int y0, int x1, int y1, int pen, int mode);
void      gfx_rp_fill(uint32_t rp, int x0, int y0, int x1, int y1, int pen, int mode);
void      gfx_rp_fill_pat(uint32_t rp, int x0, int y0, int x1, int y1, int fg, int bg, int mode, uint32_t pat, int size);
void      gfx_rp_text(uint32_t rp, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode);
void      gfx_rp_image(uint32_t rp, uint32_t image, int x, int y);
/* 0xAARRGGBB pixels (alpha 0: left alone); ordered dither on palette screens */
void      gfx_rp_rgb_pixels(uint32_t rp, int x, int y, int w, int h, const uint32_t *px);
void      gfx_rp_pixels(uint32_t rp, int dx, int dy, int w, int h, const uint32_t *rgb, const uint8_t *pens,
                        const uint8_t *penmap, int stride, int cx0, int cy0, int cx1, int cy1);
int       gfx_rp_truecolor(uint32_t rp);
uint32_t  gfx_alloc_bitmap(uint32_t w, uint32_t h, uint32_t depth, uint32_t flags, uint32_t friend_bm);
void      gfx_free_bitmap(uint32_t bm);
void      gfx_bitmap_to_canvas(uint32_t bm, canvas_t *cv, int dx, int dy, int maxw, int maxh);   /* pens or colours */
int       gfx_bitmap_depth(uint32_t bm, int *w, int *h);      /* > 8 for an RTG bitmap */
/* colour icons: the true-colour picture (0xAARRGGBB) shown where these planes are copied to a window */
void      gfx_color_image_add(uint32_t plane0, int w, int h, int depth, const uint32_t *argb);
const void *gfx_color_image(uint32_t plane0, int depth);          /* for gfx_color_at */
uint32_t  gfx_color_at(const void *h, int x, int y, int pen);   /* ARGB, 0: the pen shows */
void      gfx_proxy_bitmap(uint32_t bm, canvas_t *cv, int ox, int oy, int cx0, int cy0, int cx1, int cy1);
void      gfx_proxy_end(uint32_t bm);
void      gfx_color_bitmap(uint32_t bm, const uint32_t *rgb, int w, int h);
void      gfx_color_image_forget(uint32_t lo, uint32_t hi);    /* the memory is freed */
void      gfx_rp_text_font(uint32_t rp, uint32_t tf, int x, int ytop, const uint8_t *s, int n, int fg, int bg, int mode, int style);
int       gfx_text_width(uint32_t tf, const uint8_t *s, int n);
int       gfx_font_height(uint32_t tf, int *baseline);
uint32_t  gfx_open_font(const char *name, int ysize);          /* OpenFont: in memory */
uint32_t  gfx_open_disk_font(const char *name, int ysize);     /* OpenDiskFont: FONTS: */

void      gfx_register_screen(gscreen_t *s);
void      gfx_unregister_screen(gscreen_t *s);
void      gfx_screen_changed(gscreen_t *s);      /* palette changed: redraw */
extern const uint32_t g_wb_palette[8];

void      gfx_present_all(void);
extern void (*g_compose_hook)(void);              /* intuition: compose custom screens */
/* intuition: pixels written into a locked truecolor screen go to the layer shown there */
/* BltBitMap() into or out of a screen's BitMap meets the screen as shown:
   see screen_sync() in intuition.c */
enum { SS_PULL, SS_PUSH, SS_RESTORE };
extern void (*g_screen_sync)(gscreen_t *s, int x0, int y0, int x1, int y1, int mode);
extern canvas_t *(*g_screen_at)(gscreen_t *s, int *x, int *y);
extern void (*g_screen_writeback)(gscreen_t *s, const uint32_t *before, const uint32_t *after, int w, int h);
/* the blitter (chip_custom.c) on a screen's planes: the screen as shown.
   begin() with the address ranges the blit reads and writes; rd/wr = 0:
   not a screen's plane */
int       gfx_chip_begin(const uint32_t *lo, const uint32_t *hi, int n);
int       gfx_chip_rd(uint32_t a, uint16_t *v);
int       gfx_chip_wr(uint32_t a, uint16_t v);
void      gfx_chip_end(void);
void      gfx_after_draw(void);                   /* rate-limited present + event poll */
void      gfx_damage(uint32_t layer, int x0, int y0, int x1, int y1);   /* to DamageList, LAYERREFRESH */
void      gfx_forget_layer(uint32_t layer);
int       gfx_begin_update(uint32_t layer);       /* BeginUpdate/BeginRefresh */
void      gfx_end_update(uint32_t layer, int complete);
void      gfx_keepalive(void);                    /* every library call: host windows kept drawn */
void      gfx_lib_init(uint32_t base);

/* set by intuition when windows exist: process host events for up to ms */
extern void (*g_gui_pump)(int timeout_ms);

int gfx_rp_rgb(uint32_t rp, uint32_t cm, int x0, int y0, int w, int h, uint32_t *out);   /* PRD_DUMPRPORT */
int gfx_mode_size(uint32_t id, int *w, int *h);   /* a display mode's size */

#endif
