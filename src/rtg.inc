/* cybergraphics.library: RTG (retargetable graphics), included by gfx.c.
 *
 * A screen opened with SA_Depth > 8, or with one of the display modes
 * below, is a truecolor screen: its canvases keep a 0x00RRGGBB buffer next
 * to the pen buffer, pens are looked up in the palette when drawn, and the
 * host window shows the RGB buffer.  Bitmaps allocated deeper than 8 bits
 * (or as friends of a truecolor bitmap) are chunky ARGB32 buffers in guest
 * memory, so LockBitMapTagList() can hand out their address directly.
 * Locking a screen's BitMap copies what is shown into a guest buffer and
 * UnLockBitMap() writes the pixels that changed back into the layers. */

#define PIXFMT_LUT8 0
#define PIXFMT_RGB16 5
#define PIXFMT_RGB24 9
#define PIXFMT_ARGB32 11

#define RECTFMT_RGB 0
#define RECTFMT_RGBA 1
#define RECTFMT_ARGB 2
#define RECTFMT_LUT8 3
#define RECTFMT_GREY8 4
#define RECTFMT_RAW 5

typedef struct { int w, h, depth; } rtgmode_t;
static const rtgmode_t rtg_modes[] = {
    { 320, 240, 8 }, { 640, 480, 8 }, { 800, 600, 8 }, { 1024, 768, 8 },
    { 320, 240, 16 }, { 640, 480, 16 }, { 800, 600, 16 }, { 1024, 768, 16 },
    { 320, 240, 24 }, { 640, 480, 24 }, { 800, 600, 24 }, { 1024, 768, 24 },
    { 320, 240, 32 }, { 640, 480, 32 }, { 800, 600, 32 }, { 1024, 768, 32 },
};
#define NRTGMODES (int)(sizeof rtg_modes / sizeof rtg_modes[0])
#define RTG_ID_BASE 0x50010000u
#define RTG_ID(i) (RTG_ID_BASE + (uint32_t)(i) * 0x100u)
#define INVALID_ID 0xFFFFFFFFu

static int rtg_mode_index(uint32_t id)
{
    if (id < RTG_ID_BASE || (id - RTG_ID_BASE) % 0x100) return -1;
    uint32_t i = (id - RTG_ID_BASE) / 0x100;
    return i < (uint32_t)NRTGMODES ? (int)i : -1;
}

int rtg_mode_depth(uint32_t id)
{
    int i = rtg_mode_index(id);
    return i < 0 ? 0 : rtg_modes[i].depth;
}

void rtg_mode_size(uint32_t id, int *w, int *h)
{
    int i = rtg_mode_index(id);
    *w = i < 0 ? 640 : rtg_modes[i].w;
    *h = i < 0 ? 480 : rtg_modes[i].h;
}

static uint32_t rtg_tag(uint32_t tags, uint32_t tag, uint32_t def)
{
    for (int guard = 0; tags && guard < 256; guard++) {
        uint32_t t = rd32(tags), v = rd32(tags + 4);
        if (t == 0) break;                                    /* TAG_DONE */
        if (t == 1) { tags += 8; continue; }                  /* TAG_IGNORE */
        if (t == 2) { tags = v; continue; }                   /* TAG_MORE */
        if (t == 3) { tags += 8 * (v + 1); continue; }        /* TAG_SKIP */
        if (t == tag) return v;
        tags += 8;
    }
    return def;
}

/* ---- display modes ---- */

NATIVE(cgx_IsCyberModeID) { D(0) = rtg_mode_index(D(0)) >= 0; return 0; }

#define CYBRBIDTG_Depth 0x80050000u
#define CYBRBIDTG_NominalWidth 0x80050001u
#define CYBRBIDTG_NominalHeight 0x80050002u

NATIVE(cgx_BestCModeIDTagList)
{
    int depth = (int)rtg_tag(A(0), CYBRBIDTG_Depth, 8);
    int w = (int)rtg_tag(A(0), CYBRBIDTG_NominalWidth, 640);
    int h = (int)rtg_tag(A(0), CYBRBIDTG_NominalHeight, 480);
    int best = -1;
    int64_t bscore = (int64_t)1 << 30;
    for (int i = 0; i < NRTGMODES; i++) {
        const rtgmode_t *m = &rtg_modes[i];
        if (m->w < w || m->h < h || m->depth < depth) continue;
        int64_t score = (int64_t)(m->w - w) * (m->h - h) + (int64_t)(m->w - w + m->h - h) * 4 + (m->depth - depth) * 100000L;
        if (score < bscore) { bscore = score; best = i; }
    }
    D(0) = best < 0 ? INVALID_ID : RTG_ID(best);
    return 0;
}

#define CYBRMREQ_MinDepth 0x80040000u
#define CYBRMREQ_MaxDepth 0x80040001u
#define CYBRMREQ_MinWidth 0x80040002u
#define CYBRMREQ_MaxWidth 0x80040003u
#define CYBRMREQ_MinHeight 0x80040004u
#define CYBRMREQ_MaxHeight 0x80040005u

static int mode_ok(uint32_t tags, int i)
{
    const rtgmode_t *m = &rtg_modes[i];
    return m->depth >= (int)rtg_tag(tags, CYBRMREQ_MinDepth, 0) && m->depth <= (int)rtg_tag(tags, CYBRMREQ_MaxDepth, 32) &&
           m->w >= (int)rtg_tag(tags, CYBRMREQ_MinWidth, 0) && m->w <= (int)rtg_tag(tags, CYBRMREQ_MaxWidth, 16384) &&
           m->h >= (int)rtg_tag(tags, CYBRMREQ_MinHeight, 0) && m->h <= (int)rtg_tag(tags, CYBRMREQ_MaxHeight, 16384);
}

