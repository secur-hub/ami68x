/* MagicMenu: included by intuition.c, section "Menus".
 *
 * MagicMenu replaces Intuition's menus: it patches intuition.library and sees
 * the mouse through a commodity. Here Intuition's menus are drawn by the host,
 * over windows that are the host's own, so its patches have nothing to act on.
 * What it asks for is done by ami68x instead: while a commodity of that name
 * exists, is active (Exchange, or CXCMD_DISABLE, turns it off) and is enabled
 * in its preferences, the menus follow those preferences, pull-down and pop-up
 * ones each with its own.
 *
 * The preferences come from ENV:MagicMenu.prefs, a text file, when the
 * commodity starts, and then, as for the program itself, from the messages its
 * preferences editor sends to the port (Use, Save and Test): these carry the
 * same settings as a block of memory. One table describes both. */

#include "dtformats.h"

#define MM_SIZE 0x258                 /* the block of version 3; version 2 ends at 0x234 */
#define MM_MAGIC 0x0131D0F2u
#define MM_PEN 254                    /* on a canvas of colours: the pen that lends its colour */
#define MM_MARGIN 3                   /* a 3D box: a line of edge around, and air inside */

enum { MC_LIGHT, MC_DARK, MC_BACK, MC_TEXT, MC_HTEXT, MC_FILL, MC_SHADOW, MC_HLIGHT, MC_HDARK, MC_N };
enum { MM_STANDARD, MM_OLD3D, MM_COLOR3D };
enum { MM_HOLD, MM_STICKY, MM_CLICK };
enum { MMB_SOLID = 1, MMB_GLASS, MMB_IMAGE, MMB_GLASSIMAGE };

typedef struct { int mode, look, delay, center, bold, arrow, pressed, frame, shadow, dist, dark, back, selpen; } mmtype_t;

static struct {
    uint8_t raw[MM_SIZE];
    int type, enabled, kc, kc_alt, scrpens, precision;   /* type: 0 pull-down, 1 pop-up, 2 where the pointer is */
    uint32_t col[MC_N];
    char key[200], image[256], loaded[256];
    mmtype_t t[2];                                       /* pull-down, pop-up */
    pic_t pic;
    uint32_t *pix;                                       /* the picture behind the menus, 0x00RRGGBB */
} mm;

/* the menus being shown */
static struct {
    const mmtype_t *t;                                   /* NULL: not MagicMenu's */
    int look, mx, my, shade;                             /* the margins of a box and its shadow */
    int glass, picture, emboss;
    struct { int pen; uint32_t rgb; } c[MC_N];           /* pen < 0: the colour */
} ml = { .mx = 2, .my = 1 };

/* ---- the preferences ---- */

