/* asl.library: file, font and screen mode requesters.
 *
 * Included by intuition.c.  A requester is a real Intuition window (on the
 * Workbench it becomes a native window of its own) filled with GadTools
 * gadgets, created through the same natives the guest uses.  AslRequest()
 * runs a modal loop on the window's IDCMP port and pumps the host events, so
 * scripted input (AMI68X_EVENTS) drives it like any other window. */

#include <dirent.h>
#include <sys/stat.h>
#include <stdarg.h>

#define ASL_TB 0x80080000u
#define ASLT(n) (ASL_TB + (n))

#define ASL_FileRequest 0
#define ASL_FontRequest 1
#define ASL_ScreenModeRequest 2

#define FRF_DOPATTERNS 0x01
#define FRF_DOMULTISELECT 0x08
#define FRF_DOSAVEMODE 0x20
#define FRF_DRAWERSONLY 0x01
#define FRF_FILTERDRAWERS 0x02
#define FRF_REJECTICONS 0x04

#define FOF_DOFRONTPEN 0x01
#define FOF_DOBACKPEN 0x02
#define FOF_DOSTYLE 0x04
#define FOF_DODRAWMODE 0x08
#define FOF_FIXEDWIDTHONLY 0x10

/* struct FileRequester / FontRequester / ScreenModeRequester (NDK 3.2) */
#define FR_FILE 4
#define FR_DRAWER 8
#define FR_LEFTEDGE 22
#define FR_NUMARGS 32
#define FR_ARGLIST 36
#define FR_USERDATA 40
#define FR_PATTERN 52
#define FO_ATTR 8
#define FO_FRONTPEN 16
#define FO_BACKPEN 17
#define FO_DRAWMODE 18
#define FO_USERDATA 20
#define FO_LEFTEDGE 24
#define FO_TATTR 32
#define SM_DISPLAYID 0
#define SM_DISPLAYWIDTH 4
#define SM_DISPLAYHEIGHT 8
#define SM_DISPLAYDEPTH 12
#define SM_OVERSCANTYPE 14
#define SM_AUTOSCROLL 16
#define SM_BITMAPWIDTH 18
#define SM_BITMAPHEIGHT 22
#define SM_LEFTEDGE 26
#define SM_USERDATA 44

typedef struct {
    uint32_t req;                          /* the guest structure */
    int type;
    uint32_t size;
    char *title, *pos, *neg;
    int left, top, width, height;          /* window box, -1 = default */
    uint32_t parentwin, screen, userdata;
    /* file */
    char drawer[512], file[256], pattern[128];
    uint32_t fl1, fl2;
    char *accept, *reject;
    int showvol;
    uint32_t g_file, g_drawer, g_pattern;  /* result strings */
    uint32_t g_args, g_argsz;              /* WBArg array + names */
    int nargs;
    /* font */
    char fname[64];
    int fsize, fstyle, fflags, fpen, bpen, dmode, minh, maxh, maxfp, maxbp;
    uint32_t fofl;
    char *sample;
    uint32_t g_fname;
    /* screen mode */
    uint32_t dispid;
    int dw, dh, dd, ovs, ascroll;
    int dow, doh, dod, doovs, doas, minw, maxw, minhh, maxhh, mind, maxd;
} aslreq_t;

#define MAXASL 64
static aslreq_t *aslreqs[MAXASL];

static aslreq_t *asl_find(uint32_t req)
{
    if (!req) return NULL;
    for (int i = 0; i < MAXASL; i++) if (aslreqs[i] && aslreqs[i]->req == req) return aslreqs[i];
    return NULL;
}

static void set_hstr(char **dst, uint32_t src)
{
    free(*dst);
    *dst = src ? host_str(src) : NULL;
}

/* a pattern as ParsePattern() left it (marker byte + source) or plain */
static char *pattern_src(uint32_t p)
{
    if (!p) return NULL;
    return host_str(rd8(p) == 0x80 || rd8(p) == 0x81 ? p + 1 : p);
}

static void asl_tags(aslreq_t *r, uint32_t tags)
{
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4), tag = rd32(t);
        if (tag < ASL_TB || tag > ASLT(140)) continue;
        int n = (int)(tag - ASL_TB);
        switch (n) {                                   /* common to all three */
        case 1: set_hstr(&r->title, v); continue;
        case 2: r->parentwin = v; continue;
        case 3: r->left = (int16_t)v; continue;
        case 4: r->top = (int16_t)v; continue;
        case 5: r->width = (int16_t)v; continue;
        case 6: r->height = (int16_t)v; continue;
        case 18: set_hstr(&r->pos, v); continue;
        case 19: set_hstr(&r->neg, v); continue;
        case 40: r->screen = v; continue;
        case 52: r->userdata = v; continue;
        }
        if (r->type == ASL_FileRequest) {
            char *s;
            switch (n) {
            case 8: s = v ? host_str(v) : strdup(""); snprintf(r->file, sizeof r->file, "%s", s); free(s); break;
            case 9: s = v ? host_str(v) : strdup(""); snprintf(r->drawer, sizeof r->drawer, "%s", s); free(s); break;
            case 10: s = v ? host_str(v) : strdup(""); snprintf(r->pattern, sizeof r->pattern, "%s", s); free(s); break;
            case 20: r->fl1 = v; break;
            case 22: r->fl2 = v; break;
            case 44: r->fl1 = v ? r->fl1 | FRF_DOSAVEMODE : r->fl1 & ~FRF_DOSAVEMODE; break;
            case 45: r->fl1 = v ? r->fl1 | FRF_DOMULTISELECT : r->fl1 & ~FRF_DOMULTISELECT; break;
            case 46: r->fl1 = v ? r->fl1 | FRF_DOPATTERNS : r->fl1 & ~FRF_DOPATTERNS; break;
            case 47: r->fl2 = v ? r->fl2 | FRF_DRAWERSONLY : r->fl2 & ~FRF_DRAWERSONLY; break;
            case 60: r->fl2 = v ? r->fl2 | FRF_REJECTICONS : r->fl2 & ~FRF_REJECTICONS; break;
            case 61: free(r->reject); r->reject = pattern_src(v); break;
            case 62: free(r->accept); r->accept = pattern_src(v); break;
            case 63: r->fl2 = v ? r->fl2 | FRF_FILTERDRAWERS : r->fl2 & ~FRF_FILTERDRAWERS; break;
            case 130: r->showvol = v != 0; break;
            }
        } else if (r->type == ASL_FontRequest) {
            char *s;
            switch (n) {
            case 10: s = v ? host_str(v) : strdup("topaz.font"); snprintf(r->fname, sizeof r->fname, "%s", s); free(s); break;
            case 11: r->fsize = (int)v; break;
            case 12: r->fstyle = (int)v; break;
            case 13: r->fflags = (int)v; break;
            case 14: r->fpen = (int)v; break;
            case 15: r->bpen = (int)v; break;
            case 16: r->minh = (int)v; break;
            case 17: r->maxh = (int)v; break;
            case 20: r->fofl = v; break;
            case 44: r->fofl = v ? r->fofl | FOF_DOFRONTPEN : r->fofl & ~FOF_DOFRONTPEN; break;
            case 45: r->fofl = v ? r->fofl | FOF_DOBACKPEN : r->fofl & ~FOF_DOBACKPEN; break;
            case 46: r->fofl = v ? r->fofl | FOF_DOSTYLE : r->fofl & ~FOF_DOSTYLE; break;
            case 47: r->fofl = v ? r->fofl | FOF_DODRAWMODE : r->fofl & ~FOF_DODRAWMODE; break;
            case 48: r->fofl = v ? r->fofl | FOF_FIXEDWIDTHONLY : r->fofl & ~FOF_FIXEDWIDTHONLY; break;
            case 59: r->dmode = (int)v; break;
            case 66: r->maxfp = (int)v; break;
            case 67: r->maxbp = (int)v; break;
            case 133: set_hstr(&r->sample, v); break;
            }
        } else {
            switch (n) {
            case 100: r->dispid = v; break;
            case 101: r->dw = (int)v; break;
            case 102: r->dh = (int)v; break;
            case 103: r->dd = (int)v; break;
            case 104: r->ovs = (int)v; break;
            case 105: r->ascroll = v != 0; break;
            case 109: r->dow = v != 0; break;
            case 110: r->doh = v != 0; break;
            case 111: r->dod = v != 0; break;
            case 112: r->doovs = v != 0; break;
            case 113: r->doas = v != 0; break;
            case 116: r->minw = (int)v; break;
            case 117: r->maxw = (int)v; break;
            case 118: r->minhh = (int)v; break;
            case 119: r->maxhh = (int)v; break;
            case 120: r->mind = (int)v; break;
            case 121: r->maxd = (int)v; break;
            }
        }
    }
}

