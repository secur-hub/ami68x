/* iffparse.library, native.
 *
 * The parser state lives on the host, one record per IFFHandle; the guest
 * sees the public IFFHandle fields, a ContextNode per open chunk, and the
 * StoredProperty/CollectionItem/LocalContextItem structures it asks for.
 * Streams: DOS filehandles (InitIFFasDOS) or the program's own stream hook
 * (InitIFF), called with IFFCMD_INIT/CLEANUP/READ/WRITE/SEEK.  The
 * clipboard is not available. */
#include "os.h"
#include "cpu.h"
#include <stdlib.h>
#include <string.h>

#define ID(a, b, c, d) ((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | (uint32_t)(c) << 8 | (uint32_t)(d))
#define ID_FORM ID('F','O','R','M')
#define ID_LIST ID('L','I','S','T')
#define ID_CAT  ID('C','A','T',' ')
#define ID_PROP ID('P','R','O','P')

#define IFFERR_EOF -1
#define IFFERR_EOC -2
#define IFFERR_NOSCOPE -3
#define IFFERR_NOMEM -4
#define IFFERR_READ -5
#define IFFERR_WRITE -6
#define IFFERR_SEEK -7
#define IFFERR_MANGLED -8
#define IFFERR_SYNTAX -9
#define IFFERR_NOTIFF -10
#define IFFERR_NOHOOK -11

#define IFFPARSE_SCAN 0
#define IFFPARSE_STEP 1
#define IFFPARSE_RAWSTEP 2
#define IFFF_WRITE 1
#define IFFF_FSEEK 2
#define IFFF_RSEEK 4
#define IFFSIZE_UNKNOWN 0xFFFFFFFFu
#define IFFCMD_INIT 0
#define IFFCMD_CLEANUP 1
#define IFFCMD_READ 2
#define IFFCMD_WRITE 3
#define IFFCMD_SEEK 4
#define IFFSLI_ROOT 1
#define IFFSLI_TOP 2
#define IFFSLI_PROP 3

#define CN_SIZE 24                     /* MinNode, cn_ID, cn_Type, cn_Size, cn_Scan */
#define LCI_HDR 20                     /* MinNode, lci_ID, lci_Type, lci_Ident */

typedef struct item {                  /* properties, collection items and local items */
    uint32_t type, id, ident, g, gsize;
    int kind;                          /* 0 property, 1 collection, 2 local */
    struct item *next;
} item_t;

typedef struct {
    uint32_t id, type, size, scan;
    uint32_t cn;                       /* guest ContextNode */
    uint32_t sizepos;                  /* writing: where the size field is */
    int eoc_done;
    item_t *items;
} ctx_t;

enum { H_PROP, H_STOP, H_COLL, H_EXIT };
typedef struct { uint32_t type, id; int kind; } hnd_t;

#define MAXDEPTH 32
typedef struct {
    uint32_t g;                        /* struct IFFHandle */
    int kind;                          /* 0 none, 1 DOS, 2 hook, 3 clipboard */
    uint32_t hook, scratch, cmd;
    int writing, open, started;
    uint32_t pos;                      /* stream position (writing) */
    ctx_t st[MAXDEPTH];
    int depth;
    hnd_t *h;
    int nh;
    item_t *root;                      /* IFFSLI_ROOT local items */
} iff_t;

#define MAXIFF 32
static iff_t *iffs[MAXIFF];

static iff_t *iff_of(uint32_t g)
{
    for (int i = 0; i < MAXIFF; i++) if (iffs[i] && iffs[i]->g == g) return iffs[i];
    return NULL;
}

static int is_container(uint32_t id) { return id == ID_FORM || id == ID_LIST || id == ID_CAT || id == ID_PROP; }

/* ---- stream ---- */

static int32_t call_stream(iff_t *f, uint32_t cmd, uint32_t buf, int32_t n)
{
    wr32(f->cmd, cmd); wr32(f->cmd + 4, buf); wr32(f->cmd + 8, (uint32_t)n);
    uint32_t entry = rd32(f->hook + 8);
    if (!entry) return IFFERR_NOHOOK;
    cpu_t *c = &g_cpu;
    uint32_t sd[8], sa[8];
    memcpy(sd, c->d, sizeof sd);
    memcpy(sa, c->a, sizeof sa);
    c->a[0] = f->hook; c->a[2] = f->g; c->a[1] = f->cmd;
    cpu_call(c, entry);
    int32_t r = (int32_t)c->d[0];
    memcpy(c->d, sd, sizeof sd);
    memcpy(c->a, sa, sizeof sa);
    return r;
}

