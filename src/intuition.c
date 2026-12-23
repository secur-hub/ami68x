/* intuition.library, implemented natively on top of display.h.
 *
 * Workbench windows become native host windows (like Rosetta did with the
 * Mac toolbox): each has its own canvas, an Amiga-style frame drawn inside
 * it and its system gadgets.  Windows on a custom screen are drawn into the
 * screen's canvas, which is one native window.  Input becomes IDCMP
 * messages on the window's UserPort, exactly as on the Amiga. */
#include "os.h"
#include "gfx.h"
#include "util.h"
#include <stdlib.h>
#include <limits.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>

/* --- constants (NDK 3.2) --- */
#define IDCMP_NEWSIZE        0x00000002u
#define IDCMP_REFRESHWINDOW  0x00000004u
#define IDCMP_MOUSEBUTTONS   0x00000008u
#define IDCMP_MOUSEMOVE      0x00000010u
#define IDCMP_GADGETDOWN     0x00000020u
#define IDCMP_GADGETUP       0x00000040u
#define IDCMP_REQSET         0x00000080u
#define IDCMP_MENUPICK       0x00000100u
#define IDCMP_REQCLEAR       0x00001000u
#define IDCMP_CLOSEWINDOW    0x00000200u
#define IDCMP_RAWKEY         0x00000400u
#define IDCMP_ACTIVEWINDOW   0x00040000u
#define IDCMP_INACTIVEWINDOW 0x00080000u
#define IDCMP_VANILLAKEY     0x00200000u
#define IDCMP_INTUITICKS     0x00400000u
#define IDCMP_CHANGEWINDOW   0x02000000u

#define WFLG_SIZEGADGET    0x00000001u
#define WFLG_DRAGBAR       0x00000002u
#define WFLG_DEPTHGADGET   0x00000004u
#define WFLG_HASZOOM       0x20000000u
#define WFLG_CLOSEGADGET   0x00000008u
#define WFLG_SIZEBRIGHT    0x00000010u
#define WFLG_SIZEBBOTTOM   0x00000020u
#define WFLG_BACKDROP      0x00000100u
#define WFLG_REPORTMOUSE   0x00000200u
#define WFLG_GIMMEZEROZERO 0x00000400u
#define WFLG_BORDERLESS    0x00000800u
#define WFLG_ACTIVATE      0x00001000u
#define WFLG_WINDOWACTIVE  0x00002000u
#define WFLG_RMBTRAP       0x00010000u
#define WFLG_NW_EXTENDED   0x00040000u

#define CUSTOMSCREEN 0x000F

/* struct offsets */
#define W_NEXTWINDOW 0
#define W_LEFTEDGE 4
#define W_TOPEDGE 6
#define W_WIDTH 8
#define W_HEIGHT 10
#define W_MOUSEY 12
#define W_MOUSEX 14
#define W_MINWIDTH 16
#define W_MINHEIGHT 18
#define W_MAXWIDTH 20
#define W_MAXHEIGHT 22
#define W_FLAGS 24
#define W_MENUSTRIP 28
#define W_TITLE 32
#define W_WSCREEN 46
#define W_RPORT 50
#define W_BORDERLEFT 54
#define W_BORDERTOP 55
#define W_BORDERRIGHT 56
#define W_BORDERBOTTOM 57
#define W_BORDERRPORT 58
#define W_FIRSTGADGET 62
#define W_IDCMPFLAGS 82
#define W_USERPORT 86
#define W_WINDOWPORT 90
#define W_DETAILPEN 98
#define W_BLOCKPEN 99
#define W_SCREENTITLE 104
#define W_GZZMOUSEX 108
#define W_GZZMOUSEY 110
#define W_GZZWIDTH 112
#define W_GZZHEIGHT 114
#define W_WLAYER 124
#define W_IFONT 128
#define W_SIZE 136

#define IM_CLASS 20
#define IM_CODE 24
#define IM_QUALIFIER 26
#define IM_IADDRESS 28
#define IM_MOUSEX 32
#define IM_MOUSEY 34
#define IM_SECONDS 36
#define IM_MICROS 40
#define IM_IDCMPWINDOW 44
#define IM_SIZE 52

#define G_NEXT 0
#define G_LEFT 4
#define G_TOP 6
#define G_WIDTH 8
#define G_HEIGHT 10
#define G_FLAGS 12
#define G_ACTIVATION 14
#define G_TYPE 16
#define G_RENDER 18
#define G_SELECT 22
#define G_TEXT 26
#define G_SPECIAL 34
#define G_ID 38
#define GTYP_REQGADGET 0x1000

/* struct Requester */
#define RQ_LEFT 4
#define RQ_TOP 6
#define RQ_WIDTH 8
#define RQ_HEIGHT 10
#define RQ_RELLEFT 12
#define RQ_RELTOP 14
#define RQ_GADGET 16
#define RQ_BORDER 20
#define RQ_TEXT 24
#define RQ_FLAGS 28
#define RQ_BACKFILL 30
#define RQ_LAYER 32
#define RQ_IMAGEBMAP 68
#define RQ_RWINDOW 72
#define RQ_IMAGE 76
#define W_FIRSTREQUEST 36
#define W_REQCOUNT 44
#define POINTREL 0x0001
#define PREDRAWN 0x0002
#define USEREQIMAGE 0x0020
#define NOREQBACKFILL 0x0040
#define REQACTIVE 0x2000

#define S_FIRSTWINDOW 4
#define S_WIDTH 12
#define S_HEIGHT 14
#define S_MOUSEY 16
#define S_MOUSEX 18
#define S_FLAGS 20
#define S_TITLE 22
#define S_DEFTITLE 26
#define S_BARHEIGHT 30
#define S_VIEWPORT 44
#define S_RASTPORT 84
#define S_BITMAP 184
#define WFLG_NEWLOOKMENUS 0x00200000u
#define S_SIZE 346
#define S_DETAILPEN 330
#define S_BLOCKPEN 331

#define IB_ACTIVEWINDOW 52
#define IB_ACTIVESCREEN 56
#define IB_FIRSTSCREEN 60
#define IB_MOUSEY 68
#define IB_MOUSEX 70

/* pens of the default DrawInfo */
enum { P_DETAIL, P_BLOCK, P_TEXT, P_SHINE, P_SHADOW, P_FILL, P_FILLTEXT, P_BACKGROUND,
       P_HIGHLIGHT, P_BARDETAIL, P_BARBLOCK, P_BARTRIM };
static const uint16_t wb_pens[12] = { 0, 1, 1, 2, 1, 3, 1, 0, 2, 1, 2, 1 };

typedef struct {
    uint32_t win, rp, brp, layer;
    gscreen_t *scr;
    canvas_t *cv;
    int own;                     /* own native window (Workbench) */
    int x, y, w, h;
    int bl, bt, br, bb;
    uint32_t wport;              /* intuition's reply port */
    int our_userport;
    int active;
    int pressed;                 /* 0 none, 1 close gadget, 2 app gadget, 3 depth gadget */
    uint32_t pgad;               /* pressed gadget */
    int pinside;
    uint32_t strgad;             /* active string gadget */
    uint32_t move_msg, tick_msg;
    uint64_t last_tick;
    int serial;
    int pgrab, pdrag;            /* proportional gadget being dragged */
    int layered;                 /* on a custom screen: own canvas, composed onto the screen */
    int dragx, dragy;            /* title bar drag / size gadget: grab point */
    int was_active;              /* active before the click (depth gadget) */
    uint64_t focus_ms;           /* when the host gave it the focus */
    int gx0, gy0, x0, y0;        /* own window dragged: pointer on the desktop and window at the start */
    uint32_t superbm;            /* WA_SuperBitMap: the window shows this BitMap */
    int fresh;                   /* just opened: its layer is damaged, IDCMP_REFRESHWINDOW is due */
    int wbroot;                  /* the Workbench's main window (wb_root_win) */
    uint64_t sbm_last;
    int has_zoom, zoom[4];       /* WA_Zoom: the other box the zoom gadget switches to */
    uint32_t backfill;           /* WA_BackFill: the layer's hook that clears it (the Workbench's pattern) */
    uint32_t req;                /* Request(): the requester shown in it (one at a time) */
    int rx, ry, rw, rh;          /* its box, in window coordinates */
    uint32_t rlayer, rrp;        /* its Layer and RastPort (Requester.ReqLayer) */
    uint8_t *rsave;              /* what it covers, put back by EndRequest() */
    uint32_t *rsave_rgb;
} iwin_t;

#define MAXWIN 32
static iwin_t *wins[MAXWIN];

typedef struct gtgad gtgad_t;              /* GadTools gadgets: gadtools.inc */
static gtgad_t *gt_find(uint32_t g);
static void gt_render(iwin_t *iw, gtgad_t *gt);
static int gt_kind(gtgad_t *gt);
/* BOOPSI and proportional gadgets: boopsi.inc */
static void bo_render(iwin_t *iw, uint32_t g, int how);
static void bo_draw_image(uint32_t rp, uint32_t img, int x, int y, int state, uint32_t dri);
static void prop_render(iwin_t *iw, uint32_t rp, uint32_t g, int x, int y, int w, int h);
static void bo_string_done(iwin_t *iw, uint32_t g);
static uint32_t bo_do_n(uint32_t obj, int n, const uint32_t *w);
static void restack(iwin_t *iw, int front);
typedef struct console console_t;                    /* console.inc */
static console_t *con_of(iwin_t *iw);
static void con_key(console_t *c, int vanilla, int rawkey, uint32_t qual);
static void con_window_gone(console_t *c);
static void con_resized(console_t *c);
static void con_window_closing(iwin_t *iw);
static void clamp_layered(iwin_t *iw);
static void resize_window(iwin_t *iw, int w, int h, int from_host);
static void set_geometry(iwin_t *iw);
static void bind_rps(iwin_t *iw);
static uint32_t post(iwin_t *iw, uint32_t cls, uint32_t code, uint32_t qual, uint32_t iaddr);
static int gel_shown(void);
static int gel_disp(disp_t *d);
static gscreen_t wb;
static gscreen_t *cscreens[8];

/* public screens (SA_PubName): private when they open, public after
   PubScreenStatus(screen, 0); LockPubScreen finds them by name */
static struct { uint32_t scr; char name[140]; int priv; } pubs[8];

static void pub_add(uint32_t scr, uint32_t gname)
{
    for (int i = 0; i < 8; i++)
        if (!pubs[i].scr) {
            char *n = host_str(gname);
            pubs[i].scr = scr;
            snprintf(pubs[i].name, sizeof pubs[i].name, "%s", n);
            pubs[i].priv = 1;
            free(n);
            return;
        }
}

static void pub_remove(uint32_t scr)
{
    for (int i = 0; i < 8; i++) if (pubs[i].scr == scr) memset(&pubs[i], 0, sizeof pubs[i]);
}
static uint32_t ibase;
static uint32_t msg_free[256];
static int nmsg_free;
static uint64_t t0_ms;
static int win_serial;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
}

static void intui_pump(int timeout_ms);
static void menu_cancel(void);

/* menus currently shown (see "Menus" below) */
static struct {
    iwin_t *iw;
    canvas_t *saved;
    int menu, item, sub;
    int ov;                 /* a Workbench window: the menus are shown in overlays on the desktop */
    uint64_t t0;            /* when they opened */
    int sticky;             /* pop-up menus left open by a quick click: 1 open, 2 a button is down */
    /* MagicMenu's (magicmenu.inc): the open menu and submenu may still have to unfold */
    int mshut, sshut;
    uint64_t due;           /* when they do; 0: at a click */
    int keys;               /* opened from the keyboard */
    int lx, ly;             /* where the pointer was */
} ms;

/* the menus of a Workbench window: 0 pop-up menus at the pointer, 1 the bar on the title bar */
int g_menu_bar;


/* ------------------------------------------------------------------ */
/* Helpers                                                             */

static uint32_t next_tag(uint32_t *pp)
{
    uint32_t p = *pp;
    while (p) {
        uint32_t tag = rd32(p);
        switch (tag) {
        case 0: *pp = 0; return 0;
        case 1: p += 8; continue;
        case 2: p = rd32(p + 4); continue;
        case 3: p += 8 * (rd32(p + 4) + 1); continue;
        default: *pp = p + 8; return p;
        }
    }
    *pp = 0;
    return 0;
}

static iwin_t *find_win(uint32_t win)
{
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->win == win) return wins[i];
    return NULL;
}

static gscreen_t *find_screen(uint32_t scr)
{
    if (wb.guest && scr == wb.guest) return &wb;
    for (int i = 0; i < 8; i++) if (cscreens[i] && cscreens[i]->guest == scr) return cscreens[i];
    return NULL;
}

static int pen(gscreen_t *s, int which) { return s->pens[which]; }

static char *guest_title(uint32_t a) { return a ? host_str(a) : strdup(""); }

static int toupper_l1(int ch)
{
    ch &= 0xFF;
    if ((ch >= 'a' && ch <= 'z') || (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7)) return ch - 32;
    return ch;
}

static void update_pump(void)
{
    int any = 0;
    for (int i = 0; i < MAXWIN; i++) if (wins[i]) any = 1;
    for (int i = 0; i < 8; i++) if (cscreens[i]) any = 1;
    g_gui_pump = any ? intui_pump : NULL;
}

/* ------------------------------------------------------------------ */
/* Screens                                                             */

static void screen_struct(gscreen_t *s, const char *title)
{
    uint32_t sc = mem_alloc(S_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    s->guest = sc;
    wr16(sc + S_WIDTH, (uint32_t)s->w);
    wr16(sc + S_HEIGHT, (uint32_t)s->h);
    wr16(sc + S_FLAGS, (uint32_t)((s->is_wb ? 0x0001 : CUSTOMSCREEN) | 0x0010));   /* + SHOWTITLE */
    uint32_t t = guest_strdup(title);
    wr32(sc + S_TITLE, t);
    wr32(sc + S_DEFTITLE, t);
    wr8(sc + S_BARHEIGHT, 10);
    wr8(sc + 31, 1); wr8(sc + 32, 5); wr8(sc + 33, 2); wr8(sc + 34, 4);   /* Bar/Menu borders */
    wr8(sc + S_DETAILPEN, 0); wr8(sc + S_BLOCKPEN, 1);                       /* old-look menus use them */
    wr8(sc + 35, 2); wr8(sc + 36, 4); wr8(sc + 37, 4); wr8(sc + 38, 2);   /* WBorTop/Left/Right/Bottom */
    uint32_t ta = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(ta, guest_strdup("topaz.font"));
    wr16(ta + 4, 8);
    wr32(sc + 40, ta);                                                      /* Font */
    /* ViewPort + ColorMap */
    uint32_t vp = sc + S_VIEWPORT;
    uint32_t cm = mem_alloc(52, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t tab = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR), low = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR);
    wr8(cm + 1, 1);                                                         /* COLORMAP_TYPE_V39 */
    wr16(cm + 2, 256);
    wr32(cm + 4, tab);
    wr32(cm + 12, low);                                                     /* LowColorBits */
    wr32(vp + 4, cm);
    wr16(vp + 24, (uint32_t)s->w);
    wr16(vp + 26, (uint32_t)s->h);
    wr16(vp + 32, 0x8004);                                                  /* HIRES | LACE */
    s->cmap = cm;
    for (int i = 0; i < 256; i++) {
        uint32_t c = s->pal[i];
        wr16(tab + 2 * (uint32_t)i, ((c >> 12) & 0xF00) | ((c >> 8) & 0xF0) | ((c >> 4) & 0xF));
        wr16(low + 2 * (uint32_t)i, ((c >> 8) & 0xF00) | ((c >> 4) & 0xF0) | (c & 0xF));
    }
    /* BitMap (no planes: drawing goes to the canvas) and RastPort */
    uint32_t bm = sc + S_BITMAP;
    wr16(bm, (uint32_t)(s->w + 15) / 16 * 2);
    wr16(bm + 2, (uint32_t)s->h);
    wr8(bm + 5, (uint32_t)(s->truecolor ? s->truecolor : s->depth));
    if (s->truecolor) wr16(bm, (uint32_t)s->w * 4);
    uint32_t ri = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR);   /* ViewPort.RasInfo -> the screen's BitMap */
    wr32(ri + 4, bm);
    wr32(vp + 36, ri);
    gfx_init_rastport(sc + S_RASTPORT);
    wr32(sc + S_RASTPORT + RP_BITMAP, bm);
    /* DrawInfo */
    uint32_t di = mem_alloc(50, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t pens = mem_alloc(2 * 14, MEMF_PUBLIC | MEMF_CLEAR);
    for (int i = 0; i < 12; i++) wr16(pens + 2 * (uint32_t)i, s->pens[i]);
    wr16(pens + 24, 0xFFFF);
    wr16(di, 2);                 /* dri_Version */
    wr16(di + 2, 12);            /* dri_NumPens */
    wr32(di + 4, pens);
    wr32(di + 8, gfx_default_font());
    wr16(di + 12, (uint32_t)s->depth);
    wr16(di + 14, 44); wr16(di + 16, 44);
    wr32(di + 18, 1);            /* DRIF_NEWLOOK */
    s->drawinfo = di;
    gfx_register_screen(s);
}

static void wb_init(void)
{
    if (wb.guest) return;
    int dw, dh;
    disp_init();
    disp_desktop_size(&dw, &dh);
    wb.is_wb = 1;
    wb.w = dw < 640 ? 640 : dw;
    wb.h = dh < 256 ? 256 : dh;
    wb.depth = 3;          /* 8 colours; Prefs/ScreenMode can give up to 256 (SetIPrefs) */
    for (int i = 0; i < 8; i++) wb.pal[i] = g_wb_palette[i];
    memcpy(wb.pens, wb_pens, sizeof wb_pens);
    screen_struct(&wb, "Workbench Screen");
    if (ibase) {
        wr32(ibase + IB_FIRSTSCREEN, wb.guest);
        wr32(ibase + IB_ACTIVESCREEN, wb.guest);
    }
}

static void draw_screen_bar(gscreen_t *s)
{
    canvas_t *cv = s->bg ? s->bg : s->cv;
    if (!cv || s->custom_bm || s->no_title) return;
    char *t = guest_title(rd32(s->guest + S_TITLE));
    cv_fill(cv, 0, 0, s->w - 1, 9, pen(s, P_BARBLOCK));
    cv_line(cv, 0, 10, s->w - 1, 10, pen(s, P_BARTRIM));
    int n = (int)strlen(t);
    if (n > (s->w - 10) / 8) n = (s->w - 10) / 8;
    cv_text(cv, 5, 1, t, n, pen(s, P_BARDETAIL), 0, 0);
    free(t);
}

NATIVE(i_OpenScreenTagList)
{
    uint32_t ns = A(0), tags = A(1);
    int w = 0, h = 0, depth = 2;
    uint32_t title = 0, modes = 0x8000, colors = 0, colors32 = 0, pens = 0;
    int like_wb = 0, notitle = 0, detailp = 0, blockp = 1, left = 0, top = 0;
    uint32_t cbm = 0, pubname = 0;
    if (ns) {
        left = (int16_t)rd16(ns); top = (int16_t)rd16(ns + 2);
        detailp = rd8(ns + 10); blockp = rd8(ns + 11);
        w = (int16_t)rd16(ns + 4); h = (int16_t)rd16(ns + 6);
        depth = (int16_t)rd16(ns + 8);
        modes = rd16(ns + 12);
        title = rd32(ns + 20);
        if (rd16(ns + 14) & 0x40) cbm = rd32(ns + 28);   /* CUSTOMBITMAP: ns_CustomBitMap */
        if ((rd16(ns + 14) & 0x1000) && ns) tags = rd32(ns + 32);   /* NS_EXTENDED */
    }
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case 0x80000021: left = (int)v; break;           /* SA_Left */
        case 0x80000022: top = (int)v; break;            /* SA_Top */
        case 0x80000023: w = (int)v; break;              /* SA_Width */
        case 0x80000024: h = (int)v; break;              /* SA_Height */
        case 0x80000025: depth = (int)v; break;          /* SA_Depth */
        case 0x80000026: detailp = (int)v; break;        /* SA_DetailPen */
        case 0x80000027: blockp = (int)v; break;         /* SA_BlockPen */
        case 0x80000028: title = v; break;               /* SA_Title */
        case 0x80000029: colors = v; break;              /* SA_Colors */
        case 0x80000032: modes = v; break;               /* SA_DisplayID */
        case 0x8000003A: pens = v; break;                /* SA_Pens */
        case 0x80000043: colors32 = v; break;            /* SA_Colors32 */
        case 0x80000047: like_wb = v != 0; break;        /* SA_LikeWorkbench */
        case 0x8000002E: cbm = v; break;                 /* SA_BitMap */
        case 0x80000036: notitle = !v; break;            /* SA_ShowTitle */
        case 0x8000002F: pubname = v; break;             /* SA_PubName */
        }
    }
    int si;
    for (si = 0; si < 8; si++) if (!cscreens[si]) break;
    if (si == 8) { D(0) = 0; return 0; }
    gscreen_t *s = calloc(1, sizeof *s);
    if (cbm && mem_valid(cbm, 40)) {                    /* the screen shows the program's BitMap */
        int bw, bh, bd = gfx_bitmap_depth(cbm, &bw, &bh);
        if (w <= 0) w = bw;
        if (h <= 0) h = bh;
        depth = bd;
    } else cbm = 0;
    int mdepth = rtg_mode_depth(modes);
    if (mdepth) {                                        /* an RTG display mode */
        int mw, mh;
        rtg_mode_size(modes, &mw, &mh);
        if (w <= 0) w = mw;
        if (h <= 0) h = mh;
        if (depth <= 8 && mdepth > 8) depth = mdepth;
    }
    if (w <= 0) w = (modes & 0x8000) ? 640 : 320;
    if (h <= 0) h = (modes & 0x4) ? 512 : 256;
    if (like_wb) { w = wb.w ? wb.w : 640; h = wb.h ? wb.h : 480; depth = 3; }
    s->w = w; s->h = h;
    s->modeid = modes;
    if (depth > 8) s->truecolor = depth > 24 ? 32 : depth;
    s->depth = depth < 1 ? 1 : depth > 8 ? 8 : depth;
    for (int i = 0; i < 8; i++) s->pal[i] = g_wb_palette[i];
    memcpy(s->pens, wb_pens, sizeof wb_pens);
    if (pens) for (int i = 0; i < 12 && rd16(pens + 2 * (uint32_t)i) != 0xFFFF; i++) s->pens[i] = (uint16_t)rd16(pens + 2 * (uint32_t)i);
    if (colors)
        for (uint32_t p = colors; (int16_t)rd16(p) >= 0; p += 8) {
            int idx = (int16_t)rd16(p);
            if (idx < 256) s->pal[idx] = (uint32_t)((rd16(p + 2) & 15) * 17) << 16 | (uint32_t)((rd16(p + 4) & 15) * 17) << 8 | (uint32_t)((rd16(p + 6) & 15) * 17);
        }
    if (colors32)
        for (uint32_t t = colors32; rd32(t) >> 16;) {
            uint32_t n = rd32(t) >> 16, first = rd32(t) & 0xFFFF;
            t += 4;
            for (uint32_t i = 0; i < n; i++, t += 12)
                if (first + i < 256) s->pal[first + i] = (rd32(t) >> 24) << 16 | (rd32(t + 4) >> 24) << 8 | (rd32(t + 8) >> 24);
        }
    gfx_halfbrite(s);
    char *t = guest_title(title);
    screen_struct(s, t);
    wr8(s->guest + S_DETAILPEN, (uint32_t)detailp); wr8(s->guest + S_BLOCKPEN, (uint32_t)blockp);
    s->cv = canvas_new(w, h, s);
    /* a screen pulled down over another (Deluxe Paint's palette and ranges
       open a short one at the bottom of the display): on top of the screen
       opened last, as far down as its TopEdge */
    int sx = -1, sy = -1;
    if (top > 0)
        for (int i = 7; i >= 0; i--)
            if (cscreens[i] && cscreens[i]->cv && cscreens[i]->cv->disp && top < cscreens[i]->h) {
                disp_position(cscreens[i]->cv->disp, &sx, &sy);
                sx += left > 0 ? left : 0;
                sy += top;
                break;
            }
    s->cv->disp = disp_open(*t ? t : "Amiga screen", sx, sy, w, h, 0);
    if (!s->cv->disp) {
        free(t);
        gfx_unregister_screen(s);
        canvas_free(s->cv);
        free(s);
        D(0) = 0;
        return 0;
    }
    free(t);
    s->bg = canvas_new(w, h, s);                        /* the screen's own layer */
    gfx_bind(s->guest + S_RASTPORT, s->bg, 0, 0, 0, 0, w - 1, h - 1);
    cv_fill(s->bg, 0, 0, w - 1, h - 1, 0);
    s->no_title = notitle;
    if (cbm) {
        s->custom_bm = cbm;
        for (int i = 0; i < 40; i += 4) wr32(s->guest + S_BITMAP + (uint32_t)i, rd32(cbm + (uint32_t)i));
        gfx_unbind(s->guest + S_RASTPORT);               /* drawing goes to the BitMap itself */
        wr32(s->guest + S_RASTPORT + RP_BITMAP, cbm);
        gfx_bitmap_to_canvas(cbm, s->bg, 0, 0, s->w, s->h);
        s->cbm_last = now_ms();
    } else if (!notitle) draw_screen_bar(s);
    s->zdirty = 1;
    cscreens[si] = s;
    if (pubname) pub_add(s->guest, pubname);
    if (!t0_ms) t0_ms = now_ms();
    update_pump();
    if (ibase) { wr32(ibase + IB_FIRSTSCREEN, s->guest); wr32(ibase + IB_ACTIVESCREEN, s->guest); }
    gfx_present_all();
    D(0) = s->guest;
    return 0;
}

NATIVE(i_OpenScreen) { A(1) = 0; return i_OpenScreenTagList(c); }

/* AllocRemember(&key, size, flags): struct Remember { NextRemember, RememberSize, Memory } */
/* InitRequester: clear a struct Requester (112 bytes) */
NATIVE(i_InitRequester) { for (uint32_t i = 0; A(0) && i < 112; i += 4) wr32(A(0) + i, 0); return 0; }

NATIVE(i_AllocRemember)
{
    uint32_t key = A(0), size = D(0);
    uint32_t r = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR), m = r ? mem_alloc(size ? size : 1, D(1)) : 0;
    D(0) = 0;
    if (!m) { if (r) mem_free(r, 12); return 0; }
    wr32(r, key ? rd32(key) : 0);
    wr32(r + 4, size);
    wr32(r + 8, m);
    if (key) wr32(key, r);
    D(0) = m;
    return 0;
}

NATIVE(i_FreeRemember)
{
    uint32_t key = A(0), really = D(0);
    if (!key) return 0;
    for (uint32_t r = rd32(key), n; r; r = n) {
        n = rd32(r);
        if (really && rd32(r + 8)) mem_free(rd32(r + 8), rd32(r + 4) ? rd32(r + 4) : 1);
        mem_free(r, 12);
    }
    wr32(key, 0);
    return 0;
}

/* QueryOverscan(displayID, rect, type): the visible size of a display mode */
NATIVE(i_QueryOverscan)
{
    uint32_t id = A(0), r = A(1);
    int w, h;
    if (rtg_mode_depth(id)) rtg_mode_size(id, &w, &h);
    else {
        w = (id & 0x8020) == 0x8020 ? 1280 : (id & 0x8000) ? 640 : 320;   /* SUPERHIRES / HIRES / LORES */
        h = (id & 0xF0000) == 0x10000 ? 200 : 256;                        /* NTSC_MONITOR_ID: 200 lines */
        if (id & 0x4) h *= 2;                                             /* LACE */
    }
    if (r) { wr16(r, 0); wr16(r + 2, 0); wr16(r + 4, (uint32_t)(w - 1)); wr16(r + 6, (uint32_t)(h - 1)); }
    D(0) = r != 0;
    return 0;
}

static void snapshot(canvas_t *cv, const char *name)
{
    const char *dir = getenv("AMI68X_SNAPDIR");
    if (!dir || !cv || !cv->scr) return;
    char path[1024];
    snprintf(path, sizeof path, "%s/%s.bmp", dir, name);
    if (cv_save_bmp(cv, path) && g_verbose) warn("saved %s", path);
}

NATIVE(i_CloseScreen)
{
    gscreen_t *s = find_screen(A(0));
    if (!s || s->is_wb) { D(0) = 0; return 0; }
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->scr == s) { D(0) = 0; return 0; }  /* windows still open */
    gfx_present_all();
    snapshot(s->cv, "screen");
    gfx_unbind(s->guest + S_RASTPORT);
    disp_close(s->cv->disp);
    canvas_free(s->cv);
    canvas_free(s->bg);
    gfx_unregister_screen(s);
    for (int i = 0; i < 8; i++) if (cscreens[i] == s) cscreens[i] = NULL;
    pub_remove(s->guest);
    if (ibase) { wr32(ibase + IB_FIRSTSCREEN, wb.guest); wr32(ibase + IB_ACTIVESCREEN, wb.guest); }
    free(s);
    update_pump();
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(i_LockPubScreen)
{
    char *name = A(0) ? host_str(A(0)) : NULL;
    wb_init();
    D(0) = (!name || !*name || !strcasecmp(name, "Workbench")) ? wb.guest : 0;
    for (int i = 0; name && *name && !D(0) && i < 8; i++)
        if (pubs[i].scr && !pubs[i].priv && !strcasecmp(pubs[i].name, name)) D(0) = pubs[i].scr;
    free(name);
    return 0;
}