typedef struct { const char *name; uint16_t at; uint8_t size, kind; } mmkey_t;   /* kind: a number, Yes or No, a string */
#define MM_RGB(n, at) { n ".R", at, 4, 'n' }, { n ".G", at + 4, 4, 'n' }, { n ".B", at + 8, 4, 'n' }
#define MM_TWO(n, at) { "PD" n, at, 1, 'n' }, { "PU" n, at + 1, 1, 'n' }
static const mmkey_t mm_keys[] = {
    { "MenuType", 8, 1, 'n' }, { "Enabled", 9, 1, 'b' }, { "MarkSub", 10, 1, 'b' }, { "DblBorder", 11, 1, 'b' },
    { "KCEnabled", 13, 1, 'b' }, { "KCAltRCommand", 15, 1, 'b' }, { "KCPUCenter", 16, 1, 'b' },
    { "PreferScreenColours", 17, 1, 'b' }, { "Delayed", 18, 1, 'b' }, { "DrawFrames", 19, 1, 'b' }, { "CastShadows", 20, 1, 'b' },
    { "PDMode", 0x15, 1, 'n' }, { "PDLook", 0x16, 1, 'n' }, { "PUMode", 0x17, 1, 'n' }, { "PULook", 0x18, 1, 'n' },
    { "KCKeyStr", 0x19, 200, 's' }, { "Precision", 0xE2, 2, 'n' },
    MM_RGB("LightEdge", 0xE4), MM_RGB("DarkEdge", 0xF0), MM_RGB("Background", 0xFC), MM_RGB("Text", 0x108),
    MM_RGB("HighText", 0x114), MM_RGB("Fill", 0x120), { "Transparency", 0x12C, 1, 'b' }, { "SeparatorBarStyle", 0x12E, 1, 'n' },
    { "Backfill", 0x131, 255, 's' }, { "PDTransparent", 0x231, 1, 'b' }, { "TransHighlight", 0x232, 1, 'b' }, { "TransBackfill", 0x233, 1, 'b' },
    { "ShadowDistance", 0x234, 1, 'n' }, { "ShadowIntensity", 0x235, 1, 'n' }, MM_RGB("ShadowCol", 0x236),
    MM_TWO("OpenDelay", 0x242), MM_TWO("CenterBox", 0x244), MM_TWO("SeparatorStyle", 0x246), MM_TWO("MarkSub", 0x248),
    MM_TWO("DblBorder", 0x24A), MM_TWO("DrawFrames", 0x24C), MM_TWO("CastShadows", 0x24E), MM_TWO("ShadowDist", 0x250),
    MM_TWO("ShadowInt", 0x252), MM_TWO("Background", 0x254), MM_TWO("SelColour", 0x256), { 0, 0, 0, 0 }
};

static uint32_t mm_n(int at, int size)
{
    uint32_t v = 0;
    for (int i = 0; i < size; i++) v = v << 8 | mm.raw[at + i];
    return v;
}

/* a setting of version 3 for one kind of menu; 0: not there, as version 2 has it for both */
static int mm_two(int at, int old) { int v = mm.raw[at]; return v ? v : old; }

static void mm_decode(void)
{
    static const uint16_t at[] = { 0xE4, 0xF0, 0xFC, 0x108, 0x114, 0x120, 0x236 };      /* as the MC_ */
    const uint8_t *r = mm.raw;
    mm.type = r[8] <= 2 ? r[8] : 2;
    mm.enabled = r[9]; mm.kc = r[13]; mm.kc_alt = r[15]; mm.scrpens = r[17];
    mm.precision = (int16_t)mm_n(0xE2, 2);
    for (int k = 0; k < 7; k++)
        mm.col[k] = (uint32_t)r[at[k]] << 16 | (uint32_t)r[at[k] + 4] << 8 | r[at[k] + 8];   /* the top byte of each */
    snprintf(mm.key, sizeof mm.key, "%.199s", (const char *)r + 0x19);
    snprintf(mm.image, sizeof mm.image, "%.255s", (const char *)r + 0x131);
    for (int k = 0; k < 2; k++) {
        mmtype_t *t = &mm.t[k];
        int through = r[0x12C] && (k || r[0x231]);
        t->mode = r[0x15 + 2 * k] <= MM_CLICK ? r[0x15 + 2 * k] : MM_HOLD;
        t->look = r[0x16 + 2 * k] <= MM_COLOR3D ? r[0x16 + 2 * k] : MM_COLOR3D;
        t->delay = mm_two(0x242 + k, r[18] ? 2 : 0xFF);
        t->delay = t->delay <= 10 ? t->delay * 100 : 0;
        t->center = mm_two(0x244 + k, k && r[16] ? 2 : 1) == 2;
        t->bold = mm_two(0x246 + k, r[0x12E] + 1) == 2;
        t->arrow = mm_two(0x248 + k, r[10] + 1) == 2;
        t->pressed = mm_two(0x24A + k, r[11] + 1) == 2;
        t->frame = mm_two(0x24C + k, r[19] + 1) == 2;
        t->shadow = mm_two(0x24E + k, r[20] + 1) == 2;
        t->dist = mm_two(0x250 + k, r[0x234] ? r[0x234] : 3);
        if (t->dist > 10) t->dist = 10;
        t->dark = mm_two(0x252 + k, r[0x235] ? r[0x235] : 25);
        if (t->dark > 100) t->dark = 100;
        t->back = mm_two(0x254 + k, mm.image[0] ? (r[0x233] ? MMB_GLASSIMAGE : MMB_IMAGE) : through ? MMB_GLASS : MMB_SOLID);
        t->selpen = mm_two(0x256 + k, r[0x232] + 1) == 2;
    }
}

