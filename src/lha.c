/* LhA archives (.lha/.lzh), read only: the members of an archive held in
 * memory, and the bytes of one member. Header levels 0, 1 and 2, methods
 * -lh0- (stored) and -lh5-/-lh6-/-lh7- (LZSS with static Huffman blocks,
 * 8/32/64 KB window), the ones Amiga LhA writes. Used to read icon sets
 * straight from the archives they come in on Aminet. */
#include "lha.h"
#include <stdlib.h>
#include <string.h>

static uint32_t le16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return le16(p) | le16(p + 2) << 16; }

/* path separators: '/', '\' and the 0xFF of level 1/2 directory headers */
static char *norm_name(const uint8_t *s, size_t n)
{
    char *r = malloc(n + 1);
    for (size_t i = 0; i < n; i++) r[i] = s[i] == 0xFF || s[i] == '\\' ? '/' : (char)s[i];
    r[n] = 0;
    return r;
}

static char *join(char *dir, char *name)
{
    if (!dir || !*dir) { free(dir); return name; }
    size_t a = strlen(dir), b = strlen(name);
    char *r = malloc(a + b + 2);
    memcpy(r, dir, a);
    if (r[a - 1] != '/') r[a++] = '/';
    memcpy(r + a, name, b + 1);
    free(dir); free(name);
    return r;
}

int lha_index(const uint8_t *b, size_t len, lha_entry_t **out)
{
    size_t p = 0;
    int n = 0, cap = 0;
    lha_entry_t *e = NULL;
    while (p + 22 <= len && b[p]) {
        int level = b[p + 20];
        uint32_t packed = le32(b + p + 7), orig = le32(b + p + 11);
        char method[6];
        memcpy(method, b + p + 2, 5);
        method[5] = 0;
        if (method[0] != '-' || method[4] != '-') break;
        char *name = NULL, *dir = NULL;
        size_t data;
        int has_crc = 0;
        uint16_t crc = 0;
        if (level == 0 || level == 1) {
            size_t hs = b[p] + 2u, nl = b[p + 21];
            if (p + hs > len || 22 + nl > hs) break;
            name = norm_name(b + p + 22, nl);
            if (22 + nl + 2 <= hs) { has_crc = 1; crc = (uint16_t)le16(b + p + 22 + nl); }
            data = p + hs;
            if (level == 1) {                           /* extended headers count in the packed size */
                size_t x = p + hs - 2;
                uint32_t next = le16(b + x);
                size_t q = p + hs;
                while (next && q + next <= len) {
                    uint8_t t = b[q];
                    if (t == 1) { free(name); name = norm_name(b + q + 1, next - 3); }
                    else if (t == 2) { free(dir); dir = norm_name(b + q + 1, next - 3); }
                    packed -= next;
                    q += next;
                    next = le16(b + q - 2);
                }
                data = q;
            }
        } else if (level == 2) {
            size_t hs = le16(b + p);
            if (p + hs > len || hs < 26) break;
            has_crc = 1; crc = (uint16_t)le16(b + p + 21);
            size_t q = p + 24;
            uint32_t next = le16(b + q);
            q += 2;
            while (next && q + next <= p + hs) {
                uint8_t t = b[q];
                if (t == 1) { free(name); name = norm_name(b + q + 1, next - 3); }
                else if (t == 2) { free(dir); dir = norm_name(b + q + 1, next - 3); }
                q += next;
                next = le16(b + q - 2);
            }
            data = p + hs;
        } else break;
        if (!name) name = norm_name((const uint8_t *)"", 0);
        name = join(dir, name);
        if (data + packed > len) { free(name); break; }
        size_t nl = strlen(name);
        if (strcmp(method, "-lhd-") && nl && name[nl - 1] != '/') {   /* level 0 marks directories with a '/' */
            if (n == cap) { cap = cap ? cap * 2 : 64; e = realloc(e, sizeof *e * (size_t)cap); }
            e[n].name = name;
            e[n].off = (uint32_t)data; e[n].packed = packed; e[n].orig = orig;
            memcpy(e[n].method, method, 6);
            e[n].has_crc = has_crc; e[n].crc = crc;
            n++;
        } else free(name);
        p = data + packed;
    }
    *out = e;
    return n;
}

void lha_free_index(lha_entry_t *e, int n)
{
    for (int i = 0; i < n; i++) free(e[i].name);
    free(e);
}

/* --- -lh5-/-lh6-/-lh7- --- */

#define NC 510                       /* 256 literals + match lengths 3..256 */
#define NT 19
#define NPMAX 18

typedef struct {
    const uint8_t *s;
    size_t n, pos;
    uint32_t buf;
    int bits;
} bits_t;

static uint32_t peek(bits_t *b, int k)
{
    while (b->bits < k) {
        b->buf = b->buf << 8 | (b->pos < b->n ? b->s[b->pos] : 0);
        b->pos++;
        b->bits += 8;
    }
    return (b->buf >> (b->bits - k)) & ((1u << k) - 1);
}
static void skip(bits_t *b, int k) { b->bits -= k; }
static uint32_t get(bits_t *b, int k) { if (!k) return 0; uint32_t v = peek(b, k); skip(b, k); return v; }

