/* graphics.library GELs: VSprites and Bobs (included by intuition.c).
 *
 * The lists are kept as AmigaOS keeps them (GelsInfo, gelHead/gelTail,
 * VSprites sorted by Y and X), so programs may walk them. Drawing differs:
 * every window here is a native window, so a Bob is not blitted into the
 * screen's bitmap (and saved/restored) but shown in a small native overlay
 * window that DrawGList moves. That is how the Workbench drags its icons
 * across windows. */

#define VS_NEXT 0
#define VS_PREV 4
#define VS_OLDY 16
#define VS_OLDX 18
#define VS_FLAGS 20
#define VS_Y 22
#define VS_X 24
#define VS_HEIGHT 26
#define VS_WIDTH 28
#define VS_DEPTH 30
#define VS_BORDERLINE 40
#define VS_COLLMASK 44
#define VS_IMAGEDATA 36
#define VS_VSBOB 52
#define VS_PLANEPICK 56
#define VS_PLANEONOFF 57
#define BOB_FLAGS 0
#define BOB_IMAGESHADOW 6
#define BOB_VSPRITE 18
#define GI_HEAD 2
#define GI_TAIL 6
#define RP_GELSINFO 20

#define VSF_OVERLAY 0x0004
#define VSF_VSOVERFLOW 0x0800
#define BF_BOBSAWAY 0x0400
#define BF_BOBNIX 0x0800
#define BF_BWAITING 0x0100
#define BF_BDRAWN 0x0200

#define MAXGEL 32
static struct {
    uint32_t vs;
    disp_t *d;
    int w, h;              /* overlay size, Amiga pixels */
    uint32_t sum;          /* of the image shown */
    int x, y;              /* desktop position */
    int waiting;           /* a Workbench Bob not moved yet: no overlay so far */
} gels[MAXGEL];

static int gel_shown(void)
{
    for (int i = 0; i < MAXGEL; i++) if (gels[i].vs) return 1;
    return 0;
}

/* is d the overlay of a Bob? (it takes no input: what lands on it is for the window below) */
static int gel_disp(disp_t *d)
{
    for (int i = 0; d && i < MAXGEL; i++) if (gels[i].vs && gels[i].d == d) return 1;
    return 0;
}

static void gel_hide(uint32_t vs)
{
    for (int i = 0; i < MAXGEL; i++)
        if (gels[i].vs == vs) { if (gels[i].d) disp_close(gels[i].d); memset(&gels[i], 0, sizeof gels[i]); }
}

/* where (0,0) of the RastPort is on the desktop, and the screen it shows */
static int gel_origin(uint32_t rp, int *ox, int *oy, gscreen_t **scr)
{
    if (wb.guest && rp == wb.guest + S_RASTPORT) { *ox = 16; *oy = 16; *scr = &wb; return 1; }
    for (int i = 0; i < 8; i++)
        if (cscreens[i] && rp == cscreens[i]->guest + S_RASTPORT && cscreens[i]->cv) {
            disp_position(cscreens[i]->cv->disp, ox, oy);
            *scr = cscreens[i];
            return 1;
        }
    for (int i = 0; i < MAXWIN; i++) {
        iwin_t *w = wins[i];
        if (!w || (w->rp != rp && w->brp != rp)) continue;
        int bx = w->rp == rp && w->brp ? w->bl : 0, by = w->rp == rp && w->brp ? w->bt : 0;   /* GZZ: inner origin */
        if (w->own) disp_position(w->cv->disp, ox, oy);
        else { disp_position(w->scr->cv->disp, ox, oy); *ox += w->x; *oy += w->y; }
        *ox += bx; *oy += by;
        *scr = w->scr;
        return 1;
    }
    return 0;
}

