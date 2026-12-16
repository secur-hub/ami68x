/* icon.library: .info files (struct DiskObject) and tool types.
 *
 * File layout (big-endian), as written by every Workbench since 1.x:
 *   struct DiskObject (78 bytes) - pointer fields only say "present"
 *   OldDrawerData (56)            - if do_DrawerData
 *   struct Image (20) + planes    - gadget render
 *   struct Image (20) + planes    - select render, if present
 *   ULONG len, chars              - default tool, if present
 *   ULONG (n+1)*4, n x (len, chars) - tool types, if present
 *   ULONG len, chars              - tool window, if present
 *   dd_Flags, dd_ViewModes (6)    - if drawer data and gadget UserData == 1
 * A DiskObject read here is one guest allocation, freed by FreeDiskObject. */
#include "os.h"
#include "gfx.h"
#include "lha.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/stat.h>
#include <dirent.h>

#define DO_MAGIC 0xE310
#define DO_GADGET 4
#define DO_TYPE 48
#define DO_DEFAULTTOOL 50
#define DO_TOOLTYPES 54
#define DO_CURRENTX 58
#define DO_CURRENTY 62
#define DO_DRAWERDATA 66
#define DO_TOOLWINDOW 70
#define DO_STACKSIZE 74
#define DO_SIZE 78
#define G_RENDER 18
#define G_SELECT 22
#define G_USERDATA 40
#define NO_ICON_POSITION 0x80000000u

typedef struct { uint32_t addr, size; } dobj_t;
static dobj_t dobjs[256];

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }

/* a bump allocator over one guest block */
typedef struct { uint32_t base, used, size; } arena_t;
static uint32_t ar_take(arena_t *a, uint32_t n)
{
    n = (n + 3) & ~3u;
    if (a->used + n > a->size) return 0;
    uint32_t p = a->base + a->used;
    a->used += n;
    return p;
}

static void register_dobj(uint32_t addr, uint32_t size)
{
    for (int i = 0; i < 256; i++) if (!dobjs[i].addr) { dobjs[i].addr = addr; dobjs[i].size = size; return; }
}

/* ------------------------------------------------------------------ */
/* Colour icons. Two formats carry them in a .info besides the planar
 * images every Workbench reads:
 *   - GlowIcons (OS 3.5, also AmigaOS 3.2's icons): an IFF FORM ICON after
 *     the classic data, a FACE chunk (size) and one or two IMAG chunks
 *     (palette and pixels, run-length coded in a bit stream);
 *   - NewIcons: tool types IM1=... and IM2=..., 7-bit text encoding.
 * The picture becomes the icon's image: planes for Workbench 3.1 (in the
 * eight Workbench colours, which programs see), and its true colours shown
 * by graphics.library wherever those planes are drawn into a window. */

typedef struct { int w, h; uint32_t *img[2]; } cicon_t;

static void cicon_free(cicon_t *ci) { free(ci->img[0]); free(ci->img[1]); memset(ci, 0, sizeof *ci); }

typedef struct { const uint8_t *b; size_t n, bit; } bitrd_t;
static uint32_t getbits(bitrd_t *r, int n)
{
    uint32_t v = 0;
    for (int i = 0; i < n; i++, r->bit++) {
        size_t by = r->bit >> 3;
        v = v << 1 | (by < r->n ? (uint32_t)(r->b[by] >> (7 - (r->bit & 7))) & 1 : 0);
    }
    return v;
}

/* the run-length code of FORM ICON: an 8-bit count, then values of 'depth' bits */
static void glow_unrle(const uint8_t *d, size_t n, int depth, uint8_t *out, size_t count)
{
    bitrd_t r = { d, n, 0 };
    size_t o = 0;
    memset(out, 0, count);
    while (o < count && (r.bit >> 3) < n) {
        uint32_t c = getbits(&r, 8);
        if (c < 128) for (uint32_t k = 0; k <= c && o < count; k++) out[o++] = (uint8_t)getbits(&r, depth);
        else if (c > 128) { uint8_t v = (uint8_t)getbits(&r, depth); for (uint32_t k = 0; k < 257 - c && o < count; k++) out[o++] = v; }
    }
}

static int glow_decode(const uint8_t *f, size_t len, cicon_t *ci, size_t *formpos, size_t *formlen)
{
    size_t i;
    for (i = DO_SIZE; i + 12 <= len; i++)
        if (!memcmp(f + i, "FORM", 4) && !memcmp(f + i + 8, "ICON", 4) && i + 8 + be32(f + i + 4) <= len) break;
    if (i + 12 > len) return 0;
    size_t end = i + 8 + be32(f + i + 4), p = i + 12;
    *formpos = i; *formlen = end - i;
    int w = 0, h = 0, nimg = 0;
    uint32_t pal0[256] = { 0 }, pal[256];
    int have_pal0 = 0;
    while (p + 8 <= end && nimg < 2) {
        uint32_t n = be32(f + p + 4);
        const uint8_t *c = f + p + 8;
        if (p + 8 + n > end) break;
        if (!memcmp(f + p, "FACE", 4) && n >= 4) { w = c[0] + 1; h = c[1] + 1; }
        else if (!memcmp(f + p, "IMAG", 4) && n >= 10 && w > 0 && h > 0) {
            int tr = c[0], nc = c[1] + 1, fl = c[2], imf = c[3], plf = c[4], depth = c[5];
            uint32_t isz = be16(c + 6) + 1, psz = be16(c + 8) + 1;
            if (depth < 1 || depth > 8 || 10 + isz > n) break;
            uint8_t *px = malloc((size_t)w * h);
            if (imf == 1) glow_unrle(c + 10, isz, depth, px, (size_t)w * h);
            else { memset(px, 0, (size_t)w * h); memcpy(px, c + 10, isz < (uint32_t)(w * h) ? isz : (size_t)w * h); }
            memcpy(pal, pal0, sizeof pal);
            if ((fl & 2) && 10 + isz + psz <= n) {
                uint8_t pb[768];
                if (plf == 1) glow_unrle(c + 10 + isz, psz, 8, pb, (size_t)nc * 3);
                else { memset(pb, 0, sizeof pb); memcpy(pb, c + 10 + isz, psz < (uint32_t)nc * 3 ? psz : (size_t)nc * 3); }
                for (int k = 0; k < nc; k++) pal[k] = (uint32_t)pb[3 * k] << 16 | (uint32_t)pb[3 * k + 1] << 8 | pb[3 * k + 2];
                if (!have_pal0) { memcpy(pal0, pal, sizeof pal); have_pal0 = 1; }
            }
            uint32_t *img = malloc((size_t)w * h * 4);
            for (size_t k = 0; k < (size_t)w * h; k++)
                img[k] = ((fl & 1) && px[k] == tr) ? 0 : 0xFF000000u | pal[px[k]];
            free(px);
            ci->img[nimg++] = img;
        }
        p += 8 + n + (n & 1);
    }
    if (!nimg) return 0;
    ci->w = w; ci->h = h;
    return 1;
}

/* NewIcons: the IMn= tool types, in order. The first line: transparency
 * ('B': colour 0 is), width and height + 0x21, the number of colours in two
 * 6-bit characters, then the palette; the next lines are the pixels. Each
 * character holds 7 bits (0x20-0x9F less 0x20, 0xA0-0xD0 less 0x51); 0xD1-0xFF stand for
 * that many 7-bit zeros. Every line starts a new bit stream. */