/* struct CyberModeNode { Node; char ModeText[32]; ULONG DisplayID; UWORD Width, Height, Depth; TagItem *DisplayTagList; } */
#define CMN_SIZE 60

NATIVE(cgx_AllocCModeListTagList)
{
    uint32_t tags = A(1);
    uint32_t list = mem_alloc(14, MEMF_PUBLIC | MEMF_CLEAR);
    list_init(list);
    for (int i = 0; i < NRTGMODES; i++) {
        if (!mode_ok(tags, i)) continue;
        uint32_t n = mem_alloc(CMN_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
        char txt[32];
        snprintf(txt, sizeof txt, "AMI68X: %dx%dx%d", rtg_modes[i].w, rtg_modes[i].h, rtg_modes[i].depth);
        guest_strncpy(n + 14, txt, 32);
        wr32(n + 10, n + 14);                                 /* ln_Name */
        wr32(n + 46, RTG_ID(i));
        wr16(n + 50, (uint32_t)rtg_modes[i].w);
        wr16(n + 52, (uint32_t)rtg_modes[i].h);
        wr16(n + 54, (uint32_t)rtg_modes[i].depth);
        list_addtail(list, n);
    }
    D(0) = list;
    return 0;
}

NATIVE(cgx_FreeCModeList)
{
    uint32_t list = A(0);
    if (!list) return 0;
    for (uint32_t n; (n = list_remhead(list));) mem_free(n, CMN_SIZE);
    mem_free(list, 14);
    return 0;
}

/* no requester: AMI68X_CGX_MODE=WxHxD picks the mode, else the first that fits */
NATIVE(cgx_CModeRequestTagList)
{
    uint32_t tags = A(1);
    const char *env = getenv("AMI68X_CGX_MODE");
    int w, h, d;
    D(0) = 0;
    if (env && sscanf(env, "%dx%dx%d", &w, &h, &d) == 3) {
        for (int i = 0; i < NRTGMODES; i++)
            if (rtg_modes[i].w == w && rtg_modes[i].h == h && rtg_modes[i].depth == d) { D(0) = RTG_ID(i); return 0; }
        return 0;
    }
    if (env) return 0;                                         /* e.g. "cancel" */
    for (int i = 0; i < NRTGMODES; i++)
        if (mode_ok(tags, i) && rtg_modes[i].depth >= 16) { D(0) = RTG_ID(i); return 0; }
    return 0;
}

#define CYBRIDATTR_PIXFMT 0x80000001u
#define CYBRIDATTR_WIDTH 0x80000002u
#define CYBRIDATTR_HEIGHT 0x80000003u
#define CYBRIDATTR_DEPTH 0x80000004u
#define CYBRIDATTR_BPPIX 0x80000005u

NATIVE(cgx_GetCyberIDAttr)
{
    int i = rtg_mode_index(D(1));
    if (i < 0) { D(0) = 0xFFFFFFFFu; return 0; }
    const rtgmode_t *m = &rtg_modes[i];
    switch (D(0)) {
    case CYBRIDATTR_PIXFMT: D(0) = m->depth == 8 ? PIXFMT_LUT8 : m->depth == 16 ? PIXFMT_RGB16 : m->depth == 24 ? PIXFMT_RGB24 : PIXFMT_ARGB32; break;
    case CYBRIDATTR_WIDTH: D(0) = (uint32_t)m->w; break;
    case CYBRIDATTR_HEIGHT: D(0) = (uint32_t)m->h; break;
    case CYBRIDATTR_DEPTH: D(0) = (uint32_t)m->depth; break;
    case CYBRIDATTR_BPPIX: D(0) = (uint32_t)(m->depth + 7) / 8; break;
    default: D(0) = 0xFFFFFFFFu;
    }
    return 0;
}

/* ---- bitmaps ---- */

#define CYBRMATTR_XMOD 0x80000001u
#define CYBRMATTR_BPPIX 0x80000002u
#define CYBRMATTR_DISPADR 0x80000003u
#define CYBRMATTR_PIXFMT 0x80000004u
#define CYBRMATTR_WIDTH 0x80000005u
#define CYBRMATTR_HEIGHT 0x80000006u
#define CYBRMATTR_DEPTH 0x80000007u
#define CYBRMATTR_ISCYBERGFX 0x80000008u
#define CYBRMATTR_ISLINEARMEM 0x80000009u

NATIVE(cgx_GetCyberMapAttr)
{
    uint32_t bm = A(0), attr = D(0);
    rtgbm_t *rb = rtg_bm(bm);
    gscreen_t *s = rb ? NULL : screen_of_bm(bm);
    if (!rb && !(s && s->truecolor)) {                         /* planar: not a CyberGfx bitmap */
        switch (attr) {
        case CYBRMATTR_ISCYBERGFX: case CYBRMATTR_ISLINEARMEM: D(0) = 0; break;
        case CYBRMATTR_WIDTH: D(0) = rd16(bm) * 8u; break;
        case CYBRMATTR_HEIGHT: D(0) = rd16(bm + 2); break;
        case CYBRMATTR_DEPTH: D(0) = rd8(bm + 5); break;
        default: D(0) = 0;
        }
        return 0;
    }
    uint32_t w = rb ? rb->w : (uint32_t)s->w, h = rb ? rb->h : (uint32_t)s->h;
    switch (attr) {
    case CYBRMATTR_XMOD: D(0) = w * 4; break;
    case CYBRMATTR_BPPIX: D(0) = 4; break;
    case CYBRMATTR_DISPADR: D(0) = rb ? rb->buf : 0; break;   /* screens are reached through LockBitMap */
    case CYBRMATTR_PIXFMT: D(0) = PIXFMT_ARGB32; break;
    case CYBRMATTR_WIDTH: D(0) = w; break;
    case CYBRMATTR_HEIGHT: D(0) = h; break;
    case CYBRMATTR_DEPTH: D(0) = rb ? rb->depth : (uint32_t)s->truecolor; break;
    case CYBRMATTR_ISCYBERGFX: D(0) = 1; break;
    case CYBRMATTR_ISLINEARMEM: D(0) = rb != NULL; break;
    default: D(0) = 0xFFFFFFFFu;
    }
    return 0;
}

#define LBMI_WIDTH 0x84001001u
#define LBMI_HEIGHT 0x84001002u
#define LBMI_DEPTH 0x84001003u
#define LBMI_PIXFMT 0x84001004u
#define LBMI_BYTESPERPIX 0x84001005u
#define LBMI_BYTESPERROW 0x84001006u
#define LBMI_BASEADDRESS 0x84001007u

typedef struct { uint32_t handle, buf, w, h; gscreen_t *scr; uint32_t *before; } rtglock_t;
#define MAXLOCK 16
static rtglock_t rtglocks[MAXLOCK];
static uint32_t next_lock_handle = 0x4C4F0001u;

/* set by intuition: write a changed screen rectangle back into the window layers */
void (*g_screen_sync)(gscreen_t *s, int x0, int y0, int x1, int y1, int mode);
void (*g_screen_writeback)(gscreen_t *s, const uint32_t *before, const uint32_t *after, int w, int h);

NATIVE(cgx_LockBitMapTagList)
{
    uint32_t bm = A(0), tags = A(1);
    rtgbm_t *rb = rtg_bm(bm);
    gscreen_t *s = rb ? NULL : screen_of_bm(bm);
    int slot = -1;
    for (int i = 0; i < MAXLOCK; i++) if (!rtglocks[i].handle) { slot = i; break; }
    D(0) = 0;
    if (slot < 0 || (!rb && !(s && s->truecolor && s->cv && s->cv->rgb))) return 0;
    rtglock_t *l = &rtglocks[slot];
    memset(l, 0, sizeof *l);
    uint32_t depth;
    if (rb) {
        l->buf = rb->buf; l->w = rb->w; l->h = rb->h;
        depth = rb->depth;
    } else {
        if (g_compose_hook) g_compose_hook();                 /* what is shown, windows included */
        canvas_t *cv = s->cv;
        l->w = (uint32_t)cv->w; l->h = (uint32_t)cv->h;
        l->buf = mem_alloc(l->w * l->h * 4, MEMF_PUBLIC);
        if (!l->buf) return 0;
        l->scr = s;
        l->before = malloc((size_t)l->w * l->h * 4);
        memcpy(l->before, cv->rgb, (size_t)l->w * l->h * 4);
        uint8_t *g = H(l->buf);
        for (size_t i = 0; i < (size_t)l->w * l->h; i++) {
            uint32_t v = 0xFF000000u | cv->rgb[i];
            g[4 * i] = (uint8_t)(v >> 24); g[4 * i + 1] = (uint8_t)(v >> 16);
            g[4 * i + 2] = (uint8_t)(v >> 8); g[4 * i + 3] = (uint8_t)v;
        }
        depth = (uint32_t)s->truecolor;
    }
    l->handle = next_lock_handle++;
    for (int guard = 0; tags && guard < 64; guard++) {
        uint32_t t = rd32(tags), p = rd32(tags + 4);
        if (t == 0) break;
        tags += 8;
        if (!p) continue;
        switch (t) {
        case LBMI_WIDTH: wr32(p, l->w); break;
        case LBMI_HEIGHT: wr32(p, l->h); break;
        case LBMI_DEPTH: wr32(p, depth); break;
        case LBMI_PIXFMT: wr32(p, PIXFMT_ARGB32); break;
        case LBMI_BYTESPERPIX: wr32(p, 4); break;
        case LBMI_BYTESPERROW: wr32(p, l->w * 4); break;
        case LBMI_BASEADDRESS: wr32(p, l->buf); break;
        }
    }
    D(0) = l->handle;
    return 0;
}

NATIVE(cgx_UnLockBitMap)
{
    for (int i = 0; i < MAXLOCK; i++) {
        rtglock_t *l = &rtglocks[i];
        if (!A(0) || l->handle != A(0)) continue;
        if (l->scr) {
            size_t n = (size_t)l->w * l->h;
            uint32_t *after = malloc(n * 4);
            const uint8_t *g = H(l->buf);
            for (size_t k = 0; k < n; k++)
                after[k] = (uint32_t)g[4 * k + 1] << 16 | (uint32_t)g[4 * k + 2] << 8 | g[4 * k + 3];
            gscreen_t *s = l->scr;
            if (g_screen_writeback) g_screen_writeback(s, l->before, after, (int)l->w, (int)l->h);
            else if (s->cv && s->cv->rgb) { memcpy(s->cv->rgb, after, n * 4); s->cv->dirty = 1; }
            free(after);
            free(l->before);
            mem_free(l->buf, l->w * l->h * 4);
            gfx_after_draw();
        }
        memset(l, 0, sizeof *l);
        break;
    }
    return 0;
}

/* ---- pixel arrays through a RastPort ---- */

static int rect_bpp(int fmt)
{
    switch (fmt) {
    case RECTFMT_RGB: return 3;
    case RECTFMT_LUT8: case RECTFMT_GREY8: return 1;
    default: return 4;
    }
}

static uint32_t rect_get(uint32_t a, int fmt)
{
    switch (fmt) {
    case RECTFMT_RGB: return (uint32_t)rd8(a) << 16 | (uint32_t)rd8(a + 1) << 8 | rd8(a + 2);
    case RECTFMT_RGBA: return rd32(a) >> 8;
    case RECTFMT_GREY8: return rd8(a) * 0x010101u;
    default: return rd32(a) & 0xFFFFFF;                       /* ARGB, RAW (ARGB32) */
    }
}

static void rect_put(uint32_t a, int fmt, uint32_t c, int pen)
{
    switch (fmt) {
    case RECTFMT_RGB: wr8(a, c >> 16); wr8(a + 1, c >> 8); wr8(a + 2, c); break;
    case RECTFMT_RGBA: wr32(a, c << 8 | 0xFF); break;
    case RECTFMT_LUT8: wr8(a, (uint32_t)pen); break;
    case RECTFMT_GREY8: wr8(a, (((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 151 + (c & 255) * 28) >> 8); break;
    default: wr32(a, 0xFF000000u | c);
    }
}

NATIVE(cgx_WritePixelArray)
{
    uint32_t src = A(0), sx = D(0) & 0xFFFF, sy = D(1) & 0xFFFF, mod = D(2) & 0xFFFF;
    int dx = (int16_t)D(3), dy = (int16_t)D(4), w = (int)(D(5) & 0xFFFF), h = (int)(D(6) & 0xFFFF), fmt = (int)(D(7) & 0xFF);
    tgt_t t;
    D(0) = 0;
    if (!src || !tgt_get(A(1), &t)) return 0;
    int bpp = rect_bpp(fmt);
    for (int y = 0; y < h; y++) {
        uint32_t a = src + (sy + (uint32_t)y) * mod + sx * (uint32_t)bpp;
        for (int x = 0; x < w; x++, a += (uint32_t)bpp) {
            if (fmt == RECTFMT_LUT8) tput(&t, dx + x, dy + y, rd8(a), 0);
            else tput_rgb(&t, dx + x, dy + y, rect_get(a, fmt));
        }
    }
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_ReadPixelArray)
{
    uint32_t dst = A(0), dxo = D(0) & 0xFFFF, dyo = D(1) & 0xFFFF, mod = D(2) & 0xFFFF;
    int sx = (int16_t)D(3), sy = (int16_t)D(4), w = (int)(D(5) & 0xFFFF), h = (int)(D(6) & 0xFFFF), fmt = (int)(D(7) & 0xFF);
    tgt_t t;
    D(0) = 0;
    if (!dst || !tgt_get(A(1), &t)) return 0;
    int bpp = rect_bpp(fmt);
    for (int y = 0; y < h; y++) {
        uint32_t a = dst + (dyo + (uint32_t)y) * mod + dxo * (uint32_t)bpp;
        for (int x = 0; x < w; x++, a += (uint32_t)bpp)
            rect_put(a, fmt, tget_rgb(&t, sx + x, sy + y), fmt == RECTFMT_LUT8 ? tread(&t, sx + x, sy + y) : 0);
    }
    D(0) = (uint32_t)(w * h);
    return 0;
}

NATIVE(cgx_WriteLUTPixelArray)
{
    uint32_t src = A(0), sx = D(0) & 0xFFFF, sy = D(1) & 0xFFFF, mod = D(2) & 0xFFFF, ctab = A(2);
    int dx = (int16_t)D(3), dy = (int16_t)D(4), w = (int)(D(5) & 0xFFFF), h = (int)(D(6) & 0xFFFF);
    tgt_t t;
    D(0) = 0;
    if (!src || !ctab || !tgt_get(A(1), &t)) return 0;
    for (int y = 0; y < h; y++) {
        uint32_t a = src + (sy + (uint32_t)y) * mod + sx;
        for (int x = 0; x < w; x++) tput_rgb(&t, dx + x, dy + y, rd32(ctab + 4 * rd8(a + (uint32_t)x)));
    }
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_ScalePixelArray)
{
    uint32_t src = A(0);
    int sw = (int)(D(0) & 0xFFFF), sh = (int)(D(1) & 0xFFFF), mod = (int)(D(2) & 0xFFFF);
    int dx = (int16_t)D(3), dy = (int16_t)D(4), dw = (int)(D(5) & 0xFFFF), dh = (int)(D(6) & 0xFFFF), fmt = (int)(D(7) & 0xFF);
    tgt_t t;
    D(0) = 0;
    if (!src || !sw || !sh || !tgt_get(A(1), &t)) return 0;
    int bpp = rect_bpp(fmt);
    for (int y = 0; y < dh; y++) {
        uint32_t row = src + (uint32_t)(y * sh / dh) * (uint32_t)mod;
        for (int x = 0; x < dw; x++) {
            uint32_t a = row + (uint32_t)(x * sw / dw) * (uint32_t)bpp;
            if (fmt == RECTFMT_LUT8) tput(&t, dx + x, dy + y, rd8(a), 0);
            else tput_rgb(&t, dx + x, dy + y, rect_get(a, fmt));
        }
    }
    D(0) = (uint32_t)(dw * dh);
    gfx_after_draw();
    return 0;
}

/* WritePixelArrayAlpha: ARGB source blended over the RastPort, times globalalpha */
NATIVE(cgx_WritePixelArrayAlpha)
{
    uint32_t src = A(0), sx = D(0) & 0xFFFF, sy = D(1) & 0xFFFF, mod = D(2) & 0xFFFF, ga = D(7);
    int dx = (int16_t)D(3), dy = (int16_t)D(4), w = (int)(D(5) & 0xFFFF), h = (int)(D(6) & 0xFFFF);
    tgt_t t;
    D(0) = 0;
    if (!src || !tgt_get(A(1), &t)) return 0;
    uint32_t gal = ga >> 24 ? ga >> 24 : (ga ? ga & 0xFF : 0);  /* 0xFFFFFFFF = opaque */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t s = rd32(src + (sy + (uint32_t)y) * mod + (sx + (uint32_t)x) * 4);
            uint32_t a = ((s >> 24) * gal) / 255;
            if (!a) continue;
            uint32_t d = a == 255 ? 0 : tget_rgb(&t, dx + x, dy + y), o = 0;
            for (int sh = 0; sh < 24; sh += 8)
                o |= ((((s >> sh) & 255) * a + ((d >> sh) & 255) * (255 - a)) / 255) << sh;
            tput_rgb(&t, dx + x, dy + y, o);
        }
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

/* BltTemplateAlpha: an 8-bit alpha template painted in the RastPort's APen colour */
NATIVE(cgx_BltTemplateAlpha)
{
    uint32_t src = A(0), sx = D(0) & 0xFFFF, mod = D(1) & 0xFFFF, rp = A(1);
    int dx = (int16_t)D(2), dy = (int16_t)D(3), w = (int)(D(4) & 0xFFFF), h = (int)(D(5) & 0xFFFF);
    tgt_t t;
    if (!src || !tgt_get(rp, &t)) return 0;
    uint32_t col = (t.pal ? t.pal : default_pal())[rd8(rp + RP_FGPEN)];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t a = rd8(src + (uint32_t)y * mod + sx + (uint32_t)x);
            if (!a) continue;
            uint32_t d = a == 255 ? 0 : tget_rgb(&t, dx + x, dy + y), o = 0;
            for (int sh = 0; sh < 24; sh += 8)
                o |= ((((col >> sh) & 255) * a + ((d >> sh) & 255) * (255 - a)) / 255) << sh;
            tput_rgb(&t, dx + x, dy + y, o);
        }
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_ReadRGBPixel)
{
    tgt_t t;
    D(0) = tgt_get(A(1), &t) ? tget_rgb(&t, (int16_t)D(0), (int16_t)D(1)) : 0xFFFFFFFFu;
    return 0;
}

NATIVE(cgx_WriteRGBPixel)
{
    tgt_t t;
    if (tgt_get(A(1), &t)) tput_rgb(&t, (int16_t)D(0), (int16_t)D(1), D(2));
    D(0) = 0;
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_FillPixelArray)
{
    tgt_t t;
    int x0 = (int16_t)D(0), y0 = (int16_t)D(1), w = (int)(D(2) & 0xFFFF), h = (int)(D(3) & 0xFFFF);
    if (tgt_get(A(1), &t))
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) tput_rgb(&t, x0 + x, y0 + y, D(4));
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_InvertPixelArray)
{
    tgt_t t;
    int x0 = (int16_t)D(0), y0 = (int16_t)D(1), w = (int)(D(2) & 0xFFFF), h = (int)(D(3) & 0xFFFF);
    if (tgt_get(A(1), &t))
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) tput_rgb(&t, x0 + x, y0 + y, ~tget_rgb(&t, x0 + x, y0 + y));
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

NATIVE(cgx_MovePixelArray)
{
    tgt_t t;
    int sx = (int16_t)D(0), sy = (int16_t)D(1), dx = (int16_t)D(2), dy = (int16_t)D(3);
    int w = (int)(D(4) & 0xFFFF), h = (int)(D(5) & 0xFFFF);
    if (tgt_get(A(1), &t)) blit(&t, sx, sy, &t, dx, dy, w, h, 0xC0);
    D(0) = (uint32_t)(w * h);
    gfx_after_draw();
    return 0;
}

/* DoCDrawMethodTagList: the hook gets the RastPort's area as an ARGB32 buffer */
NATIVE(cgx_DoCDrawMethodTagList)
{
    uint32_t hook = A(0), rp = A(1);
    tgt_t t;
    if (!hook || !tgt_get(rp, &t)) return 0;
    int w, h, ox = 0, oy = 0;
    if (t.cv) { w = t.x1 - t.x0 + 1; h = t.y1 - t.y0 + 1; ox = t.x0 - t.ox; oy = t.y0 - t.oy; }
    else { w = t.x1 + 1; h = t.y1 + 1; }
    if (w <= 0 || h <= 0) return 0;
    uint32_t bpr = (uint32_t)w * 4, buf = t.cbuf && !ox && !oy ? t.cbuf : mem_alloc(bpr * (uint32_t)h, MEMF_PUBLIC);
    int own = buf != t.cbuf;
    if (own) {
        if (!buf) return 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) wr32(buf + (uint32_t)y * bpr + (uint32_t)x * 4, 0xFF000000u | tget_rgb(&t, ox + x, oy + y));
    } else bpr = t.cbpr;
    uint32_t msg = mem_alloc(26, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(msg, buf);
    wr32(msg + 4, (uint32_t)ox); wr32(msg + 8, (uint32_t)oy);
    wr32(msg + 12, (uint32_t)w); wr32(msg + 16, (uint32_t)h);
    wr16(msg + 20, bpr); wr16(msg + 22, 4); wr16(msg + 24, PIXFMT_ARGB32);
    cpu_t *c2 = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, c2->d, sizeof sd);
    memcpy(sa, c2->a, sizeof sa);
    c2->a[0] = hook; c2->a[2] = rp; c2->a[1] = msg;
    cpu_call(c2, rd32(hook + 8));                              /* h_Entry */
    memcpy(c2->d, sd, sizeof sd);
    memcpy(c2->a, sa, sizeof sa);
    if (own) {
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) tput_rgb(&t, ox + x, oy + y, rd32(buf + (uint32_t)y * bpr + (uint32_t)x * 4));
        mem_free(buf, bpr * (uint32_t)h);
    }
    mem_free(msg, 26);
    gfx_after_draw();
    return 0;
}