/* the fields a program may read before (or after) a request */
static void asl_publish(aslreq_t *r)
{
    uint32_t q = r->req;
    if (r->type == ASL_FileRequest) {
        guest_strncpy(r->g_file, r->file, 256);
        guest_strncpy(r->g_drawer, r->drawer, 512);
        guest_strncpy(r->g_pattern, r->pattern, 128);
        wr32(q + FR_FILE, r->g_file);
        wr32(q + FR_DRAWER, r->g_drawer);
        wr32(q + FR_PATTERN, r->g_pattern);
        wr32(q + FR_USERDATA, r->userdata);
        wr32(q + FR_NUMARGS, (uint32_t)r->nargs);
        wr32(q + FR_ARGLIST, r->g_args);
    } else if (r->type == ASL_FontRequest) {
        guest_strncpy(r->g_fname, r->fname, 64);
        for (uint32_t a = FO_ATTR; a <= FO_TATTR; a += FO_TATTR - FO_ATTR) {
            wr32(q + a, r->g_fname);
            wr16(q + a + 4, (uint32_t)r->fsize);
            wr8(q + a + 6, (uint32_t)r->fstyle);
            wr8(q + a + 7, (uint32_t)r->fflags);
        }
        wr32(q + FO_TATTR + 8, 0);
        wr8(q + FO_FRONTPEN, (uint32_t)r->fpen);
        wr8(q + FO_BACKPEN, (uint32_t)r->bpen);
        wr8(q + FO_DRAWMODE, (uint32_t)r->dmode);
        wr32(q + FO_USERDATA, r->userdata);
    } else {
        wr32(q + SM_DISPLAYID, r->dispid);
        wr32(q + SM_DISPLAYWIDTH, (uint32_t)r->dw);
        wr32(q + SM_DISPLAYHEIGHT, (uint32_t)r->dh);
        wr16(q + SM_DISPLAYDEPTH, (uint32_t)r->dd);
        wr16(q + SM_OVERSCANTYPE, (uint32_t)r->ovs);
        wr16(q + SM_AUTOSCROLL, (uint32_t)(r->ascroll ? 1 : 0));
        wr32(q + SM_BITMAPWIDTH, (uint32_t)r->dw);
        wr32(q + SM_BITMAPHEIGHT, (uint32_t)r->dh);
        wr32(q + SM_USERDATA, r->userdata);
    }
    if (r->width > 0) {
        uint32_t at = r->type == ASL_FileRequest ? FR_LEFTEDGE : r->type == ASL_FontRequest ? FO_LEFTEDGE : SM_LEFTEDGE;
        wr16(q + at, (uint32_t)r->left); wr16(q + at + 2, (uint32_t)r->top);
        wr16(q + at + 4, (uint32_t)r->width); wr16(q + at + 6, (uint32_t)r->height);
    }
}

static void free_args(aslreq_t *r)
{
    for (int i = 0; i < r->nargs; i++) dos_unlock(rd32(r->g_args + 8 * (uint32_t)i));
    if (r->g_args) mem_free(r->g_args, r->g_argsz);
    r->g_args = 0; r->g_argsz = 0; r->nargs = 0;
}

/* ------------------------------------------------------------------ */
/* the requester session: window, gadgets, guest scratch memory        */

typedef struct { char name[108]; int dir; long long size; } aslent_t;    /* dir: 0 file 1 drawer 2 volume */
typedef struct { char name[64]; int sizes[16]; int nsizes; } aslfont_t;
typedef struct { const char *name; uint32_t id; int w, h; } aslmode_t;

static const aslmode_t asl_modes[] = {
    { "PAL:LowRes", 0x00021000, 320, 256 }, { "PAL:HighRes", 0x00029000, 640, 256 },
    { "PAL:SuperHighRes", 0x00029020, 1280, 256 }, { "PAL:LowRes Laced", 0x00021004, 320, 512 },
    { "PAL:HighRes Laced", 0x00029004, 640, 512 }, { "PAL:SuperHighRes Laced", 0x00029024, 1280, 512 },
    { "NTSC:LowRes", 0x00011000, 320, 200 }, { "NTSC:HighRes", 0x00019000, 640, 200 },
    { "NTSC:SuperHighRes", 0x00019020, 1280, 200 }, { "NTSC:LowRes Laced", 0x00011004, 320, 400 },
    { "NTSC:HighRes Laced", 0x00019004, 640, 400 }, { "NTSC:SuperHighRes Laced", 0x00019024, 1280, 400 },
};
#define NMODES ((int)(sizeof asl_modes / sizeof *asl_modes))

enum { AG_LIST = 1, AG_PATTERN, AG_DRAWER, AG_FILE, AG_OK, AG_VOLUMES, AG_PARENT, AG_CANCEL,
       AG_SIZES, AG_SIZE, AG_BOLD, AG_ITALIC, AG_ULINE, AG_FPEN, AG_BPEN, AG_DMODE,
       AG_WIDTH, AG_HEIGHT, AG_DEPTH, AG_OSCAN, AG_ASCROLL, AG_MAX };

typedef struct {
    cpu_t *c;
    aslreq_t *r;
    iwin_t *iw;
    uint32_t perm, pused, psize;           /* guest memory for the whole session */
    uint32_t tmp, tused, tsize;            /* reset at every layout */
    uint32_t ctx;                          /* where CreateContext stores the list */
    uint32_t prev;
    uint32_t gad[AG_MAX];
    uint32_t lists[2], nodes[2], nodesz[2];
    struct { const char *h; uint32_t g; } strs[32];
    int nstrs;
    uint32_t cy_oscan, cy_dmode;
    int done, ok;
    int lastidx;
    uint64_t lastt;
    aslent_t *ents;
    int nents;
    uint8_t *marks;
    aslfont_t *fonts;
    int nfonts, fsel;
    int modes[NMODES], nmodes, msel;
    int sx, sy, sw, sh;                    /* font sample box */
} asls_t;

static uint32_t a_take(uint32_t base, uint32_t *used, uint32_t size, uint32_t n)
{
    n = (n + 3) & ~3u;
    if (*used + n > size) fatal("asl: out of scratch memory");
    uint32_t a = base + *used;
    *used += n;
    for (uint32_t i = 0; i < n; i += 4) wr32(a + i, 0);
    return a;
}
static uint32_t a_perm(asls_t *S, uint32_t n) { return a_take(S->perm, &S->pused, S->psize, n); }
static uint32_t a_tmp(asls_t *S, uint32_t n) { return a_take(S->tmp, &S->tused, S->tsize, n); }

/* a guest copy of a host string that lives as long as the session */
static uint32_t a_str(asls_t *S, const char *s)
{
    if (!s) return 0;
    for (int i = 0; i < S->nstrs; i++) if (S->strs[i].h == s) return S->strs[i].g;
    uint32_t g = a_perm(S, (uint32_t)strlen(s) + 1);
    guest_strncpy(g, s, (uint32_t)strlen(s) + 1);
    if (S->nstrs < 32) { S->strs[S->nstrs].h = s; S->strs[S->nstrs].g = g; S->nstrs++; }
    return g;
}

/* call one of our natives as the guest would, preserving the registers */
static uint32_t ncall(asls_t *S, native_fn fn, uint32_t d0, uint32_t d1, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3)
{
    cpu_t *c = S->c;
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->d[0] = d0; c->d[1] = d1; c->a[0] = a0; c->a[1] = a1; c->a[2] = a2; c->a[3] = a3;
    fn(c);
    uint32_t r = c->d[0];
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
    return r;
}

#define PT_LEFT 0x01
#define PT_RIGHT 0x02
#define PT_ABOVE 0x04
#define PT_IN 0x10

