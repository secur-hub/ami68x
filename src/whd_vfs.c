/* WHDLoad: Data= as an archive (LhA or Zip), as WHDLoad's own VFS.
 *
 * The archive is unpacked once, when the Slave starts, into a directory of
 * the host's temp space, which becomes the data directory; it is removed
 * when ami68x ends. The data is read-only, as in WHDLoad: a file written
 * without SavePath fails with ERROR_DISK_WRITE_PROTECTED (whd_files.c).
 * LhA members come from lha.c; Zip members are stored or deflated, the
 * deflate decoder below follows RFC 1951. */
#include "whd.h"
#include "lha.h"
#include "util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <errno.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

/* ---- deflate (RFC 1951) ---- */

typedef struct {
    const uint8_t *in;
    size_t n, pos;
    uint32_t bitbuf, nbits;
    uint8_t *out;
    size_t osize, opos;
    int err;
} inf_t;

static uint32_t getbits(inf_t *s, uint32_t k)
{
    while (s->nbits < k) {
        if (s->pos >= s->n) { s->err = 1; return 0; }
        s->bitbuf |= (uint32_t)s->in[s->pos++] << s->nbits;
        s->nbits += 8;
    }
    uint32_t v = s->bitbuf & ((1u << k) - 1);
    s->bitbuf >>= k;
    s->nbits -= k;
    return v;
}

/* a canonical Huffman code: how many codes of each length, and the symbols
   in code order */
typedef struct { uint16_t count[16], sym[320]; } huff_t;

static int huff_build(huff_t *h, const uint8_t *len, int n)
{
    memset(h->count, 0, sizeof h->count);
    for (int i = 0; i < n; i++) h->count[len[i]]++;
    h->count[0] = 0;
    int left = 1;
    for (int l = 1; l < 16; l++) {
        left = left * 2 - h->count[l];
        if (left < 0) return -1;                   /* more codes than the lengths allow */
    }
    uint16_t offs[16];
    offs[1] = 0;
    for (int l = 1; l < 15; l++) offs[l + 1] = (uint16_t)(offs[l] + h->count[l]);
    for (int i = 0; i < n; i++) if (len[i]) h->sym[offs[len[i]]++] = (uint16_t)i;
    return left;                                   /* > 0: incomplete (allowed for one code) */
}

static int huff_decode(inf_t *s, const huff_t *h)
{
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= (int)getbits(s, 1);
        int cnt = h->count[l];
        if (code - first < cnt) return h->sym[index + code - first];
        index += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    s->err = 1;
    return -1;
}

