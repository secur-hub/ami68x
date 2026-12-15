/* File formats behind the datatypes: decoded on the host.
 * Pictures: IFF ILBM (ByteRun1, EHB, HAM6/HAM8, deep 24/32-bit), PNG
 * (with libpng), GIF (first image), BMP.  Sounds: IFF 8SVX (also
 * Fibonacci delta), WAV (PCM 8/16 bit).  Nothing here touches guest memory. */
#include "dtformats.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef HAVE_PNG
#include <png.h>
#endif

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[3] << 24 | p[2] << 16 | p[1] << 8 | p[0]; }
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[1] << 8 | p[0]); }

void pic_free(pic_t *p) { free(p->pens); free(p->rgb); p->pens = NULL; p->rgb = NULL; }
void snd_free(snd_t *s) { free(s->data); s->data = NULL; }

static int fail(pic_t *p, const char *m) { snprintf(p->err, sizeof p->err, "%s", m); pic_free(p); return -1; }

/* find a chunk in an IFF FORM body */
static const uint8_t *iff_chunk(const uint8_t *d, size_t n, const char *id, uint32_t *len)
{
    for (size_t o = 12; o + 8 <= n;) {
        uint32_t l = be32(d + o + 4);
        if (!memcmp(d + o, id, 4)) { *len = l > n - o - 8 ? (uint32_t)(n - o - 8) : l; return d + o + 8; }
        o += 8 + l + (l & 1);
    }
    return NULL;
}

/* ---------------- ILBM ---------------- */