/* lines "name=value", as in ENV:MagicMenu.prefs, into the block */
static void mm_text(const char *p)
{
    char line[400];
    while (*p) {
        size_t n = strcspn(p, "\r\n"), k = n < sizeof line - 1 ? n : sizeof line - 1;
        memcpy(line, p, k); line[k] = 0;
        p += n; p += strspn(p, "\r\n");
        char *name = line + strspn(line, " \t"), *v = strchr(name, '=');
        if (!v) continue;
        *v++ = 0;
        for (const mmkey_t *e = mm_keys; e->name; e++) {
            if (strcmp(e->name, name)) continue;
            uint8_t *d = mm.raw + e->at;
            if (e->kind == 's') {
                size_t len;
                if (*v == '"') v++;
                len = strlen(v);
                if (len && v[len - 1] == '"') v[--len] = 0;
                memset(d, 0, e->size);
                memcpy(d, v, len < e->size ? len : (size_t)e->size - 1);
            } else {
                uint32_t x = e->kind == 'b' ? (v[0] == 'Y' || v[0] == 'y') : *v == '-' ? (uint32_t)strtol(v, NULL, 0) : (uint32_t)strtoul(v, NULL, 0);
                for (int i = e->size - 1; i >= 0; i--, x >>= 8) d[i] = (uint8_t)x;
            }
        }
    }
}

/* the commodity was made: its preferences, or what it does without them */
static void mm_read(void)
{
    static const char usual[] =
        "MenuType=2\nEnabled=Yes\nMarkSub=Yes\nKCEnabled=Yes\nKCAltRCommand=Yes\nKCPUCenter=Yes\nDrawFrames=Yes\nCastShadows=Yes\n"
        "PDLook=2\nPULook=2\nKCKeyStr=\"ramiga space\"\nPrecision=-1\n"
        "LightEdge.R=0xFFFFFFFF\nLightEdge.G=0xFFFFFFFF\nLightEdge.B=0xFFFFFFFF\n"
        "Background.R=0x95959595\nBackground.G=0x95959595\nBackground.B=0x95959595\nFill.R=0x3B3B3B3B\nFill.G=0x67676767\nFill.B=0xA3A3A3A3\n";
    size_t n;
    int err;
    memset(mm.raw, 0, sizeof mm.raw);
    mm_text(usual);
    uint8_t *b = dos_read_file("ENV:MagicMenu.prefs", &n, &err);
    if (b && n > 10 && !memcmp(b, "MagicMenu/", 10)) {
        char *t = malloc(n + 1);
        memcpy(t, b, n); t[n] = 0;
        mm_text(t);
        free(t);
    }
    free(b);
    mm_decode();
}

/* a message on its way to MagicMenu's port: 1 at $14 is "use these", with the
   block's size at $1C (0 in version 2) and its address at $24 */
