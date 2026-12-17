/* Amiga cruncher formats for WHDLoad's resload_Decrunch: RNC1 (old and new
 * format), RNC2, Imploder (IMP!, ATN!), TPWM and Crunch-Mania (CrM!, CrM2,
 * Crm!, Crm2: LZ or LZH, plain or "sampled" with delta coding).
 *
 * The decoding follows ancient, Teemu Suutari's library of Amiga
 * decompressors (https://github.com/temisu/ancient), ported to C:
 *
 *   Copyright (c) 2017-2026, Teemu Suutari
 *   All rights reserved.
 *
 *   Redistribution and use in source and binary forms, with or without
 *   modification, are permitted provided that the following conditions are met:
 *
 *   * Redistributions of source code must retain the above copyright notice, this
 *     list of conditions and the following disclaimer.
 *
 *   * Redistributions in binary form must reproduce the above copyright notice,
 *     this list of conditions and the following disclaimer in the documentation
 *     and/or other materials provided with the distribution.
 *
 *   THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
 *   AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 *   IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
 *   DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
 *   FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 *   DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
 *   SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *   CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
 *   OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 *   OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 *
 * As WHDLoad does, every format is checked where it can be: the CRCs of RNC
 * (packed and unpacked data), Imploder's checksum, and for all of them that
 * the stream ends exactly at the unpacked size. */

#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#include "decrunch.h"

#define MAXRAW (64u << 20)

typedef struct huff huff_t;

typedef struct {
    jmp_buf jb;
    const char *why;
    uint8_t *out;              /* freed on an error */
    huff_t *h[8];              /* all freed at the end, error or not */
    int nh;
} dctx_t;

#define FAIL(x, msg) do { (x)->why = (msg); longjmp((x)->jb, 1); } while (0)

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint32_t be16(const uint8_t *p) { return (uint32_t)p[0] << 8 | p[1]; }

static uint32_t crc16(const uint8_t *p, size_t n)   /* CRC-16/ARC, as RNC and resload_CRC16 */
{
    uint32_t crc = 0;
    while (n--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = crc & 1 ? (crc >> 1) ^ 0xA001 : crc >> 1;
    }
    return crc;
}

/* --- input: bytes forward or backward; Imploder reads its first 12 bytes
 * from the header copy at the end of the stream --- */

typedef struct {
    dctx_t *x;
    const uint8_t *b;
    size_t cur, end;           /* backward: cur goes down to end */
    int back, overrun, imp;
    size_t ref;
} ins_t;

static uint8_t in_byte(ins_t *s)
{
    if (!s->back) {
        if (s->cur >= s->end) {
            if (s->overrun) { s->overrun--; return 0; }
            FAIL(s->x, "packed data too short");
        }
        return s->b[s->cur++];
    }
    if (s->cur <= s->end) FAIL(s->x, "packed data too short");
    size_t i = --s->cur;
    if (s->imp && i < 12) i = i < 4 ? s->ref + i + 8 : i < 8 ? s->ref + i : s->ref + i - 8;
    return s->b[i];
}

/* --- bits: MSB or LSB first, from bytes or little-endian words --- */

typedef struct {
    ins_t *s;
    uint32_t buf;
    int len, lsb, le16;
} bits_t;

static uint32_t fetch(bits_t *r)
{
    if (r->le16) {
        uint32_t b0 = in_byte(r->s), b1 = in_byte(r->s);
        r->len = 16;
        return b1 << 8 | b0;
    }
    r->len = 8;
    return in_byte(r->s);
}

static uint32_t rbits(bits_t *r, int count)
{
    uint32_t ret = 0;
    int pos = 0;
    while (count) {
        if (!r->len) r->buf = fetch(r);
        int m = count < r->len ? count : r->len;
        uint32_t mask = (1u << m) - 1;               /* m <= 16 */
        r->len -= m;
        if (r->lsb) {
            ret |= (r->buf & mask) << pos;
            r->buf >>= m;
            pos += m;
        } else ret = ret << m | ((r->buf >> r->len) & mask);
        count -= m;
    }
    return ret;
}

static uint32_t rbit(bits_t *r) { return rbits(r, 1); }

