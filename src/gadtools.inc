/* gadtools.library gadgets (included from intuition.c).
 *
 * Each GadTools gadget is a real Intuition Gadget in the window's list, so
 * programs can walk it, read GadgetID/UserData, add/remove it.  Its look,
 * behaviour and IDCMP messages (Code = new state, level, index...) are
 * produced here, as GadTools does on the Amiga. */

#define GENERIC_KIND 0
#define BUTTON_KIND 1
#define CHECKBOX_KIND 2
#define INTEGER_KIND 3
#define LISTVIEW_KIND 4
#define MX_KIND 5
#define NUMBER_KIND 6
#define CYCLE_KIND 7
#define PALETTE_KIND 8
#define SCROLLER_KIND 9
#define SLIDER_KIND 11
#define STRING_KIND 12
#define TEXT_KIND 13

#define PLACETEXT_LEFT 1
#define PLACETEXT_RIGHT 2
#define PLACETEXT_ABOVE 4
#define PLACETEXT_BELOW 8
#define PLACETEXT_IN 16
#define NG_HIGHLABEL 32

#define GA_Disabled        0x8003000Eu
#define GA_TabCycle        0x80030024u
#define PGA_Freedom        0x80031001u
#define GT_Underscore      0x80080040u
#define GTCB_Checked       0x80080004u
#define GTLV_Top           0x80080005u
#define GTLV_Labels        0x80080006u
#define GTLV_ReadOnly      0x80080007u
#define GTLV_ShowSelected  0x80080035u
#define GTLV_Selected      0x80080036u
#define GTLV_MakeVisible   0x8008004Eu
#define GTMX_Labels        0x80080009u
#define GTMX_Active        0x8008000Au
#define GTMX_Spacing       0x8008003Du
#define GTTX_Text          0x8008000Bu
#define GTTX_CopyText      0x8008000Cu
#define GTTX_Border        0x80080039u
#define GTNM_Number        0x8008000Du
#define GTNM_Border        0x8008003Au
#define GTCY_Labels        0x8008000Eu
#define GTCY_Active        0x8008000Fu
#define GTPA_Depth         0x80080010u
#define GTPA_Color         0x80080011u
#define GTPA_ColorOffset   0x80080012u
#define GTSC_Top           0x80080015u
#define GTSC_Total         0x80080016u
#define GTSC_Visible       0x80080017u
#define GTSC_Arrows        0x8008003Bu
#define GTSL_Min           0x80080026u
#define GTSL_Max           0x80080027u
#define GTSL_Level         0x80080028u
#define GTSL_MaxLevelLen   0x80080029u
#define GTSL_LevelFormat   0x8008002Au
#define GTSL_LevelPlace    0x8008002Bu
#define GTSL_DispFunc      0x8008002Cu
#define GTST_String        0x8008002Du
#define GTST_MaxChars      0x8008002Eu
#define GTIN_Number        0x8008002Fu
#define GTIN_MaxChars      0x80080030u
#define GTBB_Recessed      0x80080033u
#define GTBB_FrameType     0x8008004Du

#define LV_ROW 9                          /* listview row height (8x8 font + 1) */

struct gtgad {
    uint32_t g;                           /* the Intuition Gadget */
    int kind;
    int x, y, w, h;                       /* GadTools box (ng_LeftEdge...) */
    uint32_t label, place;
    int underscore, disabled;
    int checked, active, count;
    uint32_t labels;                      /* cycle/mx: STRPTR array, listview: struct List */
    int top, total, visible, selected, showsel, readonly;
    int min, max, level, maxlevlen, levplace, freedom, arrows;
    uint32_t levfmt, dispfunc;
    int32_t number;
    uint32_t text;
    char textcopy[128];
    int copytext, border;
    int depth, coloroffset, spacing;
    int pressed, inside, part, grab;      /* mouse tracking */
    uint32_t alloc[4], allocsz[4];        /* guest memory owned by this gadget */
    const uint8_t *marks;                 /* listview: extra highlighted rows (ASL multi-select) */
    int nmarks;
};

#define MAXGT 256
static gtgad_t *gts[MAXGT];

static gtgad_t *gt_find(uint32_t g)
{
    if (!g) return NULL;
    for (int i = 0; i < MAXGT; i++) if (gts[i] && gts[i]->g == g) return gts[i];
    return NULL;
}

static int list_count(uint32_t lh)
{
    int n = 0;
    if (!lh || lh == 0xFFFFFFFFu) return 0;
    for (uint32_t nd = rd32(lh); nd && rd32(nd) && n < 100000; nd = rd32(nd)) n++;
    return n;
}

static uint32_t list_nth_name(uint32_t lh, int i)
{
    uint32_t nd = rd32(lh);
    for (int k = 0; k < i && nd && rd32(nd); k++) nd = rd32(nd);
    return nd && rd32(nd) ? rd32(nd + LN_NAME) : 0;
}

static int strarray_count(uint32_t arr)
{
    int n = 0;
    while (arr && rd32(arr + 4 * (uint32_t)n) && n < 256) n++;
    return n;
}

/* --- drawing helpers through the window RastPort --- */

static void gt_bevel(iwin_t *iw, int x, int y, int w, int h, int recessed)
{
    uint32_t rp = gad_rp(iw);
    gscreen_t *s = iw->scr;
    int a = recessed ? pen(s, P_SHADOW) : pen(s, P_SHINE), b = recessed ? pen(s, P_SHINE) : pen(s, P_SHADOW);
    if (w < 2 || h < 2) return;
    gfx_rp_line(rp, x, y, x + w - 2, y, a, JAM1);
    gfx_rp_line(rp, x, y, x, y + h - 1, a, JAM1);
    gfx_rp_line(rp, x + 1, y, x + 1, y + h - 2, a, JAM1);
    gfx_rp_line(rp, x + 1, y + h - 1, x + w - 1, y + h - 1, b, JAM1);
    gfx_rp_line(rp, x + w - 1, y, x + w - 1, y + h - 1, b, JAM1);
    gfx_rp_line(rp, x + w - 2, y + 1, x + w - 2, y + h - 1, b, JAM1);
}