/* create a GadTools gadget at inner coordinates; varargs: tag, value, ..., 0 */
static uint32_t mkgad(asls_t *S, int id, int kind, int x, int y, int w, int h, const char *label, uint32_t place, ...)
{
    uint32_t ng = a_tmp(S, 32), tl = a_tmp(S, 8 * 12), p = tl;
    wr16(ng + 0, (uint32_t)(x + S->iw->bl));
    wr16(ng + 2, (uint32_t)(y + S->iw->bt));
    wr16(ng + 4, (uint32_t)w);
    wr16(ng + 6, (uint32_t)h);
    wr32(ng + 8, a_str(S, label));
    wr16(ng + 16, (uint32_t)id);
    wr32(ng + 18, place);
    wr32(ng + 22, 1);                                      /* VisualInfo */
    va_list ap;
    va_start(ap, place);
    for (int k = 0; k < 11; k++) {
        uint32_t t = va_arg(ap, uint32_t);
        if (!t) break;
        wr32(p, t); wr32(p + 4, va_arg(ap, uint32_t)); p += 8;
    }
    va_end(ap);
    wr32(p, 0);
    uint32_t g = ncall(S, gt_CreateGadgetA, (uint32_t)kind, 0, S->prev, ng, tl, 0);
    if (g) { S->prev = g; S->gad[id] = g; }
    return g;
}

static int iw_depth(iwin_t *iw) { return iw->scr->depth > 0 ? iw->scr->depth : 3; }

static gtgad_t *agt(asls_t *S, int id) { return S->gad[id] ? gt_find(S->gad[id]) : NULL; }

static void gad_redraw(asls_t *S, int id)
{
    if (S->gad[id]) { render_gadget(S->iw, S->gad[id]); gfx_after_draw(); }
}

static void str_get(asls_t *S, int id, char *out, size_t max)
{
    out[0] = 0;
    if (!S->gad[id]) return;
    char *s = host_str(rd32(rd32(S->gad[id] + G_SPECIAL)));
    snprintf(out, max, "%s", s);
    free(s);
}

static void str_set(asls_t *S, int id, const char *s)
{
    uint32_t g = S->gad[id];
    if (!g) return;
    uint32_t si = rd32(g + G_SPECIAL);
    guest_strncpy(rd32(si), s, rd16(si + 10));
    int n = (int)strlen(s);
    wr16(si + 8, (uint32_t)(n < (int)rd16(si + 10) ? n : 0));
    wr16(si + 12, 0);
    gad_redraw(S, id);
}

static void int_set(asls_t *S, int id, int v)
{
    char n[16];
    snprintf(n, sizeof n, "%d", v);
    str_set(S, id, n);
    if (S->gad[id]) wr32(rd32(S->gad[id] + G_SPECIAL) + 28, (uint32_t)v);
}

/* replace the labels of a listview with host strings */
static void lv_set(asls_t *S, int which, int id, char **names, int n)
{
    if (S->nodes[which]) mem_free(S->nodes[which], S->nodesz[which]);
    S->nodes[which] = 0;
    uint32_t lh = S->lists[which], total = 0;
    list_init(lh);
    for (int i = 0; i < n; i++) total += 16 + (((uint32_t)strlen(names[i]) + 4) & ~3u);
    if (n) {
        uint32_t p = S->nodes[which] = mem_alloc(total, MEMF_PUBLIC | MEMF_CLEAR);
        S->nodesz[which] = total;
        for (int i = 0; i < n; i++) {
            uint32_t len = (uint32_t)strlen(names[i]);
            guest_strncpy(p + 16, names[i], len + 1);
            wr32(p + LN_NAME, p + 16);
            list_addtail(lh, p);
            p += 16 + ((len + 4) & ~3u);
        }
    }
    gtgad_t *gt = agt(S, id);
    if (gt) { gt->labels = lh; gt->top = 0; gt->selected = -1; gad_redraw(S, id); }
}

static void lv_select(asls_t *S, int id, int idx)
{
    gtgad_t *gt = agt(S, id);
    if (!gt) return;
    gt->selected = idx;
    gt->total = list_count(gt->labels);
    if (idx >= 0 && gt->visible > 0) {
        if (idx < gt->top) gt->top = idx;
        if (idx >= gt->top + gt->visible) gt->top = idx - gt->visible + 1;
    }
    gad_redraw(S, id);
}

static int lv_cols(asls_t *S, int id)
{
    gtgad_t *gt = agt(S, id);
    int c = gt ? (gt->w - 16 - 8) / 8 : 30;
    return c < 8 ? 8 : c;
}

/* (re)create all the gadgets for the current window size */
static void asl_layout(asls_t *S);

static void asl_relayout(asls_t *S)
{
    iwin_t *iw = S->iw;
    uint32_t win = iw->win, first = rd32(S->ctx);
    if (first) {
        remove_glist(win, first, -1);
        iw->strgad = 0;
        iw->pressed = 0;
        ncall(S, gt_FreeGadgets, 0, 0, first, 0, 0, 0);
        wr32(S->ctx, 0);
    }
    memset(S->gad, 0, sizeof S->gad);
    gfx_rp_fill(iw->rp, iw->bl, iw->bt, iw->w - iw->br - 1, iw->h - iw->bb - 1, pen(iw->scr, P_BACKGROUND), JAM2);
    S->tused = 0;
    S->prev = ncall(S, gt_CreateContext, 0, 0, S->ctx, 0, 0, 0);
    asl_layout(S);
    add_glist(win, rd32(S->ctx), -1, -1, 0);
    render_gadgets(iw, rd32(S->ctx), -1);
    draw_frame(iw);
    gfx_after_draw();
}

/* OK / Cancel style buttons along the bottom; returns the y above them */
static int bottom_buttons(asls_t *S, int W, int H, const char **lab, const int *ids, int n)
{
    int m = 4, bh = 14, y = H - m - bh, gap = 4;
    int bw = (W - 2 * m - (n - 1) * gap) / n;
    if (n == 2) {                                          /* OK left, Cancel right */
        int w0 = 8 * (int)strlen(lab[0]) + 24, w1 = 8 * (int)strlen(lab[1]) + 24;
        bw = w0 > w1 ? w0 : w1;
        if (bw < 80) bw = 80;
        if (bw > (W - 2 * m - gap) / 2) bw = (W - 2 * m - gap) / 2;
        mkgad(S, ids[0], BUTTON_KIND, m, y, bw, bh, lab[0], PT_IN, 0);
        mkgad(S, ids[1], BUTTON_KIND, W - m - bw, y, bw, bh, lab[1], PT_IN, 0);
    } else {
        for (int i = 0; i < n; i++) mkgad(S, ids[i], BUTTON_KIND, m + i * (bw + gap), y, bw, bh, lab[i], PT_IN, 0);
    }
    return y - gap;
}

/* ------------------------------------------------------------------ */
/* file requester                                                      */

static int ent_cmp(const void *pa, const void *pb)
{
    const aslent_t *a = pa, *b = pb;
    if ((a->dir != 0) != (b->dir != 0)) return a->dir ? -1 : 1;    /* drawers first */
    return strcasecmp(a->name, b->name);
}

static void fr_fill(asls_t *S)
{
    int cols = lv_cols(S, AG_LIST), namew = cols - 8;
    if (namew < 4) namew = 4;
    char **names = calloc((size_t)S->nents + 1, sizeof *names);
    for (int i = 0; i < S->nents; i++) {
        aslent_t *e = &S->ents[i];
        char right[32];
        if (e->dir == 2) snprintf(right, sizeof right, "%s", strcasecmp(e->name, "SYS:") ? "Assign" : "Volume");
        else if (e->dir == 1) snprintf(right, sizeof right, "Drawer");
        else if (e->size < 10000000) snprintf(right, sizeof right, "%lld", e->size);
        else snprintf(right, sizeof right, "%lldK", e->size >> 10);
        names[i] = malloc((size_t)cols + 2);
        snprintf(names[i], (size_t)cols + 2, "%-*.*s %7s", namew, namew, e->name, right);
    }
    lv_set(S, 0, AG_LIST, names, S->nents);
    for (int i = 0; i < S->nents; i++) free(names[i]);
    free(names);
    gtgad_t *lv = agt(S, AG_LIST);
    if (lv && (S->r->fl1 & FRF_DOMULTISELECT)) { lv->marks = S->marks; lv->nmarks = S->nents; gad_redraw(S, AG_LIST); }
}

/* an entry of the drawer, if the requester's filters let it through */
typedef struct { asls_t *S; int cap; } frscan_t;