static const native_def_t cgx_natives[] = {
    { "IsCyberModeID", cgx_IsCyberModeID },
    { "BestCModeIDTagList", cgx_BestCModeIDTagList },
    { "CModeRequestTagList", cgx_CModeRequestTagList },
    { "AllocCModeListTagList", cgx_AllocCModeListTagList },
    { "FreeCModeList", cgx_FreeCModeList },
    { "ScalePixelArray", cgx_ScalePixelArray },
    { "GetCyberMapAttr", cgx_GetCyberMapAttr },
    { "GetCyberIDAttr", cgx_GetCyberIDAttr },
    { "ReadRGBPixel", cgx_ReadRGBPixel },
    { "WriteRGBPixel", cgx_WriteRGBPixel },
    { "ReadPixelArray", cgx_ReadPixelArray },
    { "WritePixelArray", cgx_WritePixelArray },
    { "MovePixelArray", cgx_MovePixelArray },
    { "InvertPixelArray", cgx_InvertPixelArray },
    { "FillPixelArray", cgx_FillPixelArray },
    { "DoCDrawMethodTagList", cgx_DoCDrawMethodTagList },
    { "CVideoCtrlTagList", g_Nop },
    { "LockBitMapTagList", cgx_LockBitMapTagList },
    { "UnLockBitMap", cgx_UnLockBitMap },
    { "UnLockBitMapTagList", cgx_UnLockBitMap },
    { "ExtractColor", g_Zero },
    { "WriteLUTPixelArray", cgx_WriteLUTPixelArray },
    { "WritePixelArrayAlpha", cgx_WritePixelArrayAlpha },
    { "BltTemplateAlpha", cgx_BltTemplateAlpha },
    { 0, 0 }
};