/* read n bytes into guest memory: 0 or an IFFERR */
static int s_read(iff_t *f, uint32_t buf, int32_t n)
{
    if (n <= 0) return 0;
    if (f->kind == 1) return dos_fh_read(rd32(f->g), buf, n) == n ? 0 : IFFERR_READ;
    if (f->kind == 2) return call_stream(f, IFFCMD_READ, buf, n) ? IFFERR_READ : 0;
    return IFFERR_READ;
}

static int s_write(iff_t *f, uint32_t buf, int32_t n)
{
    if (n <= 0) return 0;
    int r = IFFERR_WRITE;
    if (f->kind == 1) r = dos_fh_write(rd32(f->g), buf, n) == n ? 0 : IFFERR_WRITE;
    else if (f->kind == 2) r = call_stream(f, IFFCMD_WRITE, buf, n) ? IFFERR_WRITE : 0;
    if (!r) f->pos += (uint32_t)n;
    return r;
}

static int s_seek(iff_t *f, int32_t rel)
{
    if (!rel) return 0;
    if (f->kind == 1) return dos_fh_seek(rd32(f->g), rel, 0) < 0 ? IFFERR_SEEK : 0;
    if (f->kind == 2) return call_stream(f, IFFCMD_SEEK, 0, rel) ? IFFERR_SEEK : 0;
    return IFFERR_SEEK;
}

/* skip n bytes while reading */
static int s_skip(iff_t *f, uint32_t n)
{
    if (!n) return 0;
    if ((rd32(f->g + 4) & IFFF_RSEEK) && !s_seek(f, (int32_t)n)) return 0;
    while (n) {
        int32_t k = n > 16 ? 16 : (int32_t)n;
        int r = s_read(f, f->scratch, k);
        if (r) return r;
        n -= (uint32_t)k;
    }
    return 0;
}

/* ---- contexts ---- */

static void free_items(item_t *it)
{
    while (it) {
        item_t *n = it->next;
        if (it->g) mem_free(it->g, it->gsize);
        free(it);
        it = n;
    }
}