static void mm_spy(uint32_t port, uint32_t msg)
{
    static const char want[] = "MagicMenu";
    uint32_t name = rd32(port + LN_NAME);
    if (!name || !mem_valid(name, sizeof want)) return;
    for (unsigned i = 0; i < sizeof want - 1; i++) if (rd8(name + i) != (uint8_t)want[i]) return;
    if (!mem_valid(msg, 0x28) || rd32(msg + 0x14) != 1) return;
    uint32_t p = rd32(msg + 0x24), n = rd32(msg + 0x1C);
    if (!n) n = 0x234;
    if (n > MM_SIZE) n = MM_SIZE;
    if (n < 0x234 || !p || !mem_valid(p, n) || rd32(p) != MM_MAGIC || rd32(p + 4) != 2) return;
    memset(mm.raw, 0, sizeof mm.raw);
    for (uint32_t i = 0; i < n; i++) mm.raw[i] = (uint8_t)rd8(p + i);
    mm_decode();
}

/* the picture behind the menus, when the commodity goes to work with it */
static void mm_picture(void)
{
    if (!strcmp(mm.image, mm.loaded)) return;
    strcpy(mm.loaded, mm.image);
    free(mm.pix);
    mm.pix = NULL;
    pic_free(&mm.pic);
    size_t n;
    int err;
    uint8_t *b = mm.image[0] ? dos_read_file(mm.image, &n, &err) : NULL;
    if (b && pic_load(b, n, &mm.pic) == 0 && mm.pic.w > 0 && mm.pic.h > 0) {
        size_t np = (size_t)mm.pic.w * mm.pic.h;
        mm.pix = malloc(np * 4);
        for (size_t i = 0; mm.pix && i < np; i++) mm.pix[i] = (mm.pic.rgb ? mm.pic.rgb[i] : mm.pic.pal[mm.pic.pens[i]]) & 0xFFFFFF;
    }
    free(b);
}

/* from commodities.library: a broker called MagicMenu was made, is put to work, is gone */
void mm_broker(int what)
{
    if (what == MM_MADE) { mm_read(); g_put_spy = mm_spy; }
    else if (what == MM_ACTIVE) mm_picture();
    else g_put_spy = NULL;
}

static int mm_on(void) { return cx_magicmenu_active() && mm.enabled; }

/* ---- the look ---- */

static uint32_t mm_mix(uint32_t a, uint32_t b, int part)                  /* part of 100 of b */
{
    uint32_t o = 0;
    for (int s = 0; s <= 16; s += 8) o |= (((a >> s & 255) * (uint32_t)(100 - part) + (b >> s & 255) * (uint32_t)part) / 100) << s;
    return o;
}

/* the screen's pen nearest to a colour, if it is near enough for the Precision chosen */
static int mm_nearest(gscreen_t *s, uint32_t rgb)
{
    int tol = mm.precision < 0 ? 8 : mm.precision < 16 ? 32 : mm.precision < 32 ? 64 : 96, best = -1, bd = 256;
    for (int i = 0; i < 1 << (s->depth > 8 ? 8 : s->depth); i++) {
        int d = 0;
        for (int k = 0; k <= 16; k += 8) { int e = abs((int)(s->pal[i] >> k & 255) - (int)(rgb >> k & 255)); if (e > d) d = e; }
        if (d < bd) { bd = d; best = i; }
    }
    return bd <= tol ? best : -1;
}