/* a canonical Huffman code (shorter codes first, then by symbol) */
typedef struct { int single; uint16_t count[17], sym[NC]; } huff_t;

static int huff_make(huff_t *h, const uint8_t *len, int n)
{
    int off[17];
    memset(h->count, 0, sizeof h->count);
    h->single = -1;
    for (int i = 0; i < n; i++) if (len[i] > 16) return 0; else h->count[len[i]]++;
    h->count[0] = 0;
    off[1] = 0;
    for (int l = 1; l < 16; l++) off[l + 1] = off[l] + h->count[l];
    for (int i = 0; i < n; i++) if (len[i]) h->sym[off[len[i]]++] = (uint16_t)i;
    return 1;
}

static int huff_get(bits_t *b, const huff_t *h)
{
    if (h->single >= 0) return h->single;
    int code = 0, first = 0, index = 0;
    for (int l = 1; l <= 16; l++) {
        code |= (int)get(b, 1);
        int c = h->count[l];
        if (code - c < first) return h->sym[index + (code - first)];
        index += c;
        first = (first + c) << 1;
        code <<= 1;
    }
    return -1;
}

static int read_pt(bits_t *b, huff_t *h, int nn, int nbit, int special)
{
    uint8_t len[NPMAX + NT] = { 0 };
    int n = (int)get(b, nbit);
    if (n == 0) { h->single = (int)get(b, nbit); return 1; }
    if (n > nn) return 0;
    for (int i = 0; i < n; ) {
        int c = (int)peek(b, 3);
        if (c == 7) {                                    /* 7, then one more for each further 1 bit */
            skip(b, 3);
            while (get(b, 1)) if (++c > 16) return 0;
        } else skip(b, 3);
        len[i++] = (uint8_t)c;
        if (i == special) {
            int z = (int)get(b, 2);
            while (z-- > 0 && i < nn) len[i++] = 0;
        }
    }
    if (!huff_make(h, len, nn)) return 0;
    h->single = -1;
    return 1;
}

static int read_c(bits_t *b, huff_t *c, const huff_t *pt)
{
    uint8_t len[NC] = { 0 };
    int n = (int)get(b, 9);
    if (n == 0) { c->single = (int)get(b, 9); return 1; }
    if (n > NC) return 0;
    for (int i = 0; i < n; ) {
        int k = huff_get(b, pt);
        if (k < 0) return 0;
        if (k <= 2) {
            int z = k == 0 ? 1 : k == 1 ? (int)get(b, 4) + 3 : (int)get(b, 9) + 20;
            while (z-- > 0 && i < NC) len[i++] = 0;
        } else len[i++] = (uint8_t)(k - 2);
    }
    if (!huff_make(c, len, NC)) return 0;
    c->single = -1;
    return 1;
}

static int unlzh(const uint8_t *src, size_t n, uint8_t *out, size_t olen, int dicbit)
{
    bits_t b = { src, n, 0, 0, 0 };
    huff_t ct, pt, ptab;
    int np = dicbit + 1, pbit = dicbit == 13 ? 4 : 5;
    size_t o = 0;
    uint32_t block = 0;
    while (o < olen) {
        if (!block) {
            block = get(&b, 16);
            if (!block || !read_pt(&b, &pt, NT, 5, 3) || !read_c(&b, &ct, &pt) || !read_pt(&b, &ptab, np, pbit, -1)) return 0;
            if (b.pos > n + 4) return 0;
        }
        block--;
        int c = huff_get(&b, &ct);
        if (c < 0) return 0;
        if (c < 256) { out[o++] = (uint8_t)c; continue; }
        int mlen = c - 253, j = huff_get(&b, &ptab);
        if (j < 0) return 0;
        uint32_t dist = j ? (1u << (j - 1)) + get(&b, j - 1) : 0;
        if (dist + 1 > o) return 0;
        for (int k = 0; k < mlen && o < olen; k++, o++) out[o] = out[o - dist - 1];
    }
    return 1;
}

uint8_t *lha_extract(const uint8_t *arc, const lha_entry_t *e)
{
    uint8_t *out = malloc(e->orig ? e->orig : 1);
    if (!out) return NULL;
    int ok = 0;
    if (!strcmp(e->method, "-lh0-")) { if (e->packed >= e->orig) { memcpy(out, arc + e->off, e->orig); ok = 1; } }
    else if (!strcmp(e->method, "-lh5-")) ok = unlzh(arc + e->off, e->packed, out, e->orig, 13);
    else if (!strcmp(e->method, "-lh6-")) ok = unlzh(arc + e->off, e->packed, out, e->orig, 15);
    else if (!strcmp(e->method, "-lh7-")) ok = unlzh(arc + e->off, e->packed, out, e->orig, 16);
    if (ok && e->has_crc) {                         /* CRC-16 (polynomial 0xA001, reflected) */
        uint32_t c = 0;
        for (uint32_t i = 0; i < e->orig; i++) {
            c ^= out[i];
            for (int k = 0; k < 8; k++) c = c & 1 ? c >> 1 ^ 0xA001 : c >> 1;
        }
        ok = c == e->crc;
    }
    if (!ok) { free(out); return NULL; }
    return out;
}