/* PubScreenStatus: a public screen made private or public again (PSNF_PRIVATE);
   1 when it is a public screen, 0 when it is not one */
NATIVE(i_PubScreenStatus)
{
    D(0) = A(0) && A(0) == wb.guest;
    for (int i = 0; i < 8; i++)
        if (A(0) && pubs[i].scr == A(0)) { pubs[i].priv = D(0) & 1; D(0) = 1; return 0; }
    return 0;
}

/* GetPrefs / GetDefPrefs: Intuition's default Preferences (1.x layout);
 * SetPrefs keeps what a program sets (Deluxe Paint its printer settings),
 * which GetPrefs then gives back */
static uint8_t ip_prefs[232];
static int ip_prefs_set;

static void def_prefs(uint8_t *d)
{
    memset(d, 0, 232);
    d[0] = 8;                                       /* FontHeight: TOPAZ_EIGHTY */
    d[3] = 0x96; d[2] = 0x25;                       /* BaudRate 9600 */
    d[11] = 0x00; d[9] = 0xC3; d[10] = 0x50;        /* KeyRptSpeed 0.05 s */
    d[19] = 0x00; d[17] = 0x07; d[18] = 0xA1; d[19] = 0x20;   /* KeyRptDelay 0.5 s */
    d[25] = 0x07; d[26] = 0xA1; d[27] = 0x20;       /* DoubleClick 0.5 s */
    d[109] = 1;                                     /* PointerTicks */
    static const uint16_t col[4] = { 0x0AAA, 0x0000, 0x0FFF, 0x068B };   /* color0..3 */
    for (int i = 0; i < 4; i++) { d[110 + 2 * i] = (uint8_t)(col[i] >> 8); d[111 + 2 * i] = (uint8_t)col[i]; }
    d[102] = 0x0E; d[103] = 0x44; d[104] = 0x00; d[105] = 0x00; d[106] = 0x0E; d[107] = 0xEC;   /* pointer colours */
    d[165] = 5; d[167] = 75;                        /* PrintLeftMargin, PrintRightMargin */
    d[175] = 7;                                     /* PrintThreshold */
    d[179] = 66;                                    /* PaperLength */
}

static void put_prefs(uint32_t p, int n, const uint8_t *d)
{
    if (p && n > 0) for (int i = 0; i < n && i < 232; i++) if (mem_valid(p + (uint32_t)i, 1)) wr8(p + (uint32_t)i, d[i]);
}

NATIVE(i_GetPrefs)
{
    if (!ip_prefs_set) def_prefs(ip_prefs);
    put_prefs(A(0), (int16_t)D(0), ip_prefs);
    D(0) = A(0);
    return 0;
}

NATIVE(i_GetDefPrefs)
{
    uint8_t d[232];
    def_prefs(d);
    put_prefs(A(0), (int16_t)D(0), d);
    D(0) = A(0);
    return 0;
}

NATIVE(i_SetPrefs)
{
    uint32_t p = A(0);
    int n = (int16_t)D(0);
    if (!ip_prefs_set) def_prefs(ip_prefs);
    ip_prefs_set = 1;
    for (int i = 0; i < n && i < 232; i++) if (mem_valid(p + (uint32_t)i, 1)) ip_prefs[i] = (uint8_t)rd8(p + (uint32_t)i);
    D(0) = p;
    return 0;
}

/* the Workbench screen's size: the desktop, in Amiga pixels */
static void wb_desktop(void)
{
    int w, h;
    disp_desktop_size(&w, &h);
    wb.w = w < 640 ? 640 : w;
    wb.h = h < 200 ? 200 : h;
    wr16(wb.guest + S_WIDTH, (uint32_t)wb.w);
    wr16(wb.guest + S_HEIGHT, (uint32_t)wb.h);
    wr16(wb.guest + S_VIEWPORT + 24, (uint32_t)wb.w);
    wr16(wb.guest + S_VIEWPORT + 26, (uint32_t)wb.h);
    wr16(wb.guest + S_BITMAP, (uint32_t)(wb.w + 15) / 16 * 2);
    wr16(wb.guest + S_BITMAP + 2, (uint32_t)wb.h);
}

/* a length n of a window that can be sized, on a screen that was "was" long
 * and is "now": one that filled it (but for a tenth) fills it again, a longer
 * one shrinks to it; within the window's limits */
static int refit(int n, int was, int now, int min, int max)
{
    n = n * 10 >= was * 9 ? now - (was - n) : n > now ? now : n;
    if (max && n > max) n = max;
    return n < min ? min : n;
}

/* The screen mode's size (Prefs/ScreenMode): on ami68x the Workbench is
 * the PC's desktop, so the size chosen says how big a pixel of the Amiga
 * is on it, as changing the resolution does on an Amiga: the biggest with
 * which the columns and the lines chosen all fit the desktop (on one of
 * 1920 x 1080: 640 x 256 3 times, 640 x 480 2.25, 800 x 600 1.8, 1024 x 768
 * 1.4), but never fewer than 640 columns (the Workbench's least) nor pixels
 * smaller than the PC's. Just over a whole number, that one: sharper.
 * IPrefs gives it at the start, before LoadWB opens a window, and when
 * ScreenMode uses or saves another: the windows open then change with it, as
 * the monitor's picture would. No size (0 or ~0) keeps the scale. */
static void wb_screen_size(int w, int h)
{
    if (w <= 0 || w >= 0xFFFF || h <= 0 || h >= 0xFFFF) return;
    int dw, dh, ow = wb.w, oh = wb.h;
    double was = g_disp_scale;
    g_disp_scale = 1;
    disp_desktop_size(&dw, &dh);                       /* the desktop in its own pixels */
    g_disp_scale = was;
    if (dw < 640 || dh < 400) return;
    double s = (double)dw / (w < 640 ? 640 : w);
    if (s > (double)dh / h) s = (double)dh / h;
    if (s < (int)s * 1.08) s = (int)s;
    s = disp_scale_round(s);
    if (s == was) return;
    g_disp_scale = s;
    wb_desktop();
    for (int i = 0; i < 8; i++)                        /* a screen's window keeps its place */
        if (cscreens[i] && cscreens[i]->cv && cscreens[i]->cv->disp) {
            disp_resize(cscreens[i]->cv->disp, cscreens[i]->cv->w, cscreens[i]->cv->h);
            gfx_screen_changed(cscreens[i]);
        }
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *iw = wins[i];
        if (!iw || !iw->own) continue;
        int nw = iw->w, nh = iw->h, inx = iw->x + iw->w <= ow, iny = iw->y + iw->h <= oh;
        if ((rd32(iw->win + W_FLAGS) & WFLG_SIZEGADGET) || iw->wbroot) {
            nw = refit(nw, ow, wb.w, rd16(iw->win + W_MINWIDTH), rd16(iw->win + W_MAXWIDTH));
            nh = refit(nh, oh, wb.h, rd16(iw->win + W_MINHEIGHT), rd16(iw->win + W_MAXHEIGHT));
        }
        /* one that was all on the screen stays on it */
        if (inx && iw->x + nw > wb.w) iw->x = nw < wb.w ? wb.w - nw : 0;
        if (iny && iw->y + nh > wb.h) iw->y = nh < wb.h ? wb.h - nh : 0;
        disp_move(iw->cv->disp, iw->x + 16, iw->y + 16);
        if (nw == iw->w && nh == iw->h) disp_resize(iw->cv->disp, nw, nh);
        else resize_window(iw, nw, nh, 0);
        set_geometry(iw);
        bind_rps(iw);
        post(iw, IDCMP_CHANGEWINDOW, 0, 0, 0);
    }
    gfx_screen_changed(&wb);
}

/* SetIPrefs (private): IPrefs hands Intuition the preferences it read.
 * Type 8 is the palette (Prefs/Palette): ColorSpecs (index, then red, green
 * and blue in 16 bits) up to an index of -1, for the Workbench screen. The
 * others (screen mode, IControl, pens) keep ami68x's own settings. */
NATIVE(i_SetIPrefs)
{
    uint32_t p = A(0), len = D(0);
    if (D(1) == 1 && p && len >= 10 && mem_valid(p, len)) {
        /* IScreenModePrefs: DisplayID, Width, Height, Depth, Control. More
         * than 8 colours leave free pens beyond the 8 system ones, which
         * ObtainBestPen gives to programs (Directory Opus, MUI) with their
         * own colours, as on an AGA Workbench; fewer than 8 stay 8 */
        int d = (int)rd16(p + 8);
        wb_init();
        /* "Default" width or height (STDSCREENWIDTH, ~0): the mode's own */
        int sw = (int)rd16(p + 4), sh = (int)rd16(p + 6), mw, mh;
        if ((sw == 0 || sw >= 0xFFFF || sh == 0 || sh >= 0xFFFF) && gfx_mode_size(rd32(p), &mw, &mh)) {
            if (sw == 0 || sw >= 0xFFFF) sw = mw;
            if (sh == 0 || sh >= 0xFFFF) sh = mh;
        }
        wb_screen_size(sw, sh);
        d = d < 3 ? 3 : d > 8 ? 8 : d;
        if (d != wb.depth) {
            wb.depth = d;
            wr8(wb.guest + S_BITMAP + 5, (uint32_t)d);
            if (wb.drawinfo) wr16(wb.drawinfo + 12, (uint32_t)d);
            gfx_screen_changed(&wb);
        }
    }
    if (D(1) == 8 && p && mem_valid(p, len)) {
        wb_init();
        for (uint32_t q = p; q + 8 <= p + len && rd16(q) != 0xFFFF; q += 8)
            gfx_set_color(&wb, (int)rd16(q), (rd16(q + 2) >> 8) << 16 | (rd16(q + 4) >> 8) << 8 | rd16(q + 6) >> 8);
        gfx_screen_changed(&wb);
    }
    D(0) = 0;
    return 0;
}

NATIVE(i_SetMouseQueue) { D(0) = 5; return 0; }   /* the old length */

/* IPrefs chiude e riapre il Workbench per applicare palette e penne: qui
 * lo schermo le prende al volo (SetIPrefs), quindi la "chiusura" riesce
 * sempre senza toccare le finestre. Rispondere 0 farebbe ritentare IPrefs
 * all'infinito e lo sfondo non verrebbe mai caricato. */
NATIVE(i_CloseWorkBench) { D(0) = 1; return 0; }
NATIVE(i_OpenWorkBench) { wb_init(); D(0) = wb.guest; return 0; }

/* LockPubScreenList: a List with the Workbench's PubScreenNode (the one
   public screen); IPrefs finds the Workbench's screen there */
NATIVE(i_LockPubScreenList)
{
    static uint32_t list, node;
    wb_init();
    if (!list) {
        list = mem_alloc(14, MEMF_PUBLIC | MEMF_CLEAR);
        node = mem_alloc(30, MEMF_PUBLIC | MEMF_CLEAR);
        wr32(node + LN_NAME, guest_strdup("Workbench"));
        wr8(node + LN_TYPE, 0);
        wr16(node + 18, 0x1);                        /* psn_Flags: PSNF_PRIVATE off; public */
        wr16(node + 20, 30);                         /* psn_Size */
        wr32(list, node); wr32(list + 4, 0); wr32(list + 8, node);
        wr32(node, list + 4); wr32(node + 4, list);  /* the one node, between head and tail */
    }
    wr32(node + 14, wb.guest);                       /* psn_Screen */
    D(0) = list;
    return 0;
}

NATIVE(i_UnlockPubScreenList) { return 0; }
NATIVE(i_GetDefaultPubScreen) { if (A(0)) guest_strncpy(A(0), "Workbench", 10); D(0) = 0; return 0; }

NATIVE(i_GetScreenData)
{
    wb_init();
    uint32_t src = D(1) == CUSTOMSCREEN && A(1) ? A(1) : wb.guest;
    uint32_t n = D(0) < S_SIZE ? D(0) : S_SIZE;
    memcpy(H(A(0)), H(src), n);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(i_GetScreenDrawInfo)
{
    gscreen_t *s = find_screen(A(0));
    D(0) = s ? s->drawinfo : 0;
    return 0;
}

NATIVE(i_ViewPortAddress)
{
    uint32_t scr = rd32(A(0) + W_WSCREEN);
    D(0) = scr ? scr + S_VIEWPORT : 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* IDCMP messages                                                      */

static uint32_t msg_alloc(void)
{
    if (nmsg_free) return msg_free[--nmsg_free];
    return mem_alloc(IM_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
}

static void msg_release(uint32_t m)
{
    for (int i = 0; i < MAXWIN; i++) {
        if (!wins[i]) continue;
        if (wins[i]->move_msg == m) wins[i]->move_msg = 0;
        if (wins[i]->tick_msg == m) wins[i]->tick_msg = 0;
    }
    if (nmsg_free < 256) msg_free[nmsg_free++] = m;
    else mem_free(m, IM_SIZE);
}

static int msg_queued(uint32_t port, uint32_t m)
{
    for (uint32_t n = rd32(port + MP_MSGLIST); rd32(n + LN_SUCC); n = rd32(n + LN_SUCC))
        if (n == m) return 1;
    return 0;
}

static void amiga_time(uint32_t *secs, uint32_t *micros)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    *secs = (uint32_t)(tv.tv_sec - 252460800L);
    *micros = (uint32_t)tv.tv_usec;
}

/* how long ago the input being handled happened: its messages carry that
   time, so a double click is one even when the program was busy between
   the two clicks */
static unsigned ev_age_ms;

static void event_time(uint32_t *secs, uint32_t *micros)
{
    amiga_time(secs, micros);
    int64_t t = (int64_t)*secs * 1000000 + *micros - (int64_t)ev_age_ms * 1000;
    *secs = (uint32_t)(t / 1000000);
    *micros = (uint32_t)(t % 1000000);
}

static int ask(const char *title, const char *text, char **btn, int n);

/* Quitting the Workbench ends ami68x: the main Workbench window's close
 * gadget, or the last item of its first menu (Workbench > Quit, in any
 * language), asks whether to close the whole environment, and then does.
 * Workbench 3.1 itself would refuse while a program it started still uses
 * it (ToolManager's bar), with nothing but a beep. */
static int wb_quit_pick(iwin_t *iw, uint32_t cls, uint32_t code)
{
    if (cls == IDCMP_MENUPICK) {
        if (code == 0xFFFF || (code & 0x1F) != 0 || (code >> 11) != 0x1F) return 0;   /* menu 0, an item without subitems */
        uint32_t m = rd32(iw->win + W_MENUSTRIP);
        int last = -1;
        for (uint32_t it = m ? rd32(m + 18) : 0; it && last < 63; it = rd32(it)) last++;   /* mu_FirstItem, mi_NextItem */
        if (last < 0 || (int)(code >> 5 & 0x3F) != last) return 0;
    } else if (cls != IDCMP_CLOSEWINDOW) return 0;
    int it = host_italian();
    char *btn[2] = { (char *)(it ? "Esci" : "Quit"), (char *)(it ? "Annulla" : "Cancel") };
    if (ask("ami68x", it ? "Chiudere il Workbench e uscire da ami68x?\n"
                           "Tutti i programmi aperti verranno chiusi."
                         : "Close the Workbench and quit ami68x?\n"
                           "All open programs will be closed.", btn, 2) == 0)
        os_shutdown(0);
    return 1;
}

static uint32_t post(iwin_t *iw, uint32_t cls, uint32_t code, uint32_t qual, uint32_t iaddr)
{
    if (iw->wbroot && wb_quit_pick(iw, cls, code)) return 0;
    uint32_t win = iw->win, port = rd32(win + W_USERPORT);
    if (!(rd32(win + W_IDCMPFLAGS) & cls) || !port) return 0;
    if (cls == IDCMP_MOUSEMOVE && iw->move_msg && msg_queued(port, iw->move_msg)) {
        wr16(iw->move_msg + IM_MOUSEX, rd16(win + W_MOUSEX));   /* coalesce, like Intuition */
        wr16(iw->move_msg + IM_MOUSEY, rd16(win + W_MOUSEY));
        return iw->move_msg;
    }
    uint32_t m = msg_alloc(), s, us;
    memset(H(m), 0, IM_SIZE);
    wr32(m + MN_REPLYPORT, iw->wport);
    wr16(m + MN_LENGTH, IM_SIZE);
    wr32(m + IM_CLASS, cls);
    wr16(m + IM_CODE, code);
    wr16(m + IM_QUALIFIER, qual);
    wr32(m + IM_IADDRESS, iaddr ? iaddr : win);
    wr16(m + IM_MOUSEX, rd16(win + W_MOUSEX));
    wr16(m + IM_MOUSEY, rd16(win + W_MOUSEY));
    event_time(&s, &us);
    wr32(m + IM_SECONDS, s);
    wr32(m + IM_MICROS, us);
    wr32(m + IM_IDCMPWINDOW, win);
    exec_put_msg(port, m);
    if (cls == IDCMP_MOUSEMOVE) iw->move_msg = m;
    return m;
}

static void reclaim(void)
{
    for (int i = 0; i < MAXWIN; i++) {
        if (!wins[i]) continue;
        uint32_t m;
        while ((m = list_remhead(wins[i]->wport + MP_MSGLIST))) msg_release(m);
    }
}

/* ------------------------------------------------------------------ */
/* Drawing the window frame and gadgets                                */

/* every window draws into a canvas of its own (Workbench: the native window;
 * custom screen: a backing store composed onto the screen) */
static void win_origin(iwin_t *iw, int *ox, int *oy) { (void)iw; *ox = 0; *oy = 0; }

static void frame_line(iwin_t *iw, int x0, int y0, int x1, int y1, int p)
{
    int ox, oy; win_origin(iw, &ox, &oy);
    cv_line(iw->cv, ox + x0, oy + y0, ox + x1, oy + y1, p);
}

static void frame_fill(iwin_t *iw, int x0, int y0, int x1, int y1, int p)
{
    int ox, oy; win_origin(iw, &ox, &oy);
    if (x1 >= x0 && y1 >= y0) cv_fill(iw->cv, ox + x0, oy + y0, ox + x1, oy + y1, p);
}

static void bevel(iwin_t *iw, int x0, int y0, int x1, int y1, int recessed)
{
    gscreen_t *s = iw->scr;
    int a = recessed ? pen(s, P_SHADOW) : pen(s, P_SHINE), b = recessed ? pen(s, P_SHINE) : pen(s, P_SHADOW);
    frame_line(iw, x0, y0, x1, y0, a);
    frame_line(iw, x0, y0, x0, y1, a);
    frame_line(iw, x1, y0, x1, y1, b);
    frame_line(iw, x0, y1, x1, y1, b);
}

static void render_gadgets(iwin_t *iw, uint32_t first, int count);

/* where the zoom gadget starts: left of the depth gadget */
static int zoom_x(iwin_t *iw) { return iw->w - ((rd32(iw->win + W_FLAGS) & WFLG_DEPTHGADGET) ? 46 : 23); }

static void draw_frame(iwin_t *iw)
{
    uint32_t fl = rd32(iw->win + W_FLAGS);
    if (fl & WFLG_BORDERLESS) { render_gadgets(iw, rd32(iw->win + W_FIRSTGADGET), -1); return; }
    gscreen_t *s = iw->scr;
    int w = iw->w, h = iw->h, bt = iw->bt, bl = iw->bl, br = iw->br, bb = iw->bb;
    int fill = iw->active ? pen(s, P_FILL) : pen(s, P_BACKGROUND);
    /* border areas */
    frame_fill(iw, 0, 0, w - 1, bt - 1, fill);
    frame_fill(iw, 0, bt, bl - 1, h - 1, fill);
    frame_fill(iw, w - br, bt, w - 1, h - 1, fill);
    frame_fill(iw, 0, h - bb, w - 1, h - 1, fill);
    bevel(iw, 0, 0, w - 1, h - 1, 0);
    if (bl > 1 && bt > 1) bevel(iw, bl - 1, bt - 1, w - br, h - bb, 1);
    /* gadgets in the title bar */
    int tx = 4, tright = w - 4;
    if (fl & WFLG_CLOSEGADGET) {
        bevel(iw, 0, 0, 19, bt - 1, 0);
        frame_fill(iw, 7, bt / 2 - 2, 12, bt / 2 + 1, pen(s, P_SHINE));
        frame_line(iw, 7, bt / 2 + 2, 13, bt / 2 + 2, pen(s, P_SHADOW));
        frame_line(iw, 13, bt / 2 - 2, 13, bt / 2 + 2, pen(s, P_SHADOW));
        tx = 24;
    }
    if (fl & WFLG_DEPTHGADGET) {
        int x0 = w - 23;
        bevel(iw, x0, 0, w - 1, bt - 1, 0);
        frame_fill(iw, x0 + 5, 2, x0 + 13, bt - 5, pen(s, P_BACKGROUND));
        bevel(iw, x0 + 5, 2, x0 + 13, bt - 5, 0);
        frame_fill(iw, x0 + 9, 4, x0 + 17, bt - 3, pen(s, P_SHINE));
        bevel(iw, x0 + 9, 4, x0 + 17, bt - 3, 0);
        tright = x0 - 4;
    }
    if (iw->has_zoom) {                              /* a small box in a big one, left of the depth gadget */
        int x0 = w - ((fl & WFLG_DEPTHGADGET) ? 46 : 23);
        bevel(iw, x0, 0, x0 + 22, bt - 1, 0);
        frame_fill(iw, x0 + 5, 2, x0 + 17, bt - 3, pen(s, P_BACKGROUND));
        bevel(iw, x0 + 5, 2, x0 + 17, bt - 3, 0);
        frame_fill(iw, x0 + 7, 3, x0 + 11, bt - 6, pen(s, P_SHINE));
        bevel(iw, x0 + 7, 3, x0 + 11, bt - 6, 1);
        tright = x0 - 4;
    }
    if (fl & WFLG_SIZEGADGET) {
        int x0 = w - br, y0 = h - bb;
        bevel(iw, x0, y0, w - 1, h - 1, 0);
        frame_line(iw, x0 + 4, h - 4, w - 4, y0 + 2, pen(s, P_SHADOW));
        frame_line(iw, x0 + 4, h - 4, w - 4, h - 4, pen(s, P_SHADOW));
        frame_line(iw, w - 4, y0 + 2, w - 4, h - 4, pen(s, P_SHADOW));
    }
    char *title = guest_title(rd32(iw->win + W_TITLE));
    int n = (int)strlen(title), maxc = (tright - tx) / 8;
    if (n > maxc) n = maxc > 0 ? maxc : 0;
    int ox, oy;
    win_origin(iw, &ox, &oy);
    if (bt >= 10) cv_text(iw->cv, ox + tx, oy + (bt - 8) / 2 + 1, title, n, iw->active ? pen(s, P_FILLTEXT) : pen(s, P_TEXT), 0, 0);
    free(title);
    render_gadgets(iw, rd32(iw->win + W_FIRSTGADGET), -1);
}

static void draw_border(uint32_t rp, uint32_t b, int left, int top)
{
    for (int guard = 0; b && guard < 64; guard++, b = rd32(b + 12)) {
        int bx = left + (int16_t)rd16(b), by = top + (int16_t)rd16(b + 2);
        int p = rd8(b + 4), mode = rd8(b + 6), cnt = rd8(b + 7);
        uint32_t xy = rd32(b + 8);
        for (int i = 0; i + 1 < cnt; i++)
            gfx_rp_line(rp, bx + (int16_t)rd16(xy + 4 * (uint32_t)i), by + (int16_t)rd16(xy + 4 * (uint32_t)i + 2),
                        bx + (int16_t)rd16(xy + 4 * (uint32_t)i + 4), by + (int16_t)rd16(xy + 4 * (uint32_t)i + 6), p, mode);
        if (cnt == 1) gfx_rp_line(rp, bx + (int16_t)rd16(xy), by + (int16_t)rd16(xy + 2), bx + (int16_t)rd16(xy), by + (int16_t)rd16(xy + 2), p, mode);
    }
}

/* the font of an IntuiText: its it_ITextFont if that is in memory, else the RastPort's */
static uint32_t itext_font(uint32_t rp, uint32_t it)
{
    uint32_t ta = rd32(it + 8), tf = 0;
    if (ta && rd32(ta)) {
        char *name = host_str(rd32(ta));
        tf = gfx_open_font(name, rd16(ta + 4));
        if (tf) wr16(tf + 30, rd16(tf + 30) - 1);          /* no lasting reference */
        free(name);
    }
    if (!tf && rp) tf = rd32(rp + RP_FONT);
    return tf ? tf : gfx_default_font();
}

static void print_itext(uint32_t rp, uint32_t it, int left, int top)
{
    for (int guard = 0; it && guard < 64; guard++, it = rd32(it + 16)) {
        uint32_t s = rd32(it + 12);
        if (!s) continue;
        uint32_t n = 0;
        while (n < 1024 && rd8(s + n)) n++;
        gfx_rp_text_font(rp, itext_font(rp, it), left + (int16_t)rd16(it + 4), top + (int16_t)rd16(it + 6), H(s), (int)n,
                         rd8(it), rd8(it + 1), rd8(it + 2), 0);
    }
}

/* effective gadget box in window coordinates */
static void gad_box(iwin_t *iw, uint32_t g, int *x, int *y, int *w, int *h)
{
    uint32_t fl = rd16(g + G_FLAGS);
    int bx = 0, by = 0, bw = iw->w, bh = iw->h;
    if ((rd16(g + G_TYPE) & GTYP_REQGADGET) && iw->req) { bx = iw->rx; by = iw->ry; bw = iw->rw; bh = iw->rh; }   /* a requester's: its box */
    *x = bx + (int16_t)rd16(g + G_LEFT) + ((fl & 0x10) ? bw - 1 : 0);
    *y = by + (int16_t)rd16(g + G_TOP) + ((fl & 0x08) ? bh - 1 : 0);
    *w = (int16_t)rd16(g + G_WIDTH) + ((fl & 0x20) ? bw : 0);
    *h = (int16_t)rd16(g + G_HEIGHT) + ((fl & 0x40) ? bh : 0);
}

static uint32_t gad_rp(iwin_t *iw) { return iw->brp ? iw->brp : iw->rp; }

/* the text and cursor of a string gadget (StringInfo: Buffer, BufferPos, DispPos) */
static void string_render_text(iwin_t *iw, uint32_t rp, uint32_t g, int x, int y, int w, int h)
{
    uint32_t si = rd32(g + G_SPECIAL);
    if (!si) return;
    uint32_t buf = rd32(si);
    int pos = (int16_t)rd16(si + 8), disp = (int16_t)rd16(si + 12), maxc = w / 8;
    uint32_t n = 0;
    while (buf && n < 512 && rd8(buf + n)) n++;
    if (pos < disp) disp = pos;
    if (pos - disp >= maxc) disp = pos - maxc + 1;
    if (disp < 0) disp = 0;
    wr16(si + 12, (uint32_t)disp);
    int show = (int)n - disp;
    if (show > maxc) show = maxc;
    if (show > 0) gfx_rp_text(rp, x, y + (h - 8) / 2, H(buf + (uint32_t)disp), show, pen(iw->scr, P_TEXT), 0, JAM1);
    if (iw->strgad == g) {                               /* cursor */
        int cx = x + (pos - disp) * 8;
        gfx_rp_fill(rp, cx, y + (h - 8) / 2, cx + 7, y + (h - 8) / 2 + 7, 0, COMPLEMENT);
    }
}

static void rp_ghost(uint32_t rp, int x, int y, int w, int h, int p);   /* boopsi.inc */

static void render_gadget(iwin_t *iw, uint32_t g)
{
    int x, y, w, h;
    uint32_t rp = gad_rp(iw), fl = rd16(g + G_FLAGS), type = rd16(g + G_TYPE);
    if (type & 0x8000) return;                           /* system gadgets: ours */
    if ((type & 7) == 5) { bo_render(iw, g, 1); return; }   /* BOOPSI: GM_RENDER */
    gtgad_t *gtg = gt_find(g);
    if (gtg) {
        gt_render(iw, gtg);
        if (gt_kind(gtg) != 12 && gt_kind(gtg) != 3) return;   /* STRING/INTEGER: Intuition draws the text */
    }
    gad_box(iw, g, &x, &y, &w, &h);
    if ((type & 7) == 3) {                               /* PROPGADGET */
        prop_render(iw, rp, g, x, y, w, h);
        if (rd32(g + G_TEXT)) print_itext(rp, rd32(g + G_TEXT), x, y);
        return;
    }
    int sel = (fl & 0x80) != 0, hl = fl & 3;
    uint32_t render = rd32(g + G_RENDER), selr = rd32(g + G_SELECT);
    if ((type & 7) == 4) {                               /* string gadget: clear the text area */
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(iw->scr, P_BACKGROUND), JAM2);
    }
    if (fl & 0x4) {                                      /* GFLG_GADGIMAGE */
        uint32_t img = sel && hl == 2 && selr ? selr : render;
        if (img) bo_draw_image(rp, img, x, y, sel ? 1 : 0, iw->scr->drawinfo);
    } else {
        uint32_t brd = sel && hl == 2 && selr ? selr : render;
        if (brd) draw_border(rp, brd, x, y);
    }
    if (rd32(g + G_TEXT)) print_itext(rp, rd32(g + G_TEXT), x, y);
    if ((type & 7) == 4) string_render_text(iw, rp, g, x, y, w, h);
    if (sel && hl == 0 && (type & 7) != 4) gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, 0, COMPLEMENT);   /* GADGHCOMP */
    if (sel && hl == 1) {                                                                                /* GADGHBOX */
        gfx_rp_line(rp, x - 1, y - 1, x + w, y - 1, 0, COMPLEMENT);
        gfx_rp_line(rp, x - 1, y + h, x + w, y + h, 0, COMPLEMENT);
        gfx_rp_line(rp, x - 1, y, x - 1, y + h - 1, 0, COMPLEMENT);
        gfx_rp_line(rp, x + w, y, x + w, y + h - 1, 0, COMPLEMENT);
    }
    if (fl & 0x100)                                       /* GFLG_DISABLED: ghost it */
        rp_ghost(rp, x, y, w, h, pen(iw->scr, P_BLOCK));
}

