/* colorwheel.gadget and gradientslider.gadget: the two BOOPSI gadget
 * classes of AmigaOS 3.x that palette editors (Prefs/Palette, reqtools,
 * MUI's Boopsi class) use.  Native, public under their usual names, and
 * also reachable as libraries ("gadgets/colorwheel.gadget"), whose base is
 * a ClassLibrary with cl_Class at +36.
 *
 * Included from intuition.c after boopsi.inc. */

#include <math.h>

#define WHEEL_Hue 0x84000001u
#define WHEEL_Saturation 0x84000002u
#define WHEEL_Brightness 0x84000003u
#define WHEEL_HSB 0x84000004u
#define WHEEL_Red 0x84000005u
#define WHEEL_Green 0x84000006u
#define WHEEL_Blue 0x84000007u
#define WHEEL_RGB 0x84000008u
#define WHEEL_Screen 0x84000009u
#define WHEEL_Abbrv 0x8400000Au
#define WHEEL_Donation 0x8400000Bu
#define WHEEL_BevelBox 0x8400000Cu
#define WHEEL_GradientSlider 0x8400000Du
#define WHEEL_MaxPens 0x8400000Eu

#define GRAD_MaxVal 0x85000001u
#define GRAD_CurVal 0x85000002u
#define GRAD_SkipVal 0x85000003u
#define GRAD_KnobPixels 0x85000004u
#define GRAD_PenArray 0x85000005u

#define LORIENT_HORIZ 1
#define LORIENT_VERT 2

/* --- colour conversions: 32-bit fractions, hue 0 = red --- */

static void cw_hsb_to_rgb(uint32_t h, uint32_t s, uint32_t b, uint32_t *r, uint32_t *g, uint32_t *bl)
{
    double hh = (double)h / 4294967296.0 * 6.0, ss = (double)s / 4294967295.0, vv = (double)b / 4294967295.0;
    int i = (int)hh;
    double f = hh - i, p = vv * (1 - ss), q = vv * (1 - ss * f), t = vv * (1 - ss * (1 - f)), rr, gg, bb;
    switch (i % 6) {
    case 0: rr = vv; gg = t; bb = p; break;
    case 1: rr = q; gg = vv; bb = p; break;
    case 2: rr = p; gg = vv; bb = t; break;
    case 3: rr = p; gg = q; bb = vv; break;
    case 4: rr = t; gg = p; bb = vv; break;
    default: rr = vv; gg = p; bb = q; break;
    }
    *r = (uint32_t)(rr * 4294967295.0 + 0.5);
    *g = (uint32_t)(gg * 4294967295.0 + 0.5);
    *bl = (uint32_t)(bb * 4294967295.0 + 0.5);
}

static void cw_rgb_to_hsb(uint32_t r, uint32_t g, uint32_t bl, uint32_t *h, uint32_t *s, uint32_t *b)
{
    double rr = r / 4294967295.0, gg = g / 4294967295.0, bb = bl / 4294967295.0;
    double mx = rr > gg ? (rr > bb ? rr : bb) : (gg > bb ? gg : bb);
    double mn = rr < gg ? (rr < bb ? rr : bb) : (gg < bb ? gg : bb), d = mx - mn, hh = 0;
    if (d > 0) {
        if (mx == rr) hh = (gg - bb) / d;
        else if (mx == gg) hh = 2 + (bb - rr) / d;
        else hh = 4 + (rr - gg) / d;
        if (hh < 0) hh += 6;
    }
    *h = (uint32_t)(hh / 6.0 * 4294967296.0);
    *s = mx > 0 ? (uint32_t)(d / mx * 4294967295.0 + 0.5) : 0;
    *b = (uint32_t)(mx * 4294967295.0 + 0.5);
}

NATIVE(cw_ConvertHSBToRGB)
{
    uint32_t r, g, b;
    cw_hsb_to_rgb(rd32(A(0)), rd32(A(0) + 4), rd32(A(0) + 8), &r, &g, &b);
    wr32(A(1), r); wr32(A(1) + 4, g); wr32(A(1) + 8, b);
    return 0;
}