/* the Bob's pens as host colours; DISP_KEY (or the background) where it is transparent */
static uint32_t *gel_image(uint32_t vs, uint32_t bob, gscreen_t *s, int *pw, int *ph, uint32_t *sum)
{
    int wwords = (int16_t)rd16(vs + VS_WIDTH), h = (int16_t)rd16(vs + VS_HEIGHT), depth = (int16_t)rd16(vs + VS_DEPTH);
    uint32_t img = rd32(vs + VS_IMAGEDATA), shadow = bob ? rd32(bob + BOB_IMAGESHADOW) : 0;
    if (wwords <= 0 || h <= 0 || wwords > 64 || h > 1024 || !img) return NULL;
    int w = wwords * 16;
    uint32_t psize = (uint32_t)wwords * 2 * (uint32_t)h;
    if (depth < 0) depth = 0;
    if (depth > 8) depth = 8;
    if (!mem_valid(img, psize * (uint32_t)(depth ? depth : 1))) return NULL;
    int pick = rd8(vs + VS_PLANEPICK), onoff = rd8(vs + VS_PLANEONOFF);
    int masked = (rd16(vs + VS_FLAGS) & VSF_OVERLAY) && shadow && mem_valid(shadow, psize);
    uint32_t key = disp_overlay_keyed() ? DISP_KEY : s->pal[0] & 0xFFFFFF;
    int cw = 0, ch = 0;
    const uint32_t *argb = gfx_color_image(img, depth, &cw, &ch);   /* a colour icon's picture */
    uint32_t *px = malloc((size_t)w * (size_t)h * 4);
    uint32_t hsum = 2166136261u;
    int pmask = s->depth >= 8 ? 255 : (1 << s->depth) - 1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t bit = (uint32_t)y * (uint32_t)wwords * 2 + (uint32_t)(x >> 3);
            int b = 7 - (x & 7);
            uint32_t c = key;
            if (!masked || (rd8(shadow + bit) >> b & 1)) {
                int pen = 0, plane = 0;
                for (int p = 0; p < 8; p++) {
                    int v;
                    if (pick >> p & 1) { v = plane < depth ? rd8(img + psize * (uint32_t)plane + bit) >> b & 1 : 0; plane++; }
                    else v = onoff >> p & 1;
                    pen |= v << p;
                }
                c = s->pal[pen & pmask] & 0xFFFFFF;
                uint32_t a = argb && x < cw && y < ch ? argb[(size_t)y * cw + x] : 0, al = a >> 24;
                if (al == 255) c = a & 0xFFFFFF;
                else if (al) {
                    uint32_t o = 0;
                    for (int k = 0; k < 24; k += 8)
                        o |= ((((a >> k) & 0xFF) * al + ((c >> k) & 0xFF) * (255 - al)) / 255) << k;
                    c = o;
                }
                if (c == DISP_KEY) c ^= 0x010000;       /* never see-through by chance */
            }
            px[(size_t)y * w + x] = c;
            hsum = (hsum ^ c) * 16777619u;
        }
    *pw = w; *ph = h; *sum = hsum;
    return px;
}

static void gel_show(uint32_t rp, uint32_t vs, uint32_t bob)
{
    int ox, oy;
    gscreen_t *s;
    if (!gel_origin(rp, &ox, &oy, &s)) return;
    int w, h;
    uint32_t sum;
    uint32_t *px = gel_image(vs, bob, s, &w, &h, &sum);
    if (!px) return;
    int x = ox + (int16_t)rd16(vs + VS_X), y = oy + (int16_t)rd16(vs + VS_Y);
    int slot = -1;
    for (int i = 0; i < MAXGEL; i++) if (gels[i].vs == vs) slot = i;
    if (slot >= 0 && (gels[slot].w != w || gels[slot].h != h)) { gel_hide(vs); slot = -1; }
    if (slot < 0) {
        for (int i = 0; i < MAXGEL; i++) if (!gels[i].vs) { slot = i; break; }
        if (slot < 0) { free(px); return; }
        gels[slot].vs = vs;
        gels[slot].w = w; gels[slot].h = h;
        gels[slot].x = x; gels[slot].y = y;
        gels[slot].sum = sum + 1;                       /* draw it */
        /* the Workbench adds the Bob of an icon on every click, right over
           the icon: its overlay waits until the icon is really dragged */
        gels[slot].waiting = s == &wb;
        if (!gels[slot].waiting) gels[slot].d = disp_overlay(x, y, w, h);
    }
    if (gels[slot].waiting) {
        if (gels[slot].x == x && gels[slot].y == y) { free(px); return; }
        gels[slot].waiting = 0;
        gels[slot].d = disp_overlay(x, y, w, h);
        gels[slot].x = x; gels[slot].y = y;
    }
    if (gels[slot].x != x || gels[slot].y != y) { disp_move(gels[slot].d, x, y); gels[slot].x = x; gels[slot].y = y; }
    if (gels[slot].sum != sum) { disp_present_rgb(gels[slot].d, px, w, h); gels[slot].sum = sum; }
    free(px);
}