/* Select or deselect a gadget the user is pressing. A GADGHCOMP boolean
   gadget is complemented in place, as Intuition does: its imagery may be
   drawn by the program (WBPattern's presets), which redrawing would not undo. */
static void gad_select(iwin_t *iw, uint32_t g, int on)
{
    uint32_t gf = rd16(g + G_FLAGS), nf = on ? gf | 0x80 : gf & ~0x80u;
    if (nf == gf) return;
    wr16(g + G_FLAGS, nf);
    if ((gf & 3) == 0 && (rd16(g + G_TYPE) & 0x8007) == 1 && !gt_find(g)) {
        int x, y, w, h;
        gad_box(iw, g, &x, &y, &w, &h);
        gfx_rp_fill(gad_rp(iw), x, y, x + w - 1, y + h - 1, 0, COMPLEMENT);
        gfx_after_draw();
        return;
    }
    if ((rd16(g + G_TYPE) & GTYP_REQGADGET) && iw->req) render_gadgets(iw, rd32(iw->req + 16), -1);
    else render_gadgets(iw, rd32(iw->win + W_FIRSTGADGET), -1);
}

/* Like Intuition: the other gadgets in list order, then the GadTools ones
   (GTYP_GADTOOLS) from the last to the first, so that a GENERIC_KIND
   backdrop created last (reqtools) is drawn under the gadgets before it. */
static void render_gadgets(iwin_t *iw, uint32_t g, int count)
{
    uint32_t gt[256];
    int ngt = 0;
    for (int i = 0; g && (count < 0 || i < count) && i < 256; i++, g = rd32(g + G_NEXT)) {
        if (rd16(g + G_TYPE) & 0x100) gt[ngt++] = g;
        else render_gadget(iw, g);
    }
    while (ngt) render_gadget(iw, gt[--ngt]);
}

/* ------------------------------------------------------------------ */
/* Windows                                                             */

static void bind_rps(iwin_t *iw);

/* The Workbench's wallpaper. A root pattern picture as big as a screen (640
 * pixels wide or more) is a wallpaper, not a tile: instead of repeating it as
 * workbench.library 3.1 does, the main Workbench window shows it scaled to
 * fill its inside, proportions kept and the excess cut off evenly on both
 * sides. datatypes hands it over when it loads the root picture named in
 * ENV:Sys/wbpattern.prefs and takes it back when that object goes; drawers
 * keep their tiles. */
#define WFLG_WBENCHWINDOW 0x02000000u
static struct {
    const void *owner;          /* the datatypes object it came from */
    uint32_t *rgb; int w, h;    /* the picture, 0x00RRGGBB */
    uint32_t *fit; int fw, fh;  /* scaled to a window's inside, kept for that size */
} wall;

/* the main Workbench window, told when it opens: a Workbench window that is a
   backdrop, or the first one while there is no other (drawers open after
   it), or one with the title the first one had (the catalog's string, not a
   drawer's name, even for a disk called Workbench) */
static uint32_t wb_root_title;

static int wb_root_open(const iwin_t *iw)
{
    uint32_t fl = rd32(iw->win + W_FLAGS), t = rd32(iw->win + W_TITLE);
    if (!iw->scr || !iw->scr->is_wb || !(fl & WFLG_WBENCHWINDOW)) return 0;
    if (fl & WFLG_BACKDROP) return 1;
    if (t && t == wb_root_title) return 1;
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i] && wins[i] != iw && wins[i]->scr == iw->scr && (rd32(wins[i]->win + W_FLAGS) & WFLG_WBENCHWINDOW)) return 0;
    if (t) wb_root_title = t;
    return 1;
}

static int wb_root_win(const iwin_t *iw) { return iw->wbroot; }

/* the picture for an inside of w x h: an average over the pixels each one
   covers when it shrinks, between the nearest four when it grows */
static const uint32_t *wall_fit(int w, int h)
{
    if (wall.fit && wall.fw == w && wall.fh == h) return wall.fit;
    free(wall.fit);
    wall.fit = malloc((size_t)w * h * 4);
    if (!wall.fit) return NULL;
    wall.fw = w; wall.fh = h;
    double sc = (double)w / wall.w > (double)h / wall.h ? (double)w / wall.w : (double)h / wall.h;
    double ox = (wall.w * sc - w) / 2, oy = (wall.h * sc - h) / 2;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double fx0 = (x + ox) / sc, fy0 = (y + oy) / sc, fx1 = (x + 1 + ox) / sc, fy1 = (y + 1 + oy) / sc;
            uint32_t c;
            if (sc < 1) {
                int ax = (int)fx0, ay = (int)fy0, bx = (int)fx1, by = (int)fy1;
                if (bx <= ax) bx = ax + 1;
                if (by <= ay) by = ay + 1;
                if (bx > wall.w) bx = wall.w;
                if (by > wall.h) by = wall.h;
                uint32_t r = 0, g = 0, b = 0, n = 0;
                for (int j = ay; j < by; j++)
                    for (int i = ax; i < bx; i++) {
                        uint32_t v = wall.rgb[(size_t)j * wall.w + i];
                        r += v >> 16 & 0xFF; g += v >> 8 & 0xFF; b += v & 0xFF; n++;
                    }
                if (!n) n = 1;
                c = (r / n) << 16 | (g / n) << 8 | b / n;
            } else {
                double cx = (fx0 + fx1) / 2 - 0.5, cy = (fy0 + fy1) / 2 - 0.5;
                if (cx < 0) cx = 0;
                if (cy < 0) cy = 0;
                int ix = (int)cx, iy = (int)cy, jx = ix + 1 < wall.w ? ix + 1 : ix, jy = iy + 1 < wall.h ? iy + 1 : iy;
                double tx = cx - ix, ty = cy - iy;
                uint32_t p[4] = { wall.rgb[(size_t)iy * wall.w + ix], wall.rgb[(size_t)iy * wall.w + jx],
                                  wall.rgb[(size_t)jy * wall.w + ix], wall.rgb[(size_t)jy * wall.w + jx] };
                c = 0;
                for (int k = 0; k < 24; k += 8) {
                    double v = ((p[0] >> k & 0xFF) * (1 - tx) + (p[1] >> k & 0xFF) * tx) * (1 - ty) +
                               ((p[2] >> k & 0xFF) * (1 - tx) + (p[3] >> k & 0xFF) * tx) * ty;
                    c |= (uint32_t)(v + 0.5) << k;
                }
            }
            wall.fit[(size_t)y * w + x] = c;
        }
    return wall.fit;
}

/* the main window's inside, part x0..x1, y0..y1 (window coordinates): the
   wallpaper, over pen 0 */
static void wall_draw(iwin_t *iw, int x0, int y0, int x1, int y1)
{
    int iw_ = iw->w - iw->bl - iw->br, ih = iw->h - iw->bt - iw->bb;
    if (iw_ <= 0 || ih <= 0) return;
    const uint32_t *f = wall_fit(iw_, ih);
    if (!f) return;
    if (x0 < iw->bl) x0 = iw->bl;
    if (y0 < iw->bt) y0 = iw->bt;
    if (x1 > iw->w - iw->br - 1) x1 = iw->w - iw->br - 1;
    if (y1 > iw->h - iw->bb - 1) y1 = iw->h - iw->bb - 1;
    canvas_t *cv = iw->cv;
    if (x1 >= cv->w) x1 = cv->w - 1;
    if (y1 >= cv->h) y1 = cv->h - 1;
    if (x1 < x0 || y1 < y0) return;
    canvas_want_rgb(cv);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            size_t o = (size_t)y * cv->w + x;
            cv->pix[o] = 0;
            cv->rgb[o] = f[(size_t)(y - iw->bt) * iw_ + (x - iw->bl)];
        }
    cv->dirty = 1;
}

/* the main window all over again: the wallpaper, then Workbench redraws its icons */
static void wall_refresh(void)
{
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *iw = wins[i];
        if (!iw || !wb_root_win(iw) || !iw->cv) continue;
        if (wall.rgb) wall_draw(iw, 0, 0, iw->w - 1, iw->h - 1);
        gfx_damage(iw->layer, 0, 0, iw->w - 1, iw->h - 1);
        post(iw, IDCMP_REFRESHWINDOW, 0, 0, 0);
    }
}

static void wall_set(const void *owner, const uint32_t *rgb, int w, int h)
{
    uint32_t *c = malloc((size_t)w * h * 4);
    if (!c) return;
    memcpy(c, rgb, (size_t)w * h * 4);
    free(wall.rgb); free(wall.fit);
    wall.rgb = c; wall.w = w; wall.h = h; wall.fit = NULL; wall.owner = owner;
    wall_refresh();
}

static void wall_drop(const void *owner)
{
    if (!wall.rgb || wall.owner != owner) return;
    free(wall.rgb); free(wall.fit);
    memset(&wall, 0, sizeof wall);
}

/* clear part of a window (its own coordinates, borders included) through
   its layer's backfill hook, as layers.library does: the hook gets a
   RastPort without a layer, on which the screen's coordinates draw into the
   window, and a message with the layer, the rectangle on the screen and its
   offset in the layer. 0: the window has no hook. */
static int win_backfill(iwin_t *iw, int x0, int y0, int x1, int y1)
{
    static uint32_t rp, msg, bm;
    static int depth;
    uint32_t hook = iw->backfill, entry = hook ? rd32(hook + 8) : 0;
    if (wall.rgb && wb_root_win(iw)) { wall_draw(iw, x0, y0, x1, y1); return 1; }
    if (!hook || !mem_valid(hook, 20) || !entry || depth > 2) return 0;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > iw->w - 1) x1 = iw->w - 1;
    if (y1 > iw->h - 1) y1 = iw->h - 1;
    if (x1 < x0 || y1 < y0) return 1;
    if (!rp) {
        rp = mem_alloc(RP_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
        msg = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
        bm = mem_alloc(40, MEMF_PUBLIC | MEMF_CLEAR);
    }
    if (!rp || !msg || !bm) return 0;
    for (uint32_t i = 0; i < RP_SIZE; i += 4) wr32(rp + i, rd32(iw->rp + i));
    wr32(rp + RP_LAYER, 0);
    int ox, oy;
    win_origin(iw, &ox, &oy);
    gfx_bind(rp, iw->cv, ox - iw->x, oy - iw->y, ox + x0, oy + y0, ox + x1, oy + y1);
    /* its BitMap: the screen's, as far as the hook can tell, but blits to it land in the window */
    uint32_t sbm = rd32(iw->rp + RP_BITMAP);
    for (uint32_t i = 0; i < 40; i += 4) wr32(bm + i, sbm && mem_valid(sbm, 40) ? rd32(sbm + i) : 0);
    wr32(rp + RP_BITMAP, bm);
    gfx_proxy_bitmap(bm, iw->cv, ox - iw->x, oy - iw->y, ox + x0, oy + y0, ox + x1, oy + y1);
    wr32(msg, iw->layer);
    wr16(msg + 4, (uint32_t)(iw->x + x0)); wr16(msg + 6, (uint32_t)(iw->y + y0));
    wr16(msg + 8, (uint32_t)(iw->x + x1)); wr16(msg + 10, (uint32_t)(iw->y + y1));
    wr32(msg + 12, (uint32_t)x0); wr32(msg + 16, (uint32_t)y0);
    cpu_t *c = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->a[0] = hook; c->a[1] = msg; c->a[2] = rp;
    depth++;
    cpu_call(c, entry);
    depth--;
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
    gfx_unbind(rp);
    gfx_proxy_end(bm);
    iw->cv->dirty = 1;
    return 1;
}

/* EraseRect on a window's RastPort (canvas coordinates): its backfill hook */
static int rp_backfill(uint32_t rp, int cx0, int cy0, int cx1, int cy1)
{
    uint32_t lay = mem_valid(rp, RP_SIZE) ? rd32(rp + RP_LAYER) : 0;
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *iw = wins[i];
        if (!iw || !iw->backfill || iw->superbm || (iw->rp != rp && iw->brp != rp && (!lay || lay != iw->layer))) continue;
        int ox, oy;
        win_origin(iw, &ox, &oy);
        return win_backfill(iw, cx0 - ox, cy0 - oy, cx1 - ox, cy1 - oy);
    }
    return 0;
}

static void bind_rps(iwin_t *iw)
{
    int ox, oy;
    win_origin(iw, &ox, &oy);
    int gzz = (rd32(iw->win + W_FLAGS) & WFLG_GIMMEZEROZERO) != 0;
    if (gzz) {
        gfx_bind(iw->rp, iw->cv, ox + iw->bl, oy + iw->bt, ox + iw->bl, oy + iw->bt, ox + iw->w - iw->br - 1, oy + iw->h - iw->bb - 1);
        gfx_bind(iw->brp, iw->cv, ox, oy, ox, oy, ox + iw->w - 1, oy + iw->h - 1);
    } else {
        gfx_bind(iw->rp, iw->cv, ox, oy, ox, oy, ox + iw->w - 1, oy + iw->h - 1);
    }
}

static void set_geometry(iwin_t *iw)
{
    uint32_t win = iw->win;
    wr16(win + W_LEFTEDGE, (uint32_t)iw->x);
    wr16(win + W_TOPEDGE, (uint32_t)iw->y);
    wr16(win + W_WIDTH, (uint32_t)iw->w);
    wr16(win + W_HEIGHT, (uint32_t)iw->h);
    wr16(win + W_GZZWIDTH, (uint32_t)(iw->w - iw->bl - iw->br));
    wr16(win + W_GZZHEIGHT, (uint32_t)(iw->h - iw->bt - iw->bb));
    uint32_t l = iw->layer;                             /* struct Layer: what programs read from it */
    if (l) {
        wr32(l + 12, iw->rp);                           /* rp */
        wr16(l + 16, (uint32_t)iw->x); wr16(l + 18, (uint32_t)iw->y);   /* bounds, on the screen */
        wr16(l + 20, (uint32_t)(iw->x + iw->w - 1)); wr16(l + 22, (uint32_t)(iw->y + iw->h - 1));
        wr32(l + 40, win);                              /* Window */
        if (iw->scr && iw->scr->guest) wr32(l + 68, iw->scr->guest + 224);   /* LayerInfo */
        wr16(l + 134, (uint32_t)iw->w); wr16(l + 136, (uint32_t)iw->h);   /* Width, Height */
    }
}

static void set_active(iwin_t *iw, int on)
{
    if (iw->active == on) return;
    iw->active = on;
    uint32_t fl = rd32(iw->win + W_FLAGS);
    wr32(iw->win + W_FLAGS, on ? fl | WFLG_WINDOWACTIVE : fl & ~WFLG_WINDOWACTIVE);
    if (on && ibase) { wr32(ibase + IB_ACTIVEWINDOW, iw->win); wr32(ibase + IB_ACTIVESCREEN, iw->scr->guest); }
    if (!on && ibase && rd32(ibase + IB_ACTIVEWINDOW) == iw->win) wr32(ibase + IB_ACTIVEWINDOW, 0);
    draw_frame(iw);
    post(iw, on ? IDCMP_ACTIVEWINDOW : IDCMP_INACTIVEWINDOW, 0, 0, 0);
}

static void activate(iwin_t *iw)
{
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i] != iw) set_active(wins[i], 0);
    set_active(iw, 1);
}

static uint32_t create_userport(void)
{
    /* exec CreateMsgPort() equivalent */
    uint32_t t = exec_this_task(), alloc = rd32(t + TC_SIGALLOC);
    int n;
    for (n = 31; n >= 16; n--) if (!(alloc & (1u << n))) break;
    if (n < 16) return 0;
    uint32_t p = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(t + TC_SIGALLOC, alloc | (1u << n));
    wr8(p + LN_TYPE, NT_MSGPORT);
    wr8(p + MP_SIGBIT, (uint32_t)n);
    wr32(p + MP_SIGTASK, t);
    list_init(p + MP_MSGLIST);
    return p;
}

static void delete_port(uint32_t p)
{
    uint32_t t = exec_this_task();
    int n = rd8(p + MP_SIGBIT) & 31;
    if (rd8(p + MP_FLAGS) == 0) wr32(t + TC_SIGALLOC, rd32(t + TC_SIGALLOC) & ~(1u << n));
    mem_free(p, 34);
}

/* a SuperBitMap window: copy its BitMap into the inner area */
static void super_refresh(iwin_t *iw)
{
    int ox, oy;
    win_origin(iw, &ox, &oy);
    gfx_bitmap_to_canvas(iw->superbm, iw->cv, ox + iw->bl, oy + iw->bt, iw->w - iw->bl - iw->br, iw->h - iw->bt - iw->bb);
    iw->sbm_last = now_ms();
    if (iw->layered) iw->scr->zdirty = 1;
}

NATIVE(i_OpenWindowTagList)
{
    uint32_t nw = A(0), tags = A(1);
    int x = 0, y = 0, w = 0, h = 0, innerw = 0, innerh = 0;
    uint32_t idcmp = 0, flags = 0, gadgets = 0, title = 0, scrp = 0, stitle = 0, superbm = 0, zoom = 0, backfill = 0;
    int detail = 0, block = 1, minw = 0, minh = 0, maxw = 0, maxh = 0, custom = 0;
    if (nw) {
        x = (int16_t)rd16(nw); y = (int16_t)rd16(nw + 2);
        w = (int16_t)rd16(nw + 4); h = (int16_t)rd16(nw + 6);
        detail = rd8(nw + 8); block = rd8(nw + 9);
        idcmp = rd32(nw + 10); flags = rd32(nw + 14);
        gadgets = rd32(nw + 18); title = rd32(nw + 26);
        minw = (int16_t)rd16(nw + 38); minh = (int16_t)rd16(nw + 40);
        maxw = rd16(nw + 42); maxh = rd16(nw + 44);
        if ((rd16(nw + 46) & 0xF) == CUSTOMSCREEN) { scrp = rd32(nw + 30); custom = 1; }
        if (flags & 0x80) superbm = rd32(nw + 34);         /* WFLG_SUPER_BITMAP: nw_BitMap */
        if (flags & WFLG_NW_EXTENDED) tags = rd32(nw + 48);
        if (!A(1) && !(flags & WFLG_NW_EXTENDED)) tags = 0;
    }
    if (A(1)) tags = A(1);
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4), bit = 0;
        switch (rd32(t)) {
        case 0x80000064: x = (int)v; break;                  /* WA_Left */
        case 0x80000065: y = (int)v; break;                  /* WA_Top */
        case 0x80000066: w = (int)v; break;                  /* WA_Width */
        case 0x80000067: h = (int)v; break;                  /* WA_Height */
        case 0x80000068: detail = (int)v; break;
        case 0x80000069: block = (int)v; break;
        case 0x8000006A: idcmp = v; break;                   /* WA_IDCMP */
        case 0x8000006B: flags = v; break;                   /* WA_Flags */
        case 0x8000006C: gadgets = v; break;                 /* WA_Gadgets */
        case 0x8000006E: title = v; break;                   /* WA_Title */
        case 0x8000006F: stitle = v; break;                  /* WA_ScreenTitle */
        case 0x80000070: scrp = v; custom = v != 0; break;   /* WA_CustomScreen */
        case 0x80000071: superbm = v; break;                 /* WA_SuperBitMap */
        case 0x80000072: minw = (int)v; break;
        case 0x80000073: minh = (int)v; break;
        case 0x80000074: maxw = (int)v; break;
        case 0x80000075: maxh = (int)v; break;
        case 0x80000076: innerw = (int)v; break;             /* WA_InnerWidth */
        case 0x80000077: innerh = (int)v; break;             /* WA_InnerHeight */
        case 0x80000079: if (v && find_screen(v) && !find_screen(v)->is_wb) { scrp = v; custom = 1; } break;  /* WA_PubScreen */
        case 0x80000081: bit = WFLG_SIZEGADGET; break;
        case 0x80000082: bit = WFLG_DRAGBAR; break;
        case 0x80000083: bit = WFLG_DEPTHGADGET; break;
        case 0x80000084: bit = WFLG_CLOSEGADGET; break;
        case 0x80000085: bit = WFLG_BACKDROP; break;
        case 0x80000086: bit = WFLG_REPORTMOUSE; break;
        case 0x80000088: bit = WFLG_BORDERLESS; break;
        case 0x80000089: bit = WFLG_ACTIVATE; break;
        case 0x8000008A: bit = WFLG_RMBTRAP; break;
        case 0x80000087: bit = 0x00020000u; break;           /* WA_NoCareRefresh */
        case 0x8000008C: if (v) flags = (flags & ~0xC0u) | 0x40u; break;   /* WA_SimpleRefresh */
        case 0x8000008D: if (v) flags &= ~0xC0u; break;      /* WA_SmartRefresh */
        case 0x8000008E: bit = WFLG_SIZEBRIGHT; break;       /* WA_SizeBRight */
        case 0x8000008F: bit = WFLG_SIZEBBOTTOM; break;      /* WA_SizeBBottom */
        case 0x80000091: bit = WFLG_GIMMEZEROZERO; break;
        case 0x80000093: bit = WFLG_NEWLOOKMENUS; break;     /* WA_NewLookMenus */
        case 0x8000007D: zoom = v; break;                    /* WA_Zoom: 4 WORDs */
        case 0x8000007F: backfill = v; break;                /* WA_BackFill: a hook */
        }
        if (bit) flags = v ? flags | bit : flags & ~bit;
    }
    wb_init();
    gscreen_t *s = custom && find_screen(scrp) ? find_screen(scrp) : &wb;
    int si;
    for (si = 0; si < MAXWIN; si++) if (!wins[si]) break;
    if (si == MAXWIN) { D(0) = 0; return 0; }

    iwin_t *iw = calloc(1, sizeof *iw);
    iw->scr = s;
    if (flags & WFLG_BORDERLESS) iw->bl = iw->bt = iw->br = iw->bb = 0;
    else {
        iw->bl = 4; iw->br = 4; iw->bb = 2;
        iw->bt = (title || (flags & (WFLG_DRAGBAR | WFLG_CLOSEGADGET | WFLG_DEPTHGADGET))) ? 11 : 2;
        if (flags & WFLG_SIZEGADGET) {
            if (flags & WFLG_SIZEBBOTTOM) iw->bb = 10;
            if ((flags & WFLG_SIZEBRIGHT) || !(flags & WFLG_SIZEBBOTTOM)) iw->br = 18;
        }
    }
    if (innerw) w = innerw + iw->bl + iw->br;
    if (innerh) h = innerh + iw->bt + iw->bb;
    if (w <= 0) w = s->w - x;
    if (h <= 0) h = s->h - y;
    if (!s->is_wb) {                                    /* stay inside the custom screen */
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        if (w > s->w) w = s->w;
        if (h > s->h) h = s->h;
        if (x + w > s->w) x = s->w - w;
        if (y + h > s->h) y = s->h - h;
    }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    iw->x = x; iw->y = y; iw->w = w; iw->h = h;

    uint32_t win = mem_alloc(W_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    iw->win = win;
    iw->rp = mem_alloc(RP_SIZE, MEMF_PUBLIC);
    iw->layer = mem_alloc(160, MEMF_PUBLIC | MEMF_CLEAR);
    gfx_init_rastport(iw->rp);
    wr32(iw->rp + RP_LAYER, iw->layer);
    wr32(iw->rp + RP_BITMAP, s->guest + S_BITMAP);
    if (flags & WFLG_GIMMEZEROZERO) {
        iw->brp = mem_alloc(RP_SIZE, MEMF_PUBLIC);
        gfx_init_rastport(iw->brp);
        wr32(iw->brp + RP_BITMAP, s->guest + S_BITMAP);
        wr32(win + W_BORDERRPORT, iw->brp);
    }
    set_geometry(iw);
    wr16(win + W_MINWIDTH, (uint32_t)(minw ? minw : w));
    wr16(win + W_MINHEIGHT, (uint32_t)(minh ? minh : h));
    wr16(win + W_MAXWIDTH, (uint32_t)(maxw ? maxw : w));
    wr16(win + W_MAXHEIGHT, (uint32_t)(maxh ? maxh : h));
    /* the zoom gadget: WA_Zoom gives its other box; a window that can be sized
       and moved to the back gets one anyway, its other box the smallest size */
    if (!(flags & WFLG_BORDERLESS) && ((zoom && mem_valid(zoom, 8)) ||
        (flags & (WFLG_SIZEGADGET | WFLG_DEPTHGADGET)) == (WFLG_SIZEGADGET | WFLG_DEPTHGADGET))) {
        flags |= WFLG_HASZOOM;
        iw->has_zoom = 1;
        if (zoom && mem_valid(zoom, 8))
            for (int k = 0; k < 4; k++) iw->zoom[k] = (int16_t)rd16(zoom + 2 * (uint32_t)k);
        else {
            iw->zoom[0] = x; iw->zoom[1] = y;
            iw->zoom[2] = minw > 0 ? minw : 80; iw->zoom[3] = minh > 0 ? minh : iw->bt + iw->bb + 10;
        }
    }
    wr32(win + W_FLAGS, flags & ~WFLG_WINDOWACTIVE);
    wr32(win + W_TITLE, title);
    wr32(win + W_SCREENTITLE, stitle);
    wr32(win + W_WSCREEN, s->guest);
    wr32(win + W_RPORT, iw->rp);
    wr8(win + W_BORDERLEFT, (uint32_t)iw->bl);
    wr8(win + W_BORDERTOP, (uint32_t)iw->bt);
    wr8(win + W_BORDERRIGHT, (uint32_t)iw->br);
    wr8(win + W_BORDERBOTTOM, (uint32_t)iw->bb);
    wr32(win + W_FIRSTGADGET, gadgets);
    wr32(win + W_IDCMPFLAGS, idcmp);
    wr8(win + W_DETAILPEN, (uint32_t)detail);
    wr8(win + W_BLOCKPEN, (uint32_t)block);
    wr32(win + W_WLAYER, iw->layer);
    wr32(win + W_IFONT, gfx_default_font());
    iw->wport = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    wr8(iw->wport + LN_TYPE, NT_MSGPORT);
    wr8(iw->wport + MP_FLAGS, 2);                       /* PA_IGNORE */
    list_init(iw->wport + MP_MSGLIST);
    wr32(win + W_WINDOWPORT, iw->wport);
    if (idcmp) {
        uint32_t up = create_userport();
        wr32(win + W_USERPORT, up);
        iw->our_userport = up != 0;
    }

    if (s->is_wb) {
        iw->own = 1;
        iw->cv = canvas_new(w, h, s);
        char *t = guest_title(title);
        /* no host frame: the Amiga one moves and sizes it (AMI68X_HOSTFRAME=1: the host's frame) */
        static int hostframe = -1;
        if (hostframe < 0) hostframe = getenv("AMI68X_HOSTFRAME") && *getenv("AMI68X_HOSTFRAME") == '1';
        iw->cv->disp = disp_open(*t ? t : "Amiga", x + 16, y + 16, w, h,
                                 hostframe ? ((flags & WFLG_SIZEGADGET) ? DISP_RESIZABLE : 0) : DISP_BORDERLESS);
        free(t);
        if (!iw->cv->disp) {
            canvas_free(iw->cv);
            if (iw->our_userport) delete_port(rd32(win + W_USERPORT));
            mem_free(iw->wport, 34); mem_free(iw->rp, RP_SIZE); mem_free(iw->layer, 160);
            if (iw->brp) mem_free(iw->brp, RP_SIZE);
            mem_free(win, W_SIZE);
            free(iw);
            D(0) = 0;
            return 0;
        }
    } else {
        iw->cv = canvas_new(w, h, s);
        iw->layered = 1;
        s->zdirty = 1;
    }
    int ox, oy;
    win_origin(iw, &ox, &oy);
    cv_fill(iw->cv, ox, oy, ox + w - 1, oy + h - 1, pen(s, P_BACKGROUND));
    bind_rps(iw);
    iw->wbroot = wb_root_open(iw);
    if (backfill > 1 && mem_valid(backfill, 20)) {
        iw->backfill = backfill;
        wr32(iw->layer + 118, backfill);                 /* Layer.BackFill */
        win_backfill(iw, iw->bl, iw->bt, w - iw->br - 1, h - iw->bb - 1);   /* the frame is drawn over the rest */
    }
    if (superbm && mem_valid(superbm, 40)) {             /* drawing goes to the BitMap, which the window shows */
        iw->superbm = superbm;
        gfx_unbind(iw->rp);
        wr32(iw->rp + RP_BITMAP, superbm);
        super_refresh(iw);
    }
    iw->serial = ++win_serial;
    iw->fresh = !(flags & 0x20000);                  /* not WFLG_NOCAREREFRESH */
    wins[si] = iw;
    /* link into the screen's window list */
    wr32(win + W_NEXTWINDOW, rd32(s->guest + S_FIRSTWINDOW));
    wr32(s->guest + S_FIRSTWINDOW, win);
    if (!t0_ms) t0_ms = now_ms();
    update_pump();
    draw_frame(iw);
    if (flags & WFLG_ACTIVATE) activate(iw);
    gfx_present_all();
    D(0) = win;
    return 0;
}