NATIVE(cw_ConvertRGBToHSB)
{
    uint32_t h, s, b;
    cw_rgb_to_hsb(rd32(A(0)), rd32(A(0) + 4), rd32(A(0) + 8), &h, &s, &b);
    wr32(A(1), h); wr32(A(1) + 4, s); wr32(A(1) + 8, b);
    return 0;
}

static const native_def_t cw_natives[] = {
    { "ConvertHSBToRGB", cw_ConvertHSBToRGB }, { "ConvertRGBToHSB", cw_ConvertRGBToHSB }, { 0, 0 }
};

/* --- instance data --- */

#define CW_HUE (GAD_SIZE + 0)
#define CW_SAT (GAD_SIZE + 4)
#define CW_BRI (GAD_SIZE + 8)
#define CW_SCREEN (GAD_SIZE + 12)
#define CW_GRAD (GAD_SIZE + 16)        /* attached gradientslider: its value is the brightness */
#define CW_BEVEL (GAD_SIZE + 20)
#define CW_SIZE 24

#define GS_MAX (GAD_SIZE + 0)
#define GS_CUR (GAD_SIZE + 4)
#define GS_SKIP (GAD_SIZE + 8)
#define GS_PENS (GAD_SIZE + 12)
#define GS_KNOB (GAD_SIZE + 16)        /* UWORD */
#define GS_FREEDOM (GAD_SIZE + 18)     /* UWORD */
#define GS_GRAB (GAD_SIZE + 20)        /* where the knob was taken, -1: not dragging */
#define GS_SIZE 24

static iwin_t *cw_win(uint32_t o, uint32_t gi)
{
    iwin_t *iw = gi ? find_win(rd32(gi + 4)) : NULL;
    return iw ? iw : win_with_gadget(o);
}

static void cw_redraw(uint32_t o, uint32_t gi)
{
    iwin_t *iw = cw_win(o, gi);
    if (iw) { render_gadget(iw, o); gfx_after_draw(); }
}

/* --- gradientslider.gadget --- */

static int gs_len(uint32_t o, int w, int h) { return rd16(o + GS_FREEDOM) == LORIENT_VERT ? h - 2 : w - 4; }

static int gs_knob(uint32_t o) { int k = rd16(o + GS_KNOB); return k > 0 ? k : 5; }

/* the knob's offset along the slider (inside the frame) for the value */
static int gs_knob_pos(uint32_t o, int len)
{
    uint32_t mx = rd32(o + GS_MAX), cur = rd32(o + GS_CUR);
    int room = len - gs_knob(o);
    if (room <= 0 || !mx) return 0;
    if (cur > mx) cur = mx;
    return (int)((uint64_t)cur * (uint64_t)room / mx);
}

static uint32_t gs_value_at(uint32_t o, int len, int pos)
{
    uint32_t mx = rd32(o + GS_MAX);
    int room = len - gs_knob(o);
    if (room <= 0) return 0;
    if (pos < 0) pos = 0;
    if (pos > room) pos = room;
    return (uint32_t)(((uint64_t)pos * mx + (uint64_t)room / 2) / (uint64_t)room);
}