static void fr_consider(void *ud, const char *nm, int dir, long long size)
{
    frscan_t *x = ud;
    asls_t *S = x->S;
    aslreq_t *r = S->r;
    if (nm[0] == '.' || strlen(nm) > 107) return;
    if (!dir && (r->fl2 & FRF_DRAWERSONLY)) return;
    size_t l = strlen(nm);
    if ((r->fl2 & FRF_REJECTICONS) && l > 5 && !strcasecmp(nm + l - 5, ".info")) return;
    if (!dir || (r->fl2 & FRF_FILTERDRAWERS)) {
        if (r->accept && !amiga_match(r->accept, nm, 1)) return;
        if (r->reject && amiga_match(r->reject, nm, 1)) return;
        if ((r->fl1 & FRF_DOPATTERNS) && r->pattern[0] && !amiga_match(r->pattern, nm, 1)) return;
    }
    if (S->nents == x->cap) { x->cap = x->cap ? x->cap * 2 : 64; S->ents = realloc(S->ents, (size_t)x->cap * sizeof *S->ents); }
    aslent_t *e = &S->ents[S->nents++];
    snprintf(e->name, sizeof e->name, "%s", nm);
    e->dir = dir;
    e->size = size;
}

static void fr_scan(asls_t *S)
{
    aslreq_t *r = S->r;
    free(S->ents); S->ents = NULL; S->nents = 0;
    frscan_t fx = { S, 0 };
    int cap = 0;
#define ADD_ENT(nm, d, sz) do { \
        if (S->nents == cap) { cap = cap ? cap * 2 : 64; S->ents = realloc(S->ents, (size_t)cap * sizeof *S->ents); } \
        aslent_t *e_ = &S->ents[S->nents++]; snprintf(e_->name, sizeof e_->name, "%s", nm); e_->dir = (d); e_->size = (sz); } while (0)
    if (r->showvol) {
        const char *name, *host;
        for (int i = 0; dos_assign_get(i, &name, &host); i++) {
            if (!strcasecmp(name, "PROGDIR")) continue;
            char v[40];
            snprintf(v, sizeof v, "%s:", name);
            ADD_ENT(v, 2, 0);
        }
        const char *vn;
        for (int i = 0; (vn = dos_handler_volume(i)); i++) {     /* mounted disks and handlers */
            char v[40];
            snprintf(v, sizeof v, "%.30s:", vn);
            ADD_ENT(v, 2, 0);
        }
    } else if (dos_handler_list(r->drawer, fr_consider, &fx) >= 0) {
        cap = fx.cap;                              /* a drawer on a disk image or a handler's device */
    } else {
        char *h = dos_to_host(r->drawer);
        DIR *d = h ? opendir(h) : NULL;
        struct dirent *de;
        while (d && (de = readdir(d))) {
            const char *nm = de->d_name;
            if (nm[0] == '.' || strlen(nm) > 107) continue;
            char full[PATH_MAX];
            struct stat st;
            snprintf(full, sizeof full, "%s/%s", h, nm);
            if (stat(full, &st) != 0) continue;
            fx.cap = cap;
            fr_consider(&fx, nm, S_ISDIR(st.st_mode), (long long)st.st_size);
            cap = fx.cap;
        }
        if (d) closedir(d);
        free(h);
    }
#undef ADD_ENT
    qsort(S->ents, (size_t)S->nents, sizeof *S->ents, ent_cmp);
    free(S->marks);
    S->marks = calloc((size_t)S->nents + 1, 1);
    S->lastidx = -1;
    fr_fill(S);
}

static void add_part(char *d, size_t max, const char *name)
{
    size_t n = strlen(d);
    if (n && d[n - 1] != ':' && d[n - 1] != '/') snprintf(d + n, max - n, "/%s", name);
    else snprintf(d + n, max - n, "%s", name);
}

static void fr_parent(char *d, size_t max)
{
    size_t n = strlen(d);
    if (!n || d[n - 1] == ':' || d[n - 1] == '/') {     /* make it absolute first */
        char *h = dos_to_host(d);
        if (!h) return;
        char a[512];
        dos_to_amiga(h, a, sizeof a);
        free(h);
        snprintf(d, max, "%s", a);
        n = strlen(d);
        if (!n || d[n - 1] == ':') return;                 /* a root has no parent */
    }
    char *sl = strrchr(d, '/'), *co = strrchr(d, ':');
    if (sl && (!co || sl > co)) *sl = 0;
    else if (co) co[1] = 0;
    else d[0] = 0;
}

static void fr_layout(asls_t *S, int W, int H)
{
    aslreq_t *r = S->r;
    const char *lab[4] = { r->pos ? r->pos : (r->fl1 & FRF_DOSAVEMODE) ? "Save" : "OK", "Volumes", "Parent", r->neg ? r->neg : "Cancel" };
    const int ids[4] = { AG_OK, AG_VOLUMES, AG_PARENT, AG_CANCEL };
    int m = 4, rh = 14, gap = 3, lx = m + 8 * 8;
    int y = bottom_buttons(S, W, H, lab, ids, 4);
    if (!(r->fl2 & FRF_DRAWERSONLY)) {
        y -= rh;
        mkgad(S, AG_FILE, STRING_KIND, lx, y, W - m - lx, rh, "File", PT_LEFT, GTST_String, a_str(S, r->file), GTST_MaxChars, 254, 0);
        y -= gap;
    }
    y -= rh;
    mkgad(S, AG_DRAWER, STRING_KIND, lx, y, W - m - lx, rh, "Drawer", PT_LEFT, GTST_String, a_str(S, r->drawer), GTST_MaxChars, 510, 0);
    y -= gap;
    if (r->fl1 & FRF_DOPATTERNS) {
        y -= rh;
        mkgad(S, AG_PATTERN, STRING_KIND, lx, y, W - m - lx, rh, "Pattern", PT_LEFT, GTST_String, a_str(S, r->pattern), GTST_MaxChars, 126, 0);
        y -= gap;
    }
    int lh = y - m;
    lh = 4 + ((lh - 4) / LV_ROW) * LV_ROW;
    if (lh < 4 + 3 * LV_ROW) lh = 4 + 3 * LV_ROW;
    mkgad(S, AG_LIST, LISTVIEW_KIND, m, m, W - 2 * m, lh, NULL, 0, GTLV_Labels, S->lists[0],
          GTLV_ShowSelected, (r->fl1 & FRF_DOMULTISELECT) ? 0xFFFFFFFFu : 0, 0);
    gtgad_t *lv = agt(S, AG_LIST);
    if (lv && (r->fl1 & FRF_DOMULTISELECT)) lv->showsel = 0;
}

static void fr_read_strings(asls_t *S)
{
    aslreq_t *r = S->r;
    if (S->gad[AG_FILE]) str_get(S, AG_FILE, r->file, sizeof r->file);
    if (S->gad[AG_DRAWER]) str_get(S, AG_DRAWER, r->drawer, sizeof r->drawer);
    if (S->gad[AG_PATTERN]) str_get(S, AG_PATTERN, r->pattern, sizeof r->pattern);
}

/* fr_ArgList: one WBArg (own lock on the drawer + name) per file */
static void fr_set_args(aslreq_t *r, const char **names, int n)
{
    free_args(r);
    uint32_t first = n ? dos_lock_amiga(r->drawer) : 0;   /* on the host or a handler's device */
    if (n && first) {
        uint32_t sz = 8 * (uint32_t)n;
        for (int i = 0; i < n; i++) sz += ((uint32_t)strlen(names[i]) + 4) & ~3u;
        r->g_args = mem_alloc(sz, MEMF_PUBLIC | MEMF_CLEAR);
        r->g_argsz = sz;
        uint32_t s = r->g_args + 8 * (uint32_t)n;
        for (int i = 0; i < n; i++) {
            wr32(r->g_args + 8 * (uint32_t)i, i ? dos_lock_amiga(r->drawer) : first);
            wr32(r->g_args + 8 * (uint32_t)i + 4, s);
            guest_strncpy(s, names[i], (uint32_t)strlen(names[i]) + 1);
            s += ((uint32_t)strlen(names[i]) + 4) & ~3u;
        }
        r->nargs = n;
    }
}