static size_t ni_bits(const uint8_t *s, size_t n, uint8_t *out, size_t max)
{
    size_t k = 0;
    for (size_t i = 0; i < n && k < max; i++) {
        uint8_t c = s[i];
        if (c < 0x20) continue;
        if (c < 0xA0) out[k++] = (uint8_t)((c - 0x20) & 0x7F);
        else if (c < 0xD1) out[k++] = (uint8_t)(c - 0x51);
        else for (int z = 0; z < c - 0xD0 && k < max; z++) out[k++] = 0;
    }
    return k;
}

static uint32_t *ni_image(const uint8_t *f, size_t len, int which, int *pw, int *ph)
{
    char tag[5] = { 'I', 'M', (char)('0' + which), '=', 0 };
    uint32_t *img = NULL, pal[256] = { 0 };
    int w = 0, h = 0, nc = 0, depth = 1, transp = 0;
    size_t npix = 0;
    uint8_t *v = malloc(4096);
    for (size_t i = 4; i + 4 <= len; i++) {
        if (memcmp(f + i, tag, 4)) continue;
        size_t n = be32(f + i - 4);
        if (n < 5 || i + n > len || f[i + n - 1]) continue;
        const uint8_t *s = f + i + 4;
        size_t sl = n - 5;
        if (!img) {                                 /* the first line: size and palette */
            if (sl < 5) break;
            transp = s[0] == 'B';
            w = s[1] - 0x21; h = s[2] - 0x21;
            nc = ((s[3] - 0x21) << 6) + (s[4] - 0x21);
            if (w <= 0 || h <= 0 || nc <= 0 || nc > 256) break;
            while ((1 << depth) < nc) depth++;
            size_t k = ni_bits(s + 5, sl - 5, v, 4096), nb = 0, pc = 0;
            uint32_t acc = 0;
            for (size_t j = 0; j < k && pc < (size_t)nc * 3; j++) {
                acc = acc << 7 | v[j]; nb += 7;
                if (nb >= 8) { nb -= 8; uint32_t b = (acc >> nb) & 0xFF; pal[pc / 3] |= b << (16 - 8 * (pc % 3)); pc++; }
            }
            img = calloc((size_t)w * h, 4);
        } else {
            size_t k = ni_bits(s, sl, v, 4096), nb = 0;
            uint32_t acc = 0;
            for (size_t j = 0; j < k && npix < (size_t)w * h; j++) {
                acc = acc << 7 | v[j]; nb += 7;
                while (nb >= (size_t)depth && npix < (size_t)w * h) {
                    nb -= (size_t)depth;
                    uint32_t px = (acc >> nb) & ((1u << depth) - 1);
                    img[npix++] = (transp && px == 0) ? 0 : 0xFF000000u | pal[px & 255];
                }
            }
        }
        i += n - 1;
    }
    free(v);
    if (img && npix < (size_t)w * h / 2) { free(img); img = NULL; }
    *pw = w; *ph = h;
    return img;
}

static int newicon_decode(const uint8_t *f, size_t len, cicon_t *ci)
{
    int w, h, w2, h2;
    ci->img[0] = ni_image(f, len, 1, &w, &h);
    if (!ci->img[0]) return 0;
    ci->img[1] = ni_image(f, len, 2, &w2, &h2);
    if (ci->img[1] && (w2 != w || h2 != h)) { free(ci->img[1]); ci->img[1] = NULL; }
    ci->w = w; ci->h = h;
    return 1;
}

/* the icons whose planes are pictures of ours: what PutDiskObject writes
 * back is the original (its planar images and its FORM ICON), not that */
typedef struct { uint32_t render, select, orender, oselect; int ow, oh, oflags; int32_t ox, oy, sx, sy; int moved, dw, dh, sdw, sdh; uint8_t *form; size_t formlen; } cdob_t;
#define MAXCDOB 1024
static cdob_t cdobs[MAXCDOB];

static cdob_t *cdob_of(uint32_t render)
{
    for (int i = 0; i < MAXCDOB; i++) if (render && cdobs[i].render == render) return &cdobs[i];
    return NULL;
}

static void cdob_forget(uint32_t lo, uint32_t hi)
{
    for (int i = 0; i < MAXCDOB; i++)
        if (cdobs[i].render >= lo && cdobs[i].render < hi) { free(cdobs[i].form); memset(&cdobs[i], 0, sizeof cdobs[i]); }
    gfx_color_image_forget(lo, hi);
}

/* planes in the eight Workbench colours for a picture: the nearest colour */
static void color_planes(const uint32_t *img, int w, int h, uint32_t data)
{
    uint32_t wpr = (uint32_t)(w + 15) / 16 * 2, ps = wpr * (uint32_t)h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t c = img[(size_t)y * w + x];
            int pen = 0;
            if (c >> 24 >= 128) {
                int64_t bd = -1;
                for (int i = 0; i < 8; i++) {
                    uint32_t q = g_wb_palette[i];
                    int64_t dr = (int64_t)((q >> 16) & 0xFF) - ((c >> 16) & 0xFF), dg = (int64_t)((q >> 8) & 0xFF) - ((c >> 8) & 0xFF),
                            db = (int64_t)(q & 0xFF) - (c & 0xFF), d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                    if (bd < 0 || d < bd) { bd = d; pen = i; }
                }
            }
            for (int pl = 0; pl < 3; pl++)
                if (pen & (1 << pl)) {
                    uint32_t a = data + (uint32_t)pl * ps + (uint32_t)y * wpr + (uint32_t)(x >> 3);
                    wr8(a, rd8(a) | (0x80u >> (x & 7)));
                }
        }
}

/* ------------------------------------------------------------------ */
/* Icon themes (-I): a set of .info files, a directory or an LhA archive as
 * Aminet has them (NewIcons, GlowIcons). An icon read from a disk shows the
 * picture of the theme's icon of the same name, if there is one: of those,
 * the one whose directories match the icon's own path the most. The icon
 * keeps all the rest of its own (position, type, tool types), and what
 * PutDiskObject writes back is its own images. The icons made up for files
 * without one are the theme's def_disk, def_drawer, def_tool... */

typedef struct { char *key, *path; const char *base; int src, ent; } tent_t;
typedef struct { char *root; uint8_t *arc; size_t len; lha_entry_t *ents; int nents; } tsrc_t;
#define MAXTSRC 8
static tsrc_t tsrcs[MAXTSRC];
static int ntsrcs;
static tent_t *tents;
static int ntents, captents;

static void theme_add_entry(int src, int ent, const char *rel)
{
    size_t n = strlen(rel);
    if (n < 6 || strcasecmp(rel + n - 5, ".info")) return;
    if (ntents == captents) { captents = captents ? captents * 2 : 1024; tents = realloc(tents, sizeof *tents * (size_t)captents); }
    tent_t *t = &tents[ntents++];
    t->path = strdup(rel);
    t->key = malloc(n - 4);
    for (size_t i = 0; i < n - 5; i++) t->key[i] = (char)tolower((unsigned char)(rel[i] == '\\' ? '/' : rel[i]));
    t->key[n - 5] = 0;
    const char *sl = strrchr(t->key, '/');
    t->base = sl ? sl + 1 : t->key;
    t->src = src; t->ent = ent;
}

static void theme_walk(int src, const char *dir, const char *rel, int depth)
{
    char p[2048], r[1024];
    snprintf(p, sizeof p, "%s%s%s", dir, *rel ? "/" : "", rel);
    DIR *d = opendir(p);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(r, sizeof r, "%s%s%s", rel, *rel ? "/" : "", e->d_name);
        snprintf(p, sizeof p, "%s/%s", dir, r);
        struct stat st;
        if (stat(p, &st)) continue;
        if (S_ISDIR(st.st_mode)) { if (depth < 12) theme_walk(src, dir, r, depth + 1); }
        else theme_add_entry(src, -1, r);
    }
    closedir(d);
}