static void gs_render(iwin_t *iw, uint32_t rp, uint32_t o)
{
    gscreen_t *s = iw->scr;
    int x, y, w, h;
    gad_box(iw, o, &x, &y, &w, &h);
    if (w < 6 || h < 4) return;
    int vert = rd16(o + GS_FREEDOM) == LORIENT_VERT;
    int ix = x + 2, iy = y + 1, iwid = w - 4, ih = h - 2;
    /* the pens of the gradient, ordered-dithered between neighbours */
    int pens[32], n = 0;
    uint32_t pa = rd32(o + GS_PENS);
    for (; pa && n < 32 && rd16(pa + 2u * (uint32_t)n) != 0xFFFF; n++) pens[n] = rd16(pa + 2u * (uint32_t)n);
    if (n == 0) { pens[0] = pen(s, P_SHINE); pens[1] = pen(s, P_SHADOW); n = 2; }
    static const int bayer[4][4] = { { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 } };
    int len = vert ? ih : iwid;
    for (int yy = 0; yy < ih; yy++)
        for (int xx = 0; xx < iwid;) {
            int p = pens[0];
            if (n > 1 && len > 1) {
                int t = vert ? yy : xx;
                int fix = t * (n - 1) * 16 / (len - 1), seg = fix / 16, frac = fix % 16;
                if (seg >= n - 1) { seg = n - 2; frac = 16; }
                p = frac > bayer[(iy + yy) & 3][(ix + xx) & 3] ? pens[seg + 1] : pens[seg];
            }
            int e = xx + 1;                                /* a run of one pen on this row */
            if (n == 1) e = iwid;
            gfx_rp_fill(rp, ix + xx, iy + yy, ix + e - 1, iy + yy, p, JAM2);
            xx = e;
        }
    gt_bevel(iw, x, y, w, h, 1);
    /* the knob: a raised box across the slider */
    int kp = gs_knob_pos(o, vert ? ih : iwid), k = gs_knob(o);
    int kx = vert ? ix : ix + kp, ky = vert ? iy + kp : iy, kw = vert ? iwid : k, kh = vert ? k : ih;
    gfx_rp_fill(rp, kx, ky, kx + kw - 1, ky + kh - 1, pen(s, P_BACKGROUND), JAM2);
    gfx_rp_line(rp, kx, ky, kx + kw - 1, ky, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, kx, ky, kx, ky + kh - 1, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, kx + kw - 1, ky, kx + kw - 1, ky + kh - 1, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, kx, ky + kh - 1, kx + kw - 1, ky + kh - 1, pen(s, P_SHADOW), JAM1);
}

static void gs_notify(uint32_t o, uint32_t gi, uint32_t flags)
{
    uint32_t pairs[4] = { GRAD_CurVal, rd32(o + GS_CUR), GA_ID, rd16(o + G_GADGETID) };
    bo_notify(o, gi, flags, pairs, 2);
}

static int gs_set(uint32_t o, uint32_t tags, int init)
{
    int any = 0;
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case GRAD_MaxVal: if (init) wr32(o + GS_MAX, v); break;
        case GRAD_CurVal: if (rd32(o + GS_CUR) != v) any = 1; wr32(o + GS_CUR, v); break;
        case GRAD_SkipVal: wr32(o + GS_SKIP, v); break;
        case GRAD_KnobPixels: if (init) wr16(o + GS_KNOB, v); break;
        case GRAD_PenArray: wr32(o + GS_PENS, v); any = 1; break;
        case PGA_Freedom: if (init) wr16(o + GS_FREEDOM, v); break;
        }
    }
    if (rd32(o + GS_CUR) > rd32(o + GS_MAX)) wr32(o + GS_CUR, rd32(o + GS_MAX));
    return any;
}