static int load_ilbm(const uint8_t *d, size_t n, pic_t *p)
{
    uint32_t len;
    const uint8_t *bmhd = iff_chunk(d, n, "BMHD", &len);
    if (!bmhd || len < 20) return fail(p, "ILBM without BMHD");
    int w = be16(bmhd), h = be16(bmhd + 2), depth = bmhd[8], mask = bmhd[9], comp = bmhd[10];
    if (!w || !h || !depth || depth > 32) return fail(p, "bad BMHD");
    p->w = w; p->h = h; p->depth = depth;
    p->xaspect = bmhd[14]; p->yaspect = bmhd[15];
    p->transparent = mask == 2 ? be16(bmhd + 12) : -1;
    const uint8_t *cmap = iff_chunk(d, n, "CMAP", &len);
    int ncol = cmap ? (int)(len / 3) : 0;
    if (ncol > 256) ncol = 256;
    for (int i = 0; i < ncol; i++) p->pal[i] = (uint32_t)cmap[3 * i] << 16 | cmap[3 * i + 1] << 8 | cmap[3 * i + 2];
    const uint8_t *camg = iff_chunk(d, n, "CAMG", &len);
    uint32_t mode = camg && len >= 4 ? be32(camg) : 0;
    p->modeid = mode;
    int ham = (mode & 0x800) && (depth == 6 || depth == 8);
    int ehb = (mode & 0x80) && depth == 6;
    if (ehb) { for (int i = 0; i < 32; i++) p->pal[32 + i] = (p->pal[i] >> 1) & 0x7F7F7F; ncol = 64; }
    /* a CMAP with only 4-bit values (low nibble 0): stretch like the OS does */
    int nib = 1;
    for (int i = 0; i < ncol; i++) if (p->pal[i] & 0x0F0F0F) nib = 0;
    if (nib) for (int i = 0; i < ncol; i++) p->pal[i] |= (p->pal[i] >> 4) & 0x0F0F0F;
    p->ncolors = ncol ? ncol : 1 << (depth > 8 ? 8 : depth);
    if (!ncol && depth <= 8) for (int i = 0; i < p->ncolors; i++) p->pal[i] = (uint32_t)(i * 255 / (p->ncolors - 1 ? p->ncolors - 1 : 1)) * 0x010101u;
    const uint8_t *body = iff_chunk(d, n, "BODY", &len);
    if (!body) return fail(p, "ILBM without BODY");
    int rowbytes = ((w + 15) >> 4) << 1, planes = depth + (mask == 1);
    uint8_t *raw = calloc((size_t)rowbytes * planes, 1);
    uint32_t *val = calloc((size_t)w, 4);
    if (depth <= 8 && !ham) p->pens = calloc((size_t)w * h, 1);
    else p->rgb = calloc((size_t)w * h, 4);
    const uint8_t *s = body, *e = body + len;
    for (int y = 0; y < h; y++) {
        for (int pl = 0; pl < planes; pl++) {
            uint8_t *dst = raw + (size_t)pl * rowbytes;
            if (comp == 0) {
                for (int i = 0; i < rowbytes; i++) dst[i] = s < e ? *s++ : 0;
            } else {                                /* ByteRun1 */
                int i = 0;
                while (i < rowbytes && s < e) {
                    int8_t c = (int8_t)*s++;
                    if (c >= 0) { for (int k = 0; k <= c; k++) { uint8_t b = s < e ? *s++ : 0; if (i < rowbytes) dst[i++] = b; } }
                    else if (c != -128) { uint8_t b = s < e ? *s++ : 0; for (int k = 0; k < 1 - c; k++) if (i < rowbytes) dst[i++] = b; }
                }
            }
        }
        for (int x = 0; x < w; x++) {
            uint32_t v = 0;
            for (int pl = 0; pl < depth; pl++)
                if (raw[(size_t)pl * rowbytes + (x >> 3)] & (0x80 >> (x & 7))) v |= 1u << pl;
            val[x] = v;
        }
        if (p->pens) for (int x = 0; x < w; x++) p->pens[(size_t)y * w + x] = (uint8_t)val[x];
        else if (ham) {
            int bits = depth - 2, sh = 8 - bits;
            uint32_t c = p->pal[0];
            for (int x = 0; x < w; x++) {
                uint32_t ctl = val[x] >> bits, dat = val[x] & ((1u << bits) - 1);
                uint32_t comp8 = dat << sh | (bits == 4 ? dat : dat >> (bits - sh));
                switch (ctl) {
                case 0: c = p->pal[dat]; break;
                case 1: c = (c & 0xFFFF00) | comp8; break;          /* blue */
                case 2: c = (c & 0x00FFFF) | comp8 << 16; break;    /* red */
                case 3: c = (c & 0xFF00FF) | comp8 << 8; break;     /* green */
                }
                p->rgb[(size_t)y * w + x] = c;
            }
        } else {                                    /* deep: R0..R7 G0..G7 B0..B7 [A0..A7] */
            for (int x = 0; x < w; x++) {
                uint32_t v = val[x];
                p->rgb[(size_t)y * w + x] = (v & 0xFF) << 16 | (v >> 8 & 0xFF) << 8 | (v >> 16 & 0xFF);
            }
        }
    }
    free(raw);
    free(val);
    if (ham || depth > 8) { p->depth = 24; p->ncolors = 0; }
    snprintf(p->format, sizeof p->format, "ilbm");
    return 0;
}

/* ---------------- GIF ---------------- */