/* which menus of MagicMenu's to show on this canvas, k: 0 pull-down, 1 pop-up */
static void mm_look(canvas_t *cv, int k, int overlay)
{
    static const uint8_t pens[MC_N] = { P_SHINE, P_SHADOW, P_BACKGROUND, P_TEXT, P_FILLTEXT, P_FILL, P_SHADOW, P_SHINE, P_SHADOW };
    const mmtype_t *t = &mm.t[k];
    gscreen_t *s = cv->scr;
    ml.t = t;
    ml.look = t->look;
    if (ml.look == MM_COLOR3D && overlay && !mm.scrpens) canvas_want_rgb(cv);
    if (ml.look == MM_COLOR3D && !cv->rgb && !mm.scrpens) {
        /* a screen of few colours: those there, or the old look if they do not do */
        for (int i = 0; i < 7; i++) {
            ml.c[i].pen = mm_nearest(s, mm.col[i]);
            if (ml.c[i].pen < 0) ml.look = MM_OLD3D;
        }
        ml.c[MC_HLIGHT] = ml.c[MC_LIGHT]; ml.c[MC_HDARK] = ml.c[MC_DARK];
        if (ml.c[MC_TEXT].pen == ml.c[MC_BACK].pen || ml.c[MC_HTEXT].pen == ml.c[MC_FILL].pen) ml.look = MM_OLD3D;
    } else if (ml.look == MM_COLOR3D && !mm.scrpens) {
        for (int i = 0; i < 7; i++) { ml.c[i].pen = -1; ml.c[i].rgb = mm.col[i]; }
        ml.c[MC_HLIGHT].pen = ml.c[MC_HDARK].pen = -1;
        ml.c[MC_HLIGHT].rgb = mm_mix(mm.col[MC_BACK], mm.col[MC_LIGHT], 25);
        ml.c[MC_HDARK].rgb = mm_mix(mm.col[MC_BACK], mm.col[MC_DARK], 25);
    }
    if (ml.look == MM_OLD3D || mm.scrpens) for (int i = 0; i < MC_N; i++) ml.c[i].pen = pen(s, pens[i]);
    ml.emboss = ml.look == MM_COLOR3D && ml.c[MC_HDARK].pen < 0;
    ml.picture = ml.look == MM_COLOR3D && cv->rgb && mm.pix && (t->back == MMB_IMAGE || t->back == MMB_GLASSIMAGE);
    ml.glass = ml.look == MM_COLOR3D && !overlay && s->truecolor && cv->rgb && (t->back == MMB_GLASS || t->back == MMB_GLASSIMAGE);
    ml.mx = ml.look ? MM_MARGIN : 2;
    ml.my = ml.look ? 2 : 1;
    ml.shade = ml.look && t->shadow ? t->dist : 0;
}

static void mm_nolook(void) { ml.t = NULL; ml.look = MM_STANDARD; ml.mx = 2; ml.my = 1; ml.shade = 0; }

/* the pen of one of its colours; good until the next call */
static int mcp(canvas_t *cv, int k)
{
    if (ml.c[k].pen >= 0) return ml.c[k].pen;
    cv->scr->pal[MM_PEN] = ml.c[k].rgb;
    return MM_PEN;
}

static void mm_edge(canvas_t *cv, int x0, int y0, int x1, int y1, int in)
{
    int a = mcp(cv, in ? MC_DARK : MC_LIGHT);
    cv_line(cv, x0, y0, x1, y0, a); cv_line(cv, x0, y0, x0, y1, a);
    a = mcp(cv, in ? MC_LIGHT : MC_DARK);
    cv_line(cv, x0 + 1, y1, x1, y1, a); cv_line(cv, x1, y0 + 1, x1, y1, a);
}

/* the shadow of a box: true colours get darker, else it is a pen */
static void mm_shade(canvas_t *cv, int x0, int y0, int x1, int y1)
{
    if (!cv->rgb || !cv->scr->truecolor || ms.ov) { cv_fill(cv, x0, y0, x1, y1, mcp(cv, MC_SHADOW)); return; }
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < cv->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < cv->w; x++) {
            uint32_t *p = &cv->rgb[(size_t)y * cv->w + x];
            *p = mm_mix(*p, 0, ml.t->dark);
        }
}