/* ------------------------------------------------------------------ */
/* graphics.library display database: the native PAL modes and the RTG */
/* modes, for FindDisplayInfo/NextDisplayInfo/GetDisplayInfoData and   */
/* BestModeIDA.                                                        */

static const uint32_t native_modes[] = { 0x00021000, 0x00029000, 0x00029020, 0x00021004, 0x00029004, 0x00029024 };
#define NNATIVE (int)(sizeof native_modes / sizeof native_modes[0])

static int mode_info(uint32_t id, int *w, int *h, int *depth)
{
    if (rtg_mode_index(id) >= 0) { rtg_mode_size(id, w, h); *depth = rtg_mode_depth(id); return 1; }
    for (int i = 0; i < NNATIVE; i++)
        if (native_modes[i] == id) {
            *w = (id & 0x8020) == 0x8020 ? 1280 : (id & 0x8000) ? 640 : 320;
            *h = (id & 4) ? 512 : 256;
            *depth = 8;                                       /* AGA */
            return 1;
        }
    /* a chipset mode on another monitor (NTSC, DBLPAL, Multiscan...): as the PAL one */
    uint32_t mon = id & 0xFFFF1000u;
    if (id != INVALID_ID && (mon == 0 || ((mon & 0x1000) && (mon >> 16) <= 0xA))) {
        uint32_t m = id & 0x8024u;
        *w = (m & 0x8020) == 0x8020 ? 1280 : (m & 0x8000) ? 640 : 320;
        *h = (m & 4) ? 512 : 256;
        *depth = 8;
        return 1;
    }
    return 0;
}