static void fr_accept(asls_t *S)
{
    aslreq_t *r = S->r;
    fr_read_strings(S);
    if (r->fl2 & FRF_DRAWERSONLY) r->file[0] = 0;
    /* fr_ArgList: the marked files (multi-select) or the File gadget */
    const char *names[256];
    int n = 0;
    if ((r->fl1 & FRF_DOMULTISELECT) && !r->showvol)
        for (int i = 0; i < S->nents && n < 256; i++) if (S->marks[i] && !S->ents[i].dir) names[n++] = S->ents[i].name;
    if (!n && r->file[0]) names[n++] = r->file;
    fr_set_args(r, names, n);
    S->done = S->ok = 1;
}

static void fr_event(asls_t *S, int id, uint32_t code, uint32_t qual)
{
    aslreq_t *r = S->r;
    switch (id) {
    case AG_LIST: {
        int idx = (int)code;
        if (idx < 0 || idx >= S->nents) break;
        aslent_t *e = &S->ents[idx];
        uint64_t t = now_ms();
        int dbl = idx == S->lastidx && t - S->lastt < 500;
        S->lastidx = idx; S->lastt = t;
        if (e->dir == 2) {
            snprintf(r->drawer, sizeof r->drawer, "%s", e->name);
            r->showvol = 0;
            str_set(S, AG_DRAWER, r->drawer);
            fr_scan(S);
        } else if (e->dir == 1) {
            str_get(S, AG_DRAWER, r->drawer, sizeof r->drawer);
            add_part(r->drawer, sizeof r->drawer, e->name);
            str_set(S, AG_DRAWER, r->drawer);
            fr_scan(S);
        } else {
            if (r->fl1 & FRF_DOMULTISELECT) {
                if (qual & 3) S->marks[idx] = !S->marks[idx];
                else { memset(S->marks, 0, (size_t)S->nents); S->marks[idx] = 1; }
                gad_redraw(S, AG_LIST);
            }
            str_set(S, AG_FILE, e->name);
            if (dbl) fr_accept(S);
        }
        break;
    }
    case AG_PATTERN:
        str_get(S, AG_PATTERN, r->pattern, sizeof r->pattern);
        if (!r->showvol) fr_scan(S);
        break;
    case AG_DRAWER:
        str_get(S, AG_DRAWER, r->drawer, sizeof r->drawer);
        r->showvol = 0;
        fr_scan(S);
        break;
    case AG_FILE:
        if (code == 13) fr_accept(S);
        break;
    case AG_OK: fr_accept(S); break;
    case AG_VOLUMES: r->showvol = 1; fr_scan(S); break;
    case AG_PARENT:
        str_get(S, AG_DRAWER, r->drawer, sizeof r->drawer);
        if (r->showvol) r->showvol = 0;
        else fr_parent(r->drawer, sizeof r->drawer);
        str_set(S, AG_DRAWER, r->drawer);
        fr_scan(S);
        break;
    case AG_CANCEL: S->done = 1; break;
    }
}

/* ------------------------------------------------------------------ */
/* font requester                                                      */

static int int_cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

static void fo_add_size(aslfont_t *f, int sz)
{
    for (int i = 0; i < f->nsizes; i++) if (f->sizes[i] == sz) return;
    if (f->nsizes < 16) f->sizes[f->nsizes++] = sz;
}

static int font_cmp(const void *a, const void *b) { return strcasecmp(((const aslfont_t *)a)->name, ((const aslfont_t *)b)->name); }

static void fo_scan(asls_t *S)
{
    aslreq_t *r = S->r;
    S->nfonts = 0;
    S->fonts = calloc(64, sizeof *S->fonts);
    snprintf(S->fonts[0].name, sizeof S->fonts[0].name, "topaz.font");
    fo_add_size(&S->fonts[0], 8);
    fo_add_size(&S->fonts[0], 9);
    S->nfonts = 1;
    /* FONTS: if it is assigned: name.font plus a name/ drawer with one file per size */
    const char *n0, *h0;
    int have = 0;
    for (int i = 0; dos_assign_get(i, &n0, &h0); i++) if (!strcasecmp(n0, "FONTS")) have = 1;
    char *h = have ? dos_to_host("FONTS:") : NULL;
    DIR *d = h ? opendir(h) : NULL;
    struct dirent *de;
    while (d && (de = readdir(d)) && S->nfonts < 64) {
        size_t l = strlen(de->d_name);
        if (l < 6 || l >= 60 || strcasecmp(de->d_name + l - 5, ".font")) continue;
        aslfont_t *f = NULL;
        for (int i = 0; i < S->nfonts; i++) if (!strcasecmp(S->fonts[i].name, de->d_name)) f = &S->fonts[i];
        if (!f) { f = &S->fonts[S->nfonts++]; snprintf(f->name, sizeof f->name, "%s", de->d_name); }
        char sub[PATH_MAX];
        snprintf(sub, sizeof sub, "%s/%.*s", h, (int)(l - 5), de->d_name);
        DIR *sd = opendir(sub);
        struct dirent *se;
        while (sd && (se = readdir(sd))) if (atoi(se->d_name) > 0) fo_add_size(f, atoi(se->d_name));
        if (sd) closedir(sd);
    }
    if (d) closedir(d);
    free(h);
    qsort(S->fonts, (size_t)S->nfonts, sizeof *S->fonts, font_cmp);
    for (int i = 0; i < S->nfonts; i++) {                  /* size limits */
        aslfont_t *f = &S->fonts[i];
        int k = 0;
        for (int j = 0; j < f->nsizes; j++)
            if ((!r->minh || f->sizes[j] >= r->minh) && (!r->maxh || f->sizes[j] <= r->maxh)) f->sizes[k++] = f->sizes[j];
        f->nsizes = k;
        qsort(f->sizes, (size_t)k, sizeof(int), int_cmp);
    }
    S->fsel = 0;
    for (int i = 0; i < S->nfonts; i++) if (!strcasecmp(S->fonts[i].name, r->fname)) S->fsel = i;
}

static void fo_sizes(asls_t *S)
{
    aslfont_t *f = &S->fonts[S->fsel];
    char *names[16], buf[16][8];
    int sel = -1;
    for (int i = 0; i < f->nsizes; i++) {
        snprintf(buf[i], sizeof buf[i], "%d", f->sizes[i]);
        names[i] = buf[i];
        if (f->sizes[i] == S->r->fsize) sel = i;
    }
    lv_set(S, 1, AG_SIZES, names, f->nsizes);
    lv_select(S, AG_SIZES, sel);
}

static void fo_sample(asls_t *S)
{
    aslreq_t *r = S->r;
    iwin_t *iw = S->iw;
    uint32_t rp = iw->rp;
    int x = S->sx + iw->bl, y = S->sy + iw->bt, w = S->sw, h = S->sh;
    if (w < 8 || h < 8) return;
    int bg = r->dmode == JAM2 ? r->bpen : pen(iw->scr, P_BACKGROUND);
    gfx_rp_fill(rp, x + 2, y + 1, x + w - 3, y + h - 2, bg, JAM2);
    gt_bevel(iw, x, y, w, h, 1);
    const char *t = r->sample ? r->sample : "AaBbCcDdEeFf 0123";
    int n = (int)strlen(t), room = (w - 12) / 8;
    if (n > room) n = room;
    /* the sample in the font itself, when it can be loaded */
    uint32_t tf = gfx_open_disk_font(r->fname, r->fsize);
    int fh = gfx_font_height(tf, NULL);
    while (n > 0 && gfx_text_width(tf, (const uint8_t *)t, n) > w - 12) n--;
    int ty = y + (h - fh) / 2, tx = x + 6;
    if (ty < y + 1) ty = y + 1;
    int mode = r->dmode == 2 ? COMPLEMENT : JAM1;
    gfx_rp_text_font(rp, tf, tx, ty, (const uint8_t *)t, n, r->fpen, bg, mode, r->fstyle & 7);
    if (tf) wr16(tf + 30, rd16(tf + 30) - 1);                  /* tf_Accessors */
    gfx_after_draw();
}