/* an LhA archive on a mounted disk: DH0:Icone/NewIcons46.lha, or for a
 * bare name not on the host, that name in the Icone (or Icons) drawer of
 * a mounted disk */
static uint8_t *theme_from_disk(const char *path, size_t *len, char *where, size_t wmax)
{
    const char *colon = strchr(path, ':');
    if (colon && colon - path >= 2) {                  /* not a Windows drive letter */
        snprintf(where, wmax, "%s", path);
        return dos_image_slurp(path, len);
    }
    if (colon || strchr(path, '/') || strchr(path, '\\')) return NULL;
    static const char *const dirs[] = { "Icone", "Icons" };
    for (int k = 0; k < 16; k++) {
        const char *dev = dos_mount_name(k);
        if (!dev) break;
        for (int d = 0; d < 2; d++) {
            snprintf(where, wmax, "%s:%s/%s", dev, dirs[d], path);
            uint8_t *b = dos_image_slurp(where, len);
            if (b) return b;
        }
    }
    return NULL;
}

/* -I path: a directory of icons or an LhA archive, on the host or on a
 * mounted disk; the first given wins */
int icon_theme_add(const char *path)
{
    if (ntsrcs == MAXTSRC) { warn("icons: at most %d icon sets", MAXTSRC); return 0; }
    struct stat st;
    uint8_t *onDisk = NULL;
    size_t dlen = 0;
    char where[512];
    if (stat(path, &st)) {
        onDisk = theme_from_disk(path, &dlen, where, sizeof where);
        if (!onDisk) { warn("icons: %s not found", path); return 0; }
        path = where;
    }
    tsrc_t *s = &tsrcs[ntsrcs];
    memset(s, 0, sizeof *s);
    int before = ntents;
    if (onDisk) {
        s->arc = onDisk;
        s->len = dlen;
        s->nents = lha_index(s->arc, s->len, &s->ents);
        if (s->nents <= 0) { warn("icons: %s is not an LhA archive", path); free(s->arc); return 0; }
        for (int i = 0; i < s->nents; i++) theme_add_entry(ntsrcs, i, s->ents[i].name);
    } else if (S_ISDIR(st.st_mode)) {
        s->root = strdup(path);
        theme_walk(ntsrcs, path, "", 0);
    } else {
        FILE *f = fopen(path, "rb");
        if (!f) { warn("icons: cannot read %s", path); return 0; }
        s->len = (size_t)st.st_size;
        s->arc = malloc(s->len ? s->len : 1);
        if (fread(s->arc, 1, s->len, f) != s->len) s->len = 0;
        fclose(f);
        s->nents = lha_index(s->arc, s->len, &s->ents);
        if (s->nents <= 0) { warn("icons: %s is not an LhA archive", path); free(s->arc); return 0; }
        for (int i = 0; i < s->nents; i++) theme_add_entry(ntsrcs, i, s->ents[i].name);
    }
    if (ntents == before) { warn("icons: no .info files in %s", path); return 0; }
    if (g_verbose) warn("icons: %d icons in %s", ntents - before, path);
    ntsrcs++;
    return 1;
}

static uint8_t *theme_read(const tent_t *t, size_t *len)
{
    tsrc_t *s = &tsrcs[t->src];
    if (t->ent >= 0) { *len = s->ents[t->ent].orig; return lha_extract(s->arc, &s->ents[t->ent]); }
    char p[2048];
    snprintf(p, sizeof p, "%s/%s", s->root, t->path);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = n > 0 ? malloc((size_t)n) : NULL;
    *len = b ? fread(b, 1, (size_t)n, f) : 0;
    fclose(f);
    return b;
}

/* a directory of the icon's path in a theme's, by another name: sets
 * sorted by kind call Prefs Preferences, programs Applications */
static int theme_dir_in(const char *key, const char *d)
{
    static const char *const syn[][2] = { { "prefs", "preferences" }, { "tools", "applications" }, { "utilities", "applications" },
                                          { "system", "applications" }, { "c", "applications" } };
    const char *alt[4] = { d, NULL, NULL, NULL };
    int na = 1;
    for (size_t i = 0; i < sizeof syn / sizeof syn[0] && na < 4; i++) if (!strcmp(d, syn[i][0])) alt[na++] = syn[i][1];
    for (int a = 0; a < na; a++) {
        size_t l = strlen(alt[a]);
        for (const char *p = key; p; p = strchr(p, '/'), p = p ? p + 1 : NULL)
            if (!strncmp(p, alt[a], l) && p[l] == '/') return 1;
    }
    return 0;
}

/* how well a theme's icon fits the icon's path: ten for each of the
 * directories it is in that the theme's is in too, from the innermost; one
 * for each of them that is anywhere in the theme's path */
static int theme_score(const tent_t *t, char *const *dirs, int nd)
{
    int sc = 0;
    const char *end = t->base > t->key ? t->base - 1 : t->key;
    for (int k = nd - 1; k >= 0 && end > t->key; k--) {
        const char *st = end;
        while (st > t->key && st[-1] != '/') st--;
        size_t l = (size_t)(end - st);
        if (strlen(dirs[k]) != l || strncmp(st, dirs[k], l)) break;
        sc += 10;
        end = st > t->key ? st - 1 : t->key;
    }
    for (int k = 0; k < nd; k++) sc += theme_dir_in(t->key, dirs[k]);
    return sc;
}

/* the picture of a theme's icon; group 0, a disk or drawer, only takes a
 * disk's or a drawer's, 1, a tool or project, only a tool's or project's,
 * 2 only a disk's, -1 any */
static int theme_try(const tent_t *t, int group, cicon_t *ci, uint8_t **raw, size_t *rawlen)
{
    size_t len = 0;
    uint8_t *b = theme_read(t, &len);
    if (!b) return 0;
    int ok = len >= DO_SIZE && be16(b) == DO_MAGIC;
    if (ok && group >= 0) ok = group == 2 ? b[DO_TYPE] == 1 : (b[DO_TYPE] == 3 || b[DO_TYPE] == 4) == (group == 1);
    if (ok) {
        size_t fp, fl;
        memset(ci, 0, sizeof *ci);
        if (!glow_decode(b, len, ci, &fp, &fl)) { cicon_free(ci); if (!newicon_decode(b, len, ci)) { cicon_free(ci); ok = 0; } }
    }
    if (ok && raw) { *raw = b; *rawlen = len; } else free(b);
    return ok;
}

typedef struct { int i, sc; } tcand_t;
static int tcand_cmp(const void *a, const void *b)
{
    const tcand_t *x = a, *y = b;
    return x->sc != y->sc ? y->sc - x->sc : x->i - y->i;
}

/* the best icon called 'name' (lower case) of one set */
static int theme_find_in(int src, const char *name, char *const *dirs, int nd, int group, cicon_t *ci, uint8_t **raw, size_t *rawlen)
{
    tcand_t c[64];
    int n = 0;
    for (int i = 0; i < ntents && n < 64; i++)
        if (tents[i].src == src && !strcmp(tents[i].base, name)) { c[n].i = i; c[n].sc = theme_score(&tents[i], dirs, nd); n++; }
    qsort(c, (size_t)n, sizeof *c, tcand_cmp);
    for (int k = 0; k < n; k++)
        if (theme_try(&tents[c[k].i], group, ci, raw, rawlen)) {
            if (g_verbose) warn("icons: %s: %s", name, tents[c[k].i].path);
            return 1;
        }
    return 0;
}