NATIVE(i_OpenWindow) { A(1) = 0; return i_OpenWindowTagList(c); }

static void remove_window_msgs(uint32_t port, uint32_t win)
{
    for (uint32_t n = rd32(port + MP_MSGLIST); rd32(n + LN_SUCC);) {
        uint32_t next = rd32(n + LN_SUCC);
        if (rd16(n + MN_LENGTH) == IM_SIZE && rd32(n + IM_IDCMPWINDOW) == win) { list_remove(n); msg_release(n); }
        n = next;
    }
}

NATIVE(i_CloseWindow)
{
    iwin_t *iw = find_win(A(0));
    if (!iw) return 0;
    if (ms.iw == iw) menu_cancel();
    con_window_closing(iw);
    uint32_t win = iw->win, up = rd32(win + W_USERPORT);
    reclaim();
    if (up) remove_window_msgs(up, win);
    if (iw->our_userport && up) delete_port(up);
    mem_free(iw->wport, 34);
    char name[32];
    snprintf(name, sizeof name, "window%d", iw->serial);
    if (iw->own) snapshot(iw->cv, name);
    gfx_unbind(iw->rp);
    if (iw->brp) gfx_unbind(iw->brp);
    if (iw->own) { disp_close(iw->cv->disp); canvas_free(iw->cv); }
    if (iw->layered) { iw->scr->zdirty = 1; canvas_free(iw->cv); iw->cv = NULL; }
    /* unlink from the screen */
    uint32_t sp = iw->scr->guest + S_FIRSTWINDOW;
    for (uint32_t w = rd32(sp), prev = 0; w; prev = w, w = rd32(w + W_NEXTWINDOW)) {
        if (w != win) continue;
        if (prev) wr32(prev + W_NEXTWINDOW, rd32(w + W_NEXTWINDOW)); else wr32(sp, rd32(w + W_NEXTWINDOW));
        break;
    }
    if (ibase && rd32(ibase + IB_ACTIVEWINDOW) == win) wr32(ibase + IB_ACTIVEWINDOW, 0);
    mem_free(iw->rp, RP_SIZE);
    if (iw->brp) mem_free(iw->brp, RP_SIZE);
    gfx_forget_layer(iw->layer);
    mem_free(iw->layer, 160);
    mem_free(win, W_SIZE);
    for (int i = 0; i < MAXWIN; i++) if (wins[i] == iw) wins[i] = NULL;
    free(iw);
    update_pump();
    return 0;
}

NATIVE(i_ModifyIDCMP)
{
    iwin_t *iw = find_win(A(0));
    if (!iw) { D(0) = 0; return 0; }
    uint32_t win = iw->win, up = rd32(win + W_USERPORT);
    if (D(0) && !up) { wr32(win + W_USERPORT, create_userport()); iw->our_userport = 1; }
    if (!D(0) && up && iw->our_userport) {
        remove_window_msgs(up, win);
        delete_port(up);
        wr32(win + W_USERPORT, 0);
        iw->our_userport = 0;
    }
    wr32(win + W_IDCMPFLAGS, D(0));
    D(0) = DOSTRUE;
    return 0;
}

/* a newly opened window gets one IDCMP_REFRESHWINDOW, like a damaged layer on the
 * Amiga: from the input loop, so a ModifyIDCMP() right after OpenWindow() counts */
static void fresh_refresh(void)
{
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *iw = wins[i];
        if (!iw || !iw->fresh) continue;
        iw->fresh = 0;
        gfx_damage(iw->layer, 0, 0, iw->w - 1, iw->h - 1);   /* a new layer is all damage */
        post(iw, IDCMP_REFRESHWINDOW, 0, 0, 0);
    }
}

NATIVE(i_SetWindowTitles)
{
    iwin_t *iw = find_win(A(0));
    if (!iw) return 0;
    if (A(1) != 0xFFFFFFFFu) {
        wr32(iw->win + W_TITLE, A(1));
        char *t = guest_title(A(1));
        if (iw->own) disp_title(iw->cv->disp, t);
        free(t);
    }
    if (A(2) != 0xFFFFFFFFu) wr32(iw->win + W_SCREENTITLE, A(2));
    draw_frame(iw);
    gfx_after_draw();
    return 0;
}

NATIVE(i_RefreshWindowFrame) { iwin_t *iw = find_win(A(0)); if (iw) { draw_frame(iw); gfx_after_draw(); } return 0; }
NATIVE(i_ActivateWindow) { iwin_t *iw = find_win(A(0)); if (iw) { activate(iw); if (iw->own) disp_raise(iw->cv->disp); } return 0; }
NATIVE(i_WindowToFront)
{
    iwin_t *iw = find_win(A(0));
    if (iw && iw->own) disp_raise(iw->cv->disp);
    if (iw && iw->layered) restack(iw, 1);
    return 0;
}

NATIVE(i_WindowToBack) { iwin_t *iw = find_win(A(0)); if (iw && iw->layered) restack(iw, 0); return 0; }

NATIVE(i_MoveWindowInFrontOf)
{
    iwin_t *iw = find_win(A(0)), *other = find_win(A(1));
    if (!iw || !other || !iw->layered || other->scr != iw->scr) return 0;
    for (int i = 0; i < MAXWIN; i++)                    /* make room above 'other' */
        if (wins[i] && wins[i] != iw && wins[i]->serial > other->serial) wins[i]->serial++;
    iw->serial = other->serial + 1;
    win_serial++;
    iw->scr->zdirty = 1;
    return 0;
}
NATIVE(i_Nop) { return 0; }
NATIVE(i_Zero) { D(0) = 0; return 0; }
NATIVE(i_True) { D(0) = DOSTRUE; return 0; }

/* windows on custom screens: keep them on the screen, restack them */
static void clamp_layered(iwin_t *iw)
{
    gscreen_t *s = iw->scr;
    if (iw->x + iw->w > s->w) iw->x = s->w - iw->w;
    if (iw->y + iw->h > s->h) iw->y = s->h - iw->h;
    if (iw->x < 0) iw->x = 0;
    if (iw->y < 0) iw->y = 0;
    s->zdirty = 1;
}

static int is_backdrop(iwin_t *iw) { return (rd32(iw->win + W_FLAGS) & WFLG_BACKDROP) != 0; }

static void restack(iwin_t *iw, int front)
{
    if (front) iw->serial = ++win_serial;
    else {
        int lo = iw->serial;
        for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->scr == iw->scr && wins[i]->serial < lo) lo = wins[i]->serial;
        iw->serial = lo - 1;
    }
    iw->scr->zdirty = 1;
}

/* the top non-backdrop window of a screen? */
static int is_frontmost(iwin_t *iw)
{
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i] && wins[i] != iw && wins[i]->scr == iw->scr && !is_backdrop(wins[i]) && wins[i]->serial > iw->serial) return 0;
    return 1;
}

static void resize_window(iwin_t *iw, int w, int h, int from_host)
{
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    if (w == iw->w && h == iw->h) return;
    int oldw = iw->w, oldh = iw->h;
    /* gadgets placed relative to the right or bottom edge move: their old boxes
       are erased, as Intuition does (the arrows stick out of the border by a pixel) */
    int old[32][4], nold = 0;
    for (uint32_t g = rd32(iw->win + W_FIRSTGADGET); g && mem_valid(g, 44) && nold < 32; g = rd32(g + G_NEXT))
        if (rd16(g + G_FLAGS) & 0x78) {
            gad_box(iw, g, &old[nold][0], &old[nold][1], &old[nold][2], &old[nold][3]);
            nold++;
        }
    iw->w = w; iw->h = h;
    if (iw->own || iw->layered) {
        canvas_resize(iw->cv, w, h);
        for (int i = 0; i < nold; i++)
            if (old[i][2] > 0 && old[i][3] > 0) {
                cv_fill(iw->cv, old[i][0], old[i][1], old[i][0] + old[i][2] - 1, old[i][1] + old[i][3] - 1, pen(iw->scr, P_BACKGROUND));
                gfx_damage(iw->layer, old[i][0], old[i][1], old[i][0] + old[i][2] - 1, old[i][1] + old[i][3] - 1);
            }
        /* what the old borders covered and what is new must be drawn again
           (IDCMP_REFRESHWINDOW, between BeginRefresh and EndRefresh) */
        if (w > oldw) gfx_damage(iw->layer, oldw - iw->br, 0, w - 1, h - 1);
        if (h > oldh) gfx_damage(iw->layer, 0, oldh - iw->bb, w - 1, h - 1);
        if (iw->own && !from_host) disp_resize(iw->cv->disp, w, h);
        if (iw->layered) iw->scr->zdirty = 1;
        /* new areas get the background pen; the old frame is redrawn */
        if (w > oldw) cv_fill(iw->cv, oldw - iw->br, 0, w - 1, h - 1, pen(iw->scr, P_BACKGROUND));
        if (h > oldh) cv_fill(iw->cv, 0, oldh - iw->bb, w - 1, h - 1, pen(iw->scr, P_BACKGROUND));
    }
    set_geometry(iw);
    bind_rps(iw);
    if (wall.rgb && wb_root_win(iw) && (iw->own || iw->layered)) {   /* scaled again: all of it */
        wall_draw(iw, 0, 0, w - 1, h - 1);
        gfx_damage(iw->layer, 0, 0, w - 1, h - 1);
    } else if (iw->backfill && (iw->own || iw->layered)) {     /* the new areas, through the layer's hook */
        if (w > oldw) win_backfill(iw, oldw - iw->br, 0, w - 1, h - 1);
        if (h > oldh) win_backfill(iw, 0, oldh - iw->bb, w - 1, h - 1);
        for (int i = 0; i < nold; i++)
            if (old[i][2] > 0 && old[i][3] > 0) win_backfill(iw, old[i][0], old[i][1], old[i][0] + old[i][2] - 1, old[i][1] + old[i][3] - 1);
    }
    draw_frame(iw);
    if (con_of(iw)) con_resized(con_of(iw));
    post(iw, IDCMP_NEWSIZE, 0, 0, 0);
    post(iw, IDCMP_CHANGEWINDOW, 0, 0, 0);
    post(iw, IDCMP_REFRESHWINDOW, 0, 0, 0);
}

/* BeginRefresh/EndRefresh: drawing is kept to the layer's damage (gfx.c) */
NATIVE(i_BeginRefresh) { iwin_t *iw = find_win(A(0)); if (iw) gfx_begin_update(iw->layer); return 0; }
NATIVE(i_EndRefresh) { iwin_t *iw = find_win(A(0)); if (iw) gfx_end_update(iw->layer, (int)D(0)); return 0; }

NATIVE(i_SizeWindow) { iwin_t *iw = find_win(A(0)); if (iw) resize_window(iw, iw->w + (int16_t)D(0), iw->h + (int16_t)D(1), 0); return 0; }

NATIVE(i_MoveWindow)
{
    iwin_t *iw = find_win(A(0));
    if (!iw) return 0;
    iw->x += (int16_t)D(0);
    iw->y += (int16_t)D(1);
    if (iw->own) disp_move(iw->cv->disp, iw->x + 16, iw->y + 16);
    if (iw->layered) clamp_layered(iw);
    set_geometry(iw);
    bind_rps(iw);
    post(iw, IDCMP_CHANGEWINDOW, 0, 0, 0);
    return 0;
}

NATIVE(i_ChangeWindowBox)
{
    iwin_t *iw = find_win(A(0));
    if (!iw) return 0;
    iw->x = (int16_t)D(0);
    iw->y = (int16_t)D(1);
    if (iw->own) disp_move(iw->cv->disp, iw->x + 16, iw->y + 16);
    resize_window(iw, (int16_t)D(2), (int16_t)D(3), 0);
    if (iw->layered) clamp_layered(iw);
    set_geometry(iw);
    bind_rps(iw);
    return 0;
}

/* the zoom gadget (ZipWindow): the window takes its other box, which keeps the
   one it had; a zoom box at -1,-1 changes only the size */
static void zip_window(iwin_t *iw)
{
    int nx = iw->zoom[0], ny = iw->zoom[1], nw = iw->zoom[2], nh = iw->zoom[3];
    iw->zoom[0] = iw->x; iw->zoom[1] = iw->y; iw->zoom[2] = iw->w; iw->zoom[3] = iw->h;
    if (nx == -1 && ny == -1) { nx = iw->x; ny = iw->y; }
    if (nw < 8) nw = iw->w;
    if (nh < 8) nh = iw->h;
    int maxw = rd16(iw->win + W_MAXWIDTH), maxh = rd16(iw->win + W_MAXHEIGHT);
    if (maxw && maxw != 0xFFFF && nw > maxw) nw = maxw;
    if (maxh && maxh != 0xFFFF && nh > maxh) nh = maxh;
    iw->x = nx; iw->y = ny;
    if (iw->own) disp_move(iw->cv->disp, iw->x + 16, iw->y + 16);
    if (iw->layered) clamp_layered(iw);
    resize_window(iw, nw, nh, 0);
    set_geometry(iw);
    bind_rps(iw);
    post(iw, IDCMP_CHANGEWINDOW, 0, 0, 0);
}

NATIVE(i_ZipWindow) { iwin_t *iw = find_win(A(0)); if (iw && iw->has_zoom) zip_window(iw); return 0; }

/* WindowLimits: 0 leaves a limit as it is; a minimum over the window's size
 * now, or a maximum under it, is ignored, and the answer is FALSE (MUI then
 * makes the window larger itself) */
NATIVE(i_WindowLimits)
{
    uint32_t w = A(0), v[4] = { D(0) & 0xFFFF, D(1) & 0xFFFF, D(2) & 0xFFFF, D(3) & 0xFFFF };
    uint32_t cw = rd16(w + W_WIDTH), ch = rd16(w + W_HEIGHT);
    int ok = 1;
    if (v[0]) { if (v[0] <= cw) wr16(w + W_MINWIDTH, v[0]); else ok = 0; }
    if (v[1]) { if (v[1] <= ch) wr16(w + W_MINHEIGHT, v[1]); else ok = 0; }
    if (v[2]) { if (v[2] >= cw) wr16(w + W_MAXWIDTH, v[2]); else ok = 0; }
    if (v[3]) { if (v[3] >= ch) wr16(w + W_MAXHEIGHT, v[3]); else ok = 0; }
    D(0) = ok ? DOSTRUE : 0;
    return 0;
}

NATIVE(i_ReportMouse)
{
    uint32_t w = A(0), fl = rd32(w + W_FLAGS);
    wr32(w + W_FLAGS, D(0) & 0xFFFF ? fl | WFLG_REPORTMOUSE : fl & ~WFLG_REPORTMOUSE);
    return 0;
}

NATIVE(i_SetMenuStrip) { wr32(A(0) + W_MENUSTRIP, A(1)); D(0) = DOSTRUE; return 0; }
NATIVE(i_ClearMenuStrip) { wr32(A(0) + W_MENUSTRIP, 0); return 0; }
NATIVE(i_ResetMenuStrip) { wr32(A(0) + W_MENUSTRIP, A(1)); D(0) = DOSTRUE; return 0; }

NATIVE(i_DisplayBeep) { disp_beep(); return 0; }

NATIVE(i_CurrentTime) { uint32_t s, us; amiga_time(&s, &us); wr32(A(0), s); wr32(A(1), us); return 0; }

#ifdef _WIN32
int win_dclick_ms(void);
#endif

/* the double-click time: the host's (what the user's hand is used to), at least 0.5 s */
static int64_t dclick_us(void)
{
    int ms = 500;
#ifdef _WIN32
    ms = win_dclick_ms();
#endif
    if (ms < 500) ms = 500;
    if (ms > 2000) ms = 2000;
    return (int64_t)ms * 1000;
}

NATIVE(i_DoubleClick)
{
    int64_t a = (int64_t)D(0) * 1000000 + D(1), b = (int64_t)D(2) * 1000000 + D(3);
    D(0) = (b - a >= 0 && b - a < dclick_us()) ? DOSTRUE : 0;
    return 0;
}

NATIVE(i_PrintIText) { print_itext(A(0), A(1), (int16_t)D(0), (int16_t)D(1)); gfx_after_draw(); return 0; }
NATIVE(i_DrawBorder) { draw_border(A(0), A(1), (int16_t)D(0), (int16_t)D(1)); gfx_after_draw(); return 0; }
NATIVE(i_DrawImage) { bo_draw_image(A(0), A(1), (int16_t)D(0), (int16_t)D(1), 0, 0); gfx_after_draw(); return 0; }

NATIVE(i_DrawImageState)
{
    bo_draw_image(A(0), A(1), (int16_t)D(0), (int16_t)D(1), (int)D(2), A(2));
    gfx_after_draw();
    return 0;
}

NATIVE(i_EraseImage)
{
    uint32_t img = A(1);
    if (img && (int16_t)rd16(img + 8) == -1) {
        uint32_t w[3] = { 0x204, A(0), ((uint32_t)(uint16_t)D(0) << 16) | (uint16_t)D(1) };   /* IM_ERASE */
        bo_do_n(img, 3, w);
        return 0;
    }
    int x = (int16_t)D(0) + (int16_t)rd16(img), y = (int16_t)D(1) + (int16_t)rd16(img + 2);
    gfx_rp_fill(A(0), x, y, x + (int16_t)rd16(img + 4) - 1, y + (int16_t)rd16(img + 6) - 1, 0, JAM2);
    return 0;
}

NATIVE(i_IntuiTextLength)
{
    uint32_t s = rd32(A(0) + 12), n = 0;
    while (s && n < 1024 && rd8(s + n)) n++;
    D(0) = s ? (uint32_t)gfx_text_width(itext_font(0, A(0)), H(s), (int)n) : 0;
    return 0;
}

/* gadget lists: guest address of the link field before position 'pos' */
static uint32_t gad_link(uint32_t head, int pos)
{
    uint32_t at = head;
    for (int i = 0; rd32(at) && (pos < 0 || i < pos); i++) at = rd32(at) + G_NEXT;
    return at;
}

/* AddGList(): into the window's list, or into a requester's (ReqGadget) */
static uint32_t add_glist(uint32_t win, uint32_t gad, int pos, int num, uint32_t req)
{
    uint32_t head = req ? req + RQ_GADGET : win + W_FIRSTGADGET;
    uint32_t at = gad_link(head, pos);
    uint32_t last = gad;
    for (int i = 1; (num < 0 || i < num) && rd32(last + G_NEXT); i++) last = rd32(last + G_NEXT);
    if (req) for (uint32_t g = gad;; g = rd32(g + G_NEXT)) { wr16(g + G_TYPE, rd16(g + G_TYPE) | GTYP_REQGADGET); if (g == last) break; }
    wr32(last + G_NEXT, rd32(at));
    wr32(at, gad);
    int idx = 0;
    for (uint32_t g = rd32(head); g && g != gad; g = rd32(g + G_NEXT)) idx++;
    return (uint32_t)idx;
}

NATIVE(i_AddGadget) { D(0) = add_glist(A(0), A(1), (int16_t)D(0), 1, 0); return 0; }
NATIVE(i_AddGList) { D(0) = add_glist(A(0), A(1), (int16_t)D(0), (int16_t)D(1), A(2) && mem_valid(A(2), 112) ? A(2) : 0); return 0; }

/* RemoveGList(): out of the window's list, or of the requester it is in */
static uint32_t remove_glist(uint32_t win, uint32_t gad, int num)
{
    uint32_t at = win + W_FIRSTGADGET;
    int idx = 0;
    while (rd32(at) && rd32(at) != gad) { at = rd32(at) + G_NEXT; idx++; }
    for (uint32_t req = rd32(win + W_FIRSTREQUEST); !rd32(at) && req; req = rd32(req)) {
        at = req + RQ_GADGET; idx = 0;
        while (rd32(at) && rd32(at) != gad) { at = rd32(at) + G_NEXT; idx++; }
    }
    if (!rd32(at)) return (uint32_t)-1;
    uint32_t last = gad;
    for (int i = 1; (num < 0 || i < num) && rd32(last + G_NEXT); i++) last = rd32(last + G_NEXT);
    wr32(at, rd32(last + G_NEXT));
    wr32(last + G_NEXT, 0);
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->win == win && wins[i]->strgad == gad) wins[i]->strgad = 0;
    return (uint32_t)idx;
}

NATIVE(i_RemoveGadget) { D(0) = remove_glist(A(0), A(1), 1); return 0; }
NATIVE(i_RemoveGList) { D(0) = remove_glist(A(0), A(1), (int16_t)D(0)); return 0; }

NATIVE(i_RefreshGList)
{
    iwin_t *iw = find_win(A(1));
    if (iw) render_gadgets(iw, A(0), (int16_t)D(0));
    gfx_after_draw();
    return 0;
}

NATIVE(i_RefreshGadgets) { D(0) = 0xFFFF; return i_RefreshGList(c); }

static void on_off(cpu_t *c, int off)
{
    uint32_t g = A(0);
    uint32_t fl = rd16(g + G_FLAGS);
    wr16(g + G_FLAGS, off ? fl | 0x100 : fl & ~0x100u);
    iwin_t *iw = find_win(A(1));
    if (iw) { if (!off) draw_frame(iw); else render_gadget(iw, g); gfx_after_draw(); }
}

NATIVE(i_OnGadget)  { on_off(c, 0); return 0; }
NATIVE(i_OffGadget) { on_off(c, 1); return 0; }

NATIVE(i_ActivateGadget)
{
    iwin_t *iw = find_win(A(1));
    if (iw && (rd16(A(0) + G_TYPE) & 7) == 4) { iw->strgad = A(0); render_gadget(iw, A(0)); D(0) = DOSTRUE; }
    else D(0) = 0;
    return 0;
}

