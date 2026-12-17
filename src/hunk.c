/* AmigaDOS executable ("hunk" format) loader -- the equivalent of LoadSeg().
 *
 * Each hunk is placed in guest memory as a segment:
 *   [size of allocation][BPTR to next segment][hunk data ...]
 * and the segments are chained into a seglist exactly like AmigaDOS does,
 * so programs that walk their own seglist keep working. */
#include "os.h"
#include <stdlib.h>

#define HUNK_UNIT         0x3E7
#define HUNK_NAME         0x3E8
#define HUNK_CODE         0x3E9
#define HUNK_DATA         0x3EA
#define HUNK_BSS          0x3EB
#define HUNK_RELOC32      0x3EC
#define HUNK_RELOC16      0x3ED
#define HUNK_RELOC8       0x3EE
#define HUNK_EXT          0x3EF
#define HUNK_SYMBOL       0x3F0
#define HUNK_DEBUG        0x3F1
#define HUNK_END          0x3F2
#define HUNK_HEADER       0x3F3
#define HUNK_OVERLAY      0x3F5
#define HUNK_BREAK        0x3F6
#define HUNK_DREL32       0x3F7
#define HUNK_DREL16       0x3F8
#define HUNK_DREL8        0x3F9
#define HUNK_LIB          0x3FA
#define HUNK_INDEX        0x3FB
#define HUNK_RELOC32SHORT 0x3FC
#define HUNK_RELRELOC32   0x3FD
#define HUNK_ABSRELOC16   0x3FE

/* dos error codes */
#define ERROR_NO_FREE_STORE 103
#define ERROR_FILE_NOT_OBJECT 121
#define ERROR_OBJECT_NOT_FOUND 205
#define ERROR_BAD_HUNK 122

typedef struct { const uint8_t *p; size_t n, pos; int bad; } rd_t;

static uint32_t get32(rd_t *r)
{
    if (r->pos + 4 > r->n) { r->bad = 1; r->pos = r->n; return 0; }
    const uint8_t *q = r->p + r->pos;
    r->pos += 4;
    return ((uint32_t)q[0] << 24) | ((uint32_t)q[1] << 16) | ((uint32_t)q[2] << 8) | q[3];
}

static uint32_t get16(rd_t *r)
{
    if (r->pos + 2 > r->n) { r->bad = 1; r->pos = r->n; return 0; }
    const uint8_t *q = r->p + r->pos;
    r->pos += 2;
    return ((uint32_t)q[0] << 8) | q[1];
}

static void skip_longs(rd_t *r, uint32_t n)
{
    if ((uint64_t)n * 4 > r->n - r->pos) { r->bad = 1; r->pos = r->n; return; }
    r->pos += (size_t)n * 4;
}