/* the first of the names found in the first set that has one */
static int theme_find(const char *const *names, char *const *dirs, int nd, int group, cicon_t *ci, uint8_t **raw, size_t *rawlen)
{
    for (int s = 0; s < ntsrcs; s++)
        for (int k = 0; names[k]; k++)
            if (theme_find_in(s, names[k], dirs, nd, group, ci, raw, rawlen)) return 1;
    return 0;
}

/* the theme's picture for the icon of the Amiga file 'name' of type 'type' */
static int theme_lookup(const char *name, int type, cicon_t *ci)
{
    if (!ntsrcs) return 0;
    char full[1024], low[1024];
    if (strchr(name, ':')) snprintf(full, sizeof full, "%s", name);
    else {
        char cd[512];
        dos_cur_dir_name(cd, sizeof cd);
        size_t l = strlen(cd);
        snprintf(full, sizeof full, "%s%s%s", cd, l && cd[l - 1] != ':' && cd[l - 1] != '/' && *name ? "/" : "", name);
    }
    const char *colon = strchr(full, ':');
    char vol[256];
    snprintf(vol, sizeof vol, "%.*s", (int)(colon - full), full);
    size_t j = 0;
    for (const char *p = colon + 1; *p && j + 1 < sizeof low; p++) low[j++] = (char)tolower((unsigned char)*p);
    low[j] = 0;
    char *dirs[32], *save = NULL;
    int nd = 0;
    for (char *t = strtok_r(low, "/", &save); t && nd < 32; t = strtok_r(NULL, "/", &save)) {
        if (!strcmp(t, "")) continue;
        dirs[nd++] = t;
    }
    if (!nd) return 0;
    const char *base = dirs[--nd];
    int group = type == 3 || type == 4;
    if (!nd && !strcmp(base, "disk")) {                /* a volume's own icon */
        static const char *const ram[] = { "ramdisk", "def_ramdisk", "ram", "ram disk", "def_ram1", NULL };
        static const char *const hd[] = { "hd-system", "hd", "harddisk", "amigahdisk", "def_harddisk", "def_disk", "disk", NULL };
        static const char *const fd[] = { "def_disk", "disk", "df0", NULL };
        char rv[300];
        snprintf(rv, sizeof rv, "%s:", vol);
        char *hv = dos_to_host(rv), *hr = dos_to_host("RAM:");
        struct stat st;
        int isram = !strcasecmp(vol, "RAM") || !strcasecmp(vol, "Ram Disk") || (hv && hr && !strcmp(hv, hr));
        int ishost = hv && stat(hv, &st) == 0 && S_ISDIR(st.st_mode);
        free(hv); free(hr);
        const char *const *names = isram ? ram : ishost ? hd : fd;
        for (int s = 0; s < ntsrcs; s++)                /* each name a disk's icon first, then any */
            for (int k = 0; names[k]; k++)
                if (theme_find_in(s, names[k], dirs, nd, 2, ci, NULL, NULL) || theme_find_in(s, names[k], dirs, nd, -1, ci, NULL, NULL)) return 1;
        return 0;
    }
    const char *names[4] = { base, NULL, NULL, NULL };
    char sing[64];
    int k = 1;
    if (!strcmp(base, "trashcan")) { names[k++] = "trash"; names[k++] = "def_trashcan"; }
    else if (nd && type == 4) {                        /* Devs/Printers/Generic: a printer */
        size_t l = strlen(dirs[nd - 1]);
        if (l > 2 && l < sizeof sing && dirs[nd - 1][l - 1] == 's') { snprintf(sing, sizeof sing, "%.*s", (int)l - 1, dirs[nd - 1]); names[k++] = sing; }
    }
    return theme_find(names, dirs, nd, group, ci, NULL, NULL);
}

/* the theme's icon for a made-up one of type 'type' */
static uint8_t *theme_default(int type, size_t *len)
{
    static const char *const disk[] = { "def_disk", NULL }, *const drawer[] = { "def_drawer", NULL },
        *const tool[] = { "def_tool", NULL }, *const project[] = { "def_project", NULL },
        *const trash[] = { "def_trashcan", "trashcan", "trash", NULL }, *const kick[] = { "def_kick", NULL };
    const char *const *names = type == 1 ? disk : type == 2 ? drawer : type == 3 ? tool : type == 5 ? trash : type == 7 ? kick : project;
    cicon_t ci;
    uint8_t *raw = NULL;
    if (!ntsrcs || !theme_find(names, NULL, 0, type == 3 || type == 4, &ci, &raw, len)) return NULL;
    cicon_free(&ci);
    return raw;
}

/* parse a .info file held in memory into guest memory; 'theme', when it
 * holds a picture, is shown in place of the icon's own (and is taken) */