static uint32_t mode_list(int i) { return i < NNATIVE ? native_modes[i] : i < NNATIVE + NRTGMODES ? RTG_ID(i - NNATIVE) : INVALID_ID; }

NATIVE(g_FindDisplayInfo)
{
    int w, h, d;
    if (!mode_info(D(0), &w, &h, &d)) { D(0) = 0; return 0; }
    uint32_t hd = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);       /* a handle: the mode ID inside */
    wr32(hd, 0x44484E44); wr32(hd + 4, D(0));
    D(0) = hd;
    return 0;
}

NATIVE(g_NextDisplayInfo)
{
    uint32_t last = D(0);
    int n = NNATIVE + NRTGMODES, i = 0;
    if (last != INVALID_ID) { for (i = 0; i < n && mode_list(i) != last; i++) {} i++; }
    D(0) = i < n ? mode_list(i) : INVALID_ID;
    return 0;
}

NATIVE(g_ModeNotAvailable) { int w, h, d; D(0) = mode_info(D(0), &w, &h, &d) ? 0 : 1; return 0; }

/* MonitorSpecs, for MonitorInfo.Mspc and OpenMonitor(): Prefs/ScreenMode
 * works out the scan rates from total_rows and total_colorclocks.
 * [0] pal.monitor (15.6 kHz, 50 Hz), [1] the RTG modes (31.4 kHz, 60 Hz). */