static void gt_textn(iwin_t *iw, int x, int y, const char *s, int n, int fg)
{
    gfx_rp_text(gad_rp(iw), x, y, (const uint8_t *)s, n, fg, 0, JAM1);
}

/* label text without the underscore marker; returns its length */
static int clean_label(gtgad_t *gt, uint32_t lab, char *out, int max, int *ul)
{
    int n = 0;
    *ul = -1;
    for (uint32_t p = lab; p && rd8(p) && n < max - 1; p++) {
        int ch = (int)rd8(p);
        if (gt->underscore && ch == gt->underscore && rd8(p + 1)) { *ul = n; continue; }
        out[n++] = (char)ch;
    }
    out[n] = 0;
    return n;
}

static int gt_level_len(gtgad_t *gt);

static void gt_label(iwin_t *iw, gtgad_t *gt, uint32_t place)
{
    if (!gt->label) return;
    char t[128];
    int ul, n = clean_label(gt, gt->label, t, sizeof t, &ul);
    int tw = n * 8, x, y;
    int fg = (gt->place & NG_HIGHLABEL) ? pen(iw->scr, P_HIGHLIGHT) : pen(iw->scr, P_TEXT);
    switch (place & 0x1F) {
    case PLACETEXT_RIGHT: x = gt->x + gt->w + 8; y = gt->y + (gt->h - 8) / 2; break;
    case PLACETEXT_ABOVE: x = gt->x + (gt->w - tw) / 2; y = gt->y - 10; break;
    case PLACETEXT_BELOW: x = gt->x + (gt->w - tw) / 2; y = gt->y + gt->h + 2; break;
    case PLACETEXT_IN:    x = gt->x + (gt->w - tw) / 2; y = gt->y + (gt->h - 8) / 2; break;
    default:              x = gt->x - tw - 8; y = gt->y + (gt->h - 8) / 2; break;
    }
    if (gt->kind == SLIDER_KIND && gt->levfmt && (place & 0x1F) == PLACETEXT_LEFT && gt->levplace == PLACETEXT_LEFT)
        x -= gt_level_len(gt) * 8 + 8;       /* make room for the level */
    if (gt->kind == BUTTON_KIND && gt->pressed && gt->inside) fg = pen(iw->scr, P_FILLTEXT);
    gt_textn(iw, x, y, t, n, fg);
    if (ul >= 0) gfx_rp_line(gad_rp(iw), x + ul * 8, y + 8, x + ul * 8 + 6, y + 8, fg, JAM1);
}

static uint32_t default_place(int kind)
{
    switch (kind) {
    case BUTTON_KIND: return PLACETEXT_IN;
    case LISTVIEW_KIND: return PLACETEXT_ABOVE;
    default: return PLACETEXT_LEFT;
    }
}

/* knob geometry of a prop-like gadget, in pixels along its axis */
static void knob(gtgad_t *gt, int len, int *pos, int *size)
{
    int range, vis, top;
    if (gt->kind == SLIDER_KIND) { range = gt->max - gt->min + 1; vis = 1; top = gt->level - gt->min; }
    else { range = gt->total; vis = gt->visible; top = gt->top; }
    if (range < 1) range = 1;
    if (vis > range) vis = range;
    if (vis < 1) vis = 1;
    *size = len * vis / range;
    if (*size < 6) *size = len < 6 ? len : 6;
    int span = len - *size, steps = range - vis;
    *pos = steps > 0 ? span * top / steps : 0;
}

/* container box of a prop-like gadget (without arrows) */
static void prop_box(gtgad_t *gt, int *x, int *y, int *w, int *h)
{
    *x = gt->x; *y = gt->y; *w = gt->w; *h = gt->h;
    if (gt->kind == LISTVIEW_KIND) { *x = gt->x + gt->w - 16; *w = 16; *h = gt->h - 16; return; }
    if (gt->kind == SCROLLER_KIND && gt->arrows) {
        if (gt->freedom == 2) *h -= 2 * gt->arrows; else *w -= 2 * gt->arrows;
    }
}

static void draw_prop(iwin_t *iw, gtgad_t *gt)
{
    int x, y, w, h, pos, size;
    uint32_t rp = gad_rp(iw);
    prop_box(gt, &x, &y, &w, &h);
    gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(iw->scr, P_BACKGROUND), JAM2);
    gt_bevel(iw, x, y, w, h, 0);
    int vert = gt->kind == LISTVIEW_KIND || gt->freedom == 2;
    int len = vert ? h - 4 : w - 6;
    knob(gt, len, &pos, &size);
    if (vert) {
        gfx_rp_fill(rp, x + 3, y + 2 + pos, x + w - 4, y + 2 + pos + size - 1, pen(iw->scr, P_FILL), JAM2);
        gt_bevel(iw, x + 2, y + 2 + pos, w - 4, size, 0);
    } else {
        gfx_rp_fill(rp, x + 3 + pos, y + 2, x + 3 + pos + size - 1, y + h - 3, pen(iw->scr, P_FILL), JAM2);
        gt_bevel(iw, x + 3 + pos, y + 1, size, h - 2, 0);
    }
}