static int load_gif(const uint8_t *d, size_t n, pic_t *p)
{
    if (n < 13) return fail(p, "short GIF");
    int flags = d[10];
    size_t o = 13;
    int gct = flags & 0x80 ? 2 << (flags & 7) : 0;
    if (o + 3u * gct > n) return fail(p, "short GIF");
    for (int i = 0; i < gct; i++) p->pal[i] = (uint32_t)d[o + 3 * i] << 16 | d[o + 3 * i + 1] << 8 | d[o + 3 * i + 2];
    p->ncolors = gct;
    o += 3u * gct;
    p->transparent = -1;
    while (o < n) {
        if (d[o] == 0x21) {                          /* extension */
            if (o + 1 < n && d[o + 1] == 0xF9 && o + 7 < n && (d[o + 3] & 1)) p->transparent = d[o + 6];
            o += 2;
            while (o < n && d[o]) o += d[o] + 1u;
            o++;
            continue;
        }
        if (d[o] != 0x2C || o + 10 > n) return fail(p, "GIF without image");
        int ix = le16(d + o + 1), iy = le16(d + o + 3), iw = le16(d + o + 5), ih = le16(d + o + 7), f = d[o + 9];
        o += 10;
        if (f & 0x80) {
            int lct = 2 << (f & 7);
            if (o + 3u * lct > n) return fail(p, "short GIF");
            for (int i = 0; i < lct; i++) p->pal[i] = (uint32_t)d[o + 3 * i] << 16 | d[o + 3 * i + 1] << 8 | d[o + 3 * i + 2];
            p->ncolors = lct;
            o += 3u * lct;
        }
        int interlaced = f & 0x40;
        int sw = le16(d + 6), sh = le16(d + 8);
        if (sw < ix + iw) sw = ix + iw;
        if (sh < iy + ih) sh = iy + ih;
        p->w = sw; p->h = sh;
        p->pens = calloc((size_t)sw * sh, 1);
        if (o >= n) return fail(p, "short GIF");
        int minbits = d[o++];
        /* gather the sub-blocks */
        size_t cap = n, dl = 0;
        uint8_t *data = malloc(cap);
        while (o < n && d[o]) { size_t l = d[o]; if (o + 1 + l > n) l = n - o - 1; memcpy(data + dl, d + o + 1, l); dl += l; o += l + 1; }
        /* LZW */
        static uint16_t prefix[4096];
        static uint8_t suffix[4096], stack[4097];
        int clear = 1 << minbits, eoi = clear + 1, next = clear + 2, bits = minbits + 1, old = -1;
        uint8_t first = 0;
        size_t bitpos = 0, outpos = 0, total = (size_t)iw * ih;
        uint8_t *pix = calloc(total + 1, 1);
        for (int i = 0; i < clear; i++) { prefix[i] = 0xFFFF; suffix[i] = (uint8_t)i; }
        while (outpos < total && bitpos + (size_t)bits <= dl * 8) {
            int code = 0;
            for (int b = 0; b < bits; b++, bitpos++) if (data[bitpos >> 3] & (1 << (bitpos & 7))) code |= 1 << b;
            if (code == clear) { bits = minbits + 1; next = clear + 2; old = -1; continue; }
            if (code == eoi) break;
            int sp = 0, cur = code;
            if (old < 0) { if (code >= clear) break; pix[outpos++] = (uint8_t)code; first = (uint8_t)code; old = code; continue; }
            if (code >= next) { stack[sp++] = first; cur = old; }
            while (cur >= clear && sp < 4096) { stack[sp++] = suffix[cur]; cur = prefix[cur]; }
            stack[sp++] = (uint8_t)cur;
            first = (uint8_t)cur;
            while (sp && outpos < total) pix[outpos++] = stack[--sp];
            if (next < 4096) { prefix[next] = (uint16_t)old; suffix[next] = first; next++; if (next == 1 << bits && bits < 12) bits++; }
            old = code;
        }
        free(data);
        for (int r = 0, y; r < ih; r++) {
            if (!interlaced) y = r;
            else {
                int g1 = (ih + 7) / 8, g2 = (ih + 3) / 8, g3 = (ih + 1) / 4;
                if (r < g1) y = r * 8;
                else if (r < g1 + g2) y = (r - g1) * 8 + 4;
                else if (r < g1 + g2 + g3) y = (r - g1 - g2) * 4 + 2;
                else y = (r - g1 - g2 - g3) * 2 + 1;
            }
            if (iy + y < sh) memcpy(p->pens + (size_t)(iy + y) * sw + ix, pix + (size_t)r * iw, (size_t)iw);
        }
        free(pix);
        int depth = 1;
        while ((1 << depth) < p->ncolors) depth++;
        p->depth = depth;
        if (!p->ncolors) p->ncolors = 2;
        snprintf(p->format, sizeof p->format, "gif");
        return 0;
    }
    return fail(p, "GIF without image");
}

/* ---------------- BMP ---------------- */