static uint32_t mspecs[2];

static uint32_t monitor_spec(int rtg)
{
    if (mspecs[rtg]) return mspecs[rtg];
    uint32_t ms = mem_alloc(160, MEMF_PUBLIC | MEMF_CLEAR);
    const char *name = rtg ? "rtg.monitor" : "pal.monitor";
    uint32_t nm = guest_strdup(name);
    wr8(ms + 8, 0xFE);                                        /* ln_Type: NT_GRAPHICS */
    wr32(ms + 10, nm);
    wr8(ms + 14, 2); wr8(ms + 15, 1);                         /* SS_GRAPHICS, MONITOR_SPEC_TYPE */
    wr32(ms + 26, 16); wr32(ms + 30, 16);                     /* ratioh/ratiov: RATIO_UNITY */
    wr16(ms + 34, rtg ? 525 : 312);                           /* total_rows */
    wr16(ms + 36, rtg ? 114 : 227);                           /* total_colorclocks (280 ns each) */
    wr16(ms + 38, 0xDF);                                      /* DeniseMaxDisplayColumn */
    wr16(ms + 40, rtg ? 0 : 0x20);                            /* BeamCon0: PAL */
    wr16(ms + 42, rtg ? 0 : 29);                              /* min_row */
    wr16(ms + 48, 1);                                         /* ms_OpenCount */
    wr16(ms + 66, 0); wr16(ms + 68, 0); wr16(ms + 70, 0x7FFF); wr16(ms + 72, 0x7FFF);   /* ms_LegalView */
    wr16(ms + 82, 0x47);                                      /* DeniseMinDisplayColumn */
    wr32(ms + 84, 0);                                         /* DisplayCompatible: MCOMPAT_MIXED */
    wr32(ms + 88, ms + 92); wr32(ms + 96, ms + 88);           /* DisplayInfoDataBase: an empty list */
    return mspecs[rtg] = ms;
}