/* the anchor bit of RNC (old) and Imploder: the bits above the lowest set one */
static void anchor(bits_t *r, uint8_t b)
{
    for (int i = 0; i < 7; i++)
        if (b & (1 << i)) { r->buf = b >> (i + 1); r->len = 7 - i; return; }
}

/* --- output: forward or backward, LZ copies --- */

typedef struct {
    dctx_t *x;
    uint8_t *b;
    size_t start, cur, end;
    int back;
} outs_t;

static int out_eof(const outs_t *o) { return o->back ? o->cur == o->start : o->cur == o->end; }

static void out_byte(outs_t *o, uint8_t v)
{
    if (o->back) {
        if (o->cur <= o->start) FAIL(o->x, "unpacked data too long");
        o->b[--o->cur] = v;
    } else {
        if (o->cur >= o->end) FAIL(o->x, "unpacked data too long");
        o->b[o->cur++] = v;
    }
}

static void out_copy(outs_t *o, size_t dist, size_t count)
{
    if (!dist) FAIL(o->x, "bad match distance");
    if (o->back) {
        if (o->start + count > o->cur || o->cur + dist > o->end) FAIL(o->x, "bad match");
        for (size_t i = 0; i < count; i++, o->cur--) o->b[o->cur - 1] = o->b[o->cur + dist - 1];
    } else {
        if (o->cur + count > o->end || o->start + dist > o->cur) FAIL(o->x, "bad match");
        for (size_t i = 0; i < count; i++, o->cur++) o->b[o->cur] = o->b[o->cur - dist];
    }
}

/* --- Huffman trees --- */

typedef struct { uint32_t l, r, v; } hnode_t;
struct huff { dctx_t *x; hnode_t *t; uint32_t n, cap; };

static void h_free(huff_t *h) { free(h->t); h->t = NULL; h->n = h->cap = 0; }

static huff_t *h_new(dctx_t *x)
{
    huff_t *h = calloc(1, sizeof *h);
    if (!h || x->nh == 8) { free(h); FAIL(x, "out of memory"); }
    h->x = x;
    x->h[x->nh++] = h;
    return h;
}

static void h_push(huff_t *h, uint32_t l, uint32_t r, uint32_t v)
{
    if (h->n == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 64;
        hnode_t *t = realloc(h->t, h->cap * sizeof *t);
        if (!t) FAIL(h->x, "out of memory");
        h->t = t;
    }
    h->t[h->n++] = (hnode_t){ l, r, v };
}

/* a code of 'length' bits, its first bit the highest */
static void h_insert(huff_t *h, uint32_t length, uint32_t code, uint32_t value)
{
    uint32_t i = 0;
    for (int cb = (int)length; cb >= 0; cb--) {
        uint32_t bit = cb && ((code >> (cb - 1)) & 1) ? 1 : 0;
        if (i != h->n) {
            if (!cb || (!h->t[i].l && !h->t[i].r)) FAIL(h->x, "bad Huffman table");
            uint32_t *tmp = bit ? &h->t[i].r : &h->t[i].l;
            if (!*tmp) { *tmp = h->n; i = h->n; } else i = *tmp;
        } else {
            uint32_t n = h->n;
            h_push(h, cb && !bit ? n + 1 : 0, cb && bit ? n + 1 : 0, cb ? 0 : value);
            i++;
        }
    }
}

static void h_codes(huff_t *h, const uint32_t (*c)[3], int n)
{
    for (int i = 0; i < n; i++) h_insert(h, c[i][0], c[i][1], c[i][2]);
}

/* canonical: by length, then by symbol */
static void h_orderly(huff_t *h, const uint8_t *lens, uint32_t n)
{
    uint32_t mind = 32, maxd = 0, code = 0;
    for (uint32_t i = 0; i < n; i++)
        if (lens[i]) { if (lens[i] < mind) mind = lens[i]; if (lens[i] > maxd) maxd = lens[i]; }
    if (!maxd) FAIL(h->x, "empty Huffman table");
    for (uint32_t d = mind; d <= maxd; d++)
        for (uint32_t i = 0; i < n; i++)
            if (lens[i] == d) { h_insert(h, d, code >> (maxd - d), i); code += 1u << (maxd - d); }
}