NATIVE(i_NewModifyProp)
{
    uint32_t pi = rd32(A(0) + G_SPECIAL);
    if (pi) { wr16(pi, D(0)); wr16(pi + 2, D(1)); wr16(pi + 4, D(2)); wr16(pi + 6, D(3)); wr16(pi + 8, D(4)); }
    iwin_t *iw = A(1) ? find_win(A(1)) : NULL;
    if (iw) { render_gadget(iw, A(0)); gfx_after_draw(); }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Requesters                                                          */

typedef struct { char *buf; size_t n, cap; } sbuf_t;
static void sb_put(void *ctx, int ch)
{
    sbuf_t *b = ctx;
    if (!ch) return;
    if (b->n + 2 > b->cap) { b->cap = b->cap ? b->cap * 2 : 256; b->buf = realloc(b->buf, b->cap); }
    b->buf[b->n++] = (char)ch;
    b->buf[b->n] = 0;
}

static int ask(const char *title, const char *text, char **btn, int n)
{
    int idx = disp_message_box(title, text, (const char **)btn, n);
    if (idx < 0) {
        /* no message box (headless): show it on the terminal */
        dos_flush_all();
        fprintf(stderr, "\n[%s]\n%s\n", title, text);
        for (int i = 0; i < n; i++) fprintf(stderr, "%s%s", i ? " | " : "  [", btn[i]);
        const char *a = getenv("AMI68X_REQUEST");
        idx = a ? atoi(a) : 0;
        if (idx < 0 || idx >= n) idx = 0;
        fprintf(stderr, "]  -> %s\n", btn[idx]);
    }
    return idx;
}

static uint32_t easy_request(uint32_t es, uint32_t args);

NATIVE(i_EasyRequestArgs) { D(0) = easy_request(A(1), A(3)); return 0; }

static uint32_t easy_request(uint32_t es, uint32_t args)
{
    sbuf_t text = { 0 }, gads = { 0 };
    sb_put(&text, ' '); text.n = 0; text.buf[0] = 0;
    sb_put(&gads, ' '); gads.n = 0; gads.buf[0] = 0;
    uint32_t next = raw_do_fmt(rd32(es + 12), args, sb_put, &text);
    raw_do_fmt(rd32(es + 16), next, sb_put, &gads);
    char *title = rd32(es + 8) ? host_str(rd32(es + 8)) : strdup("System Request");
    char *btn[8];
    int n = 0;
    for (char *p = gads.buf, *save = NULL, *t = strtok_r(p, "|", &save); t && n < 8; t = strtok_r(NULL, "|", &save)) btn[n++] = t;
    if (!n) { btn[0] = (char *)"OK"; n = 1; }
    int idx = ask(title, text.buf, btn, n);
    free(title); free(text.buf); free(gads.buf);
    return idx == n - 1 ? 0 : (uint32_t)(idx + 1);   /* rightmost gadget = 0 */
}

/* BuildEasyRequestArgs / BuildSysRequest: the requester is a message box of
 * the host, answered before these return; the "window" they give is a
 * stand-in that SysReqHandler reads the answer from and FreeSysRequest
 * drops. A program that loops on SysReqHandler gets the answer at once. */
#define W_SIZE_STANDIN 160                        /* a zeroed struct Window */
static struct { uint32_t win, answer; } sysreqs[8];

static uint32_t sysreq_new(uint32_t answer)
{
    for (int i = 0; i < 8; i++)
        if (!sysreqs[i].win) {
            sysreqs[i].win = mem_alloc(W_SIZE_STANDIN, MEMF_PUBLIC | MEMF_CLEAR);
            sysreqs[i].answer = answer;
            return sysreqs[i].win;
        }
    return answer ? 1 : 0;                        /* no room: TRUE or FALSE, as Intuition may return */
}

NATIVE(i_BuildEasyRequestArgs) { D(0) = sysreq_new(easy_request(A(1), A(3))); return 0; }

NATIVE(i_SysReqHandler)
{
    D(0) = A(0) <= 1 ? A(0) : (uint32_t)-2;        /* -2: no answer yet */
    for (int i = 0; i < 8; i++) if (A(0) > 1 && sysreqs[i].win == A(0)) D(0) = sysreqs[i].answer;
    if (A(1) && D(0) != (uint32_t)-2) wr32(A(1), 0);
    return 0;
}

NATIVE(i_FreeSysRequest)
{
    for (int i = 0; i < 8; i++)
        if (A(0) > 1 && sysreqs[i].win == A(0)) { mem_free(sysreqs[i].win, W_SIZE_STANDIN); sysreqs[i].win = 0; }
    return 0;
}

static uint32_t auto_request(uint32_t body, uint32_t pos_it, uint32_t neg_it);

NATIVE(i_AutoRequest) { D(0) = auto_request(A(1), A(2), A(3)); return 0; }
NATIVE(i_BuildSysRequest) { D(0) = sysreq_new(auto_request(A(1), A(2), A(3))); return 0; }

static uint32_t auto_request(uint32_t body, uint32_t pos_it, uint32_t neg_it)
{
    sbuf_t text = { 0 };
    sb_put(&text, ' '); text.n = 0; text.buf[0] = 0;
    for (uint32_t it = body; it; it = rd32(it + 16)) {
        char *s = host_str(rd32(it + 12));
        for (char *p = s; *p; p++) sb_put(&text, (unsigned char)*p);
        sb_put(&text, '\n');
        free(s);
    }
    char *pos = pos_it ? host_str(rd32(pos_it + 12)) : NULL, *neg = neg_it ? host_str(rd32(neg_it + 12)) : strdup("Cancel");
    char *btn[2];
    int n = 0;
    if (pos) btn[n++] = pos;
    btn[n++] = neg;
    int idx = ask("System Request", text.buf, btn, n);
    free(pos); free(neg); free(text.buf);
    return (pos && idx == 0) ? 1 : 0;
}

/* ------------------------------------------------------------------ */
/* Menus                                                               */
/*                                                                     */
/* While the right button is held, the menu bar, the open menu and its */
/* submenu are drawn over the window (or custom screen); the pixels    */
/* underneath are saved and restored afterwards.  Releasing over an    */
/* item sends IDCMP_MENUPICK with the standard menu/item/sub number.   */

#define MN_NEXT 0
#define MN_LEFT 4
#define MN_WIDTH 8
#define MN_FLAGS 12
#define MN_NAME 14
#define MN_FIRSTITEM 18
#define MI_NEXT 0
#define MI_LEFT 4
#define MI_TOP 6
#define MI_WIDTH 8
#define MI_HEIGHT 10
#define MI_FLAGS 12
#define MI_MUTEX 14
#define MI_FILL 18
#define MI_SELFILL 22
#define MI_COMMAND 26
#define MI_SUBITEM 28
#define MI_NEXTSELECT 32

#define CHECKIT 0x0001
#define ITEMTEXT 0x0002
#define COMMSEQ 0x0004
#define MENUTOGGLE 0x0008
#define ITEMENABLED 0x0010
#define HIGHFLAGS 0x00C0
#define HIGHCOMP 0x0040
#define HIGHBOX 0x0080
#define HIGHNONE 0x00C0
#define CHECKED 0x0100
#define MENUENABLED 0x0001
#define MENUNULL 0xFFFF
#define MENU_BAR 11            /* bar height including the trim line */

static uint32_t scratch_rp;     /* RastPort bound to the canvas being drawn */

static uint32_t nth(uint32_t first, int n)
{
    uint32_t p = first;
    for (int i = 0; p && i < n; i++) p = rd32(p);   /* Next is at offset 0 in Menu and MenuItem */
    return p;
}

static void menu_base(uint32_t menu, int *bx, int *by);
static void sub_base(uint32_t menu, uint32_t item, int *sx, int *sy);
static void menu_begin_at(iwin_t *iw, int x, int y, int keys);

static void item_pos(uint32_t menu, uint32_t item, int *x, int *y)
{
    int bx, by;
    menu_base(menu, &bx, &by);
    *x = bx + (int16_t)rd16(item + MI_LEFT);
    *y = by + (int16_t)rd16(item + MI_TOP);
}

/* bounding box of a list of items placed relative to (bx, by) */
static void list_box(uint32_t first, int bx, int by, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = *y0 = 32767; *x1 = *y1 = -32768;
    for (uint32_t it = first; it; it = rd32(it + MI_NEXT)) {
        int x = bx + (int16_t)rd16(it + MI_LEFT), y = by + (int16_t)rd16(it + MI_TOP);
        if (x < *x0) *x0 = x;
        if (y < *y0) *y0 = y;
        if (x + (int16_t)rd16(it + MI_WIDTH) - 1 > *x1) *x1 = x + (int16_t)rd16(it + MI_WIDTH) - 1;
        if (y + (int16_t)rd16(it + MI_HEIGHT) - 1 > *y1) *y1 = y + (int16_t)rd16(it + MI_HEIGHT) - 1;
    }
}

/* menu highlighting swaps the menu background and text pens, which is what
 * complementing looks like on a 4-colour Workbench */
/* a window without WA_NewLookMenus gets the menus of AmigaOS 2.0: the screen's
 * BlockPen behind (black on the Workbench) and its DetailPen for the text */
static int menu_oldlook;

static int mpen(gscreen_t *s, int which)
{
    if (!menu_oldlook || !s->guest) return pen(s, which);
    return which == P_BARDETAIL ? rd8(s->guest + S_DETAILPEN) : rd8(s->guest + S_BLOCKPEN);
}

static int menu_xor(gscreen_t *s)
{
    int m = mpen(s, P_BARBLOCK) ^ mpen(s, P_BARDETAIL);
    return m ? m : (1 << s->depth) - 1;
}

static void ghost(canvas_t *cv, int x0, int y0, int x1, int y1, int p)
{
    /* Intuition's ghosting pattern {$8888, $2222}: one dot in four on every row,
       shifted by two on odd rows, aligned to the raster like an area pattern */
    for (int y = y0; y <= y1; y++)
        for (int x = x0 + ((((y & 1) * 2) - x0) & 3); x <= x1; x += 4) cv_fill(cv, x, y, x, y, p);
}

static void menu_tick(canvas_t *cv, int x, int y, int p)         /* the check mark */
{
    static const uint8_t tick[7] = { 0x01, 0x02, 0x04, 0x88, 0x50, 0x20, 0x00 };
    for (int r = 0; r < 7; r++)
        for (int b = 0; b < 8; b++)
            if (tick[r] & (0x80 >> b)) cv_fill(cv, x + b, y + r, x + b, y + r, p);
}

#include "magicmenu.inc"

static void draw_item(canvas_t *cv, gscreen_t *s, uint32_t it, int x, int y, int hl, int enabled)
{
    uint32_t fl = rd16(it + MI_FLAGS), fill = rd32(it + MI_FILL);
    int w = (int16_t)rd16(it + MI_WIDTH), h = (int16_t)rd16(it + MI_HEIGHT);
    if (hl && (fl & HIGHFLAGS) == 0 && rd32(it + MI_SELFILL)) fill = rd32(it + MI_SELFILL);   /* HIGHIMAGE */
    if (fl & ITEMTEXT) { if (fill) print_itext(scratch_rp, fill, x, y); }
    else if (fill) gfx_rp_image(scratch_rp, fill, x, y);
    else cv_line(cv, x + 2, y + h / 2, x + w - 3, y + h / 2, mpen(s, P_BARDETAIL));   /* separator */
    if ((fl & CHECKIT) && (fl & CHECKED)) menu_tick(cv, x + 3, y + (h - 7) / 2, mpen(s, P_BARDETAIL));
    if ((fl & COMMSEQ) && rd8(it + MI_COMMAND)) {               /* Amiga-key shortcut */
        char k = (char)rd8(it + MI_COMMAND);
        int kx = x + w - 22, ky = y + (h - 8) / 2;
        cv_fill(cv, kx, ky, kx + 8, ky + 7, mpen(s, P_BARDETAIL));
        cv_text(cv, kx + 1, ky, "A", 1, mpen(s, P_BARBLOCK), 0, 0);
        cv_text(cv, kx + 11, ky, &k, 1, mpen(s, P_BARDETAIL), 0, 0);
    }
    if (hl && enabled) {
        if ((fl & HIGHFLAGS) == HIGHCOMP) cv_xor_rect(cv, x, y, x + w - 1, y + h - 1, menu_xor(s));
        else if ((fl & HIGHFLAGS) == HIGHBOX) {
            int m = menu_xor(s);
            cv_xor_rect(cv, x, y, x + w - 1, y, m); cv_xor_rect(cv, x, y + h - 1, x + w - 1, y + h - 1, m);
            cv_xor_rect(cv, x, y + 1, x, y + h - 2, m); cv_xor_rect(cv, x + w - 1, y + 1, x + w - 1, y + h - 2, m);
        }
    }
    if (!enabled) ghost(cv, x, y, x + w - 1, y + h - 1, mpen(s, P_BARBLOCK));
}

static void draw_list(canvas_t *cv, gscreen_t *s, uint32_t first, int bx, int by, int hl, int enabled)
{
    int x0, y0, x1, y1;
    list_box(first, bx, by, &x0, &y0, &x1, &y1);
    if (x1 < x0) return;
    if (ml.look) {                                              /* MagicMenu's 3D boxes */
        mm_box(cv, x0 - ml.mx, y0 - ml.my, x1 + ml.mx, y1 + ml.my);
        int k = 0;
        for (uint32_t it = first; it; it = rd32(it + MI_NEXT), k++)
            mm_item(cv, it, bx + (int16_t)rd16(it + MI_LEFT), by + (int16_t)rd16(it + MI_TOP), x0 - ml.mx + 1, x1 + ml.mx - 1,
                    k == hl, enabled && (rd16(it + MI_FLAGS) & ITEMENABLED));
        return;
    }
    cv_fill(cv, x0 - 2, y0 - 1, x1 + 2, y1 + 1, mpen(s, P_BARBLOCK));
    cv_line(cv, x0 - 2, y0 - 1, x0 - 2, y1 + 1, mpen(s, P_BARDETAIL));
    cv_line(cv, x1 + 2, y0 - 1, x1 + 2, y1 + 1, mpen(s, P_BARDETAIL));
    cv_line(cv, x0 - 2, y1 + 1, x1 + 2, y1 + 1, mpen(s, P_BARDETAIL));
    int i = 0;
    for (uint32_t it = first; it; it = rd32(it + MI_NEXT), i++)
        draw_item(cv, s, it, bx + (int16_t)rd16(it + MI_LEFT), by + (int16_t)rd16(it + MI_TOP),
                  i == hl, enabled && (rd16(it + MI_FLAGS) & ITEMENABLED));
}

/* The menus of a Workbench window (a native window of its own) belong to that
 * window: the bar covers its title bar and the open menu hangs below it, in two
 * overlays on top of the desktop, so a menu longer or wider than the window is
 * not cut where the window ends. They are drawn on a canvas whose origin is the
 * window's top left corner (ox, oy on the desktop) */
#define MENU_UNDRAWN 255                               /* canvas pen: not drawn (see-through) */
static struct { canvas_t *cv; disp_t *bar, *list; int lx, ly, lw, lh, ox, oy, bw; } mo;

/* Pop-up menus (the default for Workbench windows, as the pop-up menu
 * utilities of the Workbench did): a right click shows the menu titles in a
 * column under the pointer, the items of the title under the pointer open
 * beside it. On the same canvas, whose origin is now the top left corner of
 * the usable desktop; the column's corner is (px, py), tw wide */
#define POP_ROW 10
static struct { int on, px, py, tw, n; } pop;

static int pop_pad(void) { return ml.look ? 3 : 2; }         /* above the first title */
static int pop_h(void) { return pop.n * POP_ROW + 2 * pop_pad(); }

static canvas_t *menu_cv(iwin_t *iw);

/* MagicMenu puts the entry chosen last under the pointer: which it was, by the
 * address of the menu strip, the menu or the item it is in */
static struct { uint32_t of; int n; } chosen[32];

static int chosen_in(uint32_t of, uint32_t first)            /* -1: none yet */
{
    for (int i = 0; i < 32; i++) if (of && chosen[i].of == of) return nth(first, chosen[i].n) ? chosen[i].n : -1;
    return -1;
}

static void chosen_set(uint32_t of, int n)
{
    static int next;
    int i = 0;
    while (i < 32 && chosen[i].of != of) i++;
    if (i == 32) { i = next; next = (next + 1) & 31; }
    chosen[i].of = of; chosen[i].n = n;
}

/* the height that puts the entry chosen last (or the middle) of a box level with y */
static int center_box(uint32_t of, uint32_t first, int y)
{
    int x0, y0, x1, y1, k = chosen_in(of, first);
    if (k >= 0) { uint32_t it = nth(first, k); return y - (int16_t)rd16(it + MI_TOP) - (int16_t)rd16(it + MI_HEIGHT) / 2; }
    list_box(first, 0, 0, &x0, &y0, &x1, &y1);
    return y - (y0 + y1 + 1) / 2;
}

/* where the items of a menu are placed: under its title in the bar, or
 * beside its title in the pop-up column (kept on the desktop) */
static void menu_base(uint32_t menu, int *bx, int *by)
{
    if (!pop.on) {
        *bx = (int16_t)rd16(menu + MN_LEFT);
        *by = MENU_BAR;
        if (ml.look) {                                   /* its box has an edge, below the bar */
            int a, b, c2, d;
            list_box(rd32(menu + MN_FIRSTITEM), *bx, 0, &a, &b, &c2, &d);
            *by += ml.my - (b < 0 ? b : 0);
            if (a <= c2 && a < ml.mx) *bx += ml.mx - a;
        }
        return;
    }
    int mi = 0;
    for (uint32_t m = rd32(ms.iw->win + W_MENUSTRIP); m && m != menu; m = rd32(m + MN_NEXT)) mi++;
    int x0, y0, x1, y1;
    list_box(rd32(menu + MN_FIRSTITEM), 0, 0, &x0, &y0, &x1, &y1);
    if (x1 < x0) { x0 = y0 = 0; x1 = y1 = 0; }
    *bx = pop.px + pop.tw - 1 + ml.mx - x0;
    *by = pop.py + pop_pad() + mi * POP_ROW - y0;
    if (ml.t && ml.t->center && rd32(menu + MN_FIRSTITEM))
        *by = center_box(menu, rd32(menu + MN_FIRSTITEM), pop.py + pop_pad() + mi * POP_ROW + POP_ROW / 2);
    int cw = menu_cv(ms.iw)->w, ch = menu_cv(ms.iw)->h;
    if (*bx + x1 + ml.mx + ml.shade + 1 > cw) *bx = pop.px - ml.mx - x1;   /* no room on the right: on the left */
    if (*by + y1 + ml.my + ml.shade + 1 > ch) *by = ch - 1 - ml.my - ml.shade - y1;
    if (*by + y0 - ml.my < 0) *by = ml.my - y0;
}

/* and those of a submenu: relative to its item */
static void sub_base(uint32_t menu, uint32_t item, int *sx, int *sy)
{
    int x0, y0, x1, y1;
    uint32_t first = rd32(item + MI_SUBITEM);
    item_pos(menu, item, sx, sy);
    if (!ml.t || !first) return;
    int ix = *sx, cw = menu_cv(ms.iw)->w, ch = menu_cv(ms.iw)->h;
    if (ml.t->center) *sy = center_box(item, first, *sy + (int16_t)rd16(item + MI_HEIGHT) / 2);
    list_box(first, 0, 0, &x0, &y0, &x1, &y1);
    if (*sx + x1 + ml.mx + ml.shade + 1 > cw) *sx = ix + 12 - ml.mx - x1;
    if (*sx + x0 - ml.mx < 0) *sx = ml.mx - x0;
    if (*sy + y1 + ml.my + ml.shade + 1 > ch) *sy = ch - 1 - ml.my - ml.shade - y1;
    if (*sy + y0 - ml.my < 0) *sy = ml.my - y0;
}

/* menus are drawn on what is shown: the native window, the composed screen, or the overlays' canvas */
static canvas_t *menu_cv(iwin_t *iw) { return ms.ov ? mo.cv : iw->layered ? iw->scr->cv : iw->cv; }

static uint32_t *menu_rgb(int x0, int y0, int w, int h)
{
    canvas_t *cv = mo.cv;
    uint32_t key = disp_overlay_keyed() ? DISP_KEY : cv->scr->pal[pen(cv->scr, P_BACKGROUND)] & 0xFFFFFF;
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int cx = x0 + x, cy = y0 + y;
            uint32_t c = key;
            if (cx >= 0 && cy >= 0 && cx < cv->w && cy < cv->h) {
                size_t o = (size_t)cy * cv->w + cx;
                if (cv->pix[o] != MENU_UNDRAWN) c = cv->rgb ? cv->rgb[o] & 0xFFFFFF : cv->scr->pal[cv->pix[o]] & 0xFFFFFF;
                if (c == DISP_KEY && cv->pix[o] != MENU_UNDRAWN) c ^= 0x010000;
            }
            px[(size_t)y * w + x] = c;
        }
    return px;
}

static void menu_overlays(void)
{
    int ox = mo.ox, oy = mo.oy;                         /* the canvas on the desktop */
    uint32_t *px;
    if (pop.on) {                                       /* the column of titles */
        int w = pop.tw + ml.shade, h = pop_h() + ml.shade;
        if (!mo.bar) mo.bar = disp_overlay(ox + pop.px, oy + pop.py, w, h);
        px = menu_rgb(pop.px, pop.py, w, h);
        disp_present_rgb(mo.bar, px, w, h);
    } else {
        int h = MENU_BAR + ml.shade;
        if (!mo.bar) mo.bar = disp_overlay(ox, oy, mo.bw, h);
        px = menu_rgb(0, 0, mo.bw, h);
        disp_present_rgb(mo.bar, px, mo.bw, h);
    }
    free(px);
    /* the open menu and submenu */
    uint32_t strip = rd32(ms.iw->win + W_MENUSTRIP), menu = ms.menu >= 0 ? nth(strip, ms.menu) : 0;
    int x0 = 32767, y0 = 32767, x1 = -32768, y1 = -32768;
    if (menu && !ms.mshut) {
        int a, b, c2, d;
        int bx, by;
        menu_base(menu, &bx, &by);
        list_box(rd32(menu + MN_FIRSTITEM), bx, by, &a, &b, &c2, &d);
        if (c2 >= a) { x0 = a - ml.mx; y0 = b - ml.my; x1 = c2 + ml.mx + ml.shade; y1 = d + ml.my + ml.shade; }
        uint32_t item = ms.item >= 0 ? nth(rd32(menu + MN_FIRSTITEM), ms.item) : 0;
        if (item && rd32(item + MI_SUBITEM) && !ms.sshut) {
            int ix, iy;
            sub_base(menu, item, &ix, &iy);
            list_box(rd32(item + MI_SUBITEM), ix, iy, &a, &b, &c2, &d);
            if (c2 >= a) {
                if (a - ml.mx < x0) x0 = a - ml.mx;
                if (b - ml.my < y0) y0 = b - ml.my;
                if (c2 + ml.mx + ml.shade > x1) x1 = c2 + ml.mx + ml.shade;
                if (d + ml.my + ml.shade > y1) y1 = d + ml.my + ml.shade;
            }
        }
    }
    if (x1 < x0) {
        if (mo.list) { disp_close(mo.list); mo.list = NULL; }
        return;
    }
    if (!pop.on && y0 < MENU_BAR) y0 = MENU_BAR;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    int w = x1 - x0 + 1, h = y1 - y0 + 1;
    if (mo.list && (w != mo.lw || h != mo.lh)) { disp_close(mo.list); mo.list = NULL; }
    if (!mo.list) { mo.list = disp_overlay(ox + x0, oy + y0, w, h); mo.lx = x0; mo.ly = y0; mo.lw = w; mo.lh = h; }
    if (x0 != mo.lx || y0 != mo.ly) { disp_move(mo.list, ox + x0, oy + y0); mo.lx = x0; mo.ly = y0; }
    px = menu_rgb(x0, y0, w, h);
    disp_present_rgb(mo.list, px, w, h);
    free(px);
}

static void menu_render(void)
{
    iwin_t *iw = ms.iw;
    canvas_t *cv = menu_cv(iw);
    gscreen_t *s = iw->scr;
    cv_copy(cv, 0, 0, ms.saved, 0, 0, cv->w, cv->h);
    gfx_bind(scratch_rp, cv, 0, 0, 0, 0, cv->w - 1, cv->h - 1);
    uint32_t strip = rd32(iw->win + W_MENUSTRIP), lent = s->pal[MM_PEN];
    int i = 0;
    if (pop.on && ml.look) {
        int x0 = pop.px, y0 = pop.py, x1 = pop.px + pop.tw - 1;
        mm_box(cv, x0, y0, x1, y0 + pop_h() - 1);
        for (uint32_t m = strip; m; m = rd32(m + MN_NEXT), i++) {
            int y = y0 + pop_pad() + i * POP_ROW;
            mm_title(cv, m, x0 + 5, y + 1, x0 + 2, y, x1 - 2, y + POP_ROW - 1, i == ms.menu);
            if (ml.t->arrow && rd32(m + MN_FIRSTITEM)) mm_arrow(cv, x1 - 8, y + 2);
        }
    } else if (ml.look) {
        mm_box(cv, 0, 0, ms.ov ? mo.bw - 1 : cv->w - 1, MENU_BAR - 1);
        for (uint32_t m = strip; m; m = rd32(m + MN_NEXT), i++) {
            int x = (int16_t)rd16(m + MN_LEFT), w = (int16_t)rd16(m + MN_WIDTH);
            mm_title(cv, m, x + 4, 2, x, 1, x + w - 1, MENU_BAR - 2, i == ms.menu);
        }
    } else if (pop.on) {                               /* the titles in a column, each with its arrow */
        int x0 = pop.px, y0 = pop.py, x1 = pop.px + pop.tw - 1, y1 = pop.py + pop_h() - 1;
        cv_fill(cv, x0, y0, x1, y1, mpen(s, P_BARBLOCK));
        cv_line(cv, x0, y0, x1, y0, mpen(s, P_BARDETAIL)); cv_line(cv, x0, y1, x1, y1, mpen(s, P_BARDETAIL));
        cv_line(cv, x0, y0, x0, y1, mpen(s, P_BARDETAIL)); cv_line(cv, x1, y0, x1, y1, mpen(s, P_BARDETAIL));
        for (uint32_t m = strip; m; m = rd32(m + MN_NEXT), i++) {
            int y = y0 + 2 + i * POP_ROW;
            char *name = guest_title(rd32(m + MN_NAME));
            cv_text(cv, x0 + 4, y + 1, name, (int)strlen(name), mpen(s, P_BARDETAIL), 0, 0);
            free(name);
            for (int k = ml.t && !ml.t->arrow ? 4 : 0; k < 4; k++)   /* the arrow: a small triangle */
                cv_line(cv, x1 - 9 + k, y + 2 + k, x1 - 9 + k, y + 8 - k, mpen(s, P_BARDETAIL));
            if (!(rd16(m + MN_FLAGS) & MENUENABLED)) ghost(cv, x0 + 2, y, x1 - 2, y + POP_ROW - 1, mpen(s, P_BARBLOCK));
            if (i == ms.menu) cv_xor_rect(cv, x0 + 2, y, x1 - 2, y + POP_ROW - 1, menu_xor(s));
        }
    } else {
    cv_fill(cv, 0, 0, cv->w - 1, MENU_BAR - 2, mpen(s, P_BARBLOCK));
    cv_line(cv, 0, MENU_BAR - 1, cv->w - 1, MENU_BAR - 1, mpen(s, P_BARTRIM));
    for (uint32_t m = strip; m; m = rd32(m + MN_NEXT), i++) {
        int x = (int16_t)rd16(m + MN_LEFT), w = (int16_t)rd16(m + MN_WIDTH);
        char *name = guest_title(rd32(m + MN_NAME));
        cv_text(cv, x + 4, 1, name, (int)strlen(name), mpen(s, P_BARDETAIL), 0, 0);
        free(name);
        if (!(rd16(m + MN_FLAGS) & MENUENABLED)) ghost(cv, x, 0, x + w - 1, MENU_BAR - 2, mpen(s, P_BARBLOCK));
        if (i == ms.menu) cv_xor_rect(cv, x, 0, x + w - 1, MENU_BAR - 2, menu_xor(s));
    }
    }
    uint32_t menu = ms.menu >= 0 && !ms.mshut ? nth(strip, ms.menu) : 0;
    if (menu) {
        int menu_en = rd16(menu + MN_FLAGS) & MENUENABLED, bx, by;
        menu_base(menu, &bx, &by);
        draw_list(cv, s, rd32(menu + MN_FIRSTITEM), bx, by, ms.sub < 0 || ml.look ? ms.item : -1, menu_en);
        uint32_t item = ms.item >= 0 ? nth(rd32(menu + MN_FIRSTITEM), ms.item) : 0;
        if (item && rd32(item + MI_SUBITEM) && !ms.sshut) {
            int ix, iy;
            item_pos(menu, item, &ix, &iy);
            if (ms.sub >= 0 && !ml.look) {   /* keep the parent item highlighted */
                int en = menu_en && (rd16(item + MI_FLAGS) & ITEMENABLED);
                if (en && (rd16(item + MI_FLAGS) & HIGHFLAGS) != HIGHNONE)
                    cv_xor_rect(cv, ix, iy, ix + (int16_t)rd16(item + MI_WIDTH) - 1, iy + (int16_t)rd16(item + MI_HEIGHT) - 1, menu_xor(s));
            }
            sub_base(menu, item, &ix, &iy);
            draw_list(cv, s, rd32(item + MI_SUBITEM), ix, iy, ms.sub, menu_en && (rd16(item + MI_FLAGS) & ITEMENABLED));
        }
    }
    s->pal[MM_PEN] = lent;
    cv->dirty = 1;
    if (ms.ov) menu_overlays();
}

static int hit_list(uint32_t first, int bx, int by, int x, int y)
{
    int i = 0;
    for (uint32_t it = first; it; it = rd32(it + MI_NEXT), i++) {
        int ix = bx + (int16_t)rd16(it + MI_LEFT), iy = by + (int16_t)rd16(it + MI_TOP);
        if (x >= ix && y >= iy && x < ix + (int16_t)rd16(it + MI_WIDTH) && y < iy + (int16_t)rd16(it + MI_HEIGHT)) return i;
    }
    return -1;
}

static int in_titles(int x, int y)
{
    if (pop.on) return x >= pop.px && x < pop.px + pop.tw && y >= pop.py && y < pop.py + pop_h();
    return y < MENU_BAR;
}

/* another menu, item or subitem under the pointer. MagicMenu's boxes unfold at
 * once, when the pointer has held still for a while, or (submenus) at a click */
static void menu_goto(int m, int it, int sb)
{
    if (m == ms.menu && it == ms.item && sb == ms.sub) return;
    if (ml.t) {
        int wait = ms.keys ? 0 : ml.t->delay;
        if (m != ms.menu) { ms.mshut = wait > 0; ms.due = wait ? now_ms() + (uint64_t)wait : 0; }
        if (m != ms.menu || it != ms.item) {
            int click = ml.t->mode == MM_CLICK || ms.keys;
            ms.sshut = it >= 0 && (click || wait > 0);
            if (it >= 0) ms.due = click || !wait ? 0 : now_ms() + (uint64_t)wait;
        }
    }
    ms.menu = m; ms.item = it; ms.sub = sb;
    menu_render();
}

static void menu_unfold(void)
{
    ms.due = 0;
    if (!ms.mshut && !ms.sshut) return;
    if (ms.mshut) ms.mshut = 0; else ms.sshut = 0;
    menu_render();
}

/* from the pump: a pointer that held still long enough */
static void menu_wait(void) { if (ms.iw && ms.due && now_ms() >= ms.due) menu_unfold(); }

static void menu_track(int x, int y)
{
    uint32_t strip = rd32(ms.iw->win + W_MENUSTRIP);
    int m = ms.menu, it = -1, sb = -1;
    if (ms.due && (y != ms.ly || (!pop.on && x != ms.lx))) ms.due = now_ms() + (uint64_t)ml.t->delay;   /* a column is swept up and down */
    ms.lx = x; ms.ly = y;
    if (pop.on && in_titles(x, y)) {
        int r = (y - pop.py - pop_pad()) / POP_ROW;
        if (y >= pop.py + pop_pad() && r < pop.n) m = r;
    } else if (!pop.on && y < MENU_BAR) {
        int i = 0;
        for (uint32_t mn = strip; mn; mn = rd32(mn + MN_NEXT), i++) {
            int mx = (int16_t)rd16(mn + MN_LEFT);
            if (x >= mx && x < mx + (int16_t)rd16(mn + MN_WIDTH)) { m = i; break; }
        }
    } else if (m >= 0 && !ms.mshut) {
        uint32_t menu = nth(strip, m);
        if (ms.item >= 0 && !ms.sshut) {
            uint32_t cur = nth(rd32(menu + MN_FIRSTITEM), ms.item);
            if (cur && rd32(cur + MI_SUBITEM)) {
                int ix, iy;
                sub_base(menu, cur, &ix, &iy);
                sb = hit_list(rd32(cur + MI_SUBITEM), ix, iy, x, y);
                if (sb >= 0) it = ms.item;
            }
        }
        int bx, by;
        menu_base(menu, &bx, &by);
        if (sb < 0) it = hit_list(rd32(menu + MN_FIRSTITEM), bx, by, x, y);
        if (it < 0 && sb < 0 && ms.item >= 0 && !ms.sshut) {
            /* between the item and its submenu: keep the submenu open */
            uint32_t cur = nth(rd32(menu + MN_FIRSTITEM), ms.item);
            if (cur && rd32(cur + MI_SUBITEM)) {
                int ix, iy, x0, y0, x1, y1;
                sub_base(menu, cur, &ix, &iy);
                list_box(rd32(cur + MI_SUBITEM), ix, iy, &x0, &y0, &x1, &y1);
                if (x >= x0 - 3 && x <= x1 + 3 && y >= y0 - 2 && y <= y1 + 2) it = ms.item;
            }
        }
    }
    menu_goto(m, it, sb);
}

static void menu_begin(iwin_t *iw, int x, int y) { menu_begin_at(iw, x, y, 0); }