static int load_bmp(const uint8_t *d, size_t n, pic_t *p)
{
    if (n < 54) return fail(p, "short BMP");
    uint32_t off = le32(d + 10), hs = le32(d + 14);
    int w = (int32_t)le32(d + 18), h = (int32_t)le32(d + 22), bpp = le16(d + 28), comp = (int)le32(d + 30);
    int topdown = h < 0;
    if (topdown) h = -h;
    if (w <= 0 || h <= 0 || comp > 3 || (comp && comp != 3 && bpp != 32)) return fail(p, "unsupported BMP");
    p->w = w; p->h = h;
    size_t stride = ((size_t)w * bpp + 31) / 32 * 4;
    if (off + stride * h > n) return fail(p, "short BMP");
    if (bpp <= 8) {
        int nc = (int)le32(d + 46);
        if (!nc) nc = 1 << bpp;
        for (int i = 0; i < nc && i < 256; i++) {
            const uint8_t *q = d + 14 + hs + 4 * i;
            if (q + 4 <= d + n) p->pal[i] = (uint32_t)q[2] << 16 | q[1] << 8 | q[0];
        }
        p->ncolors = nc > 256 ? 256 : nc;
        p->depth = bpp;
        p->pens = malloc((size_t)w * h);
    } else { p->rgb = malloc((size_t)w * h * 4); p->depth = 24; }
    for (int y = 0; y < h; y++) {
        const uint8_t *row = d + off + stride * (size_t)(topdown ? y : h - 1 - y);
        for (int x = 0; x < w; x++) {
            switch (bpp) {
            case 1: p->pens[(size_t)y * w + x] = (row[x >> 3] >> (7 - (x & 7))) & 1; break;
            case 4: p->pens[(size_t)y * w + x] = (row[x >> 1] >> (x & 1 ? 0 : 4)) & 15; break;
            case 8: p->pens[(size_t)y * w + x] = row[x]; break;
            case 16: { uint16_t v = le16(row + 2 * x); p->rgb[(size_t)y * w + x] = (uint32_t)((v >> 10 & 31) * 255 / 31) << 16 | (uint32_t)((v >> 5 & 31) * 255 / 31) << 8 | (uint32_t)((v & 31) * 255 / 31); break; }
            case 24: p->rgb[(size_t)y * w + x] = (uint32_t)row[3 * x + 2] << 16 | row[3 * x + 1] << 8 | row[3 * x]; break;
            case 32: p->rgb[(size_t)y * w + x] = (uint32_t)row[4 * x + 2] << 16 | row[4 * x + 1] << 8 | row[4 * x]; break;
            default: return fail(p, "unsupported BMP depth");
            }
        }
    }
    snprintf(p->format, sizeof p->format, "bmp");
    return 0;
}

/* ---------------- PNG ---------------- */

#ifdef HAVE_PNG
typedef struct { const uint8_t *d; size_t n, o; } pngsrc_t;
static void png_rd(png_structp ps, png_bytep out, png_size_t len)
{
    pngsrc_t *s = png_get_io_ptr(ps);
    if (s->o + len > s->n) png_error(ps, "short PNG");
    memcpy(out, s->d + s->o, len);
    s->o += len;
}