static uint32_t h_decode(huff_t *h, bits_t *r)
{
    if (!h->n) FAIL(h->x, "empty Huffman table");
    uint32_t i = 0;
    while (h->t[i].l || h->t[i].r) {
        i = rbit(r) ? h->t[i].r : h->t[i].l;
        if (!i) FAIL(h->x, "bad Huffman code");
    }
    return h->t[i].v;
}

/* --- variable length values: a base, then its own number of bits --- */

typedef struct { int n; uint8_t bits[20]; uint32_t off[20]; } vlc_t;

static void vlc_init(vlc_t *v, int n, const uint8_t *lens)
{
    uint32_t l = 0;
    v->n = n;
    for (int i = 0; i < n; i++) { v->bits[i] = lens[i]; v->off[i] = l; l += 1u << lens[i]; }
}

static uint32_t vlc_decode(dctx_t *x, const vlc_t *v, bits_t *r, uint32_t base)
{
    if (base >= (uint32_t)v->n) FAIL(x, "bad code");
    return v->off[base] + rbits(r, v->bits[base]);
}

/* the value is all ones: the next base */
static uint32_t vlc_cascade(dctx_t *x, const vlc_t *v, bits_t *r)
{
    for (int i = 0; i < v->n; i++) {
        if (!v->bits[i]) FAIL(x, "bad code");
        uint32_t t = rbits(r, v->bits[i]);
        if (i == v->n - 1 || t != (1u << v->bits[i]) - 1) return v->off[i] - (uint32_t)i + t;
    }
    FAIL(x, "bad code");
}

/* ================================================================== */
/* RNC */

enum { RNC1_OLD, RNC1_NEW, RNC2_OLD, RNC2_NEW };

static int rnc_version(const uint8_t *p, size_t n)
{
    uint32_t packed = be32(p + 8);
    if (p[3] == 1) {
        if (n <= 18) return RNC1_OLD;
        uint8_t nw = p[18], old = (size_t)packed + 11 < n ? p[packed + 11] : 0;
        if (!(old & 0x80)) return RNC1_NEW;
        if ((nw & 3) || !(nw & 0x7C)) return RNC1_OLD;
        if (n >= (size_t)packed + 18 && crc16(p + 18, packed) == be16(p + 14)) return RNC1_NEW;
        return RNC1_OLD;
    }
    if (n <= 18) return RNC2_OLD;
    uint8_t nw = p[18], old = (size_t)packed + 10 < n ? p[packed + 10] : 0;
    if (!(old & 0x80)) return RNC2_NEW;
    if ((nw & 0x30) == 0x30) return RNC2_OLD;
    if (n >= (size_t)packed + 18 && crc16(p + 18, packed) == be16(p + 14)) return RNC2_NEW;
    return RNC2_OLD;
}