/* keys: opened by MagicMenu's hotkey, for the cursor keys */
static void menu_begin_at(iwin_t *iw, int x, int y, int keys)
{
    ms.iw = iw;
    menu_oldlook = !(rd32(iw->win + W_FLAGS) & WFLG_NEWLOOKMENUS);
    ms.ov = iw->own && !iw->layered;
    ms.t0 = now_ms();
    ms.sticky = 0;
    const char *mv = getenv("AMI68X_MENUS");
    pop.on = ms.ov && !g_menu_bar && !(mv && !strcasecmp(mv, "bar"));
    int mm_menus = mm_on();
    ms.mshut = ms.sshut = 0;
    ms.due = 0;
    ms.keys = keys;
    if (mm_menus) {                                    /* its kinds of menu; with both, the title bar has the pull-down ones */
        int wx = 0, wy = 0;
        if (ms.ov) disp_position(iw->cv->disp, &wx, &wy);
        pop.on = mm.type == 1 || (mm.type == 2 && !(y >= wy && y < wy + (iw->own && iw->bt > MENU_BAR ? iw->bt : MENU_BAR)));
    }
    mm_nolook();
    if (pop.on) {                                      /* x, y: on the desktop */
        int ux, uy, uw, uh;
        if (!ms.ov) {                                  /* a custom screen: on it */
            ux = uy = 0;
            uw = iw->scr->cv->w;
            uh = iw->scr->cv->h;
        } else if (!disp_usable(iw->cv->disp, &ux, &uy, &uw, &uh)) {   /* no desktop to ask: around the window */
            int wx, wy;
            disp_position(iw->cv->disp, &wx, &wy);
            ux = uy = 0;
            uw = wx + iw->w + iw->scr->w;
            uh = wy + iw->h + iw->scr->h;
        }
        mo.ox = ux; mo.oy = uy;
        pop.n = 0;
        pop.tw = 40;
        for (uint32_t m = rd32(iw->win + W_MENUSTRIP); m && mem_valid(m, 30) && pop.n < 31; m = rd32(m + MN_NEXT), pop.n++) {
            char *name = guest_title(rd32(m + MN_NAME));
            int w = (int)strlen(name) * 8 + 22;
            free(name);
            if (w > pop.tw) pop.tw = w;
        }
        x -= ux; y -= uy;
        if (ms.ov) {
            mo.cv = canvas_new(uw, uh, iw->scr);
            memset(mo.cv->pix, MENU_UNDRAWN, (size_t)mo.cv->w * mo.cv->h);
        }
        if (mm_menus) mm_look(menu_cv(iw), 1, ms.ov);
        /* the pointer on the first title */
        pop.px = x - 8;
        pop.py = y - 4 - pop_pad();
        if (ml.t && ml.t->center) {                    /* or on the one chosen last, or the middle */
            uint32_t strip = rd32(iw->win + W_MENUSTRIP);
            int k = chosen_in(strip, strip);
            pop.px = x - pop.tw / 2;
            pop.py = y - pop_pad() - (k < 0 ? pop.n / 2 : k) * POP_ROW - POP_ROW / 2;
        }
        if (pop.px + pop.tw + ml.shade > uw) pop.px = uw - pop.tw - ml.shade;
        if (pop.py + pop_h() + ml.shade > uh) pop.py = uh - pop_h() - ml.shade;
        if (pop.px < 0) pop.px = 0;
        if (pop.py < 0) pop.py = 0;
    } else if (ms.ov) {                                /* x, y: on the desktop */
        disp_position(iw->cv->disp, &mo.ox, &mo.oy);
        /* the bar is as wide as the window, or as its titles if they need more */
        mo.bw = iw->w;
        for (uint32_t m = rd32(iw->win + W_MENUSTRIP); m && mem_valid(m, 30); m = rd32(m + MN_NEXT)) {
            int r = (int16_t)rd16(m + MN_LEFT) + (int16_t)rd16(m + MN_WIDTH) + 4;
            if (r > mo.bw) mo.bw = r;
        }
        /* a window partly off the desktop or under the taskbar: the menus stay
           where they can be seen */
        int ux, uy, uw, uh;
        if (disp_usable(iw->cv->disp, &ux, &uy, &uw, &uh)) {
            if (mo.ox + mo.bw > ux + uw) mo.ox = ux + uw - mo.bw;
            if (mo.ox < ux) mo.ox = ux;
            if (mo.oy + MENU_BAR + 40 > uy + uh) mo.oy = uy + uh - MENU_BAR - 40;
            if (mo.oy < uy) mo.oy = uy;
        }
        x -= mo.ox; y -= mo.oy;
        int cw = iw->scr->w > mo.bw ? iw->scr->w : mo.bw;
        mo.cv = canvas_new(cw + iw->w, iw->scr->h + iw->h, iw->scr);   /* menus may reach past the window */
        memset(mo.cv->pix, MENU_UNDRAWN, (size_t)mo.cv->w * mo.cv->h);   /* nothing drawn yet: see-through */
    }
    if (mm_menus && !pop.on) mm_look(menu_cv(iw), 0, ms.ov);
    if (iw->layered) gfx_present_all();                /* compose the screen first */
    canvas_t *mc = menu_cv(iw);
    ms.saved = canvas_new(mc->w, mc->h, mc->scr);
    if (mc->rgb) canvas_want_rgb(ms.saved);
    cv_copy(ms.saved, 0, 0, mc, 0, 0, mc->w, mc->h);
    ms.menu = ms.item = ms.sub = -1;
    ms.lx = x; ms.ly = y;
    menu_render();
    if (!keys) { menu_track(x, y); return; }
    uint32_t strip = rd32(iw->win + W_MENUSTRIP);
    int k = chosen_in(strip, strip);
    ms.sticky = 1;
    menu_goto(k < 0 ? 0 : k, -1, -1);
}

static void menu_cancel(void)
{
    if (!ms.iw) return;
    canvas_t *mc = menu_cv(ms.iw);
    if (ms.ov) {
        if (mo.bar) disp_close(mo.bar);
        if (mo.list) disp_close(mo.list);
        canvas_free(mo.cv);
        memset(&mo, 0, sizeof mo);
        ms.ov = 0;
    } else {
        cv_copy(mc, 0, 0, ms.saved, 0, 0, mc->w, mc->h);
        mc->dirty = 1;
    }
    if (ms.iw->layered) ms.iw->scr->zdirty = 1;
    canvas_free(ms.saved);
    ms.saved = NULL;
    ms.iw = NULL;
    pop.on = 0;
    ms.due = 0;
    mm_nolook();
}

/* select an item: check marks, mutual exclusion, NextSelect */
static void select_item(uint32_t list, uint32_t it)
{
    uint32_t fl = rd16(it + MI_FLAGS);
    if (fl & CHECKIT) {
        fl = (fl & MENUTOGGLE) ? fl ^ CHECKED : fl | CHECKED;
        wr16(it + MI_FLAGS, fl);
        uint32_t mx = rd32(it + MI_MUTEX);
        int i = 0;
        for (uint32_t o = list; o && i < 32; o = rd32(o + MI_NEXT), i++)
            if (o != it && (mx & (1u << i))) wr16(o + MI_FLAGS, rd16(o + MI_FLAGS) & ~CHECKED);
    }
    wr16(it + MI_NEXTSELECT, MENUNULL);
}

static uint32_t menu_code(int m, int it, int sb) { return (uint32_t)(m & 31) | (uint32_t)(it & 63) << 5 | (uint32_t)(sb < 0 ? 31 : sb & 31) << 11; }

static void menu_finish(void)
{
    iwin_t *iw = ms.iw;
    uint32_t strip = rd32(iw->win + W_MENUSTRIP), code = MENUNULL;
    uint32_t menu = ms.menu >= 0 ? nth(strip, ms.menu) : 0;
    uint32_t item = menu && ms.item >= 0 ? nth(rd32(menu + MN_FIRSTITEM), ms.item) : 0;
    if (item && (rd16(menu + MN_FLAGS) & MENUENABLED) && (rd16(item + MI_FLAGS) & ITEMENABLED)) {
        uint32_t subs = rd32(item + MI_SUBITEM);
        if (!subs) {
            select_item(rd32(menu + MN_FIRSTITEM), item);
            code = menu_code(ms.menu, ms.item, -1);
        } else if (ms.sub >= 0) {
            uint32_t sub = nth(subs, ms.sub);
            if (sub && (rd16(sub + MI_FLAGS) & ITEMENABLED)) {
                select_item(subs, sub);
                code = menu_code(ms.menu, ms.item, ms.sub);
            }
        }
    }
    if (code != MENUNULL) {
        chosen_set(strip, ms.menu);
        chosen_set(menu, ms.item);
        if (ms.sub >= 0) chosen_set(item, ms.sub);
    }
    menu_cancel();
    post(iw, IDCMP_MENUPICK, code, 0, 0);
}

static void menu_nothing(void)                         /* closed with nothing chosen */
{
    iwin_t *iw = ms.iw;
    menu_cancel();
    post(iw, IDCMP_MENUPICK, MENUNULL, 0, 0);
}

/* what is chosen now can be: an item with no submenu, or one of a submenu */
static int menu_ready(void)
{
    uint32_t menu = ms.menu >= 0 ? nth(rd32(ms.iw->win + W_MENUSTRIP), ms.menu) : 0;
    uint32_t item = menu && ms.item >= 0 ? nth(rd32(menu + MN_FIRSTITEM), ms.item) : 0;
    if (!item || !(rd16(menu + MN_FLAGS) & MENUENABLED) || !(rd16(item + MI_FLAGS) & ITEMENABLED)) return 0;
    if (!rd32(item + MI_SUBITEM)) return 1;
    uint32_t sub = ms.sub >= 0 ? nth(rd32(item + MI_SUBITEM), ms.sub) : 0;
    return sub && (rd16(sub + MI_FLAGS) & ITEMENABLED);
}

/* the buttons in MagicMenu's menus. Hold and release: letting go of the right
 * one chooses. The sticky ones stay, the left button chooses (or opens) and
 * the right one closes them */
static void menu_button(const disp_event_t *ev, int x, int y)
{
    menu_track(x, y);
    if (ml.t->mode == MM_HOLD && !ms.sticky) {
        if (ev->button == 3 && !ev->down) menu_finish();
        return;
    }
    if (ev->button == 3) {
        if (ev->down) ms.sticky = 2;
        else if (ms.sticky == 2) menu_nothing();
        else ms.sticky = 1;
    } else if (ev->button == 1 && !ev->down) {
        if (menu_ready()) menu_finish();
        else if (ms.item >= 0 || in_titles(x, y)) menu_unfold();
        else menu_nothing();
    }
}

/* the next entry that can be chosen, or n itself */
static int menu_step(uint32_t first, int n, int d)
{
    int count = 0;
    for (uint32_t it = first; it && count < 64; it = rd32(it + MI_NEXT)) count++;
    for (int i = 0, k = n < 0 && d < 0 ? 0 : n; i < count; i++) {
        k = (k + d + count) % count;
        uint32_t it = nth(first, k);
        if ((rd16(it + MI_FLAGS) & ITEMENABLED) && ((rd16(it + MI_FLAGS) & ITEMTEXT) || rd32(it + MI_FILL))) return k;
    }
    return n;
}

/* the keys in MagicMenu's menus */
static void menu_key(int raw)
{
    uint32_t strip = rd32(ms.iw->win + W_MENUSTRIP), menu = ms.menu >= 0 ? nth(strip, ms.menu) : 0;
    uint32_t items = menu ? rd32(menu + MN_FIRSTITEM) : 0, item = ms.item >= 0 ? nth(items, ms.item) : 0;
    int n = 0, up = raw == 0x4C || raw == 0x4F, d = up ? -1 : 1;
    int along = pop.on ? raw == 0x4C || raw == 0x4D : raw == 0x4E || raw == 0x4F;    /* the way the titles go */
    for (uint32_t m = strip; m && n < 32; m = rd32(m + MN_NEXT)) n++;
    ms.keys = 1;
    if (raw == 0x45) { menu_nothing(); return; }                                 /* Esc */
    if (raw == 0x44 || raw == 0x43 || raw == 0x40) {                             /* Return, Enter, Space */
        if (menu_ready()) { menu_finish(); return; }
        raw = item ? 0x4E : pop.on ? 0x4E : 0x4D;                                /* into what it opens */
        along = 0; d = 1;
    }
    if (raw < 0x4C || raw > 0x4F || !n) return;
    if (ms.sub >= 0) {
        if (raw == 0x4F) menu_goto(ms.menu, ms.item, -1);
        else if (raw != 0x4E) menu_goto(ms.menu, ms.item, menu_step(rd32(item + MI_SUBITEM), ms.sub, d));
    } else if (item && raw == 0x4E && rd32(item + MI_SUBITEM)) {
        ms.sshut = 0;
        ms.sub = menu_step(rd32(item + MI_SUBITEM), -1, 1);
        menu_render();
    } else if (item && pop.on && raw == 0x4F) menu_goto(ms.menu, -1, -1);
    else if (along && (!item || !pop.on)) menu_goto(ms.menu < 0 ? 0 : (ms.menu + d + n) % n, -1, -1);
    else if (item ? raw == 0x4C || raw == 0x4D : raw == (pop.on ? 0x4E : 0x4D)) {
        int k = !item && ml.t->center ? chosen_in(menu, items) : -1;
        menu_goto(ms.menu, k >= 0 ? k : menu_step(items, ms.item, d), -1);
    }
}

/* MagicMenu's keys to open the menus of a window: its hotkey, and Right Amiga
 * with Right Alt, in whichever order they go down */
static int menu_hotkey(iwin_t *iw, const disp_event_t *ev)
{
    if (!mm_on() || !mm.kc || !ev->down || ev->rawkey < 0 || !rd32(iw->win + W_MENUSTRIP) || (rd32(iw->win + W_FLAGS) & WFLG_RMBTRAP)) return 0;
    if (!(mm.kc_alt && (ev->rawkey == 0x65 || ev->rawkey == 0x67) && (ev->qual & 0xA0) == 0xA0) &&
        !cx_key_match(mm.key, ev->rawkey, ev->qual)) return 0;
    int x = 0, y = 0;                                  /* the bar, or the pop-up column inside the window */
    if (iw->own) disp_position(iw->cv->disp, &x, &y);
    if (mm.type == 1) { x += iw->x * !iw->own + iw->w / 2; y += iw->y * !iw->own + iw->h / 2; }
    menu_begin_at(iw, x, y, 1);
    return 1;
}

/* Right-Amiga + key */
static int menu_shortcut(iwin_t *iw, int key)
{
    uint32_t strip = rd32(iw->win + W_MENUSTRIP);
    int mi = 0;
    for (uint32_t m = strip; m; m = rd32(m + MN_NEXT), mi++) {
        if (!(rd16(m + MN_FLAGS) & MENUENABLED)) continue;
        int ii = 0;
        for (uint32_t it = rd32(m + MN_FIRSTITEM); it; it = rd32(it + MI_NEXT), ii++) {
            uint32_t fl = rd16(it + MI_FLAGS);
            if ((fl & COMMSEQ) && (fl & ITEMENABLED) && toupper_l1((int)rd8(it + MI_COMMAND)) == toupper_l1(key)) {
                select_item(rd32(m + MN_FIRSTITEM), it);
                post(iw, IDCMP_MENUPICK, menu_code(mi, ii, -1), 0, 0);
                return 1;
            }
            int si = 0;
            for (uint32_t sb = rd32(it + MI_SUBITEM); sb; sb = rd32(sb + MI_NEXT), si++) {
                uint32_t sf = rd16(sb + MI_FLAGS);
                if ((sf & COMMSEQ) && (sf & ITEMENABLED) && (fl & ITEMENABLED) && toupper_l1((int)rd8(sb + MI_COMMAND)) == toupper_l1(key)) {
                    select_item(rd32(it + MI_SUBITEM), sb);
                    post(iw, IDCMP_MENUPICK, menu_code(mi, ii, si), 0, 0);
                    return 1;
                }
            }
        }
    }
    return 0;
}

/* decode a menu number into the Menu / MenuItem / sub item */
static uint32_t menu_lookup(uint32_t strip, uint32_t num, uint32_t *menu_out, uint32_t *item_out)
{
    if ((num & 0xFFFF) == MENUNULL) return 0;
    uint32_t m = num & 31, it = (num >> 5) & 63, sb = (num >> 11) & 31;
    uint32_t menu = m < 31 ? nth(strip, (int)m) : 0;
    if (menu_out) *menu_out = menu;
    if (!menu || it == 63) return 0;
    uint32_t item = nth(rd32(menu + MN_FIRSTITEM), (int)it);
    if (item_out) *item_out = item;
    if (!item || sb == 31) return item;
    return nth(rd32(item + MI_SUBITEM), (int)sb);
}

NATIVE(i_ItemAddress) { D(0) = menu_lookup(A(0), D(0), NULL, NULL); return 0; }

static void on_off_menu(cpu_t *c, int on)
{
    uint32_t strip = rd32(A(0) + W_MENUSTRIP), menu = 0, item = 0, num = D(0);
    uint32_t target = menu_lookup(strip, num, &menu, &item);
    if (((num >> 5) & 63) == 63) {                       /* NOITEM: the whole menu */
        if (menu) wr16(menu + MN_FLAGS, on ? rd16(menu + MN_FLAGS) | MENUENABLED : rd16(menu + MN_FLAGS) & ~MENUENABLED);
    } else if (target) {
        wr16(target + MI_FLAGS, on ? rd16(target + MI_FLAGS) | ITEMENABLED : rd16(target + MI_FLAGS) & ~ITEMENABLED);
    }
}

NATIVE(i_OnMenu)  { on_off_menu(c, 1); return 0; }
NATIVE(i_OffMenu) { on_off_menu(c, 0); return 0; }

/* ------------------------------------------------------------------ */
/* gadtools.library: menus built from NewMenu arrays                   */

#define NM_TITLE 1
#define NM_ITEM 2
#define NM_SUB 3
#define NM_IGNORE 64
#define MENU_IMAGE 128

typedef struct { uint32_t first; uint32_t *ptr; uint32_t *size; int n, cap; } gtmenu_t;
static gtmenu_t gtmenus[16];

static uint32_t gt_alloc(gtmenu_t *g, uint32_t size)
{
    uint32_t a = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (g->n == g->cap) {
        g->cap = g->cap ? g->cap * 2 : 32;
        g->ptr = realloc(g->ptr, g->cap * sizeof *g->ptr);
        g->size = realloc(g->size, g->cap * sizeof *g->size);
    }
    g->ptr[g->n] = a; g->size[g->n] = size; g->n++;
    return a;
}

static uint32_t gt_item(gtmenu_t *g, uint32_t nm, int frontpen)
{
    uint32_t it = gt_alloc(g, 34 + 4);                   /* MenuItem + GTMENUITEM_USERDATA */
    uint32_t label = rd32(nm + 2), fl = rd16(nm + 10), type = rd8(nm);
    uint32_t iflags = ITEMENABLED | HIGHCOMP;
    if (fl & ITEMENABLED) iflags &= ~ITEMENABLED;        /* NM_ITEMDISABLED */
    iflags |= fl & (CHECKIT | CHECKED | MENUTOGGLE);
    if (label == 0xFFFFFFFFu) {                          /* NM_BARLABEL: separator */
        iflags = HIGHNONE;
    } else if (type & MENU_IMAGE) {
        wr32(it + MI_FILL, label);
    } else {
        uint32_t txt = gt_alloc(g, 20);                  /* IntuiText */
        wr8(txt, (uint32_t)frontpen);
        wr8(txt + 1, 0);
        wr8(txt + 2, JAM1);
        wr16(txt + 4, (fl & CHECKIT) ? 19 : 0);          /* CHECKWIDTH */
        wr16(txt + 6, 1);
        wr32(txt + 12, label);
        wr32(it + MI_FILL, txt);
        iflags |= ITEMTEXT;
    }
    uint32_t comm = rd32(nm + 6);
    if (comm && !(fl & COMMSEQ) && rd8(comm)) { iflags |= COMMSEQ; wr8(it + MI_COMMAND, rd8(comm)); }
    wr16(it + MI_FLAGS, iflags);
    wr32(it + MI_MUTEX, rd32(nm + 12));
    wr32(it + 34, rd32(nm + 16));                        /* user data */
    return it;
}

NATIVE(gt_CreateMenusA)
{
    int gi;
    for (gi = 0; gi < 16; gi++) if (!gtmenus[gi].first) break;
    if (gi == 16) { D(0) = 0; return 0; }
    gtmenu_t *g = &gtmenus[gi];
    g->n = 0;
    int frontpen = 1;
    for (uint32_t p = A(1), t; (t = next_tag(&p));) if (rd32(t) == 0x80080032) frontpen = (int)rd32(t + 4);   /* GTMN_FrontPen */
    uint32_t first = 0, lastmenu = 0, lastitem = 0, lastsub = 0;
    for (uint32_t nm = A(0); rd8(nm); nm += 20) {
        uint32_t type = rd8(nm) & ~(uint32_t)MENU_IMAGE;
        if (rd8(nm) & NM_IGNORE) continue;
        if (type == NM_TITLE) {
            uint32_t m = gt_alloc(g, 30 + 4);            /* Menu + GTMENU_USERDATA */
            wr32(m + MN_NAME, rd32(nm + 2));
            wr16(m + MN_FLAGS, (rd16(nm + 10) & MENUENABLED) ? 0 : MENUENABLED);   /* NM_MENUDISABLED */
            wr32(m + 30, rd32(nm + 16));
            if (lastmenu) wr32(lastmenu + MN_NEXT, m); else first = m;
            lastmenu = m; lastitem = 0; lastsub = 0;
        } else if (type == NM_ITEM && (lastmenu || !first || lastitem)) {
            /* items with no title before them: CreateMenus() gives the
               items themselves, to be added to an existing menu (the
               Workbench builds its Tools menu like this) */
            uint32_t it = gt_item(g, nm, frontpen);
            if (lastitem) wr32(lastitem + MI_NEXT, it); else if (lastmenu) wr32(lastmenu + MN_FIRSTITEM, it); else first = it;
            lastitem = it; lastsub = 0;
        } else if (type == NM_SUB && (lastitem || !first || lastsub)) {
            uint32_t sb = gt_item(g, nm, frontpen);
            if (lastsub) wr32(lastsub + MI_NEXT, sb); else if (lastitem) wr32(lastitem + MI_SUBITEM, sb); else first = sb;
            lastsub = sb;
        }
    }
    g->first = first;
    if (!first) { for (int i = 0; i < g->n; i++) mem_free(g->ptr[i], g->size[i]); g->n = 0; }
    D(0) = first;
    return 0;
}

NATIVE(gt_FreeMenus)
{
    for (int i = 0; i < 16; i++) {
        gtmenu_t *g = &gtmenus[i];
        if (!g->first || g->first != A(0)) continue;
        for (int k = 0; k < g->n; k++) mem_free(g->ptr[k], g->size[k]);
        g->n = 0;
        g->first = 0;
    }
    return 0;
}

static int text_width(uint32_t it)
{
    uint32_t fl = rd16(it + MI_FLAGS), fill = rd32(it + MI_FILL);
    int w = 0;
    if ((fl & ITEMTEXT) && fill) {
        uint32_t s = rd32(fill + 12), n = 0;
        while (s && rd8(s + n) && n < 256) n++;
        w = (int)n * 8 + (int16_t)rd16(fill + 4);
    } else if (fill) w = (int16_t)rd16(fill + 4) + (int16_t)rd16(fill);
    if (fl & COMMSEQ) w += 27 + 8;                       /* COMMWIDTH */
    return w + 8;
}

static void layout_items(uint32_t first, int x)
{
    int w = 40, y = 0;
    for (uint32_t it = first; it; it = rd32(it + MI_NEXT)) { int tw = text_width(it); if (tw > w) w = tw; }
    for (uint32_t it = first; it; it = rd32(it + MI_NEXT)) {
        int bar = !(rd16(it + MI_FLAGS) & ITEMTEXT) && !rd32(it + MI_FILL);
        int h = bar ? 6 : 10;
        if (!bar && !(rd16(it + MI_FLAGS) & ITEMTEXT) && rd32(it + MI_FILL)) h = (int16_t)rd16(rd32(it + MI_FILL) + 6) + 2;
        wr16(it + MI_LEFT, (uint32_t)x);
        wr16(it + MI_TOP, (uint32_t)y);
        wr16(it + MI_WIDTH, (uint32_t)w);
        wr16(it + MI_HEIGHT, (uint32_t)h);
        y += h;
        if (rd32(it + MI_SUBITEM)) layout_items(rd32(it + MI_SUBITEM), w - 12);   /* to the right of the parent */
    }
}

NATIVE(gt_LayoutMenusA)
{
    int x = 5;
    for (uint32_t m = A(0); m; m = rd32(m + MN_NEXT)) {
        char *name = guest_title(rd32(m + MN_NAME));
        int w = (int)strlen(name) * 8 + 8;
        free(name);
        wr16(m + MN_LEFT, (uint32_t)x);
        wr16(m + MN_WIDTH, (uint32_t)w);
        wr16(m + 10, MENU_BAR - 1);                       /* Height */
        layout_items(rd32(m + MN_FIRSTITEM), 0);
        x += w + 8;
    }
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(gt_LayoutMenuItemsA) { layout_items(A(0), 0); D(0) = DOSTRUE; return 0; }
NATIVE(gt_GetVisualInfoA) { D(0) = A(0) ? A(0) : 1; return 0; }   /* any non-NULL token */

NATIVE(gt_GetIMsg)
{
    uint32_t port = A(0);
    if (g_gui_pump && !rd32(rd32(port + MP_MSGLIST) + LN_SUCC)) g_gui_pump(0);
    D(0) = list_remhead(port + MP_MSGLIST);
    return 0;
}

NATIVE(gt_ReplyIMsg) { if (A(1)) exec_reply_msg(A(1)); return 0; }

static const native_def_t gadtools_natives[] = {
    { "CreateMenusA", gt_CreateMenusA }, { "FreeMenus", gt_FreeMenus }, { "LayoutMenusA", gt_LayoutMenusA },
    { "LayoutMenuItemsA", gt_LayoutMenuItemsA }, { "GetVisualInfoA", gt_GetVisualInfoA }, { "FreeVisualInfo", i_Nop },
    { "GT_GetIMsg", gt_GetIMsg }, { "GT_ReplyIMsg", gt_ReplyIMsg },
    { "GT_BeginRefresh", i_Nop }, { "GT_EndRefresh", i_Nop },
    { 0, 0 }
};

#include "gadtools.inc"
#include "boopsi.inc"

static int gt_kind(gtgad_t *gt) { return gt->kind; }

/* ------------------------------------------------------------------ */
/* Custom screens: the screen's own layer, then its windows back to    */
/* front, each from its backing store (smart refresh for everybody).   */

static int z_cmp(const void *pa, const void *pb)
{
    iwin_t *a = *(iwin_t *const *)pa, *b = *(iwin_t *const *)pb;
    if (is_backdrop(a) != is_backdrop(b)) return is_backdrop(a) ? -1 : 1;
    return a->serial - b->serial;
}

static int screen_windows(gscreen_t *s, iwin_t **list)
{
    int n = 0;
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && wins[i]->layered && wins[i]->scr == s) list[n++] = wins[i];
    qsort(list, (size_t)n, sizeof *list, z_cmp);
    return n;
}

/* the canvas that shows pixel x, y of a screen: the topmost window there, or
   the screen's own layer (for gfx.c: a RastPort with no layer on the screen's
   BitMap draws on what is shown) */
static canvas_t *screen_at(gscreen_t *s, int *x, int *y)
{
    canvas_t *bg = s->bg ? s->bg : s->cv;
    if (!bg || *x < 0 || *y < 0 || *x >= bg->w || *y >= bg->h) return NULL;
    if (s->bg) {
        iwin_t *top = NULL;
        for (int i = 0; i < MAXWIN; i++) {
            iwin_t *u = wins[i];
            if (!u || !u->layered || u->scr != s || !u->cv) continue;
            if (*x < u->x || *y < u->y || *x >= u->x + u->cv->w || *y >= u->y + u->cv->h) continue;
            if (!top || z_cmp(&top, &u) < 0) top = u;
        }
        if (top) { *x -= top->x; *y -= top->y; return top->cv; }
    }
    return bg;
}

/* layers.library WhichLayer(li, x, y): the layer of the topmost window there */
NATIVE(ly_WhichLayer)
{
    uint32_t li = A(0);
    int x = (int16_t)D(0), y = (int16_t)D(1);
    gscreen_t *s = NULL;
    for (int i = 0; i < 8 && !s; i++) if (cscreens[i] && cscreens[i]->guest + 224 == li) s = cscreens[i];
    if (!s && wb.guest && wb.guest + 224 == li) s = &wb;
    D(0) = 0;
    if (!s) return 0;
    iwin_t *top = NULL;
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *w = wins[i];
        if (!w || w->scr != s) continue;
        int wx = (int16_t)rd16(w->win + W_LEFTEDGE), wy = (int16_t)rd16(w->win + W_TOPEDGE);
        if (x < wx || y < wy || x >= wx + w->w || y >= wy + w->h) continue;
        if (!top || z_cmp(&w, &top) > 0) top = w;
    }
    D(0) = top ? top->layer : 0;
    return 0;
}

static void compose_screen(gscreen_t *s)
{
    if (s->view_bm) return;                          /* showing a program's own View (gfx.c) */
    for (int i = 0; i < MAXWIN; i++)                    /* SuperBitMap windows: the program draws into the BitMap */
        if (wins[i] && wins[i]->scr == s && wins[i]->superbm && now_ms() - wins[i]->sbm_last >= 200) super_refresh(wins[i]);
    if (s->custom_bm && now_ms() - s->cbm_last >= 200) {  /* the program may draw into its BitMap */
        s->cbm_last = now_ms();
        gfx_bitmap_to_canvas(s->custom_bm, s->bg, 0, 0, s->w, s->h);
    }
    iwin_t *list[MAXWIN];
    int n = screen_windows(s, list), dirty = s->zdirty || s->bg->dirty;
    for (int i = 0; i < n; i++) if (list[i]->cv->dirty) dirty = 1;
    if (!dirty) return;
    cv_copy(s->cv, 0, 0, s->bg, 0, 0, s->w, s->h);
    for (int i = 0; i < n; i++) {
        iwin_t *w = list[i];
        canvas_t *wc = w->cv;
        cv_copy(s->cv, w->x, w->y, wc, 0, 0, wc->w, wc->h);
        wc->dirty = 0;
    }
    s->bg->dirty = 0;
    s->zdirty = 0;
    if (ms.iw && ms.iw->layered && ms.iw->scr == s) {  /* menus stay on top */
        cv_copy(ms.saved, 0, 0, s->cv, 0, 0, s->w, s->h);
        menu_render();
    }
    s->cv->dirty = 1;
}