static void fo_layout(asls_t *S, int W, int H)
{
    aslreq_t *r = S->r;
    const char *lab[2] = { r->pos ? r->pos : "OK", r->neg ? r->neg : "Cancel" };
    const int ids[2] = { AG_OK, AG_CANCEL };
    int m = 4, gap = 3, rh = 14;
    int y = bottom_buttons(S, W, H, lab, ids, 2);
    if (r->fofl & (FOF_DOFRONTPEN | FOF_DOBACKPEN)) {
        int ph = 18, depth = 1;
        while ((1 << depth) < (1 << iw_depth(S->iw)) && depth < 5) depth++;
        y -= ph;
        int half = (W - 2 * m - 2 * 48) / 2;
        if (r->fofl & FOF_DOFRONTPEN)
            mkgad(S, AG_FPEN, PALETTE_KIND, m + 48, y, half - gap, ph, "Text", PT_LEFT, GTPA_Depth, (uint32_t)depth, GTPA_Color, (uint32_t)r->fpen, 0);
        if (r->fofl & FOF_DOBACKPEN)
            mkgad(S, AG_BPEN, PALETTE_KIND, W - m - half, y, half, ph, "Field", PT_LEFT, GTPA_Depth, (uint32_t)depth, GTPA_Color, (uint32_t)r->bpen, 0);
        y -= gap;
    }
    if (r->fofl & FOF_DODRAWMODE) {
        y -= rh;
        mkgad(S, AG_DMODE, CYCLE_KIND, m + 48, y, W - 2 * m - 48, rh, "Mode", PT_LEFT, GTCY_Labels, S->cy_dmode,
              GTCY_Active, (uint32_t)(r->dmode > 2 ? 0 : r->dmode), 0);
        y -= gap;
    }
    if (r->fofl & FOF_DOSTYLE) {                           /* label, checkbox, label, checkbox... */
        static const char *names[3] = { "Bold", "Italic", "Underlined" };
        static const int ids3[3] = { AG_BOLD, AG_ITALIC, AG_ULINE }, bits[3] = { 2, 4, 1 };
        int x = m, total = 0;
        for (int i = 0; i < 3; i++) total += 8 * (int)strlen(names[i]) + 4 + 26;
        int sp = (W - 2 * m - total) / 2;
        if (sp < 4) sp = 4;
        y -= 11;
        for (int i = 0; i < 3; i++) {
            x += 8 * (int)strlen(names[i]) + 4;
            mkgad(S, ids3[i], CHECKBOX_KIND, x, y, 26, 11, names[i], PT_LEFT, GTCB_Checked, (uint32_t)((r->fstyle & bits[i]) != 0), 0);
            x += 26 + sp;
        }
        y -= gap;
    }
    S->sh = 28;
    y -= S->sh;
    S->sx = m; S->sy = y; S->sw = W - 2 * m;
    y -= gap;
    int sw = 64, lh = y - m - rh - gap;
    lh = 4 + ((lh - 4) / LV_ROW) * LV_ROW;
    if (lh < 4 + 3 * LV_ROW) lh = 4 + 3 * LV_ROW;
    mkgad(S, AG_LIST, LISTVIEW_KIND, m, m, W - 2 * m - sw - gap, lh + rh + gap, NULL, 0, GTLV_Labels, S->lists[0], GTLV_ShowSelected, 0, 0);
    mkgad(S, AG_SIZES, LISTVIEW_KIND, W - m - sw, m, sw, lh, NULL, 0, GTLV_Labels, S->lists[1], GTLV_ShowSelected, 0, 0);
    mkgad(S, AG_SIZE, INTEGER_KIND, W - m - sw, m + lh + gap, sw, rh, NULL, 0, GTIN_Number, (uint32_t)r->fsize, GTIN_MaxChars, 4, 0);
}

static void fo_fill(asls_t *S)
{
    char **names = calloc((size_t)S->nfonts + 1, sizeof *names);
    for (int i = 0; i < S->nfonts; i++) {
        names[i] = strdup(S->fonts[i].name);
        char *dot = strrchr(names[i], '.');
        if (dot && !strcasecmp(dot, ".font")) *dot = 0;
    }
    lv_set(S, 0, AG_LIST, names, S->nfonts);
    for (int i = 0; i < S->nfonts; i++) free(names[i]);
    free(names);
    lv_select(S, AG_LIST, S->fsel);
    fo_sizes(S);
    fo_sample(S);
}

static void fo_event(asls_t *S, int id, uint32_t code)
{
    aslreq_t *r = S->r;
    uint64_t t = now_ms();
    switch (id) {
    case AG_LIST: {
        int idx = (int)code;
        if (idx < 0 || idx >= S->nfonts) break;
        int dbl = idx == S->lastidx && t - S->lastt < 500;
        S->lastidx = idx; S->lastt = t;
        S->fsel = idx;
        snprintf(r->fname, sizeof r->fname, "%s", S->fonts[idx].name);
        fo_sizes(S);
        if (dbl) S->done = S->ok = 1;
        break;
    }
    case AG_SIZES: {
        aslfont_t *f = &S->fonts[S->fsel];
        if ((int)code >= f->nsizes) break;
        int dbl = (int)code + 1000 == S->lastidx && t - S->lastt < 500;
        S->lastidx = (int)code + 1000; S->lastt = t;
        r->fsize = f->sizes[code];
        int_set(S, AG_SIZE, r->fsize);
        if (dbl) S->done = S->ok = 1;
        break;
    }
    case AG_SIZE: {
        r->fsize = (int)rd32(rd32(S->gad[AG_SIZE] + G_SPECIAL) + 28);
        aslfont_t *f = &S->fonts[S->fsel];
        int sel = -1;
        for (int i = 0; i < f->nsizes; i++) if (f->sizes[i] == r->fsize) sel = i;
        lv_select(S, AG_SIZES, sel);
        if (code == 13) S->done = S->ok = 1;
        break;
    }
    case AG_BOLD: r->fstyle = code ? r->fstyle | 2 : r->fstyle & ~2; break;
    case AG_ITALIC: r->fstyle = code ? r->fstyle | 4 : r->fstyle & ~4; break;
    case AG_ULINE: r->fstyle = code ? r->fstyle | 1 : r->fstyle & ~1; break;
    case AG_FPEN: r->fpen = (int)code; break;
    case AG_BPEN: r->bpen = (int)code; break;
    case AG_DMODE: r->dmode = (int)code; break;
    case AG_OK:
        if (S->gad[AG_SIZE]) {
            char b[16];
            str_get(S, AG_SIZE, b, sizeof b);
            if (atoi(b) > 0) r->fsize = atoi(b);
        }
        S->done = S->ok = 1;
        break;
    case AG_CANCEL: S->done = 1; break;
    }
    fo_sample(S);
}

/* ------------------------------------------------------------------ */
/* screen mode requester                                               */

static void sm_scan(asls_t *S)
{
    aslreq_t *r = S->r;
    S->nmodes = 0;
    S->msel = 0;
    for (int i = 0; i < NMODES; i++) {
        const aslmode_t *md = &asl_modes[i];
        if (r->minw && md->w < r->minw) continue;
        if (r->maxw && md->w > r->maxw) continue;
        if (r->minhh && md->h < r->minhh) continue;
        if (r->maxhh && md->h > r->maxhh) continue;
        if (md->id == r->dispid) S->msel = S->nmodes;
        S->modes[S->nmodes++] = i;
    }
}

static void sm_layout(asls_t *S, int W, int H)
{
    aslreq_t *r = S->r;
    const char *lab[2] = { r->pos ? r->pos : "OK", r->neg ? r->neg : "Cancel" };
    const int ids[2] = { AG_OK, AG_CANCEL };
    int m = 4, gap = 3, rh = 14, lx = m + 8 * 14;
    int y = bottom_buttons(S, W, H, lab, ids, 2);
    if (r->doas) { y -= 11; mkgad(S, AG_ASCROLL, CHECKBOX_KIND, lx, y, 26, 11, "AutoScroll", PT_LEFT, GTCB_Checked, (uint32_t)r->ascroll, 0); y -= gap; }
    if (r->doovs) {
        y -= rh;
        mkgad(S, AG_OSCAN, CYCLE_KIND, lx, y, W - m - lx, rh, "Overscan", PT_LEFT, GTCY_Labels, S->cy_oscan,
              GTCY_Active, (uint32_t)(r->ovs >= 1 && r->ovs <= 4 ? r->ovs - 1 : 0), 0);
        y -= gap;
    }
    if (r->dod) {
        y -= 11;
        int mn = r->mind ? r->mind : 1, mx = r->maxd ? r->maxd : 8;
        mkgad(S, AG_DEPTH, SLIDER_KIND, lx, y, W - m - lx - 24, 11, "Depth", PT_LEFT, GTSL_Min, (uint32_t)mn, GTSL_Max, (uint32_t)mx,
              GTSL_Level, (uint32_t)(r->dd < mn ? mn : r->dd > mx ? mx : r->dd), GTSL_LevelFormat, a_str(S, "%ld"),
              GTSL_MaxLevelLen, 2, GTSL_LevelPlace, PT_RIGHT, 0);
        y -= gap;
    }
    if (r->dow || r->doh) {
        y -= rh;
        if (r->dow) mkgad(S, AG_WIDTH, INTEGER_KIND, lx, y, 56, rh, "Width", PT_LEFT, GTIN_Number, (uint32_t)r->dw, GTIN_MaxChars, 5, 0);
        if (r->doh) mkgad(S, AG_HEIGHT, INTEGER_KIND, W - m - 56, y, 56, rh, "Height", PT_LEFT, GTIN_Number, (uint32_t)r->dh, GTIN_MaxChars, 5, 0);
        y -= gap;
    }
    int lh = y - m;
    lh = 4 + ((lh - 4) / LV_ROW) * LV_ROW;
    if (lh < 4 + 3 * LV_ROW) lh = 4 + 3 * LV_ROW;
    mkgad(S, AG_LIST, LISTVIEW_KIND, m, m, W - 2 * m, lh, NULL, 0, GTLV_Labels, S->lists[0], GTLV_ShowSelected, 0, 0);
}