static void rnc_old(dctx_t *x, const uint8_t *p, uint32_t packed, uint8_t *o, uint32_t raw, int rnc2)
{
    ins_t s = { x, p, (size_t)packed + 12, 12, 1, 0, 0, 0 };
    bits_t r = { &s, 0, 0, 0, 0 };
    outs_t out = { x, o, 0, raw, raw, 1 };
    uint8_t ldb = 12, llb = 10;
    if (rnc2) {
        uint32_t t = in_byte(&s) + 1u;
        ldb = (uint8_t)(t & 15);
        llb = (uint8_t)((t >> 4) + 1);
    }
    anchor(&r, in_byte(&s));
    static const uint32_t lc[][3] = { {1,0,0}, {2,2,1}, {3,6,2}, {4,14,3}, {4,15,4} };
    static const uint32_t dc[][3] = { {1,0,1}, {2,2,0}, {2,3,2} };
    huff_t *lh = h_new(x); huff_t *dh = h_new(x);
    h_codes(lh, lc, 5);
    h_codes(dh, dc, 3);
    static const uint8_t l1[] = { 1, 1, 2, 2, 3, 10 };
    static const uint8_t l2[] = { 1, 1, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
    uint8_t lv[] = { 0, 0, 1, 2, llb }, dv[] = { 5, 8, ldb };
    vlc_t lit1, lit2, lenv, disv;
    vlc_init(&lit1, 6, l1); vlc_init(&lit2, 18, l2); vlc_init(&lenv, 5, lv); vlc_init(&disv, 3, dv);
    for (;;) {
        uint32_t lits = vlc_cascade(x, rnc2 ? &lit2 : &lit1, &r);
        for (uint32_t i = 0; i < lits; i++) out_byte(&out, in_byte(&s));
        if (out_eof(&out)) break;
        uint32_t count = vlc_decode(x, &lenv, &r, h_decode(lh, &r)) + 2;
        uint32_t dist;
        if (count != 2) dist = vlc_decode(x, &disv, &r, h_decode(dh, &r));
        else dist = rbit(&r) ? rbits(&r, 9) + 64 : rbits(&r, 6);
        out_copy(&out, dist ? dist + count - 1 : 1, count);
    }
}

static uint32_t rnc1_value(huff_t *h, bits_t *r)
{
    uint32_t v = h_decode(h, r);
    if (v >= 2) v = (1u << (v - 1)) | rbits(r, (int)v - 1);
    return v;
}

static void rnc1_table(huff_t *h, bits_t *r)
{
    uint32_t n = rbits(r, 5);
    h_free(h);                         /* each chunk has its own tables */
    if (!n) return;
    uint8_t lens[32];
    for (uint32_t i = 0; i < n; i++) lens[i] = (uint8_t)rbits(r, 4);
    h_orderly(h, lens, n);
}

static void rnc1_new(dctx_t *x, const uint8_t *p, uint32_t packed, uint8_t *o, uint32_t raw)
{
    ins_t s = { x, p, 18, (size_t)packed + 18, 0, 1, 0, 0 };
    bits_t r = { &s, 0, 0, 1, 1 };
    outs_t out = { x, o, 0, 0, raw, 0 };
    huff_t *lit = h_new(x); huff_t *dis = h_new(x); huff_t *len = h_new(x);
    rbits(&r, 2);
    while (!out_eof(&out)) {
        rnc1_table(lit, &r);
        rnc1_table(dis, &r);
        rnc1_table(len, &r);
        uint32_t count = rbits(&r, 16);
        for (uint32_t sub = 1;; sub++) {
            uint32_t n = rnc1_value(lit, &r);
            for (uint32_t i = 0; i < n; i++) out_byte(&out, in_byte(&s));
            if (sub >= count) break;
            uint32_t d = rnc1_value(dis, &r) + 1, c = rnc1_value(len, &r) + 2;
            out_copy(&out, d, c);
        }
    }
}

static uint32_t rnc2_dist(huff_t *dh, bits_t *r, ins_t *s)
{
    uint32_t m = h_decode(dh, r);
    return (in_byte(s) | m << 8) + 1;
}

static void rnc2_new(dctx_t *x, const uint8_t *p, uint32_t packed, uint8_t *o, uint32_t raw, uint32_t chunks)
{
    ins_t s = { x, p, 18, (size_t)packed + 18, 0, 0, 0, 0 };
    bits_t r = { &s, 0, 0, 0, 0 };
    outs_t out = { x, o, 0, 0, raw, 0 };
    enum { LIT, MOV, MV2, MV3, CND };
    static const uint32_t cc[][3] = { {1,0,LIT}, {2,2,MOV}, {3,6,MV2}, {4,14,MV3}, {4,15,CND} };
    static const uint32_t lc[][3] = { {2,0,4}, {2,2,5}, {3,2,6}, {3,3,7}, {3,6,8}, {3,7,9} };
    static const uint32_t dc[][3] = { {1,0,0}, {3,6,1}, {4,8,2}, {4,9,3}, {5,21,4}, {5,23,5}, {5,29,6}, {5,31,7},
        {6,40,8}, {6,41,9}, {6,44,10}, {6,45,11}, {6,56,12}, {6,57,13}, {6,60,14}, {6,61,15} };
    huff_t *ch = h_new(x); huff_t *lh = h_new(x); huff_t *dh = h_new(x);
    h_codes(ch, cc, 5); h_codes(lh, lc, 6); h_codes(dh, dc, 16);
    rbit(&r); rbit(&r);
    uint32_t found = 0;
    int done = 0;
    while (!done && found < chunks) {
        switch (h_decode(ch, &r)) {
        case LIT: out_byte(&out, in_byte(&s)); break;
        case MOV: {
            uint32_t count = h_decode(lh, &r);
            if (count != 9) { uint32_t d = rnc2_dist(dh, &r, &s); out_copy(&out, d, count); }
            else {
                uint32_t rep = (rbits(&r, 4) + 3) * 4;
                for (uint32_t i = 0; i < rep; i++) out_byte(&out, in_byte(&s));
            }
            break;
        }
        case MV2: out_copy(&out, in_byte(&s) + 1u, 2); break;
        case MV3: { uint32_t d = rnc2_dist(dh, &r, &s); out_copy(&out, d, 3); break; }
        case CND: {
            uint32_t count = in_byte(&s);
            if (count) { uint32_t d = rnc2_dist(dh, &r, &s); out_copy(&out, d, count + 8); }
            else { found++; done = !rbit(&r); }
            break;
        }
        }
    }
    if (found != chunks) FAIL(x, "wrong number of chunks");
}

/* ================================================================== */
/* Imploder */

static int imp_id(uint32_t id) { return id == 0x494D5021 /* IMP! */ || id == 0x41544E21 /* ATN! */; }

static void imp(dctx_t *x, const uint8_t *p, uint32_t endoff, uint8_t *o, uint32_t raw)
{
    ins_t s = { x, p, endoff, 0, 1, 0, 1, endoff };
    if (!(p[endoff + 16] & 0x80)) {
        if (!endoff) FAIL(x, "bad Imploder data");
        s.cur--;
    }
    bits_t r = { &s, 0, 0, 0, 0 };
    anchor(&r, p[endoff + 17]);
    outs_t out = { x, o, 0, raw, raw, 1 };
    uint32_t dvals[2][4];
    uint8_t dbits[3][4];
    for (int i = 0; i < 8; i++) dvals[i >> 2][i & 3] = be16(p + endoff + 18 + i * 2);
    for (int i = 0; i < 12; i++) dbits[i >> 2][i & 3] = p[endoff + 34 + i];
    static const uint32_t c1[][3] = { {1,0,0}, {2,2,1}, {3,6,2}, {4,14,3}, {5,30,4}, {5,31,5} };
    static const uint32_t c2[][3] = { {1,0,0}, {2,2,1}, {2,3,2} };
    huff_t *h1 = h_new(x); huff_t *h2 = h_new(x);
    h_codes(h1, c1, 6); h_codes(h2, c2, 3);
    static const uint8_t litlen[4] = { 6, 10, 10, 18 };
    static const uint8_t litbits[3][4] = { {1,1,1,1}, {2,3,3,4}, {4,5,7,14} };
    uint32_t lits = be32(p + endoff + 12);
    for (;;) {
        for (uint32_t i = 0; i < lits; i++) out_byte(&out, in_byte(&s));
        if (out_eof(&out)) break;
        uint32_t i0 = h_decode(h1, &r), sel = i0 < 4 ? i0 : 3, count = i0 + 2;
        if (count == 6) count += rbits(&r, 3);
        else if (count == 7) { count = in_byte(&s); if (!count) FAIL(x, "bad Imploder data"); }
        uint32_t i1 = h_decode(h2, &r);
        lits = i1 + i1;
        if (lits == 4) lits = litlen[sel];
        lits += rbits(&r, litbits[i1][sel]);
        uint32_t i2 = h_decode(h2, &r);
        uint32_t dist = 1 + (i2 ? dvals[i2 - 1][sel] : 0) + rbits(&r, dbits[i2][sel]);
        out_copy(&out, dist, count);
    }
}

/* ================================================================== */
/* TPWM */

static void tpwm(dctx_t *x, const uint8_t *p, size_t n, uint8_t *o, uint32_t raw)
{
    ins_t s = { x, p, 8, n, 0, 0, 0, 0 };
    bits_t r = { &s, 0, 0, 0, 0 };
    outs_t out = { x, o, 0, 0, raw, 0 };
    while (!out_eof(&out)) {
        if (rbit(&r)) {
            uint32_t b1 = in_byte(&s), b2 = in_byte(&s);
            uint32_t dist = (b1 & 0xF0) << 4 | b2, count = (b1 & 15) + 3;
            if (count > raw - out.cur) count = (uint32_t)(raw - out.cur);
            out_copy(&out, dist, count);
        } else out_byte(&out, in_byte(&s));
    }
}

/* ================================================================== */
/* Crunch-Mania */

static int crm_id(uint32_t id)
{
    return id == 0x43724D21 || id == 0x43724D32 || id == 0x43726D21 || id == 0x43726D32;   /* CrM! CrM2 Crm! Crm2 */
}

static void crm_table(huff_t *h, bits_t *r, int codelen)
{
    uint32_t maxd = rbits(r, 4);
    if (!maxd) FAIL(h->x, "bad Crunch-Mania table");
    uint32_t lens[15], code = 0;
    for (uint32_t i = 0; i < maxd; i++) lens[i] = rbits(r, (int)(i + 1 < (uint32_t)codelen ? i + 1 : (uint32_t)codelen));
    for (uint32_t d = 1; d <= maxd; d++)
        for (uint32_t i = 0; i < lens[d - 1]; i++) {
            h_insert(h, d, code >> (maxd - d), rbits(r, codelen));
            code += 1u << (maxd - d);
        }
}

static void crm(dctx_t *x, const uint8_t *p, uint32_t packed, uint8_t *o, uint32_t raw)
{
    uint32_t id = be32(p);
    int lzh = (id & 0xFF) == '2', sampled = ((id >> 8) & 0xFF) == 'm';
    size_t bo = (size_t)packed + 14 - 6;
    ins_t s = { x, p, bo, 14, 1, 0, 0, 0 };
    bits_t r = { &s, 0, 0, 1, 0 };
    uint32_t shift = be16(p + bo + 4);
    if (shift > 16) FAIL(x, "bad Crunch-Mania data");
    r.buf = be32(p + bo) >> (16 - shift);
    r.len = (int)shift + 16;
    outs_t out = { x, o, 0, raw, raw, 1 };
    if (lzh) {
        huff_t *lh = h_new(x), *dh = h_new(x);
        do {
            h_free(lh); h_free(dh);
            crm_table(lh, &r, 9);
            crm_table(dh, &r, 4);
            uint32_t items = rbits(&r, 16) + 1;
            for (uint32_t i = 0; i < items; i++) {
                uint32_t count = h_decode(lh, &r);
                if (count & 0x100) { out_byte(&out, (uint8_t)count); continue; }
                count += 3;
                uint32_t db = h_decode(dh, &r), dist;
                if (!db) dist = rbits(&r, 1) + 1;
                else dist = (rbits(&r, (int)db) | (1u << db)) + 1;
                out_copy(&out, dist, count);
            }
        } while (rbit(&r));
    } else {
        static const uint32_t lc[][3] = { {1,0,0}, {2,2,1}, {3,6,2}, {3,7,3} };
        static const uint32_t dc[][3] = { {1,0,1}, {2,2,0}, {2,3,2} };
        huff_t *lh = h_new(x); huff_t *dh = h_new(x);
        h_codes(lh, lc, 4); h_codes(dh, dc, 3);
        static const uint8_t lv[] = { 1, 2, 4, 8 }, dv[] = { 5, 9, 14 };
        vlc_t lenv, disv;
        vlc_init(&lenv, 4, lv); vlc_init(&disv, 3, dv);
        while (!out_eof(&out)) {
            if (rbit(&r)) { out_byte(&out, (uint8_t)rbits(&r, 8)); continue; }
            uint32_t count = vlc_decode(x, &lenv, &r, h_decode(lh, &r)) + 2;
            if (count == 23) {
                count = rbit(&r) ? rbits(&r, 5) + 15 : rbits(&r, 14) + 15;
                for (uint32_t i = 0; i < count; i++) out_byte(&out, (uint8_t)rbits(&r, 8));
            } else {
                if (count > 23) count--;
                uint32_t dist = vlc_decode(x, &disv, &r, h_decode(dh, &r));
                out_copy(&out, dist, count);
            }
        }
    }
    if (!out_eof(&out)) FAIL(x, "unpacked data too short");
    if (sampled) {
        uint8_t c = 0;
        for (uint32_t i = 0; i < raw; i++) { c = (uint8_t)(c + o[i]); o[i] = c; }
    }
}

/* ================================================================== */

const char *dc_format(const uint8_t *p, size_t n)
{
    if (n < 12) return NULL;
    uint32_t id = be32(p);
    if (id == 0x524E4301 || id == 0x524E4302) return id & 1 ? "RNC1" : "RNC2";
    if (imp_id(id) && n >= 0x32) return id == 0x494D5021 ? "IMP!" : "ATN!";
    if (id == 0x5450574D) return "TPWM";
    if (crm_id(id) && n >= 20) {
        static char name[5];
        memcpy(name, p, 4); name[4] = 0;
        return name;
    }
    return NULL;
}

uint32_t dc_rawsize(const uint8_t *p, size_t n)
{
    const char *f = dc_format(p, n);
    if (!f) return 0;
    return f[0] == 'C' ? be32(p + 6) : be32(p + 4);
}

size_t dc_packedsize(const uint8_t *p, size_t n)
{
    const char *f = dc_format(p, n);
    if (!f) return 0;
    uint64_t s;
    if (f[0] == 'R') {
        int v = rnc_version(p, n);
        s = (uint64_t)be32(p + 8) + (v == RNC1_OLD || v == RNC2_OLD ? 12 : 18);
    } else if (f[0] == 'I' || f[0] == 'A') s = (uint64_t)be32(p + 8) + 0x32;
    else if (f[0] == 'C') s = (uint64_t)be32(p + 10) + 14;
    else s = n;
    return s > n ? n : (size_t)s;
}

long dc_unpack(const uint8_t *p, size_t n, uint8_t **out, const char **why)
{
    const char *f = dc_format(p, n);
    *out = NULL;
    if (why) *why = "";
    if (!f) return 0;
    static dctx_t x;               /* not on the stack: setjmp leaves locals undefined */
    memset(&x, 0, sizeof x);
    uint32_t raw = dc_rawsize(p, n);
    if (setjmp(x.jb)) {
        free(x.out);
        for (int i = 0; i < x.nh; i++) { h_free(x.h[i]); free(x.h[i]); }
        if (why) *why = x.why;
        return -1;
    }
    if (!raw || raw > MAXRAW) FAIL(&x, "bad unpacked size");
    uint8_t *o = x.out = calloc(1, raw);
    if (!o) FAIL(&x, "out of memory");
    switch (f[0]) {
    case 'R': {
        uint32_t packed = be32(p + 8);
        int v = rnc_version(p, n);
        size_t hdr = v == RNC1_OLD || v == RNC2_OLD ? 12 : 18;
        if (!packed || (uint64_t)packed + hdr > n) FAIL(&x, "packed data too short");
        if (v == RNC1_NEW || v == RNC2_NEW) {
            if (crc16(p + 18, packed) != be16(p + 14)) FAIL(&x, "packed data CRC");
            if (v == RNC1_NEW) rnc1_new(&x, p, packed, o, raw);
            else rnc2_new(&x, p, packed, o, raw, p[17]);
            if (crc16(o, raw) != be16(p + 12)) FAIL(&x, "unpacked data CRC");
        } else rnc_old(&x, p, packed, o, raw, v == RNC2_OLD);
        break;
    }
    case 'I': case 'A': {
        uint32_t endoff = be32(p + 8);
        if ((endoff & 1) || endoff < 12 || (uint64_t)endoff + 0x32 > n) FAIL(&x, "packed data too short");
        uint32_t sum = 7;                              /* the checksum: IMP! and ATN! add 7 */
        for (uint32_t i = 0; i < endoff + 0x2E; i += 2) sum += be16(p + i);
        if (sum != be32(p + endoff + 0x2E)) FAIL(&x, "packed data checksum");
        imp(&x, p, endoff, o, raw);
        break;
    }
    case 'T':
        tpwm(&x, p, n, o, raw);
        break;
    case 'C': {
        uint32_t packed = be32(p + 10);
        if (packed < 6 || (uint64_t)packed + 14 > n) FAIL(&x, "packed data too short");
        crm(&x, p, packed, o, raw);
        break;
    }
    }
    for (int i = 0; i < x.nh; i++) { h_free(x.h[i]); free(x.h[i]); }
    *out = o;
    return (long)raw;
}