/* UnLockBitMap() on a truecolor screen: each changed pixel lands in the topmost layer there */
static void screen_writeback(gscreen_t *s, const uint32_t *before, const uint32_t *after, int w, int h)
{
    iwin_t *list[MAXWIN];
    int n = s->bg ? screen_windows(s, list) : 0;
    canvas_t *base = s->bg ? s->bg : s->cv;
    for (int y = 0; y < h && y < s->h; y++)
        for (int x = 0; x < w && x < s->w; x++) {
            size_t o = (size_t)y * w + x;
            if (before[o] == after[o]) continue;
            canvas_t *cv = base;
            int lx = x, ly = y;
            for (int i = n - 1; i >= 0; i--) {
                iwin_t *iw = list[i];
                if (x >= iw->x && y >= iw->y && x < iw->x + iw->cv->w && y < iw->y + iw->cv->h) {
                    cv = iw->cv; lx = x - iw->x; ly = y - iw->y;
                    break;
                }
            }
            if (cv->rgb) cv->rgb[(size_t)ly * cv->w + lx] = after[o];
            cv->dirty = 1;
        }
    s->zdirty = 1;
}

/* BltBitMap() into or out of a screen's BitMap meets the screen as shown.
   SS_PULL: the screen's layer takes, in the box, the pixels of the windows over
   it (what was there is kept aside); SS_PUSH: each pixel of the box under a
   window goes back into that window and the layer gets its own back;
   SS_RESTORE: the layer gets its own back only (the box was just read). */
static struct { gscreen_t *s; int x0, y0, x1, y1; uint8_t *pix; uint32_t *rgb; } sync_stk[4];
static int sync_n;

static int top_window_at(iwin_t **list, int n, int x, int y)
{
    for (int k = n - 1; k >= 0; k--) {
        iwin_t *u = list[k];
        if (x >= u->x && y >= u->y && x < u->x + u->cv->w && y < u->y + u->cv->h) return k;
    }
    return -1;
}

static void screen_sync(gscreen_t *s, int x0, int y0, int x1, int y1, int mode)
{
    canvas_t *bg = s->bg;
    iwin_t *list[MAXWIN];
    int n = bg ? screen_windows(s, list) : 0;
    if (mode == SS_PULL) {
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (bg && x1 >= bg->w) x1 = bg->w - 1;
        if (bg && y1 >= bg->h) y1 = bg->h - 1;
        if (sync_n == 4) return;
        int i = sync_n++;
        sync_stk[i].s = s; sync_stk[i].pix = NULL; sync_stk[i].rgb = NULL;
        sync_stk[i].x0 = x0; sync_stk[i].y0 = y0; sync_stk[i].x1 = x1; sync_stk[i].y1 = y1;
        if (!n || x1 < x0 || y1 < y0) return;            /* nothing covers the layer */
        int w = x1 - x0 + 1, h = y1 - y0 + 1;
        sync_stk[i].pix = malloc((size_t)w * h);
        if (bg->rgb) sync_stk[i].rgb = malloc((size_t)w * h * 4);
        for (int y = 0; y < h; y++) {
            memcpy(sync_stk[i].pix + (size_t)y * w, bg->pix + (size_t)(y0 + y) * bg->w + x0, (size_t)w);
            if (bg->rgb) memcpy(sync_stk[i].rgb + (size_t)y * w, bg->rgb + (size_t)(y0 + y) * bg->w + x0, (size_t)w * 4);
        }
        for (int k = 0; k < n; k++) {                    /* bottom to top: the topmost pixel stays */
            iwin_t *u = list[k];
            if (bg->rgb && !u->cv->rgb) canvas_want_rgb(u->cv);
            cv_copy(bg, x0 > u->x ? x0 : u->x, y0 > u->y ? y0 : u->y, u->cv,
                    (x0 > u->x ? x0 : u->x) - u->x, (y0 > u->y ? y0 : u->y) - u->y,
                    (x1 < u->x + u->cv->w - 1 ? x1 : u->x + u->cv->w - 1) - (x0 > u->x ? x0 : u->x) + 1,
                    (y1 < u->y + u->cv->h - 1 ? y1 : u->y + u->cv->h - 1) - (y0 > u->y ? y0 : u->y) + 1);
        }
        return;
    }
    if (!sync_n || sync_stk[sync_n - 1].s != s) return;
    int i = --sync_n;
    x0 = sync_stk[i].x0; y0 = sync_stk[i].y0; x1 = sync_stk[i].x1; y1 = sync_stk[i].y1;
    uint8_t *sp = sync_stk[i].pix;
    uint32_t *sr = sync_stk[i].rgb;
    if (!sp) return;
    int w = x1 - x0 + 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int k = top_window_at(list, n, x, y);
            if (k < 0) continue;
            size_t o = (size_t)y * bg->w + x, so = (size_t)(y - y0) * w + (x - x0);
            if (mode == SS_PUSH) {
                canvas_t *wc = list[k]->cv;
                size_t wo = (size_t)(y - list[k]->y) * wc->w + (x - list[k]->x);
                wc->pix[wo] = bg->pix[o];
                if (wc->rgb) wc->rgb[wo] = bg->rgb ? bg->rgb[o] : s->pal[bg->pix[o]];
                wc->dirty = 1;
            }
            bg->pix[o] = sp[so];
            if (sr) bg->rgb[o] = sr[so];
        }
    free(sp);
    free(sr);
    if (mode == SS_PUSH) s->zdirty = 1;
}

static void compose_all(void)
{
    for (int i = 0; i < 8; i++) if (cscreens[i] && cscreens[i]->bg) compose_screen(cscreens[i]);
}

/* ------------------------------------------------------------------ */
/* Input                                                               */

static iwin_t *win_for_disp(disp_t *d, int sx, int sy, int *wx, int *wy)
{
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i] && wins[i]->own && wins[i]->cv->disp == d) { *wx = sx; *wy = sy; return wins[i]; }
    /* a custom screen: the window holding the mouse, else the topmost one under
     * the pointer, else the active one */
    iwin_t *best = NULL, *act = NULL;
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *w = wins[i];
        if (!w || !w->layered || !w->scr->cv || w->scr->cv->disp != d) continue;
        if (w->pressed) { best = w; act = NULL; break; }
        if (w->active) act = w;
        if (sx >= w->x && sy >= w->y && sx < w->x + w->w && sy < w->y + w->h && (!best || z_cmp(&w, &best) > 0)) best = w;
    }
    if (!best) best = act;
    if (best) { *wx = sx - best->x; *wy = sy - best->y; }
    return best;
}

/* ------------------------------------------------------------------ */
/* Requesters (struct Requester): a box drawn in the window, its own gadgets
 * taking the window's input until EndRequest() or an ENDGADGET; what it
 * covers comes back afterwards. Requester.ReqLayer has a RastPort that draws
 * inside the box, in its coordinates (Deluxe Paint draws its file list
 * there). */

static void req_render(iwin_t *iw)
{
    uint32_t req = iw->req, rp = iw->rrp, fl = rd16(req + RQ_FLAGS);
    int ox, oy;
    win_origin(iw, &ox, &oy);
    if ((fl & PREDRAWN) && rd32(req + RQ_IMAGEBMAP))
        gfx_bitmap_to_canvas(rd32(req + RQ_IMAGEBMAP), iw->cv, ox + iw->rx, oy + iw->ry, iw->rw, iw->rh);
    else {
        if (!(fl & NOREQBACKFILL)) gfx_rp_fill(rp, 0, 0, iw->rw - 1, iw->rh - 1, rd8(req + RQ_BACKFILL), JAM2);
        if ((fl & USEREQIMAGE) && rd32(req + RQ_IMAGE)) bo_draw_image(rp, rd32(req + RQ_IMAGE), 0, 0, 0, iw->scr ? iw->scr->drawinfo : 0);
        if (rd32(req + RQ_BORDER)) draw_border(rp, rd32(req + RQ_BORDER), 0, 0);
        if (rd32(req + RQ_TEXT)) print_itext(rp, rd32(req + RQ_TEXT), 0, 0);
    }
    for (uint32_t g = rd32(req + RQ_GADGET); g; g = rd32(g + G_NEXT)) wr16(g + G_TYPE, rd16(g + G_TYPE) | GTYP_REQGADGET);
    render_gadgets(iw, rd32(req + RQ_GADGET), -1);
    iw->cv->dirty = 1;
    gfx_after_draw();
}