static void sm_fill(asls_t *S)
{
    char *names[NMODES];
    for (int i = 0; i < S->nmodes; i++) names[i] = (char *)asl_modes[S->modes[i]].name;
    lv_set(S, 0, AG_LIST, names, S->nmodes);
    lv_select(S, AG_LIST, S->nmodes ? S->msel : -1);
}

static void sm_event(asls_t *S, int id, uint32_t code)
{
    aslreq_t *r = S->r;
    uint64_t t = now_ms();
    switch (id) {
    case AG_LIST: {
        int idx = (int)code;
        if (idx < 0 || idx >= S->nmodes) break;
        int dbl = idx == S->lastidx && t - S->lastt < 500;
        S->lastidx = idx; S->lastt = t;
        S->msel = idx;
        const aslmode_t *md = &asl_modes[S->modes[idx]];
        r->dispid = md->id; r->dw = md->w; r->dh = md->h;
        int_set(S, AG_WIDTH, r->dw);
        int_set(S, AG_HEIGHT, r->dh);
        if (dbl) S->done = S->ok = 1;
        break;
    }
    case AG_WIDTH: r->dw = (int)rd32(rd32(S->gad[AG_WIDTH] + G_SPECIAL) + 28); break;
    case AG_HEIGHT: r->dh = (int)rd32(rd32(S->gad[AG_HEIGHT] + G_SPECIAL) + 28); break;
    case AG_DEPTH: r->dd = (int)code; break;
    case AG_OSCAN: r->ovs = (int)code + 1; break;
    case AG_ASCROLL: r->ascroll = code != 0; break;
    case AG_OK:
        if (S->nmodes) {
            const aslmode_t *md = &asl_modes[S->modes[S->msel]];
            r->dispid = md->id;
            if (!r->dow) r->dw = md->w;
            if (!r->doh) r->dh = md->h;
        }
        if (S->gad[AG_WIDTH]) { char b[16]; str_get(S, AG_WIDTH, b, sizeof b); if (atoi(b) > 0) r->dw = atoi(b); }
        if (S->gad[AG_HEIGHT]) { char b[16]; str_get(S, AG_HEIGHT, b, sizeof b); if (atoi(b) > 0) r->dh = atoi(b); }
        S->done = S->ok = 1;
        break;
    case AG_CANCEL: S->done = 1; break;
    }
}

/* ------------------------------------------------------------------ */

static void asl_layout(asls_t *S)
{
    iwin_t *iw = S->iw;
    int W = iw->w - iw->bl - iw->br, H = iw->h - iw->bt - iw->bb;
    switch (S->r->type) {
    case ASL_FileRequest: fr_layout(S, W, H); break;
    case ASL_FontRequest: fo_layout(S, W, H); break;
    default: sm_layout(S, W, H); break;
    }
}

static void asl_fill(asls_t *S)
{
    switch (S->r->type) {
    case ASL_FileRequest: fr_fill(S); break;
    case ASL_FontRequest: fo_fill(S); break;
    default: sm_fill(S); break;
    }
}

/* No window could be opened (no display): the answer may come from the
 * environment.  AMI68X_ASL_FILE="drawer/file", AMI68X_ASL_FONT="name.font/size",
 * AMI68X_ASL_MODE="hex display id"; unset means Cancel. */
static int asl_headless(aslreq_t *r)
{
    static const char *vars[3] = { "AMI68X_ASL_FILE", "AMI68X_ASL_FONT", "AMI68X_ASL_MODE" };
    const char *a = getenv(vars[r->type]);
    dos_flush_all();
    fprintf(stderr, "[ASL %s requester%s%s]", r->type == ASL_FileRequest ? "file" : r->type == ASL_FontRequest ? "font" : "screen mode",
            r->title ? ": " : "", r->title ? r->title : "");
    if (!a || !*a) { fprintf(stderr, " -> cancel (set %s to answer)\n", vars[r->type]); return 0; }
    fprintf(stderr, " -> %s\n", a);
    if (r->type == ASL_FileRequest) {
        const char *sl = strrchr(a, '/'), *co = strrchr(a, ':');
        const char *cut = sl && (!co || sl > co) ? sl : co;
        if (cut) {
            snprintf(r->drawer, sizeof r->drawer, "%.*s", (int)(cut - a + (cut == co)), a);
            snprintf(r->file, sizeof r->file, "%s", cut + 1);
        } else {
            r->drawer[0] = 0;
            snprintf(r->file, sizeof r->file, "%s", a);
        }
        if (r->fl2 & FRF_DRAWERSONLY) {
            snprintf(r->drawer, sizeof r->drawer, "%s", a);
            r->file[0] = 0;
        }
        const char *one = r->file;
        fr_set_args(r, &one, r->file[0] ? 1 : 0);
    } else if (r->type == ASL_FontRequest) {
        const char *sl = strrchr(a, '/');
        snprintf(r->fname, sizeof r->fname, "%.*s", sl ? (int)(sl - a) : (int)strlen(a), a);
        if (sl) r->fsize = atoi(sl + 1);
    } else {
        const aslmode_t *md = NULL;
        r->dispid = (uint32_t)strtoul(a, NULL, 16);
        for (int i = 0; i < NMODES; i++) if (asl_modes[i].id == r->dispid) md = &asl_modes[i];
        if (md) { r->dw = md->w; r->dh = md->h; }
    }
    return 1;
}