uint32_t load_seg_mem(const uint8_t *buf, size_t len, int *err)
{
    rd_t r = { buf, len, 0, 0 };
    *err = 0;
    if (get32(&r) != HUNK_HEADER) { *err = ERROR_FILE_NOT_OBJECT; return 0; }
    while (get32(&r)) { /* resident library names (obsolete) */
        r.pos -= 4;
        skip_longs(&r, get32(&r));
        if (r.bad) { *err = ERROR_BAD_HUNK; return 0; }
    }
    uint32_t table = get32(&r), first = get32(&r), last = get32(&r);
    (void)table;
    if (r.bad || last < first || last - first > 4096) { *err = ERROR_BAD_HUNK; return 0; }
    uint32_t nh = last - first + 1;
    uint32_t *seg = calloc(nh, sizeof *seg);     /* guest address of each hunk's data */
    uint32_t *size = calloc(nh, sizeof *size);

    for (uint32_t i = 0; i < nh; i++) {
        uint32_t s = get32(&r);
        uint32_t memf = (s >> 30) == 3 ? get32(&r) : (s >> 30) == 1 ? MEMF_CHIP : 0;
        size[i] = (s & 0x3FFFFFFF) * 4;
        uint32_t a = mem_alloc(size[i] + 8, (memf & ~MEMF_FAST) | MEMF_CLEAR | MEMF_PUBLIC);
        if (!a) { *err = ERROR_NO_FREE_STORE; goto fail; }
        wr32_raw(a, size[i] + 8);
        seg[i] = a + 8;
    }
    for (uint32_t i = 0; i + 1 < nh; i++) wr32_raw(seg[i] - 4, MKBADDR(seg[i + 1] - 4));
    wr32_raw(seg[nh - 1] - 4, 0);

    /* The hunk number moves on at each CODE/DATA/BSS block, not at HUNK_END,
     * as in AmigaOS's LoadSeg: some old linkers wrote a HUNK_END twice
     * (ABasiC on the 1985 "CLI1.0" disk); relocations and symbols go to
     * the last block started. cur = nh until the first block. */
    uint32_t cur = nh, started = 0;
    while (r.pos < r.n && !r.bad) {
        uint32_t type = get32(&r) & 0x3FFFFFFF;
        if (type == HUNK_CODE || type == HUNK_DATA || type == HUNK_BSS) {
            if (started >= nh) { *err = ERROR_BAD_HUNK; goto fail; }    /* more blocks than the header said */
            cur = started++;
        }
        switch (type) {
        case HUNK_CODE: case HUNK_DATA: {
            uint32_t n = get32(&r) & 0x3FFFFFFF;
            if (cur >= nh || n * 4 > size[cur] || r.pos + (size_t)n * 4 > r.n) { *err = ERROR_BAD_HUNK; goto fail; }
            memcpy(H(seg[cur]), r.p + r.pos, (size_t)n * 4);
            r.pos += (size_t)n * 4;
            break;
        }
        case HUNK_BSS:
            get32(&r);
            break;
        case HUNK_RELOC32: case HUNK_RELRELOC32:
            for (;;) {
                uint32_t cnt = get32(&r);
                if (!cnt || r.bad) break;
                uint32_t target = get32(&r);
                if (target >= nh || cur >= nh) { *err = ERROR_BAD_HUNK; goto fail; }
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t off = get32(&r);
                    if (off + 4 > size[cur]) { *err = ERROR_BAD_HUNK; goto fail; }
                    uint32_t a = seg[cur] + off;
                    uint32_t delta = type == HUNK_RELOC32 ? seg[target] : seg[target] - a;
                    wr32_raw(a, rd32(a) + delta);
                }
            }
            break;
        case HUNK_RELOC32SHORT: case HUNK_DREL32: {
            for (;;) {
                uint32_t cnt = get16(&r);
                if (!cnt || r.bad) break;
                uint32_t target = get16(&r);
                if (target >= nh || cur >= nh) { *err = ERROR_BAD_HUNK; goto fail; }
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t off = get16(&r);
                    if (off + 4 > size[cur]) { *err = ERROR_BAD_HUNK; goto fail; }
                    wr32_raw(seg[cur] + off, rd32(seg[cur] + off) + seg[target]);
                }
            }
            if (r.pos & 2) r.pos += 2;   /* long-align */
            break;
        }
        case HUNK_SYMBOL:
            for (;;) {
                uint32_t n = get32(&r);
                if (!n || r.bad) break;
                skip_longs(&r, (n & 0xFFFFFF) + 1);
            }
            break;
        case HUNK_DEBUG: case HUNK_NAME:
            skip_longs(&r, get32(&r));
            break;
        case HUNK_END:
            break;
        case HUNK_BREAK:
            goto done;
        case HUNK_OVERLAY:
            warn("overlaid executables are not supported");
            *err = ERROR_BAD_HUNK;
            goto fail;
        default:
            if (started >= nh) goto done;   /* trailing junk after the last hunk */
            warn("unknown hunk type $%x", type);
            *err = ERROR_BAD_HUNK;
            goto fail;
        }
    }
done:
    if (r.bad) { *err = ERROR_BAD_HUNK; goto fail; }
    /* memory may have held another program: drop stale translations */
    for (uint32_t i = 0; i < nh; i++) blocks_flush_range(seg[i] - 8, size[i] + 8);
    {
        uint32_t sl = MKBADDR(seg[0] - 4);
        free(seg); free(size);
        return sl;
    }
fail:
    for (uint32_t i = 0; i < nh; i++) if (seg[i]) mem_free(seg[i] - 8, rd32(seg[i] - 8));
    free(seg); free(size);
    if (!*err) *err = ERROR_BAD_HUNK;
    return 0;
}

uint32_t load_seg(const char *hostpath, int *err)
{
    FILE *f = fopen(hostpath, "rb");
    if (!f) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    uint8_t *buf = malloc((size_t)n + 1);
    size_t got = fread(buf, 1, (size_t)n, f);
    fclose(f);
    uint32_t sl = load_seg_mem(buf, got, err);
    free(buf);
    return sl;
}

void unload_seg(uint32_t seglist)
{
    while (seglist) {
        uint32_t a = BADDR(seglist);   /* points at the "next" field */
        uint32_t next = rd32(a);
        blocks_flush_range(a - 4, rd32(a - 4));    /* its translated code is gone too */
        mem_free(a - 4, rd32(a - 4));
        seglist = next;
    }
}