static int load_png(const uint8_t *d, size_t n, pic_t *p)
{
    png_structp ps = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop pi = ps ? png_create_info_struct(ps) : NULL;
    if (!pi) return fail(p, "libpng");
    pngsrc_t src = { d, n, 0 };
    png_bytep *rows = NULL;
    if (setjmp(png_jmpbuf(ps))) { png_destroy_read_struct(&ps, &pi, NULL); free(rows); return fail(p, "bad PNG"); }
    png_set_read_fn(ps, &src, png_rd);
    png_read_info(ps, pi);
    int w = (int)png_get_image_width(ps, pi), h = (int)png_get_image_height(ps, pi);
    int ct = png_get_color_type(ps, pi), bd = png_get_bit_depth(ps, pi);
    p->w = w; p->h = h;
    p->transparent = -1;
    if (bd == 16) png_set_strip_16(ps);
    int indexed = ct == PNG_COLOR_TYPE_PALETTE;
    if (indexed) {
        png_colorp pal; int np = 0;
        png_get_PLTE(ps, pi, &pal, &np);
        for (int i = 0; i < np && i < 256; i++) p->pal[i] = (uint32_t)pal[i].red << 16 | pal[i].green << 8 | pal[i].blue;
        p->ncolors = np;
        if (bd < 8) png_set_packing(ps);
        p->depth = bd;
    } else {
        if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(ps);
        if (bd < 8) png_set_expand(ps);
        png_set_strip_alpha(ps);
        p->depth = 24;
    }
    png_read_update_info(ps, pi);
    size_t rb = png_get_rowbytes(ps, pi);
    uint8_t *buf = malloc(rb * h);
    rows = malloc(sizeof *rows * h);
    for (int y = 0; y < h; y++) rows[y] = buf + rb * y;
    png_read_image(ps, rows);
    png_destroy_read_struct(&ps, &pi, NULL);
    free(rows);
    if (indexed) {
        p->pens = malloc((size_t)w * h);
        for (int y = 0; y < h; y++) memcpy(p->pens + (size_t)y * w, buf + rb * y, (size_t)w);
    } else {
        p->rgb = malloc((size_t)w * h * 4);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                const uint8_t *q = buf + rb * y + 3 * x;
                p->rgb[(size_t)y * w + x] = (uint32_t)q[0] << 16 | q[1] << 8 | q[2];
            }
    }
    free(buf);
    snprintf(p->format, sizeof p->format, "png");
    return 0;
}
#endif

int pic_load(const uint8_t *d, size_t n, pic_t *p)
{
    memset(p, 0, sizeof *p);
    p->transparent = -1;
    p->xaspect = p->yaspect = 1;
    if (n >= 12 && !memcmp(d, "FORM", 4) && !memcmp(d + 8, "ILBM", 4)) return load_ilbm(d, n, p);
    if (n >= 6 && !memcmp(d, "GIF8", 4)) return load_gif(d, n, p);
    if (n >= 2 && d[0] == 'B' && d[1] == 'M') return load_bmp(d, n, p);
#ifdef HAVE_PNG
    if (n >= 8 && !memcmp(d, "\x89PNG", 4)) return load_png(d, n, p);
#endif
    return fail(p, "not a picture");
}

int pic_sniff(const uint8_t *d, size_t n)
{
    if (n >= 12 && !memcmp(d, "FORM", 4) && !memcmp(d + 8, "ILBM", 4)) return 1;
    if (n >= 6 && !memcmp(d, "GIF8", 4)) return 1;
    if (n >= 14 && d[0] == 'B' && d[1] == 'M') return 1;
#ifdef HAVE_PNG
    if (n >= 8 && !memcmp(d, "\x89PNG", 4)) return 1;
#endif
    return 0;
}

/* ---------------- sounds ---------------- */

static int sfail(snd_t *s, const char *m) { snprintf(s->err, sizeof s->err, "%s", m); snd_free(s); return -1; }