static uint32_t parse_icon(const uint8_t *f, size_t len, cicon_t *theme)
{
    if (len < DO_SIZE || be16(f) != DO_MAGIC) { if (theme) cicon_free(theme); return 0; }
    cicon_t ci = { 0 };
    size_t formpos = 0, formlen = 0;
    if (!glow_decode(f, len, &ci, &formpos, &formlen)) { cicon_free(&ci); formlen = 0; if (!newicon_decode(f, len, &ci)) cicon_free(&ci); }
    int themed = theme && theme->img[0];
    if (themed) { cicon_free(&ci); ci = *theme; memset(theme, 0, sizeof *theme); }
    if (ci.img[0] && !ci.img[1]) {                     /* selected: the picture a little darker */
        ci.img[1] = malloc((size_t)ci.w * ci.h * 4);
        for (size_t k = 0; k < (size_t)ci.w * ci.h; k++) {
            uint32_t c = ci.img[0][k];
            ci.img[1][k] = (c & 0xFF000000u) | (((c >> 16) & 0xFF) * 5 / 8) << 16 | (((c >> 8) & 0xFF) * 5 / 8) << 8 | (c & 0xFF) * 5 / 8;
        }
    }
    uint32_t extra = ci.img[0] ? 2 * (24 + (uint32_t)(ci.w + 15) / 16 * 2 * (uint32_t)ci.h * 3) : 0;
    arena_t a = { 0, 0, (uint32_t)len * 2 + 4096 + extra };
    a.base = mem_alloc(a.size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!a.base) return 0;
    uint32_t dob = ar_take(&a, DO_SIZE);
    for (uint32_t i = 0; i < DO_SIZE; i++) wr8(dob + i, f[i]);
    size_t p = DO_SIZE;
    uint32_t has_dd = be32(f + DO_DRAWERDATA), has_tool = be32(f + DO_DEFAULTTOOL), has_tt = be32(f + DO_TOOLTYPES);
    uint32_t has_tw = be32(f + DO_TOOLWINDOW), has_r = be32(f + DO_GADGET + G_RENDER), has_s = be32(f + DO_GADGET + G_SELECT);
    wr32(dob + DO_GADGET + 0, 0);
    if (has_dd) {
        if (p + 56 > len) goto bad;
        uint32_t dd = ar_take(&a, 62);
        for (uint32_t i = 0; i < 56; i++) wr8(dd + i, f[p + i]);
        wr32(dob + DO_DRAWERDATA, dd);
        p += 56;
    }
    uint32_t imgs[2] = { 0, 0 };
    for (int k = 0; k < 2; k++) {
        if (!(k == 0 ? has_r : has_s)) continue;
        if (p + 20 > len) goto bad;
        uint32_t im = ar_take(&a, 20);
        for (uint32_t i = 0; i < 20; i++) wr8(im + i, f[p + i]);
        int w = (int16_t)be16(f + p + 4), h = (int16_t)be16(f + p + 6), d = (int16_t)be16(f + p + 8);
        uint32_t has_data = be32(f + p + 10);
        p += 20;
        wr32(im + 16, 0);
        if (has_data && w > 0 && h > 0 && d > 0) {
            uint32_t n = (uint32_t)((w + 15) / 16 * 2 * h * d);
            if (p + n > len) goto bad;
            uint32_t data = ar_take(&a, n);
            for (uint32_t i = 0; i < n; i++) wr8(data + i, f[p + i]);
            wr32(im + 10, data);
            p += n;
        } else wr32(im + 10, 0);
        imgs[k] = im;
    }
    wr32(dob + DO_GADGET + G_RENDER, imgs[0]);
    wr32(dob + DO_GADGET + G_SELECT, imgs[1]);
    wr32(dob + DO_DEFAULTTOOL, 0);
    if (has_tool) {
        if (p + 4 > len) goto bad;
        uint32_t n = be32(f + p);
        p += 4;
        if (p + n > len) goto bad;
        uint32_t s = ar_take(&a, n + 1);
        for (uint32_t i = 0; i < n; i++) wr8(s + i, f[p + i]);
        wr8(s + n, 0);
        wr32(dob + DO_DEFAULTTOOL, s);
        p += n;
    }
    wr32(dob + DO_TOOLTYPES, 0);
    if (has_tt) {
        if (p + 4 > len) goto bad;
        uint32_t cnt = be32(f + p) / 4;
        p += 4;
        if (cnt == 0 || cnt > 4096) goto bad;
        uint32_t arr = ar_take(&a, 4 * cnt);
        for (uint32_t k = 0; k + 1 < cnt; k++) {
            if (p + 4 > len) goto bad;
            uint32_t n = be32(f + p);
            p += 4;
            if (p + n > len) goto bad;
            uint32_t s = ar_take(&a, n + 1);
            for (uint32_t i = 0; i < n; i++) wr8(s + i, f[p + i]);
            wr8(s + n, 0);
            wr32(arr + 4 * k, s);
            p += n;
        }
        wr32(arr + 4 * (cnt - 1), 0);
        wr32(dob + DO_TOOLTYPES, arr);
    }
    wr32(dob + DO_TOOLWINDOW, 0);
    if (has_tw && p + 4 <= len) {
        uint32_t n = be32(f + p);
        p += 4;
        if (p + n <= len) {
            uint32_t s = ar_take(&a, n + 1);
            for (uint32_t i = 0; i < n; i++) wr8(s + i, f[p + i]);
            wr8(s + n, 0);
            wr32(dob + DO_TOOLWINDOW, s);
            p += n;
        }
    }
    if (has_dd && be32(f + DO_GADGET + G_USERDATA) == 1 && p + 6 <= len) {
        uint32_t dd = rd32(dob + DO_DRAWERDATA);
        for (uint32_t i = 0; i < 6; i++) wr8(dd + 56 + i, f[p + i]);
    }
    if (ci.img[0]) {                                   /* the colour picture becomes the icon's image */
        cdob_t *cd = NULL;
        for (int i = 0; i < MAXCDOB && !cd; i++) if (!cdobs[i].render) cd = &cdobs[i];
        uint32_t wpr = (uint32_t)(ci.w + 15) / 16 * 2, n = wpr * (uint32_t)ci.h * 3, im[2];
        for (int k = 0; k < 2; k++) {
            im[k] = ar_take(&a, 20);
            uint32_t data = ar_take(&a, n);
            if (!im[k] || !data) goto bad;
            for (uint32_t i = 0; i < n; i++) wr8(data + i, 0);
            wr16(im[k] + 4, (uint32_t)ci.w); wr16(im[k] + 6, (uint32_t)ci.h); wr16(im[k] + 8, 3);
            wr32(im[k] + 10, data);
            wr8(im[k] + 14, 7);                        /* PlanePick */
            color_planes(ci.img[k], ci.w, ci.h, data);
            gfx_color_image_add(data, ci.w, ci.h, 3, ci.img[k]);
        }
        if (cd) {
            cd->render = im[0]; cd->select = im[1];
            cd->orender = rd32(dob + DO_GADGET + G_RENDER); cd->oselect = rd32(dob + DO_GADGET + G_SELECT);
            cd->ow = rd16(dob + DO_GADGET + 8); cd->oh = rd16(dob + DO_GADGET + 10); cd->oflags = rd16(dob + DO_GADGET + 12);
            if (formlen) { cd->form = malloc(formlen); memcpy(cd->form, f + formpos, formlen); cd->formlen = formlen; }
        }
        wr32(dob + DO_GADGET + G_RENDER, im[0]);
        wr32(dob + DO_GADGET + G_SELECT, im[1]);
        wr16(dob + DO_GADGET + 8, (uint32_t)ci.w);
        wr16(dob + DO_GADGET + 10, (uint32_t)ci.h);
        wr16(dob + DO_GADGET + 12, (rd16(dob + DO_GADGET + 12) & ~3u) | 2);   /* GFLG_GADGHIMAGE */
        if (themed && cd) {
            /* the places were chosen for the icon's own picture: spread out
               as much as the theme's is bigger (rows and columns of the
               drawer stay rows and columns); what is written back is the
               original place, unless the icon was moved */
            int32_t x = (int32_t)rd32(dob + DO_CURRENTX), y = (int32_t)rd32(dob + DO_CURRENTY);
            cd->ox = cd->sx = x; cd->oy = cd->sy = y; cd->moved = 1;
            if ((uint32_t)x != NO_ICON_POSITION && (uint32_t)y != NO_ICON_POSITION) {
                int64_t nx = (int64_t)x * (ci.w + 16) / (cd->ow + 16), ny = (int64_t)y * (ci.h + 12) / (cd->oh + 12);
                cd->sx = nx > x ? (int32_t)nx : x; cd->sy = ny > y ? (int32_t)ny : y;
                wr32(dob + DO_CURRENTX, (uint32_t)cd->sx);
                wr32(dob + DO_CURRENTY, (uint32_t)cd->sy);
            }
            uint32_t dd = rd32(dob + DO_DRAWERDATA);
            if (dd) {                                  /* its window, for icons as big as this */
                cd->dw = cd->sdw = (int)rd16(dd + 4); cd->dh = cd->sdh = (int)rd16(dd + 6);
                int nw = cd->dw * (ci.w + 16) / (cd->ow + 16), nh = cd->dh * (ci.h + 12) / (cd->oh + 12);
                if (nw > cd->dw) cd->sdw = nw < 640 ? nw : 640;
                if (nh > cd->dh) cd->sdh = nh < 400 ? nh : 400;
                if (cd->sdw < cd->dw) cd->sdw = cd->dw;
                if (cd->sdh < cd->dh) cd->sdh = cd->dh;
                wr16(dd + 4, (uint32_t)cd->sdw);
                wr16(dd + 6, (uint32_t)cd->sdh);
            }
        }
        cicon_free(&ci);
    }
    register_dobj(dob, a.size);
    if (dob != a.base) fatal("icon: arena");
    return dob;
bad:
    cicon_free(&ci);
    cdob_forget(a.base, a.base + a.size);
    mem_free(a.base, a.size);
    return 0;
}

/* whether a .info file has colour pictures of its own (GlowIcons or NewIcons) */
static int own_colour(const uint8_t *b, size_t len)
{
    for (size_t i = 0; i + 4 <= len; i++)
        if ((b[i] == 'F' && !memcmp(b + i, "FACE", 4)) || (b[i] == 'I' && !memcmp(b + i, "IM1=", 4))) return 1;
    return 0;
}