/* the inside of a box */
static void mm_back(canvas_t *cv, int x0, int y0, int x1, int y1)
{
    cv_fill(cv, x0, y0, x1, y1, mcp(cv, MC_BACK));
    if (!ml.picture && !ml.glass) return;
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < cv->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < cv->w; x++) {
            uint32_t c = mm.col[MC_BACK];
            if (ml.picture && mm.pix) c = mm.pix[(size_t)((y - y0) % mm.pic.h) * mm.pic.w + (x - x0) % mm.pic.w];
            if (ml.glass) {                                     /* what is behind, blurred */
                uint32_t r = 0, g = 0, b = 0, n = 0;
                for (int j = y - 1; j <= y + 1; j++)
                    for (int i = x - 1; i <= x + 1; i++) {
                        if (i < 0 || j < 0 || i >= ms.saved->w || j >= ms.saved->h) continue;
                        uint32_t v = ms.saved->rgb[(size_t)j * ms.saved->w + i];
                        r += v >> 16 & 255; g += v >> 8 & 255; b += v & 255; n++;
                    }
                c = mm_mix((r / n) << 16 | (g / n) << 8 | b / n, c, 50);
            }
            cv->rgb[(size_t)y * cv->w + x] = c;
        }
}

static void mm_box(canvas_t *cv, int x0, int y0, int x1, int y1)
{
    if (ml.shade) {
        mm_shade(cv, x1 + 1, y0 + ml.shade, x1 + ml.shade, y1 + ml.shade);
        mm_shade(cv, x0 + ml.shade, y1 + 1, x1, y1 + ml.shade);
    }
    mm_back(cv, x0, y0, x1, y1);
    mm_edge(cv, x0, y0, x1, y1, ml.t->pressed);
}

/* the entry under the pointer */
static void mm_select(canvas_t *cv, int x0, int y0, int x1, int y1)
{
    if (!ml.glass) cv_fill(cv, x0, y0, x1, y1, mcp(cv, MC_FILL));
    else for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < cv->h; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < cv->w; x++) {
            uint32_t *p = &cv->rgb[(size_t)y * cv->w + x];
            *p = ml.t->selpen ? mm_mix(*p, mm.col[MC_FILL], 50) : mm_mix(*p, 0xFFFFFF, 25);
        }
    if (ml.t->frame) mm_edge(cv, x0, y0, x1, y1, !ml.t->pressed);
}

/* the chain of texts of an item, in MagicMenu's colours instead of its own; a
   "\273" at the end, the mark of a submenu, gives way to the arrow */
static void mm_itext(uint32_t it, int left, int top, int fg, int nomark)
{
    for (int guard = 0; it && guard < 64; guard++, it = rd32(it + 16)) {
        uint32_t s = rd32(it + 12), n = 0;
        if (!s) continue;
        while (n < 1024 && rd8(s + n)) n++;
        if (nomark && n && rd8(s + n - 1) == 0xBB) n--;
        if (n) gfx_rp_text_font(scratch_rp, itext_font(scratch_rp, it), left + (int16_t)rd16(it + 4), top + (int16_t)rd16(it + 6), H(s), (int)n, fg, 0, JAM1, 0);
    }
}

/* the small arrow of an entry that opens more: 4 x 7 pixels */
static void mm_arrow(canvas_t *cv, int x, int y)
{
    for (int k = 0; k < 4; k++) {
        cv_line(cv, x + k, y + k, x + k, y + 6 - k, mcp(cv, MC_FILL));
        cv_fill(cv, x + k, y + k, x + k, y + k, mcp(cv, MC_LIGHT));
        cv_fill(cv, x + k, y + 6 - k, x + k, y + 6 - k, mcp(cv, MC_DARK));
    }
    cv_line(cv, x, y, x, y + 5, mcp(cv, MC_LIGHT));
}