static uint32_t gel_info(uint32_t rp) { return rp && mem_valid(rp + RP_GELSINFO, 4) ? rd32(rp + RP_GELSINFO) : 0; }

static void gel_unlink(uint32_t vs)
{
    uint32_t prev = rd32(vs + VS_PREV), next = rd32(vs + VS_NEXT);
    if (prev) wr32(prev + VS_NEXT, next);
    if (next) wr32(next + VS_PREV, prev);
    wr32(vs + VS_NEXT, 0); wr32(vs + VS_PREV, 0);
}

static int gel_before(uint32_t a, uint32_t b)             /* a sorts before b */
{
    int ay = (int16_t)rd16(a + VS_Y), by = (int16_t)rd16(b + VS_Y);
    return ay < by || (ay == by && (int16_t)rd16(a + VS_X) < (int16_t)rd16(b + VS_X));
}

static void gel_insert(uint32_t gi, uint32_t vs)
{
    uint32_t head = rd32(gi + GI_HEAD), tail = rd32(gi + GI_TAIL);
    if (!head || !tail) return;
    uint32_t p = rd32(head + VS_NEXT);
    for (int guard = 0; p && p != tail && !gel_before(vs, p) && guard < 4096; guard++) p = rd32(p + VS_NEXT);
    if (!p) p = tail;
    uint32_t prev = rd32(p + VS_PREV);
    wr32(vs + VS_NEXT, p); wr32(vs + VS_PREV, prev);
    if (prev) wr32(prev + VS_NEXT, vs);
    wr32(p + VS_PREV, vs);
}

/* InitGels(head, tail, gInfo) */
NATIVE(g_InitGels)
{
    uint32_t head = A(0), tail = A(1), gi = A(2);
    wr32(head + VS_NEXT, tail); wr32(head + VS_PREV, 0);
    wr32(tail + VS_NEXT, 0); wr32(tail + VS_PREV, head);
    wr16(head + VS_Y, 0x8000); wr16(head + VS_X, 0x8000);
    wr16(tail + VS_Y, 0x7FFF); wr16(tail + VS_X, 0x7FFF);
    wr16(head + VS_OLDY, 0x8000); wr16(tail + VS_OLDY, 0x7FFF);
    if (gi) { wr32(gi + GI_HEAD, head); wr32(gi + GI_TAIL, tail); }
    return 0;
}

/* AddVSprite(vs, rp) */
NATIVE(g_AddVSprite)
{
    uint32_t vs = A(0), gi = gel_info(A(1));
    if (!vs || !gi) return 0;
    wr16(vs + VS_OLDX, rd16(vs + VS_X)); wr16(vs + VS_OLDY, rd16(vs + VS_Y));
    gel_insert(gi, vs);
    return 0;
}

/* AddBob(bob, rp) */
NATIVE(g_AddBob)
{
    uint32_t bob = A(0), gi = gel_info(A(1));
    if (!bob || !gi) return 0;
    uint32_t vs = rd32(bob + BOB_VSPRITE);
    if (!vs) return 0;
    wr16(bob + BOB_FLAGS, rd16(bob + BOB_FLAGS) & ~(uint32_t)(BF_BOBSAWAY | BF_BOBNIX | BF_BWAITING | BF_BDRAWN));
    wr32(vs + VS_VSBOB, bob);
    wr16(vs + VS_OLDX, rd16(vs + VS_X)); wr16(vs + VS_OLDY, rd16(vs + VS_Y));
    gel_insert(gi, vs);
    return 0;
}

/* RemVSprite(vs) */
NATIVE(g_RemVSprite) { if (A(0)) { gel_hide(A(0)); gel_unlink(A(0)); } return 0; }

/* RemIBob(bob, rp, vp): away at once */
NATIVE(g_RemIBob)
{
    uint32_t bob = A(0), vs = bob ? rd32(bob + BOB_VSPRITE) : 0;
    if (!vs) return 0;
    gel_hide(vs);
    gel_unlink(vs);
    wr16(bob + BOB_FLAGS, (rd16(bob + BOB_FLAGS) | BF_BOBNIX) & ~(uint32_t)(BF_BOBSAWAY | BF_BDRAWN));
    return 0;
}