uint32_t icon_get(const char *name)
{
    char path[1024];
    snprintf(path, sizeof path, "%s.info", name);
    size_t len = 0;
    int err = 0;
    uint8_t *b = dos_read_file(path, &len, &err);   /* on the host or on a disk image */
    if (!b) { dos_ioerr_set(205); return 0; }       /* ERROR_OBJECT_NOT_FOUND */
    cicon_t th = { 0 };
    if (len > DO_TYPE && !theme_lookup(name, b[DO_TYPE], &th) && b[DO_TYPE] == 2 && !own_colour(b, len)) {
        /* a drawer the theme has no icon for, with no colours of its own:
           the theme's def_drawer, so that it is as big as its neighbours */
        static const char *const drawer[] = { "def_drawer", NULL };
        if (ntsrcs) theme_find(drawer, NULL, 0, 0, &th, NULL, NULL);
    }
    uint32_t d = parse_icon(b, len, &th);
    free(b);
    return d;
}

/* --- default icons: a simple framed picture, 2 planes --- */

static uint32_t default_icon_plain(int type);

/* a made-up icon: the theme's, if one has it (no position, tool or tool types) */
static uint32_t default_icon(int type)
{
    size_t len = 0;
    uint8_t *b = theme_default(type, &len);
    if (b && (type == 1 || type == 2 || type == 5) && !be32(b + DO_DRAWERDATA)) { free(b); b = NULL; }   /* a drawer needs its window */
    uint32_t dob = b ? parse_icon(b, len, NULL) : 0;
    free(b);
    if (!dob) return default_icon_plain(type);
    wr8(dob + DO_TYPE, (uint32_t)type);
    wr32(dob + DO_CURRENTX, NO_ICON_POSITION);
    wr32(dob + DO_CURRENTY, NO_ICON_POSITION);
    wr32(dob + DO_DEFAULTTOOL, 0);
    wr32(dob + DO_TOOLTYPES, 0);
    wr32(dob + DO_TOOLWINDOW, 0);
    if (type == 3 && rd32(dob + DO_STACKSIZE) < 4096) wr32(dob + DO_STACKSIZE, 4096);
    return dob;
}

static uint32_t default_icon_plain(int type)
{
    static const char *art[] = {
        "################################",
        "#..............................#",
        "#.##########################...#",
        "#.#........................#...#",
        "#.#..++++..++++..++++......#...#",
        "#.#..+..+..+..+..+..+......#...#",
        "#.#..++++..++++..++++......#...#",
        "#.#........................#...#",
        "#.##########################...#",
        "#..............................#",
        "#..............................#",
        "################################",
    };
    const int w = 32, h = 12, d = 2, bpr = 4;
    uint32_t size = DO_SIZE + 62 + 20 + (uint32_t)(bpr * h * d) + 64;
    uint32_t dob = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (!dob) return 0;
    uint32_t im = dob + DO_SIZE + 64, data = im + 20;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            char c = art[y][x];
            int pen = c == '#' ? 1 : c == '+' ? 3 : 0;
            for (int pl = 0; pl < d; pl++)
                if (pen & (1 << pl)) {
                    uint32_t a = data + (uint32_t)(pl * bpr * h + y * bpr + x / 8);
                    wr8(a, rd8(a) | (0x80u >> (x & 7)));
                }
        }
    wr16(im + 4, (uint32_t)w); wr16(im + 6, (uint32_t)h); wr16(im + 8, (uint32_t)d);
    wr32(im + 10, data);
    wr8(im + 14, 3);
    wr16(dob, DO_MAGIC);
    wr16(dob + 2, 1);
    wr16(dob + DO_GADGET + 8, (uint32_t)w);
    wr16(dob + DO_GADGET + 10, (uint32_t)h);
    wr16(dob + DO_GADGET + 12, 5);                  /* GADGIMAGE | GADGHBOX */
    wr16(dob + DO_GADGET + 14, 3);                  /* RELVERIFY | GADGIMMEDIATE */
    wr16(dob + DO_GADGET + 16, 1);                  /* BOOLGADGET */
    wr32(dob + DO_GADGET + G_RENDER, im);
    wr32(dob + DO_GADGET + G_USERDATA, 1);
    wr8(dob + DO_TYPE, (uint32_t)type);
    wr32(dob + DO_CURRENTX, NO_ICON_POSITION);
    wr32(dob + DO_CURRENTY, NO_ICON_POSITION);
    if (type == 1 || type == 2 || type == 5) wr32(dob + DO_DRAWERDATA, dob + DO_SIZE);
    if (type == 3) wr32(dob + DO_STACKSIZE, 4096);
    register_dobj(dob, size);
    return dob;
}

/* --- writing --- */

typedef struct { uint8_t *b; size_t n, cap; } obuf_t;
static void ob_put(obuf_t *o, const void *p, size_t n)
{
    if (o->n + n > o->cap) { o->cap = (o->n + n) * 2 + 256; o->b = realloc(o->b, o->cap); }
    memcpy(o->b + o->n, p, n);
    o->n += n;
}
static void ob_be32(obuf_t *o, uint32_t v) { uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v }; ob_put(o, b, 4); }
static void ob_guest(obuf_t *o, uint32_t a, uint32_t n) { for (uint32_t i = 0; i < n; i++) { uint8_t c = (uint8_t)rd8(a + i); ob_put(o, &c, 1); } }
static void ob_str(obuf_t *o, uint32_t s)
{
    uint32_t n = 0;
    while (rd8(s + n) && n < 65536) n++;
    ob_be32(o, n + 1);
    ob_guest(o, s, n + 1);
}

static int icon_put(const char *name, uint32_t dob)
{
    obuf_t o = { 0 };
    ob_guest(&o, dob, DO_SIZE);
    o.b[0] = DO_MAGIC >> 8; o.b[1] = DO_MAGIC & 0xFF;
    uint32_t dd = rd32(dob + DO_DRAWERDATA), r = rd32(dob + DO_GADGET + G_RENDER), sel = rd32(dob + DO_GADGET + G_SELECT);
    cdob_t *cd = cdob_of(r);
    if (cd) {                                         /* a colour icon: its own planar images */
        r = cd->orender; sel = cd->oselect;
        o.b[DO_GADGET + 8] = (uint8_t)(cd->ow >> 8); o.b[DO_GADGET + 9] = (uint8_t)cd->ow;
        o.b[DO_GADGET + 10] = (uint8_t)(cd->oh >> 8); o.b[DO_GADGET + 11] = (uint8_t)cd->oh;
        o.b[DO_GADGET + 12] = (uint8_t)(cd->oflags >> 8); o.b[DO_GADGET + 13] = (uint8_t)cd->oflags;
        for (int k = 0; k < 4; k++) {
            o.b[DO_GADGET + G_RENDER + k] = r ? 0xAA : 0;
            o.b[DO_GADGET + G_SELECT + k] = sel ? 0xAA : 0;
        }
        if (cd->moved && (int32_t)rd32(dob + DO_CURRENTX) == cd->sx && (int32_t)rd32(dob + DO_CURRENTY) == cd->sy)   /* not moved: its own place */
            for (int k = 0; k < 4; k++) {
                o.b[DO_CURRENTX + k] = (uint8_t)((uint32_t)cd->ox >> (24 - 8 * k));
                o.b[DO_CURRENTY + k] = (uint8_t)((uint32_t)cd->oy >> (24 - 8 * k));
            }
    }
    if (dd) {
        size_t at = o.n;
        ob_guest(&o, dd, 56);
        if (cd && cd->moved && (int)rd16(dd + 4) == cd->sdw && (int)rd16(dd + 6) == cd->sdh) {   /* not resized: its own size */
            o.b[at + 4] = (uint8_t)(cd->dw >> 8); o.b[at + 5] = (uint8_t)cd->dw;
            o.b[at + 6] = (uint8_t)(cd->dh >> 8); o.b[at + 7] = (uint8_t)cd->dh;
        }
    }
    uint32_t imgs[2] = { r, sel };
    for (int k = 0; k < 2; k++) {
        uint32_t im = imgs[k];
        if (!im) continue;
        ob_guest(&o, im, 20);
        int w = (int16_t)rd16(im + 4), h = (int16_t)rd16(im + 6), d = (int16_t)rd16(im + 8);
        if (rd32(im + 10) && w > 0 && h > 0 && d > 0) ob_guest(&o, rd32(im + 10), (uint32_t)((w + 15) / 16 * 2 * h * d));
    }
    if (rd32(dob + DO_DEFAULTTOOL)) ob_str(&o, rd32(dob + DO_DEFAULTTOOL));
    uint32_t tt = rd32(dob + DO_TOOLTYPES);
    if (tt) {
        uint32_t n = 0;
        while (rd32(tt + 4 * n) && n < 4096) n++;
        ob_be32(&o, 4 * (n + 1));
        for (uint32_t i = 0; i < n; i++) ob_str(&o, rd32(tt + 4 * i));
    }
    if (rd32(dob + DO_TOOLWINDOW)) ob_str(&o, rd32(dob + DO_TOOLWINDOW));
    if (dd && rd32(dob + DO_GADGET + G_USERDATA) == 1) ob_guest(&o, dd + 56, 6);
    if (cd && cd->form) ob_put(&o, cd->form, cd->formlen);
    char path[1024];
    snprintf(path, sizeof path, "%s.info", name);
    int ok = dos_write_file(path, o.b, o.n);
    free(o.b);
    return ok;
}