/* OpenMonitor(name, displayID): the spec of that monitor (by name, else
 * by the display ID); CloseMonitor: nothing to free */
NATIVE(g_OpenMonitor)
{
    char *name = A(1) ? host_str(A(1)) : NULL;
    int rtg = name && name[0] ? !strncasecmp(name, "rtg", 3) : rtg_mode_index(D(0)) >= 0;
    free(name);
    D(0) = monitor_spec(rtg);
    return 0;
}

NATIVE(g_CloseMonitor) { D(0) = 0; return 0; }

static void wr_rect(uint32_t r, int w, int h) { wr16(r, 0); wr16(r + 2, 0); wr16(r + 4, (uint32_t)(w - 1)); wr16(r + 6, (uint32_t)(h - 1)); }

NATIVE(g_GetDisplayInfoData)
{
    uint32_t hd = A(0), buf = A(1), size = D(0), tag = D(1), id = D(2);
    if (hd && mem_valid(hd, 8) && rd32(hd) == 0x44484E44) id = rd32(hd + 4);
    int w, h, depth;
    D(0) = 0;
    if (!buf || !mode_info(id, &w, &h, &depth)) return 0;
    uint8_t tmp[128];
    memset(tmp, 0, sizeof tmp);
    uint32_t t = mem_alloc(128, MEMF_PUBLIC | MEMF_CLEAR), len = 0;
    wr32(t, tag); wr32(t + 4, id); wr32(t + 8, 0);
    int rtg = rtg_mode_index(id) >= 0;
    switch (tag) {
    case 0x80000000:                                             /* DTAG_DISP: struct DisplayInfo */
        len = 56;
        /* PropertyFlags: DIPF_IS_WB 0x100, IS_DRAGGABLE 0x200, IS_FOREIGN 0x80000000;
         * the chipset modes also IS_PAL 0x20, IS_ECS 0x10, IS_AA 0x10000,
         * IS_SPRITES 0x40, IS_BEAMSYNC 0x800, IS_LACE 1 */
        wr32(t + 18, rtg ? 0x80000300u : 0x00010B70u | ((id & 4) ? 1u : 0u));
        wr16(t + 22, rtg ? 22 : (id & 0x8000) ? 22 : 44); wr16(t + 24, rtg ? 22 : (id & 4) ? 22 : 44);   /* Resolution */
        wr16(t + 26, 35); wr16(t + 28, rtg ? 0 : 8); wr16(t + 30, rtg ? 256 : 4096);
        wr8(t + 40, 8); wr8(t + 41, 8); wr8(t + 42, 8);
        break;
    case 0x80001000:                                             /* DTAG_DIMS: struct DimensionInfo */
        len = 88;
        wr16(t + 16, (uint32_t)(depth > 8 ? 24 : depth));
        wr16(t + 18, 16); wr16(t + 20, 1); wr16(t + 22, 16368); wr16(t + 24, 16384);
        for (uint32_t r = 26; r <= 58; r += 8) wr_rect(t + r, w, h);
        break;
    case 0x80002000:                                             /* DTAG_MNTR: struct MonitorInfo */
        len = 96;
        wr32(t + 16, monitor_spec(rtg));                         /* Mspc */
        wr16(t + 24, 22); wr16(t + 26, 22);
        wr16(t + 36, rtg ? 525 : 312); wr16(t + 38, rtg ? 114 : 227);
        wr16(t + 42, 1);                                         /* MCOMPAT_SELF */
        wr32(t + 84, id);
        break;
    case 0x80003000: {                                           /* DTAG_NAME: struct NameInfo */
        len = 56;
        char name[32];
        if (rtg) snprintf(name, sizeof name, "RTG:%dx%dx%d", w, h, depth);
        else snprintf(name, sizeof name, "PAL:%s%s", (id & 0x8020) == 0x8020 ? "SuperHighRes" : (id & 0x8000) ? "HighRes" : "LowRes", (id & 4) ? " Laced" : "");
        guest_strncpy(t + 16, name, 32);
        break;
    }
    default: mem_free(t, 128); return 0;
    }
    uint32_t n = size < len ? size : len;
    for (uint32_t i = 0; i < n; i++) wr8(buf + i, rd8(t + i));
    mem_free(t, 128);
    D(0) = n;
    return 0;
}