static uint32_t gs_dispatch(uint32_t cl, uint32_t o, uint32_t msg)
{
    uint32_t m = rd32(msg);
    switch (m) {
    case OM_NEW: {
        uint32_t ob = bo_super(cl, o, msg);
        if (!ob) return 0;
        wr32(ob + GS_MAX, 0xFFFF); wr32(ob + GS_SKIP, 0x1111);
        wr16(ob + GS_KNOB, 5); wr16(ob + GS_FREEDOM, LORIENT_HORIZ);
        wr32(ob + GS_GRAB, 0xFFFFFFFFu);
        gs_set(ob, rd32(msg + 4), 1);
        return ob;
    }
    case OM_SET: case OM_UPDATE: {
        uint32_t r = bo_super(cl, o, msg), gi = rd32(msg + 8);
        if (gs_set(o, rd32(msg + 4), 0)) {
            r = 1;
            if (gi) cw_redraw(o, gi);
            if (m == OM_UPDATE) gs_notify(o, gi, rd32(msg + 12));
        }
        return r;
    }
    case OM_GET: {
        uint32_t idt = rd32(msg + 4), st = rd32(msg + 8), v;
        switch (idt) {
        case GRAD_MaxVal: v = rd32(o + GS_MAX); break;
        case GRAD_CurVal: v = rd32(o + GS_CUR); break;
        case GRAD_SkipVal: v = rd32(o + GS_SKIP); break;
        case GRAD_KnobPixels: v = rd16(o + GS_KNOB); break;
        case GRAD_PenArray: v = rd32(o + GS_PENS); break;
        case PGA_Freedom: v = rd16(o + GS_FREEDOM); break;
        default: return bo_super(cl, o, msg);
        }
        if (st) wr32(st, v);
        return 1;
    }
    case GM_RENDER: {
        iwin_t *iw = cw_win(o, rd32(msg + 4));
        if (iw) gs_render(iw, rd32(msg + 8), o);
        return 0;
    }
    case GM_GOACTIVE: case GM_HANDLEINPUT: {
        uint32_t gi = rd32(msg + 4), ie = rd32(msg + 8);
        iwin_t *iw = cw_win(o, gi);
        if (!iw) return GMR_NOREUSE;
        int x, y, w, h;
        gad_box(iw, o, &x, &y, &w, &h);
        int vert = rd16(o + GS_FREEDOM) == LORIENT_VERT, len = gs_len(o, w, h);
        int mx, my;
        if (m == GM_GOACTIVE) { mx = (int16_t)rd16(iw->win + W_MOUSEX); my = (int16_t)rd16(iw->win + W_MOUSEY); }
        else { uint32_t mouse = rd32(msg + 16); mx = x + (int16_t)(mouse >> 16); my = y + (int16_t)(mouse & 0xFFFF); }
        int at = vert ? my - (y + 1) : mx - (x + 2);
        uint32_t old = rd32(o + GS_CUR);
        if (m == GM_GOACTIVE) {
            if (!ie) return GMR_NOREUSE;                   /* ActivateGadget(): nothing to do */
            int kp = gs_knob_pos(o, len);
            if (at >= kp && at < kp + gs_knob(o)) wr32(o + GS_GRAB, (uint32_t)(at - kp));
            else {                                         /* a click on the body moves by SkipVal */
                uint32_t sk = rd32(o + GS_SKIP), mxv = rd32(o + GS_MAX);
                if (at < kp) wr32(o + GS_CUR, old > sk ? old - sk : 0);
                else wr32(o + GS_CUR, old + sk < mxv ? old + sk : mxv);
                wr32(o + GS_GRAB, 0xFFFFFFFFu);
            }
        } else if (rd32(o + GS_GRAB) != 0xFFFFFFFFu)
            wr32(o + GS_CUR, gs_value_at(o, len, at - (int)rd32(o + GS_GRAB)));
        int final = m == GM_GOACTIVE ? rd32(o + GS_GRAB) == 0xFFFFFFFFu
                                     : (ie && rd8(ie + 4) == 2 && rd16(ie + 6) == 0xE8);
        if (rd32(o + GS_CUR) != old || final) {
            render_gadget(iw, o);
            gfx_after_draw();
            gs_notify(o, gi, final ? 0 : OPUF_INTERIM);
        }
        if (final) {
            wr32(o + GS_GRAB, 0xFFFFFFFFu);
            if (m == GM_HANDLEINPUT) wr32(rd32(msg + 12), rd32(o + GS_CUR));
            return GMR_NOREUSE | GMR_VERIFY;
        }
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE: wr32(o + GS_GRAB, 0xFFFFFFFFu); return 0;
    default: return bo_super(cl, o, msg);
    }
}

/* --- colorwheel.gadget --- */

/* the wheel fills the box (an ellipse), inside a bevel box with WHEEL_BevelBox */
static void cw_geom(iwin_t *iw, uint32_t o, double *cx, double *cy, double *rx, double *ry, int *x, int *y, int *w, int *h)
{
    gad_box(iw, o, x, y, w, h);
    int in = rd8(o + CW_BEVEL) ? 4 : 0;
    *rx = (*w - 2 * in) / 2.0 - 0.5; *ry = (*h - 2 * in) / 2.0 - 0.5;
    *cx = *x + *w / 2.0 - 0.5; *cy = *y + *h / 2.0 - 0.5;
}

/* the hue and saturation under a point; 0 when it is outside the wheel */
static int cw_at(double cx, double cy, double rx, double ry, double px, double py, uint32_t *hue, uint32_t *sat)
{
    if (rx < 1 || ry < 1) return 0;
    double dx = (px - cx) / rx, dy = (cy - py) / ry, r = sqrt(dx * dx + dy * dy);
    double a = atan2(dy, dx);                          /* counter-clockwise from the right: red */
    if (a < 0) a += 2 * M_PI;
    *hue = (uint32_t)(a / (2 * M_PI) * 4294967295.0);
    *sat = r >= 1 ? 0xFFFFFFFFu : (uint32_t)(r * 4294967295.0);
    return r <= 1.0;
}

static void cw_render(iwin_t *iw, uint32_t rp, uint32_t o)
{
    gscreen_t *s = iw->scr;
    double cx, cy, rx, ry;
    int x, y, w, h;
    cw_geom(iw, o, &cx, &cy, &rx, &ry, &x, &y, &w, &h);
    if (w < 4 || h < 4) return;
    gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
    if (rd8(o + CW_BEVEL)) gt_bevel(iw, x, y, w, h, 1);
    uint32_t *px = calloc((size_t)w * (size_t)h, 4);
    if (!px) return;
    for (int yy = 0; yy < h; yy++)
        for (int xx = 0; xx < w; xx++) {
            uint32_t hu, sa, r, g, b;
            if (!cw_at(cx, cy, rx, ry, x + xx, y + yy, &hu, &sa)) continue;
            cw_hsb_to_rgb(hu, sa, 0xFFFFFFFFu, &r, &g, &b);   /* the wheel at full brightness */
            px[(size_t)yy * w + xx] = 0xFF000000u | (r >> 24) << 16 | (g >> 24) << 8 | (b >> 24);
        }
    gfx_rp_rgb_pixels(rp, x, y, w, h, px);
    free(px);
    /* the knob: a small box around the current colour */
    double a = (double)rd32(o + CW_HUE) / 4294967296.0 * 2 * M_PI, r = (double)rd32(o + CW_SAT) / 4294967295.0;
    int kx = (int)lround(cx + cos(a) * r * rx), ky = (int)lround(cy - sin(a) * r * ry);
    gfx_rp_line(rp, kx - 2, ky - 2, kx + 2, ky - 2, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, kx - 2, ky + 2, kx + 2, ky + 2, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, kx - 2, ky - 1, kx - 2, ky + 1, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, kx + 2, ky - 1, kx + 2, ky + 1, pen(s, P_SHADOW), JAM1);
    gfx_rp_line(rp, kx - 1, ky - 1, kx + 1, ky - 1, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, kx - 1, ky + 1, kx + 1, ky + 1, pen(s, P_SHINE), JAM1);
    gfx_rp_line(rp, kx - 1, ky, kx + 1, ky, pen(s, P_SHINE), JAM1);
}

/* brightness comes from the attached slider: its top/left end is full */
static void cw_pull_brightness(uint32_t o)
{
    uint32_t gs = rd32(o + CW_GRAD);
    if (!gs || !bo_isa(gs, BC_GRADS)) return;
    uint32_t v = rd32(gs + GS_CUR) & 0xFFFF;
    v = 0xFFFF - v;
    wr32(o + CW_BRI, v * 0x10000u + v);
}

static void cw_push_brightness(uint32_t o, uint32_t gi)
{
    uint32_t gs = rd32(o + CW_GRAD);
    if (!gs || !bo_isa(gs, BC_GRADS)) return;
    uint32_t v = 0xFFFF - (rd32(o + CW_BRI) >> 16);
    if (rd32(gs + GS_CUR) == v) return;
    wr32(gs + GS_CUR, v);
    if (gi) cw_redraw(gs, gi);
}

static void cw_notify(uint32_t o, uint32_t gi, uint32_t flags)
{
    uint32_t r, g, b;
    cw_pull_brightness(o);
    cw_hsb_to_rgb(rd32(o + CW_HUE), rd32(o + CW_SAT), rd32(o + CW_BRI), &r, &g, &b);
    uint32_t pairs[12] = { WHEEL_Hue, rd32(o + CW_HUE), WHEEL_Saturation, rd32(o + CW_SAT),
                           WHEEL_Red, r, WHEEL_Green, g, WHEEL_Blue, b, GA_ID, rd16(o + G_GADGETID) };
    bo_notify(o, gi, flags, pairs, 6);
}

/* returns: bit 0 colour changed (notify), bit 1 the wheel needs drawing */
static int cw_set(uint32_t o, uint32_t tags, int init)
{
    int ch = 0;
    uint32_t r, g, b, h = rd32(o + CW_HUE), s = rd32(o + CW_SAT), br = rd32(o + CW_BRI);
    cw_pull_brightness(o);
    br = rd32(o + CW_BRI);
    cw_hsb_to_rgb(h, s, br, &r, &g, &b);
    int rgb_set = 0;
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case WHEEL_Hue: h = v; ch |= 1; break;
        case WHEEL_Saturation: s = v; ch |= 1; break;
        case WHEEL_Brightness: br = v; ch |= 1; break;
        case WHEEL_HSB: if (v) { h = rd32(v); s = rd32(v + 4); br = rd32(v + 8); ch |= 1; } break;
        case WHEEL_Red: r = v; rgb_set = 1; break;
        case WHEEL_Green: g = v; rgb_set = 1; break;
        case WHEEL_Blue: b = v; rgb_set = 1; break;
        case WHEEL_RGB: if (v) { r = rd32(v); g = rd32(v + 4); b = rd32(v + 8); rgb_set = 1; } break;
        case WHEEL_Screen: if (init) wr32(o + CW_SCREEN, v); break;
        case WHEEL_BevelBox: if (init) wr8(o + CW_BEVEL, v != 0); break;
        case WHEEL_GradientSlider: wr32(o + CW_GRAD, v); ch |= 2; break;
        }
    }
    if (rgb_set) { cw_rgb_to_hsb(r, g, b, &h, &s, &br); ch |= 1; }
    if (ch & 1) {
        if (h != rd32(o + CW_HUE) || s != rd32(o + CW_SAT)) ch |= 2;
        wr32(o + CW_HUE, h); wr32(o + CW_SAT, s); wr32(o + CW_BRI, br);
    }
    return ch;
}