static void arrow(iwin_t *iw, int x, int y, int w, int h, int dir)   /* dir: 0 up 1 down 2 left 3 right */
{
    uint32_t rp = gad_rp(iw);
    gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(iw->scr, P_BACKGROUND), JAM2);
    gt_bevel(iw, x, y, w, h, 0);
    int cx = x + w / 2, cy = y + h / 2, p = pen(iw->scr, P_TEXT);
    for (int i = 0; i < 3; i++) {
        switch (dir) {
        case 0: gfx_rp_line(rp, cx - i, cy - 1 + i, cx + i, cy - 1 + i, p, JAM1); break;
        case 1: gfx_rp_line(rp, cx - i, cy + 1 - i, cx + i, cy + 1 - i, p, JAM1); break;
        case 2: gfx_rp_line(rp, cx - 1 + i, cy - i, cx - 1 + i, cy + i, p, JAM1); break;
        default: gfx_rp_line(rp, cx + 1 - i, cy - i, cx + 1 - i, cy + i, p, JAM1); break;
        }
    }
}

/* the text of a slider level: GTSL_LevelFormat applied to the level, or to
 * what GTSL_DispFunc, LONG f(struct Gadget *, WORD level), makes of it
 * (C convention: the arguments on the stack, the result in D0) */
static void gt_level_text(gtgad_t *gt, int level, char *out, size_t max)
{
    out[0] = 0;
    if (!gt->levfmt) return;
    static uint32_t scratch;
    if (!scratch) scratch = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);
    int32_t v = level;
    if (gt->dispfunc) {
        cpu_t *c = &g_cpu;
        uint32_t sd[8], sa[8];
        memcpy(sd, c->d, sizeof sd);
        memcpy(sa, c->a, sizeof sa);
        push32(c, (uint32_t)(int32_t)(int16_t)level);
        push32(c, gt->g);
        cpu_call(c, gt->dispfunc);
        v = (int32_t)c->d[0];
        memcpy(c->d, sd, sizeof sd);
        memcpy(c->a, sa, sizeof sa);
    }
    wr32(scratch, (uint32_t)v);
    sbuf_t b = { 0 };
    raw_do_fmt(gt->levfmt, scratch, sb_put, &b);
    snprintf(out, max, "%s", b.buf ? b.buf : "");
    free(b.buf);
}

static void gt_format_level(gtgad_t *gt, char *out, size_t max) { gt_level_text(gt, gt->level, out, max); }

/* room for the level beside the slider: its longest text at the ends of the
 * range, at most GTSL_MaxLevelLen characters */
static int gt_level_len(gtgad_t *gt)
{
    char a[64], b[64];
    gt_level_text(gt, gt->min, a, sizeof a);
    gt_level_text(gt, gt->max, b, sizeof b);
    int n = (int)strlen(a) > (int)strlen(b) ? (int)strlen(a) : (int)strlen(b);
    if (n < 1) n = 1;
    return n < gt->maxlevlen ? n : gt->maxlevlen;
}