/* SortGList(rp): by Y, then X */
NATIVE(g_SortGList)
{
    uint32_t gi = gel_info(A(1));
    if (!gi) return 0;
    uint32_t head = rd32(gi + GI_HEAD), tail = rd32(gi + GI_TAIL);
    if (!head || !tail) return 0;
    uint32_t list[1024];
    int n = 0;
    for (uint32_t p = rd32(head + VS_NEXT); p && p != tail && n < 1024; p = rd32(p + VS_NEXT)) list[n++] = p;
    for (int i = 1; i < n; i++) {                       /* stable insertion sort */
        uint32_t v = list[i];
        int j = i - 1;
        while (j >= 0 && gel_before(v, list[j])) { list[j + 1] = list[j]; j--; }
        list[j + 1] = v;
    }
    uint32_t prev = head;
    for (int i = 0; i < n; i++) { wr32(prev + VS_NEXT, list[i]); wr32(list[i] + VS_PREV, prev); prev = list[i]; }
    wr32(prev + VS_NEXT, tail); wr32(tail + VS_PREV, prev);
    return 0;
}

/* DrawGList(rp, vp): show the Bobs where they are now; remove those marked away */
NATIVE(g_DrawGList)
{
    uint32_t rp = A(1), gi = gel_info(rp);
    if (!gi) return 0;
    uint32_t head = rd32(gi + GI_HEAD), tail = rd32(gi + GI_TAIL);
    if (!head || !tail) return 0;
    for (uint32_t p = rd32(head + VS_NEXT), n; p && p != tail; p = n) {
        n = rd32(p + VS_NEXT);
        uint32_t bob = rd32(p + VS_VSBOB);
        if (bob && (rd16(bob + BOB_FLAGS) & BF_BOBSAWAY)) {
            gel_hide(p);
            gel_unlink(p);
            wr16(bob + BOB_FLAGS, (rd16(bob + BOB_FLAGS) | BF_BOBNIX) & ~(uint32_t)(BF_BOBSAWAY | BF_BDRAWN));
            continue;
        }
        if (!bob) continue;                             /* a hardware VSprite: not shown */
        gel_show(rp, p, bob);
        wr16(bob + BOB_FLAGS, rd16(bob + BOB_FLAGS) | BF_BDRAWN);
        wr16(p + VS_OLDX, rd16(p + VS_X)); wr16(p + VS_OLDY, rd16(p + VS_Y));
    }
    gfx_after_draw();
    return 0;
}

/* InitMasks(vs): BorderLine and CollMask from the image */
NATIVE(g_InitMasks)
{
    uint32_t vs = A(0);
    int wwords = (int16_t)rd16(vs + VS_WIDTH), h = (int16_t)rd16(vs + VS_HEIGHT), depth = (int16_t)rd16(vs + VS_DEPTH);
    uint32_t img = rd32(vs + VS_IMAGEDATA), bl = rd32(vs + VS_BORDERLINE), cm = rd32(vs + VS_COLLMASK);
    if (wwords <= 0 || h <= 0 || !img) return 0;
    uint32_t psize = (uint32_t)wwords * 2 * (uint32_t)h;
    for (uint32_t i = 0; cm && i < psize; i++) {
        uint32_t v = 0;
        for (int p = 0; p < depth && p < 8; p++) v |= rd8(img + psize * (uint32_t)p + i);
        wr8(cm + i, v);
    }
    for (int x = 0; bl && x < wwords * 2; x++) {
        uint32_t v = 0;
        for (int y = 0; y < h; y++) v |= cm ? rd8(cm + (uint32_t)(y * wwords * 2 + x)) : 0xFF;
        wr8(bl + (uint32_t)x, v);
    }
    return 0;
}

NATIVE(g_DoCollision) { (void)c; return 0; }

static const native_def_t gel_natives[] = {
    { "InitGels", g_InitGels }, { "AddVSprite", g_AddVSprite }, { "AddBob", g_AddBob },
    { "RemVSprite", g_RemVSprite }, { "RemIBob", g_RemIBob }, { "SortGList", g_SortGList },
    { "DrawGList", g_DrawGList }, { "InitMasks", g_InitMasks }, { "DoCollision", g_DoCollision },
    { 0, 0 }
};