static uint32_t cw_dispatch_wheel(uint32_t cl, uint32_t o, uint32_t msg)
{
    uint32_t m = rd32(msg);
    switch (m) {
    case OM_NEW: {
        uint32_t ob = bo_super(cl, o, msg);
        if (!ob) return 0;
        wr32(ob + CW_BRI, 0xFFFFFFFFu);
        cw_set(ob, rd32(msg + 4), 1);
        cw_push_brightness(ob, 0);
        return ob;
    }
    case OM_SET: case OM_UPDATE: {
        uint32_t r = bo_super(cl, o, msg), gi = rd32(msg + 8);
        int ch = cw_set(o, rd32(msg + 4), 0);
        if (ch & 1) cw_push_brightness(o, gi);
        if (ch & 2 && gi) cw_redraw(o, gi);
        if (ch & 1) cw_notify(o, gi, m == OM_UPDATE ? rd32(msg + 12) : 0);
        return r | (uint32_t)(ch != 0);
    }
    case OM_GET: {
        uint32_t idt = rd32(msg + 4), st = rd32(msg + 8), r, g, b, v;
        cw_pull_brightness(o);
        uint32_t h = rd32(o + CW_HUE), s = rd32(o + CW_SAT), br = rd32(o + CW_BRI);
        cw_hsb_to_rgb(h, s, br, &r, &g, &b);
        switch (idt) {
        case WHEEL_Hue: v = h; break;
        case WHEEL_Saturation: v = s; break;
        case WHEEL_Brightness: v = br; break;
        case WHEEL_Red: v = r; break;
        case WHEEL_Green: v = g; break;
        case WHEEL_Blue: v = b; break;
        case WHEEL_Screen: v = rd32(o + CW_SCREEN); break;
        case WHEEL_GradientSlider: v = rd32(o + CW_GRAD); break;
        case WHEEL_HSB: if (st) { wr32(st, h); wr32(st + 4, s); wr32(st + 8, br); } return 1;
        case WHEEL_RGB: if (st) { wr32(st, r); wr32(st + 4, g); wr32(st + 8, b); } return 1;
        default: return bo_super(cl, o, msg);
        }
        if (st) wr32(st, v);
        return 1;
    }
    case GM_HITTEST: {
        iwin_t *iw = cw_win(o, rd32(msg + 4));
        if (!iw) return 0;
        double cx, cy, rx, ry;
        int x, y, w, h;
        uint32_t hu, sa, mouse = rd32(msg + 8);
        cw_geom(iw, o, &cx, &cy, &rx, &ry, &x, &y, &w, &h);
        return cw_at(cx, cy, rx, ry, x + (int16_t)(mouse >> 16), y + (int16_t)(mouse & 0xFFFF), &hu, &sa) ? GMR_GADGETHIT : 0;
    }
    case GM_RENDER: {
        iwin_t *iw = cw_win(o, rd32(msg + 4));
        if (iw) cw_render(iw, rd32(msg + 8), o);
        return 0;
    }
    case GM_GOACTIVE: case GM_HANDLEINPUT: {
        uint32_t gi = rd32(msg + 4), ie = rd32(msg + 8);
        iwin_t *iw = cw_win(o, gi);
        if (!iw || (m == GM_GOACTIVE && !ie)) return GMR_NOREUSE;
        double cx, cy, rx, ry;
        int x, y, w, h, mx, my;
        cw_geom(iw, o, &cx, &cy, &rx, &ry, &x, &y, &w, &h);
        if (m == GM_GOACTIVE) { mx = (int16_t)rd16(iw->win + W_MOUSEX); my = (int16_t)rd16(iw->win + W_MOUSEY); }
        else { uint32_t mouse = rd32(msg + 16); mx = x + (int16_t)(mouse >> 16); my = y + (int16_t)(mouse & 0xFFFF); }
        uint32_t hu, sa;
        cw_at(cx, cy, rx, ry, mx, my, &hu, &sa);           /* outside: on the rim, in that direction */
        int moved = hu != rd32(o + CW_HUE) || sa != rd32(o + CW_SAT);
        int final = m == GM_HANDLEINPUT && ie && rd8(ie + 4) == 2 && rd16(ie + 6) == 0xE8;
        if (moved) {
            wr32(o + CW_HUE, hu); wr32(o + CW_SAT, sa);
            render_gadget(iw, o);
            gfx_after_draw();
        }
        if (moved || final) cw_notify(o, gi, final ? 0 : OPUF_INTERIM);
        if (final) return GMR_NOREUSE | GMR_VERIFY;
        return GMR_MEACTIVE;
    }
    case GM_GOINACTIVE: return 0;
    default: return bo_super(cl, o, msg);
    }
}

static uint32_t cw_dispatch(int id, uint32_t cl, uint32_t o, uint32_t msg)
{
    return id == BC_CWHEEL ? cw_dispatch_wheel(cl, o, msg) : gs_dispatch(cl, o, msg);
}

/* the library bases: struct ClassLibrary, cl_Class at +36 */
void intui_class_library_init(uint32_t base)
{
    bo_init();
    char *n = host_str(rd32(base + 10));
    if (!strcasecmp(n, "colorwheel.gadget")) wr32(base + 36, bo_class[BC_CWHEEL]);
    if (!strcasecmp(n, "gradientslider.gadget")) wr32(base + 36, bo_class[BC_GRADS]);
    free(n);
}

static void cw_lib_register(void)
{
    hle_register("colorwheel.gadget", cw_natives);
}