static void gt_render(iwin_t *iw, gtgad_t *gt)
{
    gscreen_t *s = iw->scr;
    uint32_t rp = gad_rp(iw);
    int x = gt->x, y = gt->y, w = gt->w, h = gt->h;
    uint32_t place = gt->place & 0x1F ? gt->place : default_place(gt->kind);
    switch (gt->kind) {
    case BUTTON_KIND: {
        int down = gt->pressed && gt->inside;
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, down ? pen(s, P_FILL) : pen(s, P_BACKGROUND), JAM2);
        gt_bevel(iw, x, y, w, h, down);
        break;
    }
    case CHECKBOX_KIND: {
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        gt_bevel(iw, x, y, w, h, 0);
        if (gt->checked) {
            static const uint8_t tick[7] = { 0x01, 0x02, 0x04, 0x88, 0x50, 0x20, 0x00 };
            int ox = x + (w - 8) / 2, oy = y + (h - 7) / 2;
            for (int r = 0; r < 7; r++)
                for (int b = 0; b < 8; b++)
                    if (tick[r] & (0x80 >> b)) { gfx_rp_fill(rp, ox + b, oy + r, ox + b + 1, oy + r, pen(s, P_TEXT), JAM2); }
        }
        break;
    }
    case CYCLE_KIND: {
        gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        gt_bevel(iw, x, y, w, h, 0);
        int cx = x + 6, cy = y + h / 2 - 3, p = pen(s, P_TEXT);   /* cycle glyph */
        gfx_rp_line(rp, cx + 1, cy, cx + 6, cy, p, JAM1);
        gfx_rp_line(rp, cx, cy + 1, cx, cy + 5, p, JAM1);
        gfx_rp_line(rp, cx + 1, cy + 6, cx + 6, cy + 6, p, JAM1);
        gfx_rp_line(rp, cx + 7, cy + 1, cx + 7, cy + 2, p, JAM1);
        gfx_rp_line(rp, cx + 5, cy + 2, cx + 9, cy + 2, p, JAM1);
        gfx_rp_line(rp, x + 19, y + 2, x + 19, y + h - 3, pen(s, P_SHADOW), JAM1);
        gfx_rp_line(rp, x + 20, y + 2, x + 20, y + h - 3, pen(s, P_SHINE), JAM1);
        if (gt->labels && gt->active < gt->count) {
            char *t = host_str(rd32(gt->labels + 4 * (uint32_t)gt->active));
            int n = (int)strlen(t), room = (w - 26) / 8;
            if (n > room) n = room;
            gt_textn(iw, x + 22 + (w - 24 - n * 8) / 2, y + (h - 8) / 2, t, n, pen(s, P_TEXT));
            free(t);
        }
        break;
    }
    case MX_KIND: {
        int step = 8 + gt->spacing + 1;
        for (int i = 0; i < gt->count; i++) {
            int by = y + i * step;
            gfx_rp_fill(rp, x, by, x + w - 1, by + h - 1, i == gt->active ? pen(s, P_FILL) : pen(s, P_BACKGROUND), JAM2);
            gt_bevel(iw, x, by, w, h, i == gt->active);
            char *t = host_str(rd32(gt->labels + 4 * (uint32_t)i));
            gt_textn(iw, x + w + 8, by + (h - 8) / 2, t, (int)strlen(t), pen(s, P_TEXT));
            free(t);
        }
        place = PLACETEXT_LEFT;
        break;
    }
    case STRING_KIND: case INTEGER_KIND:
        gt_bevel(iw, x, y, w, h, 0);                       /* ridge */
        gt_bevel(iw, x + 2, y + 1, w - 4, h - 2, 1);
        break;
    case LISTVIEW_KIND: {
        int lw = w - 16, rows = (h - 4) / LV_ROW;
        gt->visible = rows;
        gt->total = list_count(gt->labels);
        if (gt->top > gt->total - rows) gt->top = gt->total - rows;
        if (gt->top < 0) gt->top = 0;
        gfx_rp_fill(rp, x, y, x + lw - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        gt_bevel(iw, x, y, lw, h, 1);
        for (int r = 0; r < rows && gt->top + r < gt->total; r++) {
            int idx = gt->top + r, ry = y + 2 + r * LV_ROW;
            int sel = (gt->showsel && idx == gt->selected) || (gt->marks && idx < gt->nmarks && gt->marks[idx]);
            if (sel) gfx_rp_fill(rp, x + 2, ry, x + lw - 3, ry + LV_ROW - 1, pen(s, P_FILL), JAM2);
            char *t = host_str(list_nth_name(gt->labels, idx));
            int n = (int)strlen(t), room = (lw - 8) / 8;
            if (n > room) n = room;
            gt_textn(iw, x + 4, ry + 1, t, n, sel ? pen(s, P_FILLTEXT) : pen(s, P_TEXT));
            free(t);
        }
        draw_prop(iw, gt);
        arrow(iw, x + w - 16, y + h - 16, 16, 8, 0);
        arrow(iw, x + w - 16, y + h - 8, 16, 8, 1);
        break;
    }
    case SCROLLER_KIND:
        draw_prop(iw, gt);
        if (gt->arrows) {
            if (gt->freedom == 2) { arrow(iw, x, y + h - 2 * gt->arrows, w, gt->arrows, 0); arrow(iw, x, y + h - gt->arrows, w, gt->arrows, 1); }
            else { arrow(iw, x + w - 2 * gt->arrows, y, gt->arrows, h, 2); arrow(iw, x + w - gt->arrows, y, gt->arrows, h, 3); }
        }
        break;
    case SLIDER_KIND: {
        draw_prop(iw, gt);
        if (gt->levfmt) {
            char lv[64];
            gt_format_level(gt, lv, sizeof lv);
            int n = (int)strlen(lv), lx, ml = gt_level_len(gt);
            if (n > ml) n = ml;
            if (gt->levplace == PLACETEXT_RIGHT) lx = x + w + 8;
            else lx = x - 8 - n * 8;
            int clr = gt->levplace == PLACETEXT_RIGHT ? x + w + 8 : x - 8 - ml * 8;
            gfx_rp_fill(rp, clr, y + (h - 8) / 2, clr + ml * 8 - 1, y + (h - 8) / 2 + 7, pen(s, P_BACKGROUND), JAM2);
            gt_textn(iw, lx, y + (h - 8) / 2, lv, n, pen(s, P_TEXT));
        }
        break;
    }
    case PALETTE_KIND: {
        int n = 1 << gt->depth, cols = 1, rows = 1;
        while (cols * rows < n) { if ((w - 4) / (cols + 1) >= (h - 4) / rows) cols++; else rows++; }
        int cw = (w - 4) / cols, ch = (h - 4) / rows;
        gt_bevel(iw, x, y, w, h, 0);
        for (int i = 0; i < n; i++) {
            int cx = x + 2 + (i % cols) * cw, cy = y + 2 + (i / cols) * ch, col = gt->coloroffset + i;
            gfx_rp_fill(rp, cx, cy, cx + cw - 1, cy + ch - 1, col == gt->active ? pen(s, P_TEXT) : pen(s, P_BACKGROUND), JAM2);
            gfx_rp_fill(rp, cx + 2, cy + 2, cx + cw - 3, cy + ch - 3, col, JAM2);
        }
        break;
    }
    case TEXT_KIND: case NUMBER_KIND: {
        char buf[160];
        if (gt->kind == NUMBER_KIND) snprintf(buf, sizeof buf, "%d", gt->number);
        else if (gt->copytext) snprintf(buf, sizeof buf, "%s", gt->textcopy);
        else { char *t = host_str(gt->text); snprintf(buf, sizeof buf, "%s", t); free(t); }
        /* an empty text gadget leaves its inside alone: reqtools draws the
           requester body there with the backdrop gadget, drawn before it */
        if (buf[0] || gt->kind == NUMBER_KIND) gfx_rp_fill(rp, x, y, x + w - 1, y + h - 1, pen(s, P_BACKGROUND), JAM2);
        if (gt->border) gt_bevel(iw, x, y, w, h, 1);
        int n = (int)strlen(buf), room = (w - 8) / 8;
        if (n > room) n = room;
        gt_textn(iw, x + 4, y + (h - 8) / 2, buf, n, pen(s, P_TEXT));
        break;
    }
    }
    gt_label(iw, gt, place);
    if (gt->disabled) {
        int dy = gt->kind == MX_KIND ? gt->count * (8 + gt->spacing + 1) : h;
        for (int yy = y; yy < y + dy; yy += 2)
            for (int xx = x + ((yy - y) / 2 & 1) * 2; xx < x + w; xx += 4) gfx_rp_fill(rp, xx, yy, xx, yy, pen(s, P_BLOCK), JAM1);
    }
}