/* --- natives --- */

NATIVE(ic_GetDiskObject)
{
    char *n = host_str(A(0));
    D(0) = icon_get(n);
    free(n);
    return 0;
}

NATIVE(ic_GetDiskObjectNew)
{
    char *n = host_str(A(0));
    uint32_t d = icon_get(n);
    if (!d) {                                        /* no icon: a default one of the right kind */
        char *h = dos_to_host(n);
        int type = 4;
        struct stat st;
        if (h && stat(h, &st) == 0) {
            if (S_ISDIR(st.st_mode)) type = strchr(n, ':') && !strchr(n, ':')[1] ? 1 : 2;   /* "Vol:" is a disk */
            else {
                uint8_t hdr[4];
                FILE *fp = fopen(h, "rb");
                if (fp) {
                    if (fread(hdr, 1, 4, fp) == 4 && be32(hdr) == 0x3F3) type = 3;   /* an executable */
                    fclose(fp);
                }
            }
        }
        free(h);
        d = default_icon(type);
    }
    free(n);
    D(0) = d;
    return 0;
}

NATIVE(ic_FreeDiskObject)
{
    for (int i = 0; i < 256; i++)
        if (dobjs[i].addr && dobjs[i].addr == A(0)) {
            cdob_forget(dobjs[i].addr, dobjs[i].addr + dobjs[i].size);
            mem_free(dobjs[i].addr, dobjs[i].size);
            dobjs[i].addr = 0;
        }
    return 0;
}

NATIVE(ic_PutDiskObject)
{
    char *n = host_str(A(0));
    D(0) = icon_put(n, A(1)) ? DOSTRUE : 0;
    free(n);
    return 0;
}

NATIVE(ic_DeleteDiskObject)
{
    char *n = host_str(A(0)), path[1024];
    snprintf(path, sizeof path, "%s.info", n);
    char *h = dos_to_host(path);
    D(0) = h && unlink(h) == 0 ? DOSTRUE : 0;
    free(h);
    free(n);
    return 0;
}

NATIVE(ic_GetDefDiskObject) { D(0) = default_icon((int)D(0)); return 0; }

/* FindToolType(array, "NAME"): "NAME=value" -> value, "NAME" -> "" */
static uint32_t find_tooltype(uint32_t arr, const char *want)
{
    size_t wl = strlen(want);
    for (uint32_t i = 0; arr && rd32(arr + 4 * i) && i < 4096; i++) {
        uint32_t s = rd32(arr + 4 * i);
        size_t k = 0;
        while (k < wl && rd8(s + k) && toupper(rd8(s + k)) == toupper((unsigned char)want[k])) k++;
        if (k < wl) continue;
        uint32_t c = rd8(s + k);
        if (c == '=') return s + (uint32_t)k + 1;
        if (c == 0) return s + (uint32_t)k;
    }
    return 0;
}

NATIVE(ic_FindToolType)
{
    char *w = host_str(A(1));
    D(0) = find_tooltype(A(0), w);
    free(w);
    return 0;
}

/* MatchToolValue("a|b|c", "B") */
NATIVE(ic_MatchToolValue)
{
    char *t = host_str(A(0)), *v = host_str(A(1)), *save = NULL;
    D(0) = 0;
    for (char *p = strtok_r(t, "|", &save); p; p = strtok_r(NULL, "|", &save))
        if (!strcasecmp(p, v)) { D(0) = DOSTRUE; break; }
    free(t); free(v);
    return 0;
}

NATIVE(ic_GetIconTagList)
{
    if (!A(0)) { D(0) = default_icon(4); return 0; }
    char *n = host_str(A(0));
    D(0) = icon_get(n);
    free(n);
    return 0;
}

NATIVE(ic_NewDiskObject) { D(0) = default_icon((int)D(0)); return 0; }
NATIVE(ic_True) { D(0) = DOSTRUE; return 0; }
NATIVE(ic_Zero) { D(0) = 0; return 0; }

/* AddFreeList(freelist, mem, len) and FreeFreeList(freelist): a FreeList
 * { WORD fl_NumFree; struct List fl_MemList; } of one-entry MemLists, as
 * Workbench keeps the memory of its objects */
static int fl_add(uint32_t fl, uint32_t mem, uint32_t len)
{
    uint32_t ml = mem_alloc(24, MEMF_PUBLIC | MEMF_CLEAR);
    if (!ml) return 0;
    wr8(ml + LN_TYPE, 10);                         /* NT_MEMORY */
    wr16(ml + 14, 1);                              /* ml_NumEntries */
    wr32(ml + 16, mem);
    wr32(ml + 20, len);
    list_addhead(fl + 2, ml);
    wr16(fl, rd16(fl) + 1);
    return 1;
}

NATIVE(ic_AddFreeList) { D(0) = fl_add(A(0), A(1), A(2)) ? DOSTRUE : 0; return 0; }

/* GetIcon(name, icon, freelist): the 1.x call Workbench still uses: the
 * .info read into its own DiskObject, the memory behind it on the freelist */