static int load_8svx(const uint8_t *d, size_t n, snd_t *s)
{
    uint32_t len;
    const uint8_t *vhdr = iff_chunk(d, n, "VHDR", &len);
    if (!vhdr || len < 20) return sfail(s, "8SVX without VHDR");
    s->rate = be16(vhdr + 12);
    s->oneshot = be32(vhdr);
    s->repeat = be32(vhdr + 4);
    int comp = vhdr[15];
    uint32_t vol = be32(vhdr + 16);
    s->volume = vol >= 0x10000 ? 64 : (int)(vol * 64 / 0x10000);
    const uint8_t *chan = iff_chunk(d, n, "CHAN", &len);
    s->channels = chan && len >= 4 && be32(chan) == 6 ? 2 : 1;
    const uint8_t *body = iff_chunk(d, n, "BODY", &len);
    if (!body) return sfail(s, "8SVX without BODY");
    s->bits = 8;
    if (comp == 1) {                                 /* Fibonacci delta: 2 samples per byte */
        static const int8_t fib[16] = { -34, -21, -13, -8, -5, -3, -2, -1, 0, 1, 2, 3, 5, 8, 13, 21 };
        if (len < 2) return sfail(s, "short BODY");
        uint32_t m = (len - 2) * 2;
        int8_t *o = malloc(m ? m : 1);
        int8_t x = (int8_t)body[1];
        for (uint32_t i = 0; i < m; i++) {
            uint8_t b = body[2 + i / 2];
            x = (int8_t)(x + fib[i & 1 ? b & 15 : b >> 4]);
            o[i] = x;
        }
        s->data = o;
        s->bytes = m;
    } else if (comp == 0) {
        s->data = malloc(len ? len : 1);
        memcpy(s->data, body, len);
        s->bytes = len;
    } else return sfail(s, "unknown 8SVX compression");
    if (s->channels == 2) {                           /* left block, then right block: interleave */
        uint32_t half = (uint32_t)s->bytes / 2;
        int8_t *o = malloc(half ? (size_t)half * 2 : 1), *in = s->data;
        for (uint32_t i = 0; i < half; i++) { o[2 * i] = in[i]; o[2 * i + 1] = in[half + i]; }
        free(s->data);
        s->data = o;
        s->bytes = half * 2;
    }
    s->frames = s->bytes / (size_t)s->channels;
    snprintf(s->format, sizeof s->format, "8svx");
    return 0;
}

static int load_wav(const uint8_t *d, size_t n, snd_t *s)
{
    const uint8_t *fmt = NULL, *data = NULL;
    uint32_t dlen = 0;
    for (size_t o = 12; o + 8 <= n;) {
        uint32_t l = le32(d + o + 4);
        if (!memcmp(d + o, "fmt ", 4) && l >= 16) fmt = d + o + 8;
        if (!memcmp(d + o, "data", 4)) { data = d + o + 8; dlen = l > n - o - 8 ? (uint32_t)(n - o - 8) : l; }
        o += 8 + l + (l & 1);
    }
    if (!fmt || !data) return sfail(s, "WAV without fmt/data");
    if (le16(fmt) != 1) return sfail(s, "WAV not PCM");
    s->channels = le16(fmt + 2);
    s->rate = (int)le32(fmt + 4);
    s->bits = le16(fmt + 14);
    s->volume = 64;
    if ((s->bits != 8 && s->bits != 16) || s->channels < 1 || s->channels > 2) return sfail(s, "unsupported WAV");
    int fs = s->channels * s->bits / 8;
    s->frames = dlen / (uint32_t)fs;
    s->bytes = s->frames * (size_t)fs;
    s->data = malloc(s->bytes ? s->bytes : 1);
    if (s->bits == 8) { uint8_t *o = (uint8_t *)s->data; for (size_t i = 0; i < s->bytes; i++) o[i] = (uint8_t)(data[i] ^ 0x80); }
    else { uint8_t *o = (uint8_t *)s->data; for (size_t i = 0; i < s->bytes; i += 2) { o[i] = data[i + 1]; o[i + 1] = data[i]; } } /* big-endian */
    snprintf(s->format, sizeof s->format, "wave");
    return 0;
}

int snd_load(const uint8_t *d, size_t n, snd_t *s)
{
    memset(s, 0, sizeof *s);
    if (n >= 12 && !memcmp(d, "FORM", 4) && !memcmp(d + 8, "8SVX", 4)) return load_8svx(d, n, s);
    if (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4)) return load_wav(d, n, s);
    return sfail(s, "not a sound");
}

int snd_sniff(const uint8_t *d, size_t n)
{
    return (n >= 12 && !memcmp(d, "FORM", 4) && !memcmp(d + 8, "8SVX", 4)) ||
           (n >= 12 && !memcmp(d, "RIFF", 4) && !memcmp(d + 8, "WAVE", 4));
}