static const uint16_t len_base[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                                       35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const uint8_t len_extra[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                                       3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const uint16_t dist_base[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385,
                                        513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
static const uint8_t dist_extra[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7,
                                        8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

static int inflate_codes(inf_t *s, const huff_t *lit, const huff_t *dist)
{
    for (;;) {
        int sym = huff_decode(s, lit);
        if (s->err) return -1;
        if (sym < 256) {
            if (s->opos >= s->osize) return -1;
            s->out[s->opos++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 0;
        } else {
            sym -= 257;
            if (sym >= 29) return -1;
            size_t len = len_base[sym] + getbits(s, len_extra[sym]);
            int ds = huff_decode(s, dist);
            if (s->err || ds < 0 || ds >= 30) return -1;
            size_t d = dist_base[ds] + getbits(s, dist_extra[ds]);
            if (s->err || d > s->opos || s->opos + len > s->osize) return -1;
            for (size_t i = 0; i < len; i++, s->opos++) s->out[s->opos] = s->out[s->opos - d];
        }
    }
}

static int inflate_raw(const uint8_t *in, size_t n, uint8_t *out, size_t osize);

/* a .gz file (RFC 1952) unpacked, or NULL (unix_hw.c: NetBSD's kernels) */
uint8_t *gunzip(const uint8_t *in, size_t n, size_t *len)
{
    if (n < 20 || in[0] != 0x1F || in[1] != 0x8B || in[2] != 8) return NULL;
    size_t p = 10;
    int f = in[3];
    if (f & 4) p += 2 + (size_t)(in[p] | in[p + 1] << 8);
    for (int k = 8; k <= 16; k <<= 1)                   /* the name, the comment */
        if (f & k) { while (p < n && in[p]) p++; p++; }
    if (f & 2) p += 2;
    if (p + 8 >= n) return NULL;
    size_t l = in[n - 4] | (size_t)in[n - 3] << 8 | (size_t)in[n - 2] << 16 | (size_t)in[n - 1] << 24;
    if (!l || l > 256u << 20) return NULL;
    uint8_t *out = malloc(l);
    if (out && inflate_raw(in + p, n - p - 8, out, l)) { free(out); out = NULL; }
    *len = l;
    return out;
}

static int inflate_raw(const uint8_t *in, size_t n, uint8_t *out, size_t osize)
{
    inf_t s = { in, n, 0, 0, 0, out, osize, 0, 0 };
    huff_t lit, dist;
    int last;
    do {
        last = (int)getbits(&s, 1);
        uint32_t type = getbits(&s, 2);
        if (s.err) return -1;
        if (type == 0) {                           /* stored */
            s.bitbuf = 0;
            s.nbits = 0;
            if (s.pos + 4 > s.n) return -1;
            uint32_t len = in[s.pos] | in[s.pos + 1] << 8, nlen = in[s.pos + 2] | in[s.pos + 3] << 8;
            s.pos += 4;
            if (len != (~nlen & 0xFFFF) || s.pos + len > s.n || s.opos + len > s.osize) return -1;
            memcpy(out + s.opos, in + s.pos, len);
            s.pos += len;
            s.opos += len;
        } else if (type == 1) {                    /* fixed codes */
            uint8_t l[288];
            for (int i = 0; i < 288; i++) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            huff_build(&lit, l, 288);
            for (int i = 0; i < 30; i++) l[i] = 5;
            huff_build(&dist, l, 30);
            if (inflate_codes(&s, &lit, &dist)) return -1;
        } else if (type == 2) {                    /* dynamic codes */
            static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
            uint32_t nlit = getbits(&s, 5) + 257, ndist = getbits(&s, 5) + 1, ncode = getbits(&s, 4) + 4;
            if (s.err || nlit > 286 || ndist > 30) return -1;
            uint8_t l[320] = { 0 };
            for (uint32_t i = 0; i < ncode; i++) l[order[i]] = (uint8_t)getbits(&s, 3);
            huff_t lens;
            if (s.err || huff_build(&lens, l, 19) != 0) return -1;
            uint32_t i = 0;
            while (i < nlit + ndist) {
                int sym = huff_decode(&s, &lens);
                if (s.err || sym < 0) return -1;
                if (sym < 16) { l[i++] = (uint8_t)sym; continue; }
                uint8_t v = 0;
                uint32_t rep;
                if (sym == 16) { if (!i) return -1; v = l[i - 1]; rep = 3 + getbits(&s, 2); }
                else if (sym == 17) rep = 3 + getbits(&s, 3);
                else rep = 11 + getbits(&s, 7);
                if (s.err || i + rep > nlit + ndist) return -1;
                while (rep--) l[i++] = v;
            }
            if (!l[256]) return -1;                /* no end-of-block code */
            int r1 = huff_build(&lit, l, (int)nlit), r2 = huff_build(&dist, l + nlit, (int)ndist);
            int used1 = 0, used2 = 0;                /* an incomplete code: only one of one bit */
            for (uint32_t k = 0; k < nlit; k++) used1 += l[k] != 0;
            for (uint32_t k = 0; k < ndist; k++) used2 += l[nlit + k] != 0;
            if (r1 < 0 || (r1 > 0 && used1 != 1)) return -1;
            if (r2 < 0 || (r2 > 0 && used2 != 1)) return -1;
            if (inflate_codes(&s, &lit, &dist)) return -1;
        } else return -1;
    } while (!last);
    return s.opos == osize ? 0 : -1;
}

static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

/* ---- writing the members ---- */

static int safe_name(char *n)
{
    for (char *p = n; *p; p++) if (*p == '\\') *p = '/';
    if (n[0] == '/' || strchr(n, ':')) return 0;
    for (char *p = n; p;) {                        /* no ".." component */
        if (p[0] == '.' && p[1] == '.' && (p[2] == '/' || !p[2])) return 0;
        p = strchr(p, '/');
        if (p) p++;
    }
    return 1;
}

static int put_member(const char *root, char *name, const uint8_t *data, size_t n, int dir)
{
    if (!safe_name(name)) return 0;               /* skipped, as nothing outside the root is written */
    char path[8192];
    snprintf(path, sizeof path, "%s/%s", root, name);
    size_t rl = strlen(root);
    for (char *p = path + rl + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(path, 0755); *p = '/'; }
    if (dir) {
        size_t l = strlen(path);
        if (l && path[l - 1] == '/') path[l - 1] = 0;
        mkdir(path, 0755);
        return 0;
    }
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t w = n ? fwrite(data, 1, n, f) : 0;
    return fclose(f) == 0 && w == n ? 0 : -1;
}

static uint32_t le16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int unzip(const uint8_t *z, size_t len, const char *root, char *err, size_t en)
{
    size_t e = len >= 22 ? len - 22 : 0;
    for (;; e--) {                                 /* the end of central directory record */
        if (len >= 22 && le32(z + e) == 0x06054b50) break;
        if (!e || len - e > 22 + 65535) { snprintf(err, en, "not a Zip archive"); return -1; }
    }
    uint32_t count = le16(z + e + 10), cd = le32(z + e + 16);
    size_t p = cd;
    for (uint32_t k = 0; k < count; k++) {
        if (p + 46 > len || le32(z + p) != 0x02014b50) { snprintf(err, en, "damaged Zip directory"); return -1; }
        uint32_t method = le16(z + p + 10), crc = le32(z + p + 16), csize = le32(z + p + 20), usize = le32(z + p + 24);
        uint32_t nl = le16(z + p + 28), xl = le16(z + p + 30), cl = le16(z + p + 32), lho = le32(z + p + 42);
        if (p + 46 + nl > len) { snprintf(err, en, "damaged Zip directory"); return -1; }
        char *name = malloc(nl + 1);
        memcpy(name, z + p + 46, nl);
        name[nl] = 0;
        p += 46 + nl + xl + cl;
        int dir = nl && name[nl - 1] == '/';
        if (lho + 30 > len || le32(z + lho) != 0x04034b50) { snprintf(err, en, "%s: damaged Zip entry", name); free(name); return -1; }
        size_t data = lho + 30 + le16(z + lho + 26) + le16(z + lho + 28);
        if (dir) { put_member(root, name, NULL, 0, 1); free(name); continue; }
        if (data + csize > len || usize > (256u << 20)) { snprintf(err, en, "%s: damaged Zip entry", name); free(name); return -1; }
        uint8_t *out = malloc(usize ? usize : 1);
        int bad = !out;
        if (!bad && method == 0) { if (csize != usize) bad = 1; else memcpy(out, z + data, usize); }
        else if (!bad && method == 8) bad = inflate_raw(z + data, csize, out, usize) != 0;
        else if (!bad) { snprintf(err, en, "%s: Zip method %u (only stored and deflated)", name, method); free(out); free(name); return -1; }
        if (!bad && crc32(out, usize) != crc) bad = 1;
        if (bad) { snprintf(err, en, "%s: damaged data (Zip)", name); free(out); free(name); return -1; }
        if (put_member(root, name, out, usize, 0)) { snprintf(err, en, "%s: %s", name, strerror(errno)); free(out); free(name); return -1; }
        free(out);
        free(name);
    }
    return 0;
}

static int unlha(const uint8_t *a, size_t len, const char *root, char *err, size_t en)
{
    lha_entry_t *e;
    int n = lha_index(a, len, &e);
    if (n <= 0) { snprintf(err, en, "not an LhA archive, or an empty one"); return -1; }
    int r = 0;
    for (int i = 0; i < n && !r; i++) {
        uint8_t *d = lha_extract(a, &e[i]);
        if (!d) { snprintf(err, en, "%s: damaged data or method %s (LhA)", e[i].name, e[i].method); r = -1; break; }
        if (put_member(root, e[i].name, d, e[i].orig, 0)) { snprintf(err, en, "%s: %s", e[i].name, strerror(errno)); r = -1; }
        free(d);
    }
    lha_free_index(e, n);
    return r;
}

/* ---- the temp directory ---- */

static char vfs_root[4096];

static void vfs_cleanup(void) { if (*vfs_root) host_rm_tree(vfs_root); }

int whd_vfs_is_archive(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

int whd_vfs_open(const char *path, char *dir, size_t dn)
{
    int it = g_whd.it;
    char err[512] = "";
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "ami68x: WHDLoad: %s: %s\n", path, strerror(errno)); return -1; }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *a = len > 0 ? malloc((size_t)len) : NULL;
    size_t got = a ? fread(a, 1, (size_t)len, f) : 0;
    fclose(f);
    if (!a || got != (size_t)len) { free(a); fprintf(stderr, "ami68x: WHDLoad: %s: cannot read\n", path); return -1; }

    const char *td = getenv("TMPDIR");
    static unsigned seq;
    for (int k = 0; k < 1000; k++) {
        snprintf(vfs_root, sizeof vfs_root, "%s/ami68x-whd-data-%ld-%u", td && *td ? td : "/tmp", (long)getpid(), seq++);
        if (mkdir(vfs_root, 0700) == 0) break;
        if (errno != EEXIST) { *vfs_root = 0; break; }
    }
    if (!*vfs_root) { free(a); fprintf(stderr, "ami68x: WHDLoad: no temp directory for %s\n", path); return -1; }
    atexit(vfs_cleanup);

    int zip = len >= 4 && le32(a) == 0x04034b50, lha = len >= 7 && a[2] == '-' && a[3] == 'l' && a[6] == '-';
    int r = zip ? unzip(a, (size_t)len, vfs_root, err, sizeof err)
          : lha ? unlha(a, (size_t)len, vfs_root, err, sizeof err)
          : (snprintf(err, sizeof err, it ? "non è un archivio LhA né Zip" : "not an LhA or Zip archive"), -1);
    free(a);
    if (r) {
        fprintf(stderr, it ? "ami68x: WHDLoad: Data=%s: %s\n" : "ami68x: WHDLoad: Data=%s: %s\n", path, err);
        return -1;
    }
    snprintf(dir, dn, "%s", vfs_root);
    return 0;
}