static int asl_run(cpu_t *c, aslreq_t *r)
{
    asls_t S0, *S = &S0;
    memset(S, 0, sizeof *S);
    S->c = c;
    S->r = r;
    S->lastidx = -1;
    S->psize = 4096; S->perm = mem_alloc(S->psize, MEMF_PUBLIC | MEMF_CLEAR);
    S->tsize = 8192; S->tmp = mem_alloc(S->tsize, MEMF_PUBLIC | MEMF_CLEAR);
    S->ctx = a_perm(S, 4);
    S->lists[0] = a_perm(S, 16); list_init(S->lists[0]);
    S->lists[1] = a_perm(S, 16); list_init(S->lists[1]);
    static const char *oscan[] = { "Text Size", "Graphics Size", "Extreme Size", "Maximum Size" };
    static const char *dmodes[] = { "Text", "Text+Field", "Complement" };
    S->cy_oscan = a_perm(S, 4 * 5);
    for (int i = 0; i < 4; i++) wr32(S->cy_oscan + 4 * (uint32_t)i, a_str(S, oscan[i]));
    S->cy_dmode = a_perm(S, 4 * 4);
    for (int i = 0; i < 3; i++) wr32(S->cy_dmode + 4 * (uint32_t)i, a_str(S, dmodes[i]));

    /* where and how big */
    iwin_t *pw = r->parentwin ? find_win(r->parentwin) : NULL;
    gscreen_t *s = pw ? pw->scr : r->screen && find_screen(r->screen) ? find_screen(r->screen) : (wb_init(), &wb);
    int iwid = 0, ihgt = 0;
    switch (r->type) {
    case ASL_FileRequest: iwid = 320; ihgt = 186; break;
    case ASL_FontRequest:
        iwid = 320; ihgt = 160;
        if (r->fofl & FOF_DOSTYLE) ihgt += 14;
        if (r->fofl & FOF_DODRAWMODE) ihgt += 17;
        if (r->fofl & (FOF_DOFRONTPEN | FOF_DOBACKPEN)) ihgt += 21;
        break;
    default:
        iwid = 300; ihgt = 130 + (r->dow || r->doh ? 17 : 0) + (r->dod ? 14 : 0) + (r->doovs ? 17 : 0) + (r->doas ? 14 : 0);
        break;
    }
    const char *title = r->title ? r->title : r->type == ASL_FileRequest ? "Select a file"
                      : r->type == ASL_FontRequest ? "Select a font" : "Select a screen mode";
    uint32_t tl = a_tmp(S, 8 * 20), p = tl;
#define TAG(t, v) do { wr32(p, (t)); wr32(p + 4, (uint32_t)(v)); p += 8; } while (0)
    int x = r->left, y = r->top;
    int ww = r->width > 0 ? r->width : iwid + 8, hh = r->height > 0 ? r->height : ihgt + 11 + 10;
    if (r->left < 0 || r->width <= 0) {
        if (pw && !pw->own) { x = pw->x + (pw->w - ww) / 2; y = pw->y + 12; }
        else if (pw) { x = pw->x + 30; y = pw->y + 20; }
        else { x = (s->w - ww) / 2; y = (s->h - hh) / 3; }
        if (x < 0) x = 0;
        if (y < 0) y = 0;
    }
    TAG(0x80000064, x); TAG(0x80000065, y);
    TAG(0x80000066, ww); TAG(0x80000067, hh);
    TAG(0x8000006E, a_str(S, title));
    TAG(0x8000006A, IDCMP_GADGETUP | IDCMP_GADGETDOWN | IDCMP_MOUSEMOVE | IDCMP_NEWSIZE | IDCMP_CLOSEWINDOW |
                    IDCMP_VANILLAKEY | IDCMP_REFRESHWINDOW);
    TAG(0x8000006B, WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_SIZEGADGET | WFLG_SIZEBBOTTOM | WFLG_ACTIVATE);
    TAG(0x80000072, iwid * 3 / 4); TAG(0x80000073, ihgt * 3 / 4);
    TAG(0x80000074, 4096); TAG(0x80000075, 4096);
    if (!s->is_wb) TAG(0x80000070, s->guest);
    TAG(0, 0);
#undef TAG
    int ok = 0;
    uint32_t win = ncall(S, i_OpenWindowTagList, 0, 0, 0, tl, 0, 0);
    S->iw = win ? find_win(win) : NULL;
    if (!S->iw) {
        ok = asl_headless(r);
    } else {
        if (r->type == ASL_FontRequest) fo_scan(S);
        if (r->type == ASL_ScreenModeRequest) sm_scan(S);
        asl_relayout(S);
        if (r->type == ASL_FileRequest) fr_scan(S); else asl_fill(S);
        uint32_t up = rd32(win + W_USERPORT);
        while (!S->done) {
            uint32_t m = list_remhead(up + MP_MSGLIST);
            if (!m) {
                if (g_sigint) break;
                intui_pump(30);
                continue;
            }
            uint32_t cls = rd32(m + IM_CLASS), code = rd16(m + IM_CODE), qual = rd16(m + IM_QUALIFIER), ia = rd32(m + IM_IADDRESS);
            exec_reply_msg(m);
            if (cls == IDCMP_CLOSEWINDOW) break;
            if (cls == IDCMP_VANILLAKEY && code == 27) break;
            if (cls == IDCMP_NEWSIZE) {
                if (r->type == ASL_FileRequest) fr_read_strings(S);
                asl_relayout(S);
                asl_fill(S);
                continue;
            }
            int id = 0;
            if (cls == IDCMP_GADGETUP || cls == IDCMP_GADGETDOWN)
                for (int k = 1; k < AG_MAX; k++) if (S->gad[k] && S->gad[k] == ia) id = k;
            if (cls == IDCMP_VANILLAKEY && code == 13) id = AG_OK;
            if (!id || (cls == IDCMP_GADGETDOWN && id != AG_LIST && id != AG_DEPTH)) continue;
            if (r->type == ASL_FileRequest) fr_event(S, id, code, qual);
            else if (r->type == ASL_FontRequest) fo_event(S, id, code);
            else sm_event(S, id, code);
        }
        ok = S->ok;
        r->left = rd16(win + W_LEFTEDGE); r->top = rd16(win + W_TOPEDGE);
        r->width = rd16(win + W_WIDTH); r->height = rd16(win + W_HEIGHT);
        /* the port's signal may still be pending: it dies with the window */
        uint32_t t = exec_this_task();
        wr32(t + TC_SIGRECVD, rd32(t + TC_SIGRECVD) & ~(1u << (rd8(up + MP_SIGBIT) & 31)));
        uint32_t first = rd32(S->ctx);
        ncall(S, i_CloseWindow, 0, 0, win, 0, 0, 0);
        ncall(S, gt_FreeGadgets, 0, 0, first, 0, 0, 0);
    }
    for (int i = 0; i < 2; i++) if (S->nodes[i]) mem_free(S->nodes[i], S->nodesz[i]);
    mem_free(S->perm, S->psize);
    mem_free(S->tmp, S->tsize);
    free(S->ents); free(S->marks); free(S->fonts);
    asl_publish(r);
    return ok;
}

/* ------------------------------------------------------------------ */

NATIVE(asl_AllocAslRequest)
{
    int type = (int)D(0), i;
    D(0) = 0;
    if (type < 0 || type > 2) return 0;
    for (i = 0; i < MAXASL; i++) if (!aslreqs[i]) break;
    if (i == MAXASL) return 0;
    aslreq_t *r = calloc(1, sizeof *r);
    r->type = type;
    r->size = 64;
    r->req = mem_alloc(r->size, MEMF_PUBLIC | MEMF_CLEAR);
    r->left = r->top = -1;
    r->fpen = 1; r->bpen = 0; r->dmode = JAM1; r->fsize = 8;
    snprintf(r->fname, sizeof r->fname, "topaz.font");
    r->dispid = 0x00029000; r->dw = 640; r->dh = 256; r->dd = 2; r->ovs = 1;
    if (type == ASL_FileRequest) { r->g_file = mem_alloc(256, MEMF_PUBLIC | MEMF_CLEAR); r->g_drawer = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR); r->g_pattern = mem_alloc(128, MEMF_PUBLIC | MEMF_CLEAR); snprintf(r->pattern, sizeof r->pattern, "#?"); }
    if (type == ASL_FontRequest) r->g_fname = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    asl_tags(r, A(0));
    aslreqs[i] = r;
    asl_publish(r);
    D(0) = r->req;
    return 0;
}

NATIVE(asl_AllocFileRequest) { D(0) = ASL_FileRequest; A(0) = 0; return asl_AllocAslRequest(c); }

NATIVE(asl_FreeAslRequest)
{
    aslreq_t *r = asl_find(A(0));
    if (!r) return 0;
    free_args(r);
    if (r->g_file) { mem_free(r->g_file, 256); mem_free(r->g_drawer, 512); mem_free(r->g_pattern, 128); }
    if (r->g_fname) mem_free(r->g_fname, 64);
    mem_free(r->req, r->size);
    free(r->title); free(r->pos); free(r->neg); free(r->accept); free(r->reject); free(r->sample);
    for (int i = 0; i < MAXASL; i++) if (aslreqs[i] == r) aslreqs[i] = NULL;
    free(r);
    return 0;
}

NATIVE(asl_AslRequest)
{
    aslreq_t *r = asl_find(A(0));
    if (!r) { D(0) = 0; return 0; }
    asl_tags(r, A(1));
    D(0) = asl_run(c, r) ? 1 : 0;
    return 0;
}

NATIVE(asl_RequestFile) { A(1) = 0; return asl_AslRequest(c); }

static const native_def_t asl_natives[] = {
    { "AllocFileRequest", asl_AllocFileRequest }, { "FreeFileRequest", asl_FreeAslRequest },
    { "RequestFile", asl_RequestFile }, { "AllocAslRequest", asl_AllocAslRequest },
    { "FreeAslRequest", asl_FreeAslRequest }, { "AslRequest", asl_AslRequest },
    { "AbortAslRequest", i_Nop }, { "ActivateAslRequest", i_Nop },
    { 0, 0 }
};