/* --- creating gadgets --- */

static void gt_apply_tags(gtgad_t *gt, uint32_t tags)
{
    for (uint32_t p = tags, t; (t = next_tag(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case GA_Disabled: gt->disabled = v != 0; break;
        case GT_Underscore: gt->underscore = (int)(v & 0xFF); break;
        case PGA_Freedom: gt->freedom = (int)v; break;
        case GTCB_Checked: gt->checked = v != 0; break;
        case GTCY_Labels: case GTMX_Labels: gt->labels = v; gt->count = strarray_count(v); if (gt->active >= gt->count) gt->active = 0; break;
        case GTCY_Active: case GTMX_Active: gt->active = (int)v; break;
        case GTMX_Spacing: gt->spacing = (int)v; break;
        case GTLV_Labels: gt->labels = v == 0xFFFFFFFFu ? 0 : v; break;
        case GTLV_Top: gt->top = (int)v; break;
        case GTLV_MakeVisible: gt->top = (int)v; break;
        case GTLV_ReadOnly: gt->readonly = v != 0; break;
        case GTLV_ShowSelected: gt->showsel = 1; break;
        case GTLV_Selected: gt->selected = (int)(int32_t)v; break;
        case GTTX_Text: gt->text = v; if (gt->copytext) { char *t = host_str(v); snprintf(gt->textcopy, sizeof gt->textcopy, "%s", t); free(t); } break;
        case GTTX_CopyText: gt->copytext = v != 0; break;
        case GTTX_Border: case GTNM_Border: gt->border = v != 0; break;
        case GTNM_Number: case GTIN_Number: gt->number = (int32_t)v; break;
        case GTPA_Depth: gt->depth = (int)v; break;
        case GTPA_Color: gt->active = (int)v; break;
        case GTPA_ColorOffset: gt->coloroffset = (int)v; break;
        case GTSC_Top: gt->top = (int)v; break;
        case GTSC_Total: gt->total = (int)v; break;
        case GTSC_Visible: gt->visible = (int)v; break;
        case GTSC_Arrows: gt->arrows = (int)v; break;
        case GTSL_Min: gt->min = (int)(int16_t)v; break;
        case GTSL_Max: gt->max = (int)(int16_t)v; break;
        case GTSL_Level: gt->level = (int)(int16_t)v; break;
        case GTSL_MaxLevelLen: gt->maxlevlen = (int)v; break;
        case GTSL_LevelFormat: gt->levfmt = v; break;
        case GTSL_LevelPlace: gt->levplace = (int)v; break;
        case GTSL_DispFunc: gt->dispfunc = v; break;
        }
    }
    if (gt->kind == SLIDER_KIND) {
        if (gt->level < gt->min) gt->level = gt->min;
        if (gt->level > gt->max) gt->level = gt->max;
    }
}

static uint32_t gt_mem(gtgad_t *gt, uint32_t size)
{
    for (int i = 0; i < 4; i++)
        if (!gt->alloc[i]) {
            gt->alloc[i] = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
            gt->allocsz[i] = size;
            return gt->alloc[i];
        }
    return 0;
}

/* CreateContext(&glist): a hidden gadget heading the list */
NATIVE(gt_CreateContext)
{
    uint32_t g = mem_alloc(44, MEMF_PUBLIC | MEMF_CLEAR);
    wr16(g + G_FLAGS, 3);                                 /* GADGHNONE */
    wr16(g + G_TYPE, 0x101);                              /* GTYP_GADTOOLS BOOLGADGET, 0x0 size: never hit */
    if (A(0)) wr32(A(0), g);
    D(0) = g;
    return 0;
}

NATIVE(gt_CreateGadgetA)
{
    int kind = (int)D(0);
    uint32_t prev = A(0), ng = A(1), tags = A(2);
    if (!prev || !ng) { D(0) = 0; return 0; }
    int i;
    for (i = 0; i < MAXGT; i++) if (!gts[i]) break;
    if (i == MAXGT) { D(0) = 0; return 0; }
    gtgad_t *gt = calloc(1, sizeof *gt);
    gt->kind = kind;
    gt->x = (int16_t)rd16(ng); gt->y = (int16_t)rd16(ng + 2);
    gt->w = (int16_t)rd16(ng + 4); gt->h = (int16_t)rd16(ng + 6);
    gt->label = rd32(ng + 8);
    gt->place = rd32(ng + 18);
    gt->max = 15; gt->maxlevlen = 2; gt->levplace = PLACETEXT_LEFT;
    gt->freedom = kind == SCROLLER_KIND || kind == SLIDER_KIND ? 1 : 0;
    gt->depth = 1; gt->spacing = 1; gt->selected = -1;
    gt->total = 1; gt->visible = 1;
    if (kind == LISTVIEW_KIND) gt->freedom = 2;
    gt_apply_tags(gt, tags);
    if (kind == CHECKBOX_KIND) { gt->w = 26; gt->h = 11; }      /* fixed size unless scaled */
    if (kind == MX_KIND) { gt->w = 17; gt->h = 9; }

    uint32_t g = mem_alloc(44, MEMF_PUBLIC | MEMF_CLEAR);
    gt->g = g;
    wr16(g + G_LEFT, (uint32_t)gt->x);
    wr16(g + G_TOP, (uint32_t)gt->y);
    wr16(g + G_WIDTH, (uint32_t)gt->w);
    wr16(g + G_HEIGHT, (uint32_t)(kind == MX_KIND ? gt->count * (8 + gt->spacing + 1) : gt->h));
    wr16(g + G_FLAGS, 3 | (gt->disabled ? 0x100 : 0) | (gt->checked ? 0x80 : 0));   /* GADGHNONE */
    wr16(g + G_ACTIVATION, 1);                                 /* RELVERIFY */
    wr16(g + G_TYPE, 0x101);                                   /* GTYP_GADTOOLS | BOOLGADGET */
    wr16(g + G_ID, rd16(ng + 16));
    wr32(g + 40, rd32(ng + 26));                               /* UserData */
    if (kind == STRING_KIND || kind == INTEGER_KIND) {
        int maxc = 64;
        uint32_t init = 0;
        for (uint32_t p = tags, t; (t = next_tag(&p));) {
            if (rd32(t) == GTST_MaxChars || rd32(t) == GTIN_MaxChars) maxc = (int)rd32(t + 4);
            if (rd32(t) == GTST_String) init = rd32(t + 4);
        }
        if (kind == INTEGER_KIND && maxc == 64) maxc = 10;
        uint32_t si = gt_mem(gt, 36), buf = gt_mem(gt, (uint32_t)maxc + 2), undo = gt_mem(gt, (uint32_t)maxc + 2);
        wr32(si, buf); wr32(si + 4, undo);
        wr16(si + 10, (uint32_t)maxc + 1);
        if (kind == INTEGER_KIND) {
            char num[16];
            snprintf(num, sizeof num, "%d", gt->number);
            guest_strncpy(buf, num, (uint32_t)maxc + 1);
            wr32(si + 28, (uint32_t)gt->number);
        } else if (init) {
            char *t = host_str(init);
            guest_strncpy(buf, t, (uint32_t)maxc + 1);
            free(t);
        }
        /* the Intuition string gadget is the text area inside the ridge */
        wr16(g + G_LEFT, (uint32_t)(gt->x + 6));
        wr16(g + G_TOP, (uint32_t)(gt->y + 3));
        wr16(g + G_WIDTH, (uint32_t)(gt->w - 12));
        wr16(g + G_HEIGHT, (uint32_t)(gt->h - 6));
        wr16(g + G_TYPE, 0x104);                               /* GTYP_GADTOOLS | STRGADGET */
        wr16(g + G_FLAGS, gt->disabled ? 0x100 : 0);
        wr32(g + G_SPECIAL, si);
    }
    if (kind == GENERIC_KIND) {                                /* the program renders it */
        free(gt);
        wr16(g + G_FLAGS, 3);
        wr32(prev + G_NEXT, g);
        D(0) = g;
        return 0;
    }
    gts[i] = gt;
    wr32(prev + G_NEXT, g);
    D(0) = g;
    return 0;
}

NATIVE(gt_FreeGadgets)
{
    for (uint32_t g = A(0), next; g; g = next) {
        next = rd32(g + G_NEXT);
        gtgad_t *gt = gt_find(g);
        if (gt) {
            for (int k = 0; k < 4; k++) if (gt->alloc[k]) mem_free(gt->alloc[k], gt->allocsz[k]);
            for (int k = 0; k < MAXGT; k++) if (gts[k] == gt) gts[k] = NULL;
            free(gt);
        }
        mem_free(g, 44);
    }
    return 0;
}

static iwin_t *win_of_gadget(uint32_t win, uint32_t g)
{
    iwin_t *iw = win ? find_win(win) : NULL;
    if (iw) return iw;
    for (int i = 0; i < MAXWIN; i++)
        if (wins[i])
            for (uint32_t x = rd32(wins[i]->win + W_FIRSTGADGET); x; x = rd32(x + G_NEXT))
                if (x == g) return wins[i];
    return NULL;
}

NATIVE(gt_SetGadgetAttrsA)
{
    gtgad_t *gt = gt_find(A(0));
    if (!gt) return 0;
    gt_apply_tags(gt, A(3));
    uint32_t g = gt->g;
    wr16(g + G_FLAGS, (rd16(g + G_FLAGS) & ~0x180u) | (gt->disabled ? 0x100 : 0) | (gt->checked && gt->kind == CHECKBOX_KIND ? 0x80 : 0));
    if (gt->kind == STRING_KIND || gt->kind == INTEGER_KIND) {
        uint32_t si = rd32(g + G_SPECIAL), buf = rd32(si);
        int maxc = (int16_t)rd16(si + 10);
        for (uint32_t p = A(3), t; (t = next_tag(&p));) {
            if (rd32(t) == GTST_String) { char *s = host_str(rd32(t + 4)); guest_strncpy(buf, s, (uint32_t)maxc); free(s); wr16(si + 8, 0); }
            if (rd32(t) == GTIN_Number) { char n[16]; snprintf(n, sizeof n, "%d", (int32_t)rd32(t + 4)); guest_strncpy(buf, n, (uint32_t)maxc); wr32(si + 28, rd32(t + 4)); wr16(si + 8, 0); }
        }
    }
    iwin_t *iw = A(1) ? win_of_gadget(A(1), g) : NULL;
    if (iw) { render_gadget(iw, g); gfx_after_draw(); }
    return 0;
}

NATIVE(gt_GetGadgetAttrsA)
{
    gtgad_t *gt = gt_find(A(0));
    uint32_t n = 0;
    if (gt)
        for (uint32_t p = A(3), t; (t = next_tag(&p));) {
            uint32_t dst = rd32(t + 4), v;
            switch (rd32(t)) {
            case GA_Disabled: v = (uint32_t)gt->disabled; break;
            case GTCB_Checked: v = (uint32_t)gt->checked; break;
            case GTCY_Active: case GTMX_Active: case GTPA_Color: v = (uint32_t)gt->active; break;
            case GTLV_Top: case GTSC_Top: v = (uint32_t)gt->top; break;
            case GTLV_Selected: v = (uint32_t)gt->selected; break;
            case GTLV_Labels: case GTCY_Labels: case GTMX_Labels: v = gt->labels; break;
            case GTSC_Total: v = (uint32_t)gt->total; break;
            case GTSC_Visible: v = (uint32_t)gt->visible; break;
            case GTSL_Level: v = (uint32_t)gt->level; break;
            case GTSL_Min: v = (uint32_t)gt->min; break;
            case GTSL_Max: v = (uint32_t)gt->max; break;
            case GTNM_Number: v = (uint32_t)gt->number; break;
            case GTTX_Text: v = gt->text; break;
            case GTST_String: v = rd32(rd32(gt->g + G_SPECIAL)); break;
            case GTIN_Number: v = rd32(rd32(gt->g + G_SPECIAL) + 28); break;
            default: continue;
            }
            if (dst) wr32(dst, v);
            n++;
        }
    D(0) = n;
    return 0;
}

NATIVE(gt_RefreshWindow)
{
    iwin_t *iw = find_win(A(0));
    if (iw) { render_gadgets(iw, rd32(iw->win + W_FIRSTGADGET), -1); gfx_after_draw(); }
    return 0;
}

NATIVE(gt_DrawBevelBoxA)
{
    uint32_t rp = A(0);
    int x = (int16_t)D(0), y = (int16_t)D(1), w = (int16_t)D(2), h = (int16_t)D(3), rec = 0, ridge = 0;
    for (uint32_t p = A(1), t; (t = next_tag(&p));) {
        if (rd32(t) == GTBB_Recessed) rec = rd32(t + 4) != 0;
        if (rd32(t) == GTBB_FrameType) ridge = rd32(t + 4) == 2 || rd32(t + 4) == 3;
    }
    gscreen_t *s = wb.guest ? &wb : NULL;
    for (int i = 0; i < MAXWIN; i++) if (wins[i] && (wins[i]->rp == rp || wins[i]->brp == rp)) s = wins[i]->scr;
    if (!s) return 0;
    int a = rec ? pen(s, P_SHADOW) : pen(s, P_SHINE), b = rec ? pen(s, P_SHINE) : pen(s, P_SHADOW);
    for (int k = 0; k < (ridge ? 2 : 1); k++) {
        int xx = x + k * 2, yy = y + k, ww = w - k * 4, hh = h - k * 2;
        if (k) { int t = a; a = b; b = t; }
        gfx_rp_line(rp, xx, yy, xx + ww - 2, yy, a, JAM1);
        gfx_rp_line(rp, xx, yy, xx, yy + hh - 1, a, JAM1);
        gfx_rp_line(rp, xx + 1, yy, xx + 1, yy + hh - 2, a, JAM1);
        gfx_rp_line(rp, xx + 1, yy + hh - 1, xx + ww - 1, yy + hh - 1, b, JAM1);
        gfx_rp_line(rp, xx + ww - 1, yy, xx + ww - 1, yy + hh - 1, b, JAM1);
        gfx_rp_line(rp, xx + ww - 2, yy + 1, xx + ww - 2, yy + hh - 1, b, JAM1);
    }
    gfx_after_draw();
    return 0;
}

NATIVE(gt_FilterIMsg) { D(0) = A(1); return 0; }       /* messages are already GadTools-style */
NATIVE(gt_PostFilterIMsg) { D(0) = A(1); return 0; }

/* --- input --- */

/* value along a prop gadget's axis for a pointer position */
static int prop_value(gtgad_t *gt, int mx, int my)
{
    int x, y, w, h, pos, size;
    prop_box(gt, &x, &y, &w, &h);
    int vert = gt->kind == LISTVIEW_KIND || gt->freedom == 2;
    int len = vert ? h - 4 : w - 6;
    knob(gt, len, &pos, &size);
    int p = (vert ? my - y - 2 : mx - x - 3) - gt->grab;
    int span = len - size;
    int range, vis;
    if (gt->kind == SLIDER_KIND) { range = gt->max - gt->min + 1; vis = 1; }
    else { range = gt->total; vis = gt->visible; }
    int steps = range - vis;
    if (steps <= 0 || span <= 0) return gt->kind == SLIDER_KIND ? gt->min : 0;
    int v = (p * steps + span / 2) / span;
    if (v < 0) v = 0;
    if (v > steps) v = steps;
    return gt->kind == SLIDER_KIND ? gt->min + v : v;
}

static int in_box(int mx, int my, int x, int y, int w, int h) { return mx >= x && my >= y && mx < x + w && my < y + h; }

static void gt_set_value(gtgad_t *gt, int v)
{
    if (gt->kind == SLIDER_KIND) gt->level = v; else gt->top = v;
}

static int gt_value(gtgad_t *gt) { return gt->kind == SLIDER_KIND ? gt->level : gt->top; }

/* returns 1 if the event was a GadTools gadget's */
static int gt_mouse(iwin_t *iw, gtgad_t *gt, int mx, int my, int what, uint32_t qual)   /* what: 0 down 1 move 2 up */
{
    uint32_t g = gt->g;
    if (gt->disabled) return 1;
    int inside = in_box(mx, my, gt->x, gt->y, gt->w, gt->kind == MX_KIND ? gt->count * (8 + gt->spacing + 1) : gt->h);
    switch (gt->kind) {
    case BUTTON_KIND: case CHECKBOX_KIND: case CYCLE_KIND: case PALETTE_KIND:
        if (what == 0) { gt->pressed = 1; gt->inside = 1; }
        else if (what == 1) { if (inside == gt->inside) return 1; gt->inside = inside; }
        else {
            gt->pressed = 0;
            if (inside) {
                if (gt->kind == BUTTON_KIND) post(iw, IDCMP_GADGETUP, 0, qual, g);
                if (gt->kind == CHECKBOX_KIND) {
                    gt->checked = !gt->checked;
                    wr16(g + G_FLAGS, gt->checked ? rd16(g + G_FLAGS) | 0x80 : rd16(g + G_FLAGS) & ~0x80u);
                    post(iw, IDCMP_GADGETUP, (uint32_t)gt->checked, qual, g);
                }
                if (gt->kind == CYCLE_KIND && gt->count) {
                    gt->active = (qual & 3) ? (gt->active + gt->count - 1) % gt->count : (gt->active + 1) % gt->count;
                    post(iw, IDCMP_GADGETUP, (uint32_t)gt->active, qual, g);
                }
                if (gt->kind == PALETTE_KIND) {
                    int n = 1 << gt->depth, cols = 1, rows = 1;
                    while (cols * rows < n) { if ((gt->w - 4) / (cols + 1) >= (gt->h - 4) / rows) cols++; else rows++; }
                    int cw = (gt->w - 4) / cols, ch = (gt->h - 4) / rows;
                    int cx = (mx - gt->x - 2) / (cw ? cw : 1), cy = (my - gt->y - 2) / (ch ? ch : 1);
                    if (cx >= 0 && cy >= 0 && cx < cols && cy * cols + cx < n) {
                        gt->active = gt->coloroffset + cy * cols + cx;
                        post(iw, IDCMP_GADGETUP, (uint32_t)gt->active, qual, g);
                    }
                }
            }
        }
        break;
    case MX_KIND:
        if (what == 0) {
            int i = (my - gt->y) / (8 + gt->spacing + 1);
            if (i >= 0 && i < gt->count) { gt->active = i; post(iw, IDCMP_GADGETDOWN, (uint32_t)i, qual, g); }
        }
        break;
    case LISTVIEW_KIND: {
        int lw = gt->w - 16, ax = gt->x + gt->w - 16, ay = gt->y + gt->h - 16;
        if (what == 0) {
            gt->part = 0;
            if (in_box(mx, my, gt->x, gt->y, lw, gt->h)) {
                int idx = gt->top + (my - gt->y - 2) / LV_ROW;
                if (my >= gt->y + 2 && idx < gt->total && !gt->readonly) {
                    gt->selected = idx;
                    post(iw, IDCMP_GADGETUP, (uint32_t)idx, qual, g);
                }
            } else if (in_box(mx, my, ax, ay, 16, 8)) { if (gt->top > 0) gt->top--; }
            else if (in_box(mx, my, ax, ay + 8, 16, 8)) { if (gt->top < gt->total - gt->visible) gt->top++; }
            else { gt->part = 1; gt->grab = 0; gt->top = prop_value(gt, mx, my); }
        } else if (what == 1 && gt->part == 1) {
            int v = prop_value(gt, mx, my);
            if (v == gt->top) return 1;
            gt->top = v;
        } else if (what == 2) gt->part = 0;
        break;
    }
    case SCROLLER_KIND: case SLIDER_KIND: {
        int x, y, w, h, pos, size, vert = gt->freedom == 2;
        prop_box(gt, &x, &y, &w, &h);
        int len = vert ? h - 4 : w - 6;
        knob(gt, len, &pos, &size);
        if (what == 0) {
            int coord = vert ? my - y - 2 : mx - x - 3;
            if (gt->kind == SCROLLER_KIND && gt->arrows && !in_box(mx, my, x, y, w, h)) {
                int dec = vert ? my < gt->y + gt->h - gt->arrows : mx < gt->x + gt->w - gt->arrows;
                int v = gt->top + (dec ? -1 : 1);
                if (v < 0) v = 0;
                if (v > gt->total - gt->visible) v = gt->total - gt->visible > 0 ? gt->total - gt->visible : 0;
                gt->top = v;
                post(iw, IDCMP_GADGETUP, (uint32_t)gt->top, qual, g);
                break;
            }
            if (coord >= pos && coord < pos + size) { gt->part = 1; gt->grab = coord - pos; }
            else {                                       /* click beside the knob: jump there */
                gt->part = 1; gt->grab = size / 2;
                gt_set_value(gt, prop_value(gt, mx, my));
            }
            post(iw, IDCMP_GADGETDOWN, (uint32_t)gt_value(gt), qual, g);
        } else if (what == 1 && gt->part == 1) {
            int v = prop_value(gt, mx, my);
            if (v == gt_value(gt)) return 1;
            gt_set_value(gt, v);
            post(iw, IDCMP_MOUSEMOVE, (uint32_t)v, qual, g);
        } else if (what == 2 && gt->part == 1) {
            gt->part = 0;
            post(iw, IDCMP_GADGETUP, (uint32_t)gt_value(gt), qual, g);
        }
        break;
    }
    default:
        return 1;
    }
    render_gadget(iw, g);
    gfx_after_draw();
    return 1;
}

static const native_def_t gadtools_gadget_natives[] = {
    { "GT_RefreshWindow", gt_RefreshWindow },
    { "CreateContext", gt_CreateContext }, { "CreateGadgetA", gt_CreateGadgetA }, { "FreeGadgets", gt_FreeGadgets },
    { "GT_SetGadgetAttrsA", gt_SetGadgetAttrsA }, { "GT_GetGadgetAttrsA", gt_GetGadgetAttrsA },
    { "DrawBevelBoxA", gt_DrawBevelBoxA }, { "GT_FilterIMsg", gt_FilterIMsg }, { "GT_PostFilterIMsg", gt_PostFilterIMsg },
    { 0, 0 }
};