/* what is written in an item, in one colour */
static void mm_label(canvas_t *cv, uint32_t it, int x, int y, int ink, int sub)
{
    uint32_t fl = rd16(it + MI_FLAGS), fill = rd32(it + MI_FILL);
    int w = (int16_t)rd16(it + MI_WIDTH), h = (int16_t)rd16(it + MI_HEIGHT);
    if ((fl & ITEMTEXT) && fill) mm_itext(fill, x, y, mcp(cv, ink), sub && ml.t->arrow);
    if ((fl & CHECKIT) && (fl & CHECKED)) menu_tick(cv, x + 3, y + (h - 7) / 2, mcp(cv, ink));
    if ((fl & COMMSEQ) && rd8(it + MI_COMMAND)) {
        char k = (char)rd8(it + MI_COMMAND);
        int kx = x + w - 22, ky = y + (h - 8) / 2;
        cv_fill(cv, kx, ky, kx + 8, ky + 7, mcp(cv, ink));
        cv_text(cv, kx + 1, ky, "A", 1, mcp(cv, ink == MC_HTEXT ? MC_FILL : MC_BACK), 0, 0);
        cv_text(cv, kx + 11, ky, &k, 1, mcp(cv, ink), 0, 0);
    }
}

/* bx0, bx1: the inside of the box, for a bold separator */
static void mm_item(canvas_t *cv, uint32_t it, int x, int y, int bx0, int bx1, int hl, int enabled)
{
    uint32_t fl = rd16(it + MI_FLAGS), fill = rd32(it + MI_FILL);
    int w = (int16_t)rd16(it + MI_WIDTH), h = (int16_t)rd16(it + MI_HEIGHT), sub = rd32(it + MI_SUBITEM) != 0;
    if (!(fl & ITEMTEXT) && !fill) {                            /* separator */
        int bold = ml.look == MM_COLOR3D && ml.t->bold;
        int x0 = bold ? bx0 : x + 2, x1 = bold ? bx1 : x + w - 3;
        cv_line(cv, x0, y + h / 2 - 1, x1, y + h / 2 - 1, mcp(cv, bold ? MC_DARK : MC_HDARK));
        cv_line(cv, x0, y + h / 2, x1, y + h / 2, mcp(cv, bold ? MC_LIGHT : MC_HLIGHT));
        return;
    }
    int on = hl && enabled && (fl & HIGHFLAGS) != HIGHNONE;
    if (on) mm_select(cv, x, y, x + w - 1, y + h - 1);
    if (!(fl & ITEMTEXT)) {
        if (on && (fl & HIGHFLAGS) == 0 && rd32(it + MI_SELFILL)) fill = rd32(it + MI_SELFILL);   /* HIGHIMAGE */
        gfx_rp_image(scratch_rp, fill, x, y);
    }
    if (!enabled && ml.emboss) {
        mm_label(cv, it, x + 1, y + 1, MC_HLIGHT, sub);
        mm_label(cv, it, x, y, MC_HDARK, sub);
    } else mm_label(cv, it, x, y, on ? MC_HTEXT : MC_TEXT, sub);
    if (sub && ml.t->arrow) mm_arrow(cv, x + w - 7, y + (h - 7) / 2);
    if (!enabled && (!ml.emboss || !(fl & ITEMTEXT))) ghost(cv, x, y, x + w - 1, y + h - 1, mcp(cv, MC_BACK));
}

/* the title of a menu, in the bar or in the pop-up column: x0 to x1 is its row */
static void mm_title(canvas_t *cv, uint32_t menu, int x, int y, int x0, int y0, int x1, int y1, int hl)
{
    char *name = guest_title(rd32(menu + MN_NAME));
    int n = (int)strlen(name), en = rd16(menu + MN_FLAGS) & MENUENABLED;
    if (hl) mm_select(cv, x0, y0, x1, y1);
    if (!en && ml.emboss) {
        cv_text(cv, x + 1, y + 1, name, n, mcp(cv, MC_HLIGHT), 0, 0);
        cv_text(cv, x, y, name, n, mcp(cv, MC_HDARK), 0, 0);
    } else cv_text(cv, x, y, name, n, mcp(cv, hl ? MC_HTEXT : MC_TEXT), 0, 0);
    if (!en && !ml.emboss) ghost(cv, x0, y0, x1, y1, mcp(cv, MC_BACK));
    free(name);
}