static ctx_t *push(iff_t *f, uint32_t id, uint32_t type, uint32_t size)
{
    if (f->depth >= MAXDEPTH) return NULL;
    ctx_t *t = &f->st[f->depth++];
    memset(t, 0, sizeof *t);
    t->id = id; t->type = type; t->size = size;
    t->cn = mem_alloc(CN_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(t->cn + 8, id); wr32(t->cn + 12, type); wr32(t->cn + 16, size);
    wr32(f->g + 8, (uint32_t)f->depth);
    return t;
}

static void pop(iff_t *f)
{
    if (!f->depth) return;
    ctx_t *t = &f->st[--f->depth];
    free_items(t->items);
    mem_free(t->cn, CN_SIZE);
    wr32(f->g + 8, (uint32_t)f->depth);
    if (f->depth) {
        ctx_t *p = &f->st[f->depth - 1];
        p->scan += 8 + t->size + (t->size & 1);
        wr32(p->cn + 20, p->scan);
    }
}

static int handler(iff_t *f, uint32_t type, uint32_t id, int kind)
{
    for (int i = 0; i < f->nh; i++) if (f->h[i].kind == kind && f->h[i].type == type && f->h[i].id == id) return 1;
    return 0;
}

static void add_handler(iff_t *f, uint32_t type, uint32_t id, int kind)
{
    if (handler(f, type, id, kind)) return;
    f->h = realloc(f->h, sizeof *f->h * (size_t)(f->nh + 1));
    f->h[f->nh++] = (hnd_t){ type, id, kind };
}

/* the context properties of the current scope go to: the FORM, or for PROP the LIST */
static ctx_t *prop_scope(iff_t *f)
{
    if (f->depth < 2) return NULL;
    ctx_t *p = &f->st[f->depth - 2];
    if (p->id == ID_PROP && f->depth >= 3) return &f->st[f->depth - 3];
    return p;
}

static item_t *find_item(iff_t *f, uint32_t type, uint32_t id, int kind, uint32_t ident)
{
    for (int d = f->depth - 1; d >= 0; d--)
        for (item_t *it = f->st[d].items; it; it = it->next)
            if (it->kind == kind && it->type == type && it->id == id && (kind != 2 || it->ident == ident)) return it;
    if (kind == 2) for (item_t *it = f->root; it; it = it->next) if (it->type == type && it->id == id && it->ident == ident) return it;
    return NULL;
}

/* read the current chunk into a stored property or a collection item */
static int store_chunk(iff_t *f, int coll)
{
    ctx_t *t = &f->st[f->depth - 1], *scope = prop_scope(f);
    if (!scope) return 0;
    uint32_t hdr = coll ? 12 : 8, g = mem_alloc(hdr + t->size + 1, MEMF_PUBLIC | MEMF_CLEAR);
    if (!g) return IFFERR_NOMEM;
    int r = s_read(f, g + hdr, (int32_t)t->size);
    if (r) { mem_free(g, hdr + t->size + 1); return r; }
    t->scan = t->size;
    item_t *it = calloc(1, sizeof *it);
    it->type = t->type; it->id = t->id; it->g = g; it->gsize = hdr + t->size + 1; it->kind = coll;
    if (coll) {                         /* struct CollectionItem: Next, Size, Data; newest first */
        item_t *prev = find_item(f, t->type, t->id, 1, 0);
        wr32(g, prev ? prev->g : 0); wr32(g + 4, t->size); wr32(g + 8, g + 12);
    } else {                            /* struct StoredProperty: Size, Data */
        for (item_t **pp = &scope->items; *pp; pp = &(*pp)->next)
            if ((*pp)->kind == 0 && (*pp)->type == t->type && (*pp)->id == t->id) {
                item_t *old = *pp; *pp = old->next; old->next = NULL; free_items(old); break;
            }
        wr32(g, t->size); wr32(g + 4, g + 8);
    }
    it->next = scope->items;
    scope->items = it;
    return 0;
}

static int32_t parse(iff_t *f, int control)
{
    for (int guard = 0; guard < 1000000; guard++) {
        if (!f->depth) {
            if (f->started) return IFFERR_EOF;
            f->started = 1;
            int r = s_read(f, f->scratch, 12);
            if (r) return r == IFFERR_READ ? IFFERR_NOTIFF : r;
            uint32_t id = rd32(f->scratch), size = rd32(f->scratch + 4), type = rd32(f->scratch + 8);
            if (id != ID_FORM && id != ID_LIST && id != ID_CAT) return IFFERR_NOTIFF;
            ctx_t *t = push(f, id, type, size);
            if (!t) return IFFERR_NOMEM;
            t->scan = 4;
            wr32(t->cn + 20, 4);
            if (control != IFFPARSE_SCAN) return 0;
            continue;
        }
        ctx_t *t = &f->st[f->depth - 1];
        if (is_container(t->id) && t->scan + 8 <= t->size) {      /* the next chunk */
            int r = s_read(f, f->scratch, 8);
            if (r) return r;
            uint32_t id = rd32(f->scratch), size = rd32(f->scratch + 4), type = t->type;
            if (size > t->size - t->scan - 8) return IFFERR_MANGLED;
            int cont = is_container(id);
            if (cont) {
                if ((r = s_read(f, f->scratch, 4))) return r;
                type = rd32(f->scratch);
            }
            ctx_t *n = push(f, id, type, size);
            if (!n) return IFFERR_NOMEM;
            if (cont) { n->scan = 4; wr32(n->cn + 20, 4); }
            if (!cont) {
                if (handler(f, type, id, H_PROP)) { if ((r = store_chunk(f, 0))) return r; if (control != IFFPARSE_SCAN) return 0; continue; }
                if (handler(f, type, id, H_COLL)) { if ((r = store_chunk(f, 1))) return r; if (control != IFFPARSE_SCAN) return 0; continue; }
                if (handler(f, type, id, H_STOP)) return 0;
            }
            if (control != IFFPARSE_SCAN) return 0;
            continue;
        }
        /* this chunk is done */
        if (!t->eoc_done && (control != IFFPARSE_SCAN || handler(f, t->type, t->id, H_EXIT))) {
            t->eoc_done = 1;
            return IFFERR_EOC;
        }
        uint32_t left = t->size > t->scan ? t->size - t->scan : 0;
        int r = s_skip(f, left + (t->size & 1));
        if (r && f->depth > 1) return r;                 /* a missing pad byte at the very end is fine */
        t->scan = t->size;
        pop(f);
    }
    return IFFERR_SYNTAX;
}

/* ---- natives ---- */

NATIVE(iff_AllocIFF)
{
    int slot = -1;
    for (int i = 0; i < MAXIFF; i++) if (!iffs[i]) { slot = i; break; }
    D(0) = 0;
    if (slot < 0) return 0;
    iff_t *f = calloc(1, sizeof *f);
    f->g = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    f->scratch = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    f->cmd = mem_alloc(12, MEMF_PUBLIC | MEMF_CLEAR);
    iffs[slot] = f;
    D(0) = f->g;
    return 0;
}

NATIVE(iff_InitIFF) { iff_t *f = iff_of(A(0)); if (f) { f->kind = 2; f->hook = A(1); wr32(f->g + 4, rd32(f->g + 4) | (D(0) & 6)); } return 0; }
NATIVE(iff_InitIFFasDOS) { iff_t *f = iff_of(A(0)); if (f) { f->kind = 1; wr32(f->g + 4, rd32(f->g + 4) | IFFF_FSEEK | IFFF_RSEEK); } return 0; }
NATIVE(iff_InitIFFasClip) { iff_t *f = iff_of(A(0)); if (f) f->kind = 3; return 0; }

NATIVE(iff_OpenIFF)
{
    iff_t *f = iff_of(A(0));
    uint32_t mode = D(0);
    D(0) = (uint32_t)IFFERR_NOMEM;
    if (!f) return 0;
    if (f->kind == 0 || f->kind == 3 || (f->kind == 1 && !rd32(f->g))) { D(0) = (uint32_t)(f->kind == 3 ? IFFERR_READ : IFFERR_NOHOOK); return 0; }
    f->writing = (mode & IFFF_WRITE) != 0;
    wr32(f->g + 4, (rd32(f->g + 4) & ~1u) | (uint32_t)f->writing);
    f->open = 1; f->started = 0; f->depth = 0; f->pos = 0;
    if (f->kind == 2) call_stream(f, IFFCMD_INIT, 0, 0);
    D(0) = 0;
    return 0;
}

NATIVE(iff_ParseIFF)
{
    iff_t *f = iff_of(A(0));
    D(0) = !f || !f->open || f->writing ? (uint32_t)IFFERR_SYNTAX : (uint32_t)parse(f, (int)D(0));
    return 0;
}

static int32_t pop_write(iff_t *f);

NATIVE(iff_CloseIFF)
{
    iff_t *f = iff_of(A(0));
    if (!f || !f->open) return 0;
    if (f->writing) while (f->depth) pop_write(f);
    while (f->depth) pop(f);
    if (f->kind == 2) call_stream(f, IFFCMD_CLEANUP, 0, 0);
    f->open = 0;
    return 0;
}

NATIVE(iff_FreeIFF)
{
    iff_t *f = iff_of(A(0));
    if (!f) return 0;
    while (f->depth) pop(f);
    free_items(f->root);
    free(f->h);
    mem_free(f->g, 64); mem_free(f->scratch, 16); mem_free(f->cmd, 12);
    for (int i = 0; i < MAXIFF; i++) if (iffs[i] == f) iffs[i] = NULL;
    free(f);
    return 0;
}

NATIVE(iff_ReadChunkBytes)
{
    iff_t *f = iff_of(A(0));
    int32_t n = (int32_t)D(0);
    D(0) = (uint32_t)IFFERR_EOF;
    if (!f || !f->depth || n < 0) return 0;
    ctx_t *t = &f->st[f->depth - 1];
    uint32_t left = t->size > t->scan ? t->size - t->scan : 0;
    if ((uint32_t)n > left) n = (int32_t)left;
    int r = s_read(f, A(1), n);
    if (r) { D(0) = (uint32_t)r; return 0; }
    t->scan += (uint32_t)n;
    wr32(t->cn + 20, t->scan);
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(iff_ReadChunkRecords)
{
    iff_t *f = iff_of(A(0));
    uint32_t rs = D(0), nr = D(1);
    D(0) = (uint32_t)IFFERR_EOF;
    if (!f || !f->depth || !rs) return 0;
    ctx_t *t = &f->st[f->depth - 1];
    uint32_t left = t->size > t->scan ? t->size - t->scan : 0;
    if (nr > left / rs) nr = left / rs;
    int r = s_read(f, A(1), (int32_t)(nr * rs));
    if (r) { D(0) = (uint32_t)r; return 0; }
    t->scan += nr * rs;
    wr32(t->cn + 20, t->scan);
    D(0) = nr;
    return 0;
}

NATIVE(iff_PushChunk)
{
    iff_t *f = iff_of(A(0));
    uint32_t type = D(0), id = D(1), size = D(2);
    D(0) = (uint32_t)IFFERR_SYNTAX;
    if (!f || !f->open) return 0;
    if (!f->writing) {                  /* reading: a user context */
        ctx_t *t = push(f, id, type, size);
        D(0) = t ? 0 : (uint32_t)IFFERR_NOMEM;
        return 0;
    }
    int cont = is_container(id);
    if (!f->depth && !cont) return 0;
    if (f->depth && !cont) type = f->st[f->depth - 1].type;
    uint32_t sizepos = f->pos + 4;
    wr32(f->scratch, id);
    wr32(f->scratch + 4, cont && size != IFFSIZE_UNKNOWN ? size : size);
    wr32(f->scratch + 8, type);
    int r = s_write(f, f->scratch, cont ? 12 : 8);
    if (r) { D(0) = (uint32_t)r; return 0; }
    ctx_t *t = push(f, id, type, size);
    if (!t) { D(0) = (uint32_t)IFFERR_NOMEM; return 0; }
    t->sizepos = sizepos;
    if (cont) t->scan = 4;
    D(0) = 0;
    return 0;
}

static int32_t pop_write(iff_t *f)
{
    ctx_t *t = &f->st[f->depth - 1];
    int r = 0;
    if (t->size == IFFSIZE_UNKNOWN) {   /* patch the size now that it is known */
        uint32_t here = f->pos;
        wr32(f->scratch, t->scan);
        if (f->kind == 1) {
            if (dos_fh_seek(rd32(f->g), (int32_t)t->sizepos, -1) < 0) r = IFFERR_SEEK;
            else if (dos_fh_write(rd32(f->g), f->scratch, 4) != 4) r = IFFERR_WRITE;
            dos_fh_seek(rd32(f->g), (int32_t)here, -1);
        } else {
            r = s_seek(f, -(int32_t)(here - t->sizepos));
            if (!r) { r = call_stream(f, IFFCMD_WRITE, f->scratch, 4) ? IFFERR_WRITE : 0; }
            if (!r) r = s_seek(f, (int32_t)(here - t->sizepos - 4));
        }
        t->size = t->scan;
    } else if (t->scan != t->size) r = IFFERR_MANGLED;
    if (t->size & 1) { wr8(f->scratch, 0); int w = s_write(f, f->scratch, 1); if (!r) r = w; }
    pop(f);
    return r;
}

NATIVE(iff_PopChunk)
{
    iff_t *f = iff_of(A(0));
    D(0) = (uint32_t)IFFERR_EOF;
    if (!f || !f->depth) return 0;
    if (!f->writing) { pop(f); D(0) = 0; return 0; }
    D(0) = (uint32_t)pop_write(f);
    return 0;
}

NATIVE(iff_WriteChunkBytes)
{
    iff_t *f = iff_of(A(0));
    int32_t n = (int32_t)D(0);
    D(0) = (uint32_t)IFFERR_EOC;
    if (!f || !f->depth || !f->writing || n < 0) return 0;
    ctx_t *t = &f->st[f->depth - 1];
    if (t->size != IFFSIZE_UNKNOWN && t->scan + (uint32_t)n > t->size) n = (int32_t)(t->size - t->scan);
    int r = s_write(f, A(1), n);
    if (r) { D(0) = (uint32_t)r; return 0; }
    t->scan += (uint32_t)n;
    wr32(t->cn + 20, t->scan);
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(iff_WriteChunkRecords)
{
    uint32_t rs = D(0), nr = D(1);
    D(0) = rs * nr;
    iff_WriteChunkBytes(c);
    if ((int32_t)D(0) >= 0 && rs) D(0) /= rs;
    return 0;
}

static void handlers_from_array(iff_t *f, uint32_t arr, uint32_t n, int kind)
{
    for (uint32_t i = 0; i < n; i++) add_handler(f, rd32(arr + 8 * i), rd32(arr + 8 * i + 4), kind);
}

NATIVE(iff_PropChunk) { iff_t *f = iff_of(A(0)); if (f) add_handler(f, D(0), D(1), H_PROP); D(0) = 0; return 0; }
NATIVE(iff_StopChunk) { iff_t *f = iff_of(A(0)); if (f) add_handler(f, D(0), D(1), H_STOP); D(0) = 0; return 0; }
NATIVE(iff_CollectionChunk) { iff_t *f = iff_of(A(0)); if (f) add_handler(f, D(0), D(1), H_COLL); D(0) = 0; return 0; }
NATIVE(iff_StopOnExit) { iff_t *f = iff_of(A(0)); if (f) add_handler(f, D(0), D(1), H_EXIT); D(0) = 0; return 0; }
NATIVE(iff_PropChunks) { iff_t *f = iff_of(A(0)); if (f) handlers_from_array(f, A(1), D(0), H_PROP); D(0) = 0; return 0; }
NATIVE(iff_StopChunks) { iff_t *f = iff_of(A(0)); if (f) handlers_from_array(f, A(1), D(0), H_STOP); D(0) = 0; return 0; }
NATIVE(iff_CollectionChunks) { iff_t *f = iff_of(A(0)); if (f) handlers_from_array(f, A(1), D(0), H_COLL); D(0) = 0; return 0; }
NATIVE(iff_Handler) { D(0) = 0; return 0; }   /* Entry/ExitHandler: accepted, not called */

NATIVE(iff_FindProp)
{
    iff_t *f = iff_of(A(0));
    item_t *it = f ? find_item(f, D(0), D(1), 0, 0) : NULL;
    D(0) = it ? it->g : 0;
    return 0;
}

NATIVE(iff_FindCollection)
{
    iff_t *f = iff_of(A(0));
    item_t *it = f ? find_item(f, D(0), D(1), 1, 0) : NULL;
    D(0) = it ? it->g : 0;
    return 0;
}

NATIVE(iff_CurrentChunk)
{
    iff_t *f = iff_of(A(0));
    D(0) = f && f->depth ? f->st[f->depth - 1].cn : 0;
    return 0;
}

NATIVE(iff_ParentChunk)
{
    uint32_t cn = A(0);
    D(0) = 0;
    for (int i = 0; i < MAXIFF; i++) {
        iff_t *f = iffs[i];
        if (!f) continue;
        for (int d = 1; d < f->depth; d++) if (f->st[d].cn == cn) { D(0) = f->st[d - 1].cn; return 0; }
    }
    return 0;
}

NATIVE(iff_FindPropContext)
{
    iff_t *f = iff_of(A(0));
    D(0) = 0;
    if (!f) return 0;
    for (int d = f->depth - 1; d >= 0; d--)
        if (f->st[d].id == ID_FORM || f->st[d].id == ID_LIST) { D(0) = f->st[d].cn; return 0; }
    return 0;
}

/* local context items: LocalContextItem header, then the data */
static item_t *loose[256];

NATIVE(iff_AllocLocalItem)
{
    uint32_t size = D(3), g = mem_alloc(LCI_HDR + size, MEMF_PUBLIC | MEMF_CLEAR);
    D(0) = 0;
    if (!g) return 0;
    wr32(g + 8, D(1)); wr32(g + 12, D(0)); wr32(g + 16, D(2));
    item_t *it = calloc(1, sizeof *it);
    it->type = rd32(g + 12); it->id = rd32(g + 8); it->ident = rd32(g + 16); it->g = g; it->gsize = LCI_HDR + size; it->kind = 2;
    for (int i = 0; i < 256; i++) if (!loose[i]) { loose[i] = it; break; }
    D(0) = g;
    return 0;
}

static item_t *take_loose(uint32_t g)
{
    for (int i = 0; i < 256; i++) if (loose[i] && loose[i]->g == g) { item_t *it = loose[i]; loose[i] = NULL; return it; }
    return NULL;
}

NATIVE(iff_LocalItemData) { D(0) = A(0) ? A(0) + LCI_HDR : 0; return 0; }
NATIVE(iff_FreeLocalItem) { item_t *it = take_loose(A(0)); if (it) free_items(it); return 0; }

NATIVE(iff_StoreLocalItem)
{
    iff_t *f = iff_of(A(0));
    item_t *it = take_loose(A(1));
    uint32_t pos = D(0);
    D(0) = (uint32_t)IFFERR_NOSCOPE;
    if (!f || !it) return 0;
    if (pos == IFFSLI_ROOT || !f->depth) { it->next = f->root; f->root = it; D(0) = 0; return 0; }
    ctx_t *t = &f->st[f->depth - 1];
    if (pos == IFFSLI_PROP) { ctx_t *s = prop_scope(f); if (s) t = s; }
    it->next = t->items;
    t->items = it;
    D(0) = 0;
    return 0;
}

NATIVE(iff_StoreItemInContext)
{
    iff_t *f = iff_of(A(0));
    item_t *it = take_loose(A(1));
    if (!f || !it) return 0;
    for (int d = 0; d < f->depth; d++)
        if (f->st[d].cn == A(2)) { it->next = f->st[d].items; f->st[d].items = it; return 0; }
    it->next = f->root;
    f->root = it;
    return 0;
}

NATIVE(iff_FindLocalItem)
{
    iff_t *f = iff_of(A(0));
    item_t *it = f ? find_item(f, D(0), D(1), 2, D(2)) : NULL;
    D(0) = it ? it->g : 0;
    return 0;
}

NATIVE(iff_Zero) { D(0) = 0; return 0; }

static int good_char(int ch) { return ch >= 0x20 && ch <= 0x7E; }

NATIVE(iff_GoodID)
{
    uint32_t id = D(0);
    int ok = (id >> 24) != ' ';
    for (int s = 24; s >= 0; s -= 8) if (!good_char((int)(id >> s) & 0xFF)) ok = 0;
    D(0) = ok ? (uint32_t)-1 : 0;
    return 0;
}

NATIVE(iff_GoodType)
{
    uint32_t id = D(0);
    int ok = (id >> 24) != ' ';
    for (int s = 24; s >= 0; s -= 8) {
        int ch = (int)(id >> s) & 0xFF;
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ')) ok = 0;
    }
    D(0) = ok ? (uint32_t)-1 : 0;
    return 0;
}

NATIVE(iff_IDtoStr)
{
    uint32_t id = D(0), b = A(0);
    for (int i = 0; i < 4; i++) wr8(b + (uint32_t)i, id >> (24 - 8 * i));
    wr8(b + 4, 0);
    D(0) = b;
    return 0;
}

static const native_def_t iff_natives[] = {
    { "AllocIFF", iff_AllocIFF }, { "OpenIFF", iff_OpenIFF }, { "ParseIFF", iff_ParseIFF }, { "CloseIFF", iff_CloseIFF },
    { "FreeIFF", iff_FreeIFF }, { "ReadChunkBytes", iff_ReadChunkBytes }, { "WriteChunkBytes", iff_WriteChunkBytes },
    { "ReadChunkRecords", iff_ReadChunkRecords }, { "WriteChunkRecords", iff_WriteChunkRecords },
    { "PushChunk", iff_PushChunk }, { "PopChunk", iff_PopChunk }, { "EntryHandler", iff_Handler }, { "ExitHandler", iff_Handler },
    { "PropChunk", iff_PropChunk }, { "PropChunks", iff_PropChunks }, { "StopChunk", iff_StopChunk }, { "StopChunks", iff_StopChunks },
    { "CollectionChunk", iff_CollectionChunk }, { "CollectionChunks", iff_CollectionChunks }, { "StopOnExit", iff_StopOnExit },
    { "FindProp", iff_FindProp }, { "FindCollection", iff_FindCollection }, { "FindPropContext", iff_FindPropContext },
    { "CurrentChunk", iff_CurrentChunk }, { "ParentChunk", iff_ParentChunk },
    { "AllocLocalItem", iff_AllocLocalItem }, { "LocalItemData", iff_LocalItemData }, { "SetLocalItemPurge", iff_Zero },
    { "FreeLocalItem", iff_FreeLocalItem }, { "FindLocalItem", iff_FindLocalItem }, { "StoreLocalItem", iff_StoreLocalItem },
    { "StoreItemInContext", iff_StoreItemInContext }, { "InitIFF", iff_InitIFF }, { "InitIFFasDOS", iff_InitIFFasDOS },
    { "InitIFFasClip", iff_InitIFFasClip }, { "OpenClipboard", iff_Zero }, { "CloseClipboard", iff_Zero },
    { "GoodID", iff_GoodID }, { "GoodType", iff_GoodType }, { "IDtoStr", iff_IDtoStr },
    { 0, 0 }
};

void iffparse_init(void) { hle_register("iffparse.library", iff_natives); }