static int req_begin(iwin_t *iw, uint32_t req)
{
    if (iw->req || !iw->cv) return 0;                   /* one at a time */
    int w = (int16_t)rd16(req + RQ_WIDTH), h = (int16_t)rd16(req + RQ_HEIGHT), x, y;
    uint32_t fl = rd16(req + RQ_FLAGS);
    if (w <= 0 || h <= 0) return 0;
    if (w > iw->w) w = iw->w;
    if (h > iw->h) h = iw->h;
    if (fl & POINTREL) {                                /* centred on the pointer, moved by RelLeft/RelTop */
        x = (int16_t)rd16(iw->win + W_MOUSEX) - w / 2 + (int16_t)rd16(req + RQ_RELLEFT);
        y = (int16_t)rd16(iw->win + W_MOUSEY) - h / 2 + (int16_t)rd16(req + RQ_RELTOP);
    } else {
        x = (int16_t)rd16(req + RQ_LEFT);
        y = (int16_t)rd16(req + RQ_TOP);
    }
    if (x + w > iw->w) x = iw->w - w;
    if (y + h > iw->h) y = iw->h - h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    int ox, oy;
    win_origin(iw, &ox, &oy);
    canvas_t *cv = iw->cv;
    iw->rsave = malloc((size_t)w * h);
    iw->rsave_rgb = cv->rgb ? malloc((size_t)w * h * 4) : NULL;
    for (int r = 0; r < h; r++) {
        size_t o = (size_t)(oy + y + r) * cv->w + (size_t)(ox + x);
        memcpy(iw->rsave + (size_t)r * w, cv->pix + o, (size_t)w);
        if (iw->rsave_rgb) memcpy(iw->rsave_rgb + (size_t)r * w, cv->rgb + o, (size_t)w * 4);
    }
    iw->req = req; iw->rx = x; iw->ry = y; iw->rw = w; iw->rh = h;
    /* its layer and RastPort, drawing in the box */
    iw->rlayer = mem_alloc(200, MEMF_PUBLIC | MEMF_CLEAR);
    iw->rrp = mem_alloc(RP_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    gfx_init_rastport(iw->rrp);
    for (uint32_t k = RP_FONT; k < RP_SIZE; k += 2) wr16(iw->rrp + k, rd16(iw->rp + k));   /* the window's font */
    wr32(iw->rrp + RP_LAYER, iw->rlayer);
    wr32(iw->rrp + RP_BITMAP, rd32(iw->rp + RP_BITMAP));
    wr32(iw->rlayer + 12, iw->rrp);
    wr16(iw->rlayer + 16, (uint32_t)(iw->x + x)); wr16(iw->rlayer + 18, (uint32_t)(iw->y + y));
    wr16(iw->rlayer + 20, (uint32_t)(iw->x + x + w - 1)); wr16(iw->rlayer + 22, (uint32_t)(iw->y + y + h - 1));
    wr32(iw->rlayer + 40, iw->win);
    gfx_bind(iw->rrp, cv, ox + x, oy + y, ox + x, oy + y, ox + x + w - 1, oy + y + h - 1);
    wr32(req + RQ_LAYER, iw->rlayer);
    wr32(req + RQ_RWINDOW, iw->win);
    wr16(req + RQ_FLAGS, fl | REQACTIVE);
    wr32(req, rd32(iw->win + W_FIRSTREQUEST));          /* OlderRequest */
    wr32(iw->win + W_FIRSTREQUEST, req);
    wr16(iw->win + W_REQCOUNT, rd16(iw->win + W_REQCOUNT) + 1);
    if (iw->strgad) { uint32_t old = iw->strgad; iw->strgad = 0; render_gadget(iw, old); }
    iw->pressed = 0;
    req_render(iw);
    post(iw, IDCMP_REQSET, 0, 0, req);
    return 1;
}

static void req_end(iwin_t *iw)
{
    uint32_t req = iw->req;
    if (!req) return;
    int ox, oy;
    win_origin(iw, &ox, &oy);
    canvas_t *cv = iw->cv;
    for (int r = 0; r < iw->rh && iw->rsave; r++) {
        size_t o = (size_t)(oy + iw->ry + r) * cv->w + (size_t)(ox + iw->rx);
        memcpy(cv->pix + o, iw->rsave + (size_t)r * iw->rw, (size_t)iw->rw);
        if (iw->rsave_rgb && cv->rgb) memcpy(cv->rgb + o, iw->rsave_rgb + (size_t)r * iw->rw, (size_t)iw->rw * 4);
    }
    free(iw->rsave); free(iw->rsave_rgb);
    iw->rsave = NULL; iw->rsave_rgb = NULL;
    cv->dirty = 1;
    if (iw->layered && iw->scr) iw->scr->zdirty = 1;
    if (iw->strgad && (rd16(iw->strgad + G_TYPE) & GTYP_REQGADGET)) iw->strgad = 0;
    if (iw->pressed && iw->pgad && (rd16(iw->pgad + G_TYPE) & GTYP_REQGADGET)) iw->pressed = 0;
    gfx_unbind(iw->rrp);
    mem_free(iw->rrp, RP_SIZE);
    mem_free(iw->rlayer, 200);
    iw->rrp = iw->rlayer = 0;
    wr32(req + RQ_LAYER, 0);
    wr16(req + RQ_FLAGS, rd16(req + RQ_FLAGS) & ~REQACTIVE);
    for (uint32_t p = iw->win + W_FIRSTREQUEST; rd32(p); p = rd32(p))   /* out of the window's list (OlderRequest links) */
        if (rd32(p) == req) { wr32(p, rd32(req)); break; }
    if (rd16(iw->win + W_REQCOUNT)) wr16(iw->win + W_REQCOUNT, rd16(iw->win + W_REQCOUNT) - 1);
    iw->req = 0;
    gfx_after_draw();
    post(iw, IDCMP_REQCLEAR, 0, 0, req);
}

NATIVE(i_Request)
{
    iwin_t *iw = A(1) ? find_win(A(1)) : NULL;
    D(0) = iw && A(0) && req_begin(iw, A(0)) ? DOSTRUE : 0;
    return 0;
}

NATIVE(i_EndRequest)
{
    iwin_t *iw = A(1) ? find_win(A(1)) : NULL;
    if (iw && iw->req == A(0)) req_end(iw);
    return 0;
}

static uint32_t gadget_at(iwin_t *iw, int x, int y)
{
    uint32_t hit = 0;
    /* a requester takes the window's input: only its own gadgets answer */
    for (uint32_t g = iw->req ? rd32(iw->req + 16) : rd32(iw->win + W_FIRSTGADGET); g; g = rd32(g + G_NEXT)) {
        if (rd16(g + G_TYPE) & 0x8000) continue;
        if (rd16(g + G_FLAGS) & 0x100) continue;     /* disabled */
        int gx, gy, gw, gh;
        gad_box(iw, g, &gx, &gy, &gw, &gh);
        if (x >= gx && y >= gy && x < gx + gw && y < gy + gh) hit = g;
    }
    return hit;
}

static void set_mouse(iwin_t *iw, int x, int y)
{
    wr16(iw->win + W_MOUSEX, (uint32_t)x);
    wr16(iw->win + W_MOUSEY, (uint32_t)y);
    wr16(iw->win + W_GZZMOUSEX, (uint32_t)(x - iw->bl));
    wr16(iw->win + W_GZZMOUSEY, (uint32_t)(y - iw->bt));
    if (ibase) { wr16(ibase + IB_MOUSEX, (uint32_t)(x + iw->x)); wr16(ibase + IB_MOUSEY, (uint32_t)(y + iw->y)); }
    if (iw->scr && iw->scr->guest) {                   /* Screen.MouseX/Y (the Workbench drags icons with them) */
        wr16(iw->scr->guest + S_MOUSEX, (uint32_t)(x + iw->x));
        wr16(iw->scr->guest + S_MOUSEY, (uint32_t)(y + iw->y));
    }
}

/* a LONGINT (or INTEGER_KIND) string gadget: si_LongInt follows the text,
 * also when the gadget is left with a click elsewhere, without Return
 * (Deluxe Paint's "Set Frame Count" reads it after its Ok gadget) */
static void string_longint(uint32_t g)
{
    uint32_t si = rd32(g + G_SPECIAL);
    gtgad_t *gtg = gt_find(g);
    if (!si || !((gtg && gt_kind(gtg) == 3) || (rd16(g + G_ACTIVATION) & 0x800))) return;
    char *t = host_str(rd32(si));
    wr32(si + 28, (uint32_t)(int32_t)strtol(t, NULL, 10));
    free(t);
}

static void string_key(iwin_t *iw, int ch, int raw)
{
    uint32_t g = iw->strgad, si = rd32(g + G_SPECIAL);
    if (!si) return;
    uint32_t buf = rd32(si);
    int maxc = (int16_t)rd16(si + 10), pos = (int16_t)rd16(si + 8), n = 0;
    while (buf && rd8(buf + (uint32_t)n) && n < 4096) n++;
    if (ch == 13 || (ch == 9 && (gt_find(g) || (rd16(g + G_FLAGS) & 0x200)))) {   /* Return (or Tab): done */
        string_longint(g);                             /* INTEGER_KIND / LONGINT */
        iw->strgad = 0;
        render_gadget(iw, g);
        bo_string_done(iw, g);
        if (rd16(g + G_ACTIVATION) & 1) post(iw, IDCMP_GADGETUP, (uint32_t)ch, 0, g);
        if (ch == 13 && (rd16(g + G_ACTIVATION) & 4) && iw->req && (rd16(g + G_TYPE) & GTYP_REQGADGET)) { req_end(iw); return; }   /* GACT_ENDGADGET */
        if (ch == 9) {                                 /* activate the next string gadget */
            uint32_t first = rd32(iw->win + W_FIRSTGADGET), nx = rd32(g + G_NEXT);
            for (int pass = 0; pass < 2 && !iw->strgad; pass++)
                for (uint32_t x = pass ? first : nx; x && (pass == 0 || x != g); x = rd32(x + G_NEXT))
                    if (((rd16(x + G_TYPE) & 7) == 4 || bo_isa(x, BC_STRG)) && !(rd16(x + G_FLAGS) & 0x100)) { iw->strgad = x; wr16(rd32(x + G_SPECIAL) + 8, 0); render_gadget(iw, x); break; }
        }
        return;
    }
    if (ch == 8 && pos > 0) { memmove(H(buf + (uint32_t)pos - 1), H(buf + (uint32_t)pos), (size_t)(n - pos + 1)); pos--; }
    else if (ch == 127 && pos < n) memmove(H(buf + (uint32_t)pos), H(buf + (uint32_t)pos + 1), (size_t)(n - pos));
    else if (raw == 0x4F && pos > 0) pos--;
    else if (raw == 0x4E && pos < n) pos++;
    else if (ch >= 32 && ch != 127 && n + 1 < maxc) {
        memmove(H(buf + (uint32_t)pos + 1), H(buf + (uint32_t)pos), (size_t)(n - pos + 1));
        wr8(buf + (uint32_t)pos, (uint32_t)ch);
        pos++;
    }
    wr16(si + 8, (uint32_t)pos);
    for (n = 0; buf && rd8(buf + (uint32_t)n) && n < 4096; n++) {}
    wr16(si + 16, (uint32_t)n);                       /* si_NumChars */
    string_longint(g);
    render_gadget(iw, g);
}

static void handle_event(const disp_event_t *ev);

static void handle(const disp_event_t *ev)
{
    ev_age_ms = ev->age_ms;
    handle_event(ev);
    ev_age_ms = 0;
}

static iwin_t *hold_iw;     /* the window that took the press of the button held down */
static int lb_held;         /* the left button is down for Intuition: its release has not come */
static disp_event_t lb_last;    /* the last mouse event while it was held */

static int win_open(const iwin_t *iw)
{
    for (int i = 0; i < MAXWIN; i++) if (wins[i] == iw) return 1;
    return 0;
}

/* input that landed on a Bob's overlay goes to the window under it: the
   one holding the mouse, else the active one, else the newest one there */
static void handle_through_overlay(const disp_event_t *ev)
{
    if (ev->type != DE_MOTION && ev->type != DE_BUTTON && ev->type != DE_KEY && ev->type != DE_TEXT) return;
    int gx, gy;
    disp_mouse_global(ev->d, ev->x, ev->y, &gx, &gy);
    iwin_t *t = hold_iw && win_open(hold_iw) && hold_iw->own ? hold_iw : NULL;
    for (int i = 0; i < MAXWIN && !t; i++) if (wins[i] && wins[i]->own && wins[i]->pressed) t = wins[i];
    for (int pass = 0; pass < 2 && !t; pass++)
        for (int i = 0; i < MAXWIN; i++) {
            iwin_t *w = wins[i];
            if (!w || !w->own || (pass == 0 && !w->active)) continue;
            int px, py;
            disp_position(w->cv->disp, &px, &py);
            if (gx < px || gy < py || gx >= px + w->w || gy >= py + w->h) continue;
            if (!t || (is_backdrop(t) && !is_backdrop(w)) || (is_backdrop(t) == is_backdrop(w) && w->serial > t->serial)) t = w;
        }
    if (!t) return;
    disp_event_t e = *ev;
    int px, py;
    e.d = t->cv->disp;
    disp_position(e.d, &px, &py);
    e.x = gx - px; e.y = gy - py;
    handle_event(&e);
}

static void handle_event(const disp_event_t *ev)
{
    int wx = ev->x, wy = ev->y;
    if (gel_disp(ev->d)) { handle_through_overlay(ev); return; }
    if (ms.iw && ev->type == DE_EXPOSE) {            /* uncovered by a menu: drawn again even now */
        for (int i = 0; i < MAXWIN; i++)
            if (wins[i] && wins[i]->own && wins[i]->cv->disp == ev->d) wins[i]->cv->dirty = 1;
        for (int i = 0; i < 8; i++) if (cscreens[i] && cscreens[i]->cv && cscreens[i]->cv->disp == ev->d) cscreens[i]->cv->dirty = 1;
        return;
    }
    if (ms.iw) {                                     /* menus are showing */
        int mx = ev->x, my = ev->y;
        if (ms.ov) {                                   /* where the pointer is, from the window's corner */
            int gx, gy;
            disp_mouse_global(ev->d, ev->x, ev->y, &gx, &gy);
            mx = gx - mo.ox; my = gy - mo.oy;
        }
        if (ev->type == DE_MOTION) {
            if (mx != ms.lx || my != ms.ly) { ms.keys = 0; menu_track(mx, my); }
        } else if (ml.t && ev->type == DE_BUTTON) menu_button(ev, mx, my);
        else if (ml.t && ev->type == DE_KEY) { if (ev->down) menu_key(ev->rawkey); }
        else if (ev->type == DE_BUTTON && ms.sticky) {   /* left open: the next click chooses (or closes) */
            menu_track(mx, my);
            if (ev->down) ms.sticky = 2;
            else if (ms.sticky == 2) menu_finish();
        } else if (ev->type == DE_BUTTON && ev->button == 3 && !ev->down) {
            /* a quick click that chose nothing leaves pop-up menus open */
            if (pop.on && ms.item < 0 && now_ms() - ms.t0 < 350) ms.sticky = 1;
            else menu_finish();
        }
        else if ((ev->type == DE_FOCUS && !ev->gained && !ms.ov) || ev->type == DE_CLOSE) { iwin_t *mw = ms.iw; menu_cancel(); post(mw, IDCMP_MENUPICK, MENUNULL, 0, 0); }
        return;
    }
    iwin_t *iw = win_for_disp(ev->d, ev->x, ev->y, &wx, &wy);
    if (ev->type == DE_KEY || ev->type == DE_TEXT)     /* keys go to the active window, wherever the pointer is */
        for (int i = 0; i < MAXWIN; i++) {
            iwin_t *w = wins[i];
            if (w && w->active && w->layered && w->scr->cv && w->scr->cv->disp == ev->d) {
                iw = w; wx = ev->x - w->x; wy = ev->y - w->y;
                break;
            }
        }
    /* a release that went astray: another program's window took the mouse
       while the left button was down (the game a double click started, on
       Windows), so this one never saw it go up. Now the pointer moves with
       no button, the host says the button is up, or a new press comes: the
       window that took the press gets its release, where it last saw the
       pointer, as if the button had gone up there, and the new press goes to
       the window under the pointer */
    if (lb_held && ((ev->type == DE_MOTION && !(ev->qual & 0x4000))
                    || (ev->type == DE_BUTTON && ev->button == 1 && ev->down)
                    || (ev->type == DE_FOCUS && ev->gained && !(disp_buttons_global() & 1)))) {
        lb_held = 0;
        if (hold_iw && win_open(hold_iw)) {
            disp_event_t up = lb_last;
            up.type = DE_BUTTON; up.button = 1; up.down = 0; up.qual &= ~0x4000; up.age_ms = 0;
            handle_event(&up);
            iw = win_for_disp(ev->d, ev->x, ev->y, &wx, &wy);
        }
        hold_iw = NULL;
    }
    if (ev->type == DE_BUTTON && ev->button == 1) lb_held = ev->down;
    if (lb_held && (ev->type == DE_BUTTON || ev->type == DE_MOTION)) lb_last = *ev;
    if (ev->type == DE_MOTION && !(ev->qual & 0x7000)) hold_iw = NULL;   /* no button held any more */
    if (ev->type == DE_BUTTON || (ev->type == DE_MOTION && hold_iw)) {
        /* while a button is held the window that took the press keeps the
           mouse, as the active window does on the Amiga: moves and the
           release reach it wherever the pointer is */
        if (hold_iw && hold_iw != iw && win_open(hold_iw) && hold_iw->own) {
            int gx, gy, px, py;
            disp_mouse_global(ev->d, ev->x, ev->y, &gx, &gy);
            disp_position(hold_iw->cv->disp, &px, &py);
            iw = hold_iw; wx = gx - px; wy = gy - py;
        }
        if (ev->type == DE_BUTTON) hold_iw = ev->down ? iw : NULL;
    }
    if (!iw) return;
    uint32_t fl = rd32(iw->win + W_FLAGS);
    switch (ev->type) {
    case DE_CLOSE:
        if (con_of(iw)) { con_window_gone(con_of(iw)); break; }
        post(iw, IDCMP_CLOSEWINDOW, 0, (uint32_t)ev->qual, 0);
        break;
    case DE_FOCUS:
        if (iw->own) {
            if (ev->gained) { iw->focus_ms = now_ms(); activate(iw); }
            else if (!gel_shown()) set_active(iw, 0);   /* a dragged icon's overlay takes no focus away */
        }
        break;
    case DE_EXPOSE:
        iw->cv->dirty = 1;
        break;
    case DE_RESIZE:
        if (iw->own) resize_window(iw, ev->w, ev->h, 1);
        break;
    case DE_MOTION:
        set_mouse(iw, wx, wy);
        if (iw->pressed == 4 && gt_find(iw->pgad)) gt_mouse(iw, gt_find(iw->pgad), wx, wy, 1, (uint32_t)ev->qual);
        if (iw->pressed == 5 && bo_input(iw, iw->pgad, wx, wy, 1, (uint32_t)ev->qual, 0) != 1) iw->pressed = 0;
        if (iw->pressed == 7 && iw->own) {               /* own window: it moves on the desktop */
            int gx, gy;
            disp_mouse_global(iw->cv->disp, wx, wy, &gx, &gy);
            int nx = iw->x0 + gx - iw->gx0, ny = iw->y0 + gy - iw->gy0;
            if (ny < -16) ny = -16;                      /* the title bar stays reachable */
            if (nx != iw->x || ny != iw->y) {
                iw->x = nx; iw->y = ny;
                disp_move(iw->cv->disp, iw->x + 16, iw->y + 16);
                set_geometry(iw);
            }
            set_mouse(iw, iw->dragx, iw->dragy);
        } else if (iw->pressed == 7) {                   /* dragging by the title bar */
            iw->x += wx - iw->dragx;
            iw->y += wy - iw->dragy;
            clamp_layered(iw);
            set_geometry(iw);
            set_mouse(iw, iw->dragx, iw->dragy);
        }
        if (iw->pressed == 8) {                          /* the size gadget */
            int nw = wx + iw->dragx, nh = wy + iw->dragy;
            int minw = rd16(iw->win + W_MINWIDTH), minh = rd16(iw->win + W_MINHEIGHT);
            int maxw = rd16(iw->win + W_MAXWIDTH), maxh = rd16(iw->win + W_MAXHEIGHT);
            if (nw < minw) nw = minw;
            if (nh < minh) nh = minh;
            if (maxw && nw > maxw) nw = maxw;
            if (maxh && nh > maxh) nh = maxh;
            if (!iw->own && iw->x + nw > iw->scr->w) nw = iw->scr->w - iw->x;
            if (!iw->own && iw->y + nh > iw->scr->h) nh = iw->scr->h - iw->y;
            if (nw < 40) nw = 40;
            if (nh < iw->bt + iw->bb + 4) nh = iw->bt + iw->bb + 4;
            if (nw != iw->w || nh != iw->h) resize_window(iw, nw, nh, 0);
        }
        if (iw->pressed == 6 && prop_track(iw, iw->pgad, wx, wy, 1, &iw->pgrab, &iw->pdrag)) {
            render_gadget(iw, iw->pgad);
            gfx_after_draw();
            if (rd16(iw->pgad + G_ACTIVATION) & 8) post(iw, IDCMP_MOUSEMOVE, 0, (uint32_t)ev->qual, iw->pgad);
        }
        if (iw->pressed == 2) {
            int gx, gy, gw, gh, in;
            gad_box(iw, iw->pgad, &gx, &gy, &gw, &gh);
            in = wx >= gx && wy >= gy && wx < gx + gw && wy < gy + gh;
            if (in != iw->pinside && !(rd16(iw->pgad + G_ACTIVATION) & 0x100)) {
                iw->pinside = in;
                gad_select(iw, iw->pgad, in);
            }
        }
        if (fl & WFLG_REPORTMOUSE) post(iw, IDCMP_MOUSEMOVE, 0, (uint32_t)ev->qual, 0);
        break;
    case DE_BUTTON:
        set_mouse(iw, wx, wy);
        if (ev->button == 1 && ev->down && iw->pressed == 5) {   /* a click while a custom gadget is active */
            int r = bo_input(iw, iw->pgad, wx, wy, 3, (uint32_t)ev->qual, 0);
            if (r == 1) break;
            iw->pressed = 0;
            if (r != 2) break;                           /* GMR_REUSE: the click goes on */
        }
        if (ev->button == 1 && ev->down) {
            iw->was_active = iw->active && now_ms() - iw->focus_ms > 150;   /* not just focused by this click */
            if (!iw->active) activate(iw);
            if (!(fl & WFLG_BORDERLESS) && (fl & WFLG_CLOSEGADGET) && wx < 20 && wy < iw->bt) { iw->pressed = 1; break; }
            if (!(fl & WFLG_BORDERLESS) && (fl & WFLG_DEPTHGADGET) && wx >= iw->w - 23 && wy < iw->bt) { iw->pressed = 3; break; }
            if (iw->has_zoom && wy < iw->bt && wx >= zoom_x(iw) && wx < zoom_x(iw) + 23) { iw->pressed = 9; break; }
            uint32_t g = gadget_at(iw, wx, wy);
            if (iw->strgad && iw->strgad != g) { uint32_t old = iw->strgad; iw->strgad = 0; render_gadget(iw, old); }
            gtgad_t *gtg = g ? gt_find(g) : NULL;
            if (gtg && gtg->kind != STRING_KIND && gtg->kind != INTEGER_KIND) {
                iw->pressed = 4; iw->pgad = g;
                gt_mouse(iw, gtg, wx, wy, 0, (uint32_t)ev->qual);
                break;
            }
            if (g && (rd16(g + G_TYPE) & 7) == 5) {     /* BOOPSI gadget */
                int r = bo_input(iw, g, wx, wy, 0, (uint32_t)ev->qual, 0);
                if (r == 1) { iw->pressed = 5; iw->pgad = g; }
                if (r >= 0) break;
                g = 0;
            }
            if (g && (rd16(g + G_TYPE) & 7) == 3) {     /* PROPGADGET */
                uint32_t act = rd16(g + G_ACTIVATION);
                prop_track(iw, g, wx, wy, 0, &iw->pgrab, &iw->pdrag);
                render_gadget(iw, g);
                gfx_after_draw();
                if (act & 2) post(iw, IDCMP_GADGETDOWN, 0, (uint32_t)ev->qual, g);
                if (iw->pdrag) { iw->pressed = 6; iw->pgad = g; }
                else if (act & 1) post(iw, IDCMP_GADGETUP, 0, (uint32_t)ev->qual, g);
                break;
            }
            if (g) {
                uint32_t act = rd16(g + G_ACTIVATION), gf = rd16(g + G_FLAGS);
                if ((rd16(g + G_TYPE) & 7) == 4) {      /* string gadget */
                    uint32_t si = rd32(g + G_SPECIAL);
                    int gx, gy, gw, gh;
                    gad_box(iw, g, &gx, &gy, &gw, &gh);
                    if (si) {
                        int n = 0, pos = (int16_t)rd16(si + 12) + (wx - gx) / 8;
                        while (rd32(si) && rd8(rd32(si) + (uint32_t)n) && n < 4096) n++;
                        wr16(si + 8, (uint32_t)(pos < n ? pos : n));
                    }
                    iw->strgad = g;
                    render_gadget(iw, g);
                    if (act & 2) post(iw, IDCMP_GADGETDOWN, 0, (uint32_t)ev->qual, g);
                    break;
                }
                iw->pressed = 2; iw->pgad = g; iw->pinside = 1;
                gad_select(iw, g, (act & 0x100) ? !(gf & 0x80) : 1);   /* TOGGLESELECT flips it */
                if (act & 2) post(iw, IDCMP_GADGETDOWN, 0, (uint32_t)ev->qual, g);
                break;
            }
            if ((iw->layered || iw->own) && !(fl & WFLG_BORDERLESS)) {   /* Intuition moves and sizes it */
                int sb = iw->bb > 2 ? iw->bb : 10;
                if ((fl & WFLG_SIZEGADGET) && wx >= iw->w - 18 && wy >= iw->h - sb) {
                    iw->pressed = 8; iw->dragx = iw->w - wx; iw->dragy = iw->h - wy;
                    break;
                }
                if ((fl & WFLG_DRAGBAR) && wy < iw->bt) {
                    iw->pressed = 7; iw->dragx = wx; iw->dragy = wy;
                    if (iw->own) { disp_mouse_global(iw->cv->disp, wx, wy, &iw->gx0, &iw->gy0); iw->x0 = iw->x; iw->y0 = iw->y; }
                    break;
                }
            }
            post(iw, IDCMP_MOUSEBUTTONS, 0x68, (uint32_t)ev->qual, 0);         /* SELECTDOWN */
        } else if (ev->button == 1) {
            int p = iw->pressed;
            iw->pressed = 0;
            if (p == 1) { if (wx < 20 && wy < iw->bt) post(iw, IDCMP_CLOSEWINDOW, 0, (uint32_t)ev->qual, 0); break; }
            if (p == 3) {
                if (iw->own && wx >= iw->w - 23 && wx < iw->w && wy >= 0 && wy < iw->bt) {
                    if (iw->was_active) disp_lower(iw->cv->disp);   /* the active one is in front: to the back */
                    else disp_raise(iw->cv->disp);
                }
                if (iw->layered && wx >= iw->w - 23 && wx < iw->w && wy >= 0 && wy < iw->bt) restack(iw, !is_frontmost(iw));
                break;
            }
            if (p == 7) { post(iw, IDCMP_CHANGEWINDOW, 0, 0, 0); break; }
            if (p == 9) { if (wy >= 0 && wy < iw->bt && wx >= zoom_x(iw) && wx < zoom_x(iw) + 23) zip_window(iw); break; }
            if (p == 8) break;
            if (p == 4) { if (gt_find(iw->pgad)) gt_mouse(iw, gt_find(iw->pgad), wx, wy, 2, (uint32_t)ev->qual); break; }
            if (p == 5) { if (bo_input(iw, iw->pgad, wx, wy, 2, (uint32_t)ev->qual, 0) == 1) iw->pressed = 5; break; }
            if (p == 6) {
                prop_track(iw, iw->pgad, wx, wy, 2, &iw->pgrab, &iw->pdrag);
                render_gadget(iw, iw->pgad);
                gfx_after_draw();
                if (rd16(iw->pgad + G_ACTIVATION) & 1) post(iw, IDCMP_GADGETUP, 0, (uint32_t)ev->qual, iw->pgad);
                break;
            }
            if (p == 2) {
                uint32_t g = iw->pgad, act = rd16(g + G_ACTIVATION);
                if (!(act & 0x100)) gad_select(iw, g, 0);
                if (iw->pinside && (act & 1)) post(iw, IDCMP_GADGETUP, 0, (uint32_t)ev->qual, g);
                if (iw->pinside && (act & 4) && iw->req && (rd16(g + G_TYPE) & GTYP_REQGADGET)) req_end(iw);   /* GACT_ENDGADGET */
                break;
            }
            post(iw, IDCMP_MOUSEBUTTONS, 0xE8, (uint32_t)ev->qual, 0);         /* SELECTUP */
        } else if (ev->button == 3) {
            if ((fl & WFLG_RMBTRAP) || !rd32(iw->win + W_MENUSTRIP))
                post(iw, IDCMP_MOUSEBUTTONS, ev->down ? 0x69 : 0xE9, (uint32_t)ev->qual, 0);
            else if (ev->down) {
                if (!iw->active) activate(iw);
                if (iw->own) { int gx, gy; disp_mouse_global(ev->d, ev->x, ev->y, &gx, &gy); menu_begin(iw, gx, gy); }
                else menu_begin(iw, ev->x, ev->y);
            }
        } else {
            post(iw, IDCMP_MOUSEBUTTONS, ev->down ? 0x6A : 0xEA, (uint32_t)ev->qual, 0);
        }
        break;
    case DE_KEY: {
        uint32_t idcmp = rd32(iw->win + W_IDCMPFLAGS);
        if (con_of(iw)) { if (ev->down) con_key(con_of(iw), ev->vanilla, ev->rawkey, (uint32_t)ev->qual); break; }
        if (menu_hotkey(iw, ev)) break;
        /* Right-Amiga (host: Win/Cmd key, or AltGr) + key: menu shortcut */
        if (ev->down && (ev->qual & 0xA0) && ev->key && rd32(iw->win + W_MENUSTRIP) && menu_shortcut(iw, ev->key)) break;
        if (iw->pressed == 5 && ev->rawkey >= 0) {     /* an active custom gadget gets the keys */
            int x0 = (int16_t)rd16(iw->win + W_MOUSEX), y0 = (int16_t)rd16(iw->win + W_MOUSEY);
            if (bo_input(iw, iw->pgad, x0, y0, 4, (uint32_t)ev->qual, ev->rawkey | (ev->down ? 0 : 0x80)) != 1) iw->pressed = 0;
            break;
        }
        if (iw->strgad && ev->down) {
            if (ev->vanilla >= 0 || ev->rawkey == 0x4F || ev->rawkey == 0x4E) string_key(iw, ev->vanilla, ev->rawkey);
            break;
        }
        if (iw->strgad) break;
        int typing = ev->rawkey >= 0 && (ev->rawkey <= 0x3A || ev->rawkey == 0x40) && !(ev->qual & 0x8);
        if (ev->down && ev->vanilla >= 0 && (idcmp & IDCMP_VANILLAKEY)) {
            post(iw, IDCMP_VANILLAKEY, (uint32_t)ev->vanilla, (uint32_t)ev->qual, 0);
            break;
        }
        if (ev->rawkey < 0 || !(idcmp & IDCMP_RAWKEY)) break;
        if ((idcmp & IDCMP_VANILLAKEY) && (typing || ev->vanilla >= 0)) break;   /* delivered as VANILLAKEY */
        post(iw, IDCMP_RAWKEY, (uint32_t)ev->rawkey | (ev->down ? 0 : 0x80), (uint32_t)ev->qual, 0);
        break;
    }
    case DE_TEXT:
        if (con_of(iw)) { for (const char *p = ev->text; *p; p++) con_key(con_of(iw), (unsigned char)*p, -1, (uint32_t)ev->qual); break; }
        for (const char *p = ev->text; *p; p++) {
            if (iw->strgad) string_key(iw, (unsigned char)*p, -1);
            else post(iw, IDCMP_VANILLAKEY, (unsigned char)*p, (uint32_t)ev->qual, 0);
        }
        break;
    }
}

/* Scripted input for automated tests:
 * AMI68X_EVENTS="300:click:40:30;600:key:a;900:close"  (ms after the first window) */
static void scripted(void)
{
    static const char *p;
    static int started, busy, held;   /* held: the scripted buttons down, as qualifier bits */
    if (!started) { p = getenv("AMI68X_EVENTS"); started = 1; }
    if (busy) return;              /* a gadget dispatcher drawing re-enters the pump: events stay in order */
    busy = 1;
    while (p && *p) {
        char cmd[256];
        size_t n = strcspn(p, ";");
        if (n >= sizeof cmd) n = sizeof cmd - 1;
        memcpy(cmd, p, n); cmd[n] = 0;
        int t = atoi(cmd);
        if (now_ms() - t0_ms < (uint64_t)t) break;
        p += n + (p[n] == ';');
        iwin_t *iw = NULL;
        for (int i = 0; i < MAXWIN; i++) if (wins[i] && (!iw || wins[i]->serial > iw->serial)) iw = wins[i];
        if (!iw) continue;
        char *f[5] = { 0 };
        int nf = 0;
        for (char *s = cmd, *save = NULL, *tok = strtok_r(s, ":", &save); tok && nf < 5; tok = strtok_r(NULL, ":", &save)) f[nf++] = tok;
        if (nf < 2) continue;
        disp_event_t ev;
        memset(&ev, 0, sizeof ev);
        ev.rawkey = ev.vanilla = -1;
        ev.d = iw->own ? iw->cv->disp : iw->scr->cv->disp;
        /* coordinates are relative to the newest window; "@x" means the screen's own */
        int absolute = nf > 2 && f[2][0] == '@';
        int ax = nf > 2 ? atoi(f[2] + absolute) : 0, ay = nf > 3 ? atoi(f[3]) : 0;
        if (!iw->own && !absolute) { ax += iw->x; ay += iw->y; }
        if (!strcmp(f[1], "click") || !strcmp(f[1], "rclick") || !strcmp(f[1], "sclick")) {
            if (f[1][0] == 's') ev.qual = 1;                /* with left Shift */
            ev.type = DE_MOTION; ev.x = ax; ev.y = ay; disp_warp(ev.d, ax, ay); handle(&ev);
            ev.type = DE_BUTTON; ev.button = f[1][0] == 'r' ? 3 : 1; ev.down = 1; handle(&ev);
            ev.down = 0; handle(&ev);
        } else if (!strcmp(f[1], "lost")) {             /* the left button went up over another program's window */
            held &= ~0x4000;
        } else if (!strcmp(f[1], "move")) {
            ev.qual |= held;
            ev.type = DE_MOTION; ev.x = ax; ev.y = ay; disp_warp(ev.d, ax, ay); handle(&ev);
        } else if (!strcmp(f[1], "down") || !strcmp(f[1], "up") || !strcmp(f[1], "rdown") || !strcmp(f[1], "rup")) {
            int b = f[1][0] == 'r' ? 0x2000 : 0x4000, dn = f[1][f[1][0] == 'r'] == 'd';
            ev.qual |= held;
            ev.type = DE_MOTION; ev.x = ax; ev.y = ay; disp_warp(ev.d, ax, ay); handle(&ev);
            held = dn ? held | b : held & ~b;
            ev.qual = (ev.qual & ~0x7000) | held;
            ev.type = DE_BUTTON; ev.button = f[1][0] == 'r' ? 3 : 1; ev.down = dn; handle(&ev);
        } else if (!strcmp(f[1], "amiga") && nf > 2) {          /* Right-Amiga + key */
            ev.type = DE_KEY; ev.down = 1; ev.qual = 0x80; ev.key = (unsigned char)f[2][0]; handle(&ev);
            ev.down = 0; handle(&ev);
        } else if (!strcmp(f[1], "raw") && nf > 2) {           /* a raw key code and the qualifiers, hexadecimal */
            ev.type = DE_KEY; ev.down = 1; ev.rawkey = (int)strtol(f[2], NULL, 16);
            ev.qual = nf > 3 ? (int)strtol(f[3], NULL, 16) : 0; handle(&ev);
            ev.down = 0; handle(&ev);
        } else if (!strcmp(f[1], "key") && nf > 2) {
            static const struct { const char *n; int raw, van; } named[] = {
                { "return", 0x44, 13 }, { "esc", 0x45, 27 }, { "bs", 0x41, 8 }, { "tab", 0x42, 9 }, { "del", 0x46, 127 },
                { "up", 0x4C, -1 }, { "down", 0x4D, -1 }, { "right", 0x4E, -1 }, { "left", 0x4F, -1 }, { "space", 0x40, -1 } };
            int done = 0;
            for (unsigned k = 0; k < sizeof named / sizeof *named; k++)
                if (!strcmp(f[2], named[k].n)) {
                    ev.type = DE_KEY; ev.down = 1; ev.rawkey = named[k].raw; ev.vanilla = named[k].van; handle(&ev);
                    if (!strcmp(f[2], "space")) { disp_event_t te = ev; te.type = DE_TEXT; strcpy(te.text, " "); handle(&te); }
                    ev.down = 0; handle(&ev);
                    done = 1;
                }
            for (const char *p = f[2]; !done && *p; p++) {
                /* as from a keyboard: a letter comes as its key, then as text */
                static const char rows[] = "qwertyuiop\0\0\0\0\0\0asdfghjkl\0\0\0\0\0\0\0\0zxcvbnm";
                const char *at = *p >= 'a' && *p <= 'z' ? memchr(rows, *p, sizeof rows) : NULL;
                int raw = at ? 0x10 + (int)(at - rows) : *p >= '1' && *p <= '9' ? *p - '0' : *p == '0' ? 0x0A : -1;
                disp_event_t k = ev;
                if (raw >= 0) { k.type = DE_KEY; k.down = 1; k.rawkey = raw; k.vanilla = -1; handle(&k); }
                disp_event_t t = ev;
                t.type = DE_TEXT; t.text[0] = *p; t.text[1] = 0; handle(&t);
                if (raw >= 0) { k.down = 0; handle(&k); }
            }
        } else if (!strcmp(f[1], "front") && nf > 2) {   /* the window whose title starts so becomes the target */
            for (int k = 0; k < MAXWIN; k++) {
                iwin_t *w = wins[k];
                uint32_t tp = w ? rd32(w->win + W_TITLE) : 0;
                char *t = tp ? host_str(tp) : NULL;
                if (t && !strncmp(t, f[2], strlen(f[2]))) w->serial = ++win_serial;
                free(t);
            }
        } else if (!strcmp(f[1], "close")) {
            ev.type = DE_CLOSE; ev.x = ax; ev.y = ay; handle(&ev);   /* on a custom screen: the window there */
        } else if (!strcmp(f[1], "resize") && nf > 3 && iw->own) {
            disp_resize(iw->cv->disp, atoi(f[2]), atoi(f[3]));
            ev.type = DE_RESIZE; ev.w = atoi(f[2]); ev.h = atoi(f[3]); handle(&ev);
        } else if (!strcmp(f[1], "menus")) {             /* the menus of every window, on stderr */
            for (int k = 0; k < MAXWIN; k++) {
                iwin_t *w = wins[k];
                if (!w) continue;
                if (rd32(w->win + W_MENUSTRIP)) fprintf(stderr, "menus of a window\n");
                for (uint32_t m = rd32(w->win + W_MENUSTRIP), nm = 0; m && mem_valid(m, 30) && nm < 31; m = rd32(m + MN_NEXT), nm++) {
                    char *name = guest_title(rd32(m + MN_NAME));
                    fprintf(stderr, "menu %s:", name);
                    free(name);
                    for (uint32_t it = rd32(m + MN_FIRSTITEM), ni = 0; it && mem_valid(it, 34) && ni < 64; it = rd32(it + MI_NEXT), ni++) {
                        uint32_t fill = rd32(it + MI_FILL);
                        char *t = (rd16(it + MI_FLAGS) & 2) && fill && mem_valid(fill, 20) ? guest_title(rd32(fill + 12)) : strdup("(immagine)");
                        fprintf(stderr, " [%s]", t);
                        free(t);
                    }
                    fputc('\n', stderr);
                }
            }
        } else if (!strcmp(f[1], "snapall") && nf > 2) {   /* every window: prefix-serial-title */
            gfx_present_all();
            for (int k = 0; k < MAXWIN; k++) {
                iwin_t *w = wins[k];
                if (!w) continue;
                char t[40] = "", nm[128];
                uint32_t tp = rd32(w->win + 32);          /* Window.Title */
                for (int j = 0; tp && j < 39 && rd8(tp + (uint32_t)j); j++) {
                    int ch = rd8(tp + (uint32_t)j);
                    t[j] = isalnum(ch) ? (char)ch : '_';
                    t[j + 1] = 0;
                }
                snprintf(nm, sizeof nm, "%.40s-%d-%s", f[2], w->serial, t);
                if (w->own) snapshot(w->cv, nm);
            }
            if (iw && !iw->own) snapshot(iw->scr->cv, f[2]);
        } else if (!strcmp(f[1], "desktop")) {           /* the Workbench's size and its windows, on stderr */
            fprintf(stderr, "desktop %dx%d, scale %.3f\n", wb.w, wb.h, g_disp_scale);
            for (int k = 0; k < MAXWIN; k++) {
                iwin_t *w = wins[k];
                char *t = w && w->own ? guest_title(rd32(w->win + W_TITLE)) : NULL;
                if (t) fprintf(stderr, "window %s: %d,%d %dx%d\n", t, w->x, w->y, w->w, w->h);
                free(t);
            }
        } else if (!strcmp(f[1], "hostsnap") && nf > 2) {   /* the window as the host shows it, scaled */
            const char *dir = getenv("AMI68X_SNAPDIR");
            char path[1024];
            gfx_present_all();
            if (dir && snprintf(path, sizeof path, "%s/%s.bmp", dir, f[2]) < (int)sizeof path) disp_save_window(ev.d, path);
        } else if (!strcmp(f[1], "snap") && nf > 2) {
            gfx_present_all();
            snapshot(iw->own ? iw->cv : iw->scr->cv, f[2]);
            if (ms.ov && mo.cv) { char mn[96]; snprintf(mn, sizeof mn, "%.80s-menu", f[2]); snapshot(mo.cv, mn); }
        }
    }
    busy = 0;
}

static void intui_pump(int timeout_ms)
{
    dos_pending_poll();
    fresh_refresh();
    reclaim();
    scripted();
    menu_wait();
    gfx_present_all();
    disp_event_t ev;
    if (disp_poll(&ev, timeout_ms)) {
        handle(&ev);
        while (disp_poll(&ev, 0)) handle(&ev);
    }
    uint64_t t = now_ms();
    static uint64_t last_gtick;
    if (t - last_gtick >= 100) {                         /* timer events for active custom gadgets */
        last_gtick = t;
        for (int i = 0; i < MAXWIN; i++) {
            iwin_t *iw = wins[i];
            if (!iw || iw->pressed != 5) continue;
            int x0 = (int16_t)rd16(iw->win + W_MOUSEX), y0 = (int16_t)rd16(iw->win + W_MOUSEY);
            if (bo_input(iw, iw->pgad, x0, y0, 5, 0, 0) != 1) iw->pressed = 0;
        }
    }
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *iw = wins[i];
        if (!iw || !iw->active || !(rd32(iw->win + W_IDCMPFLAGS) & IDCMP_INTUITICKS)) continue;
        if (t - iw->last_tick < 100) continue;
        iw->last_tick = t;
        uint32_t up = rd32(iw->win + W_USERPORT);
        if (iw->tick_msg && up && msg_queued(up, iw->tick_msg)) continue;   /* one at a time */
        iw->tick_msg = post(iw, IDCMP_INTUITICKS, 0, 0, 0);
    }
    gfx_present_all();
}

/* at exit: save snapshots of what is still open */
void intui_shutdown(void)
{
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i] && wins[i]->own) {
            char name[32];
            gfx_present_all();
            snprintf(name, sizeof name, "window%d", wins[i]->serial);
            snapshot(wins[i]->cv, name);
        }
    for (int i = 0; i < 8; i++) if (cscreens[i]) snapshot(cscreens[i]->cv, "screen");
}

#include "asl.inc"
#include "console.inc"
#include "datatypes.inc"
#include "colorwheel.inc"
#include "gels.inc"

/* ------------------------------------------------------------------ */

static const native_def_t intuition_natives[] = {
    { "OpenWindow", i_OpenWindow }, { "OpenWindowTagList", i_OpenWindowTagList }, { "CloseWindow", i_CloseWindow },
    { "OpenScreen", i_OpenScreen }, { "OpenScreenTagList", i_OpenScreenTagList }, { "CloseScreen", i_CloseScreen },
    { "QueryOverscan", i_QueryOverscan }, { "AllocRemember", i_AllocRemember }, { "InitRequester", i_InitRequester }, { "FreeRemember", i_FreeRemember },
    { "LockPubScreen", i_LockPubScreen }, { "SetIPrefs", i_SetIPrefs }, { "PubScreenStatus", i_PubScreenStatus }, { "UnlockPubScreen", i_Nop }, { "OpenWorkBench", i_OpenWorkBench }, { "GetPrefs", i_GetPrefs }, { "GetDefPrefs", i_GetDefPrefs }, { "SetPrefs", i_SetPrefs }, { "SetMouseQueue", i_SetMouseQueue },
    { "AlohaWorkbench", i_Nop },   /* Workbench says hello: nothing to send it */
    { "CloseWorkBench", i_CloseWorkBench }, { "WBenchToFront", i_True }, { "WBenchToBack", i_True },
    { "GetDefaultPubScreen", i_GetDefaultPubScreen }, { "GetScreenData", i_GetScreenData },
    { "GetScreenDrawInfo", i_GetScreenDrawInfo }, { "FreeScreenDrawInfo", i_Nop }, { "ViewPortAddress", i_ViewPortAddress },
    { "ScreenToFront", i_Nop }, { "ScreenToBack", i_Nop }, { "ShowTitle", i_Nop }, { "MakeScreen", i_Zero },
    { "RethinkDisplay", i_Zero }, { "RemakeDisplay", i_Zero },
    { "ModifyIDCMP", i_ModifyIDCMP }, { "SetWindowTitles", i_SetWindowTitles }, { "RefreshWindowFrame", i_RefreshWindowFrame },
    { "ActivateWindow", i_ActivateWindow }, { "WindowToFront", i_WindowToFront }, { "WindowToBack", i_WindowToBack },
    { "MoveWindowInFrontOf", i_MoveWindowInFrontOf },
    { "LockPubScreenList", i_LockPubScreenList }, { "UnlockPubScreenList", i_UnlockPubScreenList },
    { "MoveWindow", i_MoveWindow }, { "SizeWindow", i_SizeWindow }, { "ChangeWindowBox", i_ChangeWindowBox }, { "ZipWindow", i_ZipWindow },
    { "WindowLimits", i_WindowLimits }, { "ReportMouse", i_ReportMouse }, { "BeginRefresh", i_BeginRefresh }, { "EndRefresh", i_EndRefresh },
    { "SetPointer", i_Nop }, { "ClearPointer", i_Nop }, { "SetWindowPointerA", i_Nop },
    { "SetMenuStrip", i_SetMenuStrip }, { "ClearMenuStrip", i_ClearMenuStrip }, { "ResetMenuStrip", i_ResetMenuStrip },
    { "OnMenu", i_OnMenu }, { "OffMenu", i_OffMenu }, { "ItemAddress", i_ItemAddress },
    { "DisplayBeep", i_DisplayBeep }, { "CurrentTime", i_CurrentTime }, { "DoubleClick", i_DoubleClick },
    { "PrintIText", i_PrintIText }, { "DrawBorder", i_DrawBorder }, { "DrawImage", i_DrawImage },
    { "DrawImageState", i_DrawImageState }, { "EraseImage", i_EraseImage }, { "IntuiTextLength", i_IntuiTextLength },
    { "AddGadget", i_AddGadget }, { "AddGList", i_AddGList }, { "RemoveGadget", i_RemoveGadget }, { "RemoveGList", i_RemoveGList },
    { "RefreshGadgets", i_RefreshGadgets }, { "RefreshGList", i_RefreshGList }, { "OnGadget", i_OnGadget },
    { "OffGadget", i_OffGadget }, { "ActivateGadget", i_ActivateGadget }, { "ModifyProp", i_NewModifyProp },
    { "NewModifyProp", i_NewModifyProp },
    { "EasyRequestArgs", i_EasyRequestArgs }, { "AutoRequest", i_AutoRequest },
    { "BuildEasyRequestArgs", i_BuildEasyRequestArgs }, { "BuildSysRequest", i_BuildSysRequest },
    { "SysReqHandler", i_SysReqHandler }, { "FreeSysRequest", i_FreeSysRequest },
    { "LockIBase", i_Zero }, { "UnlockIBase", i_Nop }, { "Request", i_Request }, { "EndRequest", i_EndRequest },
    { 0, 0 }
};

void intui_init(void)
{
    extern int (*g_backfill_fn)(uint32_t, int, int, int, int);
    g_backfill_fn = rp_backfill;
    disp_own_pixels();
    hle_register("intuition.library", intuition_natives);
    hle_register("gadtools.library", gadtools_natives);
    hle_register("gadtools.library", gadtools_gadget_natives);
    hle_register("asl.library", asl_natives);
    hle_register("intuition.library", boopsi_natives);
    hle_register("datatypes.library", dt_natives);
    cw_lib_register();
    static const native_def_t ly_natives[] = { { "WhichLayer", ly_WhichLayer }, { 0, 0 } };
    hle_register("layers.library", ly_natives);
    hle_register("graphics.library", gel_natives);
    g_compose_hook = compose_all;
    g_screen_writeback = screen_writeback;
    g_screen_sync = screen_sync;
    g_screen_at = screen_at;
}

void intui_lib_init(uint32_t base)
{
    ibase = base;
    gfx_ensure_font();
    wb_init();
    if (!scratch_rp) { scratch_rp = mem_alloc(RP_SIZE, MEMF_PUBLIC); gfx_init_rastport(scratch_rp); }
    bo_init();
}