/* BestModeIDA: a mode at least as big and deep as asked; RTG beyond 8 bits */
NATIVE(g_BestModeIDA)
{
    uint32_t tags = A(0);
    int depth = (int)rtg_tag(tags, 0x80000008u, 1);              /* BIDTAG_Depth */
    int w = (int)rtg_tag(tags, 0x80000004u, 640), h = (int)rtg_tag(tags, 0x80000005u, 256);   /* BIDTAG_NominalWidth/Height */
    int best = -1;
    int64_t bscore = (int64_t)1 << 30;
    for (int i = 0; i < NNATIVE + NRTGMODES; i++) {
        int mw, mh, md;
        mode_info(mode_list(i), &mw, &mh, &md);
        if (mw < w || mh < h || md < depth) continue;
        int64_t score = (int64_t)(mw - w) + (mh - h) + (md - depth) * 1000L;
        if (score < bscore) { bscore = score; best = i; }
    }
    D(0) = best < 0 ? INVALID_ID : mode_list(best);
    return 0;
}

static const native_def_t gfx_dispdb_natives[] = {
    { "FindDisplayInfo", g_FindDisplayInfo }, { "NextDisplayInfo", g_NextDisplayInfo },
    { "GetDisplayInfoData", g_GetDisplayInfoData }, { "ModeNotAvailable", g_ModeNotAvailable },
    { "BestModeIDA", g_BestModeIDA }, { "OpenMonitor", g_OpenMonitor }, { "CloseMonitor", g_CloseMonitor }, { 0, 0 }
};


/* ViewPortExtra for VideoControl(VTAG_VIEWPORTEXTRA_GET) and GfxLookUp():
 * one per screen, its DisplayClip the whole screen */
static struct { gscreen_t *s; uint32_t vpe; } vpes[16];

static uint32_t screen_vpe(gscreen_t *s)
{
    if (!s) return 0;
    int free_i = -1;
    for (int i = 0; i < 16; i++) {
        if (vpes[i].s == s) return vpes[i].vpe;
        if (!vpes[i].s && free_i < 0) free_i = i;
    }
    if (free_i < 0) return 0;
    uint32_t v = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    wr8(v + 8, 0xFE);                                          /* ln_Type: NT_GRAPHICS */
    wr32(v + 24, s->guest + 44);                               /* ViewPort */
    wr16(v + 28, 0); wr16(v + 30, 0);
    wr16(v + 32, (uint32_t)(s->w - 1)); wr16(v + 34, (uint32_t)(s->h - 1));   /* DisplayClip */
    vpes[free_i].s = s;
    vpes[free_i].vpe = v;
    if (s->cmap) wr32(s->cmap + 8, v);                         /* cm_vpe */
    return v;
}

NATIVE(g_VideoControl)
{
    gscreen_t *s = screen_by_cm(A(0));
    for (uint32_t t = A(1); t;) {
        uint32_t tag = rd32(t);
        if (tag == 0) break;                                   /* VTAG_END_CM */
        if (tag == 2) { t = rd32(t + 4); continue; }
        if (tag == 0x80000013) wr32(t + 4, screen_vpe(s));     /* VTAG_VIEWPORTEXTRA_GET: in ti_Data */
        else if (tag == 0x80000081 || tag == 0x80000083 || tag == 0x80000085 || tag == 0x80000032 ||
                 tag == 0x8000003C || tag == 0x80000039 || tag == 0x8000002E) wr32(t + 4, 0);   /* other _GETs: off */
        t += 8;
    }
    D(0) = 0;                                                  /* success */
    return 0;
}

NATIVE(g_GfxLookUp)
{
    uint32_t n = A(0);
    D(0) = 0;
    for (int i = 0; i < 16; i++) if (screens[i] && screens[i]->guest + 44 == n) D(0) = screen_vpe(screens[i]);
    return 0;
}

static const native_def_t gfx_video_natives[] = { { "VideoControl", g_VideoControl }, { "GfxLookUp", g_GfxLookUp }, { 0, 0 } };

void rtg_init(void)
{
    hle_register("cybergraphics.library", cgx_natives);
    hle_register("graphics.library", gfx_dispdb_natives);
    hle_register("graphics.library", gfx_video_natives);
}