NATIVE(ic_GetIcon)
{
    char *n = host_str(A(0));
    uint32_t d = icon_get(n);
    free(n);
    D(0) = 0;
    if (!d) return 0;
    for (uint32_t i = 0; i < DO_SIZE; i++) wr8(A(1) + i, rd8(d + i));
    for (int i = 0; i < 256; i++)
        if (dobjs[i].addr == d) {
            if (A(2)) fl_add(A(2), dobjs[i].addr, dobjs[i].size);   /* FreeFreeList frees it */
            dobjs[i].addr = 0;
            break;
        }
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(ic_PutIcon)
{
    char *n = host_str(A(0));
    D(0) = icon_put(n, A(1)) ? DOSTRUE : 0;
    free(n);
    return 0;
}

NATIVE(ic_FreeFreeList)
{
    uint32_t fl = A(0), ml;
    if (!fl) return 0;
    while ((ml = list_remhead(fl + 2))) {
        for (uint32_t i = 0, n = rd16(ml + 14); i < n; i++)
            if (rd32(ml + 16 + 8 * i)) {
                cdob_forget(rd32(ml + 16 + 8 * i), rd32(ml + 16 + 8 * i) + rd32(ml + 20 + 8 * i));
                mem_free(rd32(ml + 16 + 8 * i), rd32(ml + 20 + 8 * i));
            }
        mem_free(ml, 16 + 8 * (rd16(ml + 14) ? rd16(ml + 14) : 1));
    }
    wr16(fl, 0);
    return 0;
}

static const native_def_t icon_natives[] = {
    { "AddFreeList", ic_AddFreeList }, { "FreeFreeList", ic_FreeFreeList },
    { "iconPrivate3", ic_GetIcon }, { "iconPrivate4", ic_PutIcon },   /* GetIcon, PutIcon */
    { "GetDiskObject", ic_GetDiskObject }, { "GetDiskObjectNew", ic_GetDiskObjectNew },
    { "FreeDiskObject", ic_FreeDiskObject }, { "PutDiskObject", ic_PutDiskObject },
    { "DeleteDiskObject", ic_DeleteDiskObject }, { "GetDefDiskObject", ic_GetDefDiskObject },
    { "PutDefDiskObject", ic_Zero }, { "FindToolType", ic_FindToolType }, { "MatchToolValue", ic_MatchToolValue },
    { "GetIconTagList", ic_GetIconTagList }, { "PutIconTagList", ic_PutDiskObject }, { "NewDiskObject", ic_NewDiskObject },
    { "LayoutIconA", ic_True }, { "IconControlA", ic_Zero },
    { 0, 0 }
};

/* --- the icons of the volumes ami68x serves itself (SYS:, RAM:) ---
 * On an Amiga the RAM disk has its own Disk.info, made by ram-handler; here
 * SYS: and RAM: get one when the directory has none: a memory chip and a
 * hard disk, drawn for ami68x in the four Workbench pens
 * ('.' grey, '#' black, 'o' white, '+' blue). */
static const char *const ram_art[] = {
    "................................................",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......o#..o#..o#..o#..o#..o#..o#..o#..o#.......",
    "...ooooooooooooooooooooooooooooooooooooooooo#...",
    "...o#########################################...",
    "...o#########################################...",
    "...o###########ooo###oo##o###o###############...",
    "...o###########o##o#o##o#oo#oo###############...",
    "....###########ooo##oooo#o#o#o###############...",
    "....###########o#o##o##o#o###o###############...",
    "...o###########o##o#o##o#o###o###############...",
    "...o###############################++########...",
    "...o###############################++########...",
    "...o#########################################...",
    "...##########################################...",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......oo..oo..oo..oo..oo..oo..oo..oo..oo.......",
    ".......o#..o#..o#..o#..o#..o#..o#..o#..o#.......",
    "................................................",
    NULL
};
static const char *const hd_art[] = {
    "................................................",
    "................................................",
    "......########################################..",
    "......#oooooooooooooooooooooooooooooooooooooo#..",
    ".....#oooooooooooooooooooooooooooooooooooooo##..",
    "....#oooooooooooooooooooooooooooooooooooooo#+#..",
    "...#oooooooooooooooooooooooooooooooooooooo#++#..",
    "..#oooooooooooooooooooooooooooooooooooooo#+++#..",
    ".#########################################+++#..",
    ".#ooooooooooooooooooooooooooooooooooooooo#+++#..",
    ".#o......................................#+++#..",
    ".#o......................................#+++#..",
    ".#o......................................#+++#..",
    ".#o...#####################......++++....#+++#..",
    ".#o...#ooooooooooooooooooo#......++++....#+++#..",
    ".#o......................................#++##..",
    ".#o......................................#+##...",
    ".#o......................................###....",
    ".#o......................................##.....",
    ".#########################################......",
    "................................................",
    "................................................",
    NULL
};

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }

/* a .info file for a disk: DiskObject, DrawerData, one 2-plane Image */
static uint8_t *disk_info(const char *const *art, size_t *len)
{
    int h = 0, w = (int)strlen(art[0]);
    while (art[h]) h++;
    int bpr = (w + 15) / 16 * 2, d = 2;
    size_t n = DO_SIZE + 56 + 20 + (size_t)(bpr * h * d);
    uint8_t *b = calloc(1, n);
    if (!b) return NULL;
    put16(b, DO_MAGIC);
    put16(b + 2, 1);
    put16(b + 4 + 8, (uint32_t)w);                 /* do_Gadget: Width, Height */
    put16(b + 4 + 10, (uint32_t)h);
    put16(b + 4 + 12, 4);                          /* GFLG_GADGIMAGE, selected: complemented */
    put16(b + 4 + 14, 3);                          /* RELVERIFY | GADGIMMEDIATE */
    put16(b + 4 + 16, 1);                          /* BOOLGADGET */
    put32(b + 4 + G_RENDER, 1);                    /* an image follows */
    b[DO_TYPE] = 1;                                /* WBDISK */
    put32(b + DO_CURRENTX, NO_ICON_POSITION);
    put32(b + DO_CURRENTY, NO_ICON_POSITION);
    put32(b + DO_DRAWERDATA, 1);
    uint8_t *dd = b + DO_SIZE;                     /* the drawer's NewWindow */
    put16(dd, 60); put16(dd + 2, 40); put16(dd + 4, 400); put16(dd + 6, 120);
    dd[8] = dd[9] = 255;
    put16(dd + 38, 90); put16(dd + 40, 40); put16(dd + 42, 0xFFFF); put16(dd + 44, 0xFFFF);
    put16(dd + 46, 1);                             /* WBENCHSCREEN */
    uint8_t *im = dd + 56, *data = im + 20;
    put16(im + 4, (uint32_t)w); put16(im + 6, (uint32_t)h); put16(im + 8, (uint32_t)d);
    put32(im + 10, 1);
    im[14] = 3;                                    /* PlanePick */
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            char c = art[y][x];
            int pen = c == '#' ? 1 : c == 'o' ? 2 : c == '+' ? 3 : 0;
            for (int pl = 0; pl < d; pl++)
                if (pen & (1 << pl)) data[pl * bpr * h + y * bpr + x / 8] |= (uint8_t)(0x80 >> (x & 7));
        }
    *len = n;
    return b;
}

/* ~/.ami68x/icons/ram.info or sys.info, written the first time: kept after
 * that, so a Snapshot of the disk icon stays */
const char *icon_volume_path(int ram)
{
    static char path[2][1024];
    char *p = path[ram ? 1 : 0];
    if (!*p) {
        const char *home = getenv("HOME");
        snprintf(p, 1024, "%s/.ami68x/icons", home ? home : "/tmp");
        mkdir(p, 0755);
        snprintf(p + strlen(p), 1024 - strlen(p), "/%s.info", ram ? "ram" : "sys");
    }
    if (access(p, R_OK) != 0) {
        size_t n = 0;
        uint8_t *b = disk_info(ram ? ram_art : hd_art, &n);
        FILE *f = b ? fopen(p, "wb") : NULL;
        if (f) { fwrite(b, 1, n, f); fclose(f); }
        free(b);
        if (!f) return NULL;
    }
    return p;
}

void icon_init(void) { hle_register("icon.library", icon_natives); }
