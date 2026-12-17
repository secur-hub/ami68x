/* Common OS-emulation infrastructure: guest heap, strings, exec lists,
 * library creation and the native-call dispatcher. */
#include "os.h"
#include "lvo.h"
#include "gfx.h"
#include <stdlib.h>
#include <ctype.h>

/* ------------------------------------------------------------------ */
/* Guest heap: first-fit free lists for chip and fast RAM.             */

typedef struct { uint32_t a, n; } span_t;
typedef struct { span_t *v; int n, cap; uint32_t lo, hi; } heap_t;
static heap_t heaps[2];   /* 0 = chip, 1 = fast */

static void heap_insert(heap_t *h, int i, uint32_t a, uint32_t n)
{
    if (h->n == h->cap) {
        h->cap = h->cap ? h->cap * 2 : 64;
        h->v = realloc(h->v, h->cap * sizeof(span_t));
        if (!h->v) fatal("out of memory");
    }
    memmove(&h->v[i + 1], &h->v[i], (h->n - i) * sizeof(span_t));
    h->v[i].a = a;
    h->v[i].n = n;
    h->n++;
}

static void heap_del(heap_t *h, int i)
{
    memmove(&h->v[i], &h->v[i + 1], (h->n - i - 1) * sizeof(span_t));
    h->n--;
}

static uint32_t heap_alloc(heap_t *h, uint32_t n, int reverse)
{
    if (reverse) {
        for (int i = h->n - 1; i >= 0; i--) {
            if (h->v[i].n < n) continue;
            h->v[i].n -= n;
            uint32_t a = h->v[i].a + h->v[i].n;
            if (!h->v[i].n) heap_del(h, i);
            return a;
        }
        return 0;
    }
    for (int i = 0; i < h->n; i++) {
        if (h->v[i].n < n) continue;
        uint32_t a = h->v[i].a;
        h->v[i].a += n;
        h->v[i].n -= n;
        if (!h->v[i].n) heap_del(h, i);
        return a;
    }
    return 0;
}

static void heap_free(heap_t *h, uint32_t a, uint32_t n)
{
    int lo = 0, hi = h->n;
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (h->v[mid].a < a) lo = mid + 1; else hi = mid;
    }
    /* lo = first span starting at or after a */
    if ((lo < h->n && a + n > h->v[lo].a) || (lo > 0 && h->v[lo - 1].a + h->v[lo - 1].n > a)) {
        warn("FreeMem($%08x, %u): memory was not allocated (double free?)", a, n);
        return;
    }
    int merged_prev = lo > 0 && h->v[lo - 1].a + h->v[lo - 1].n == a;
    int merged_next = lo < h->n && a + n == h->v[lo].a;
    if (merged_prev && merged_next) {
        h->v[lo - 1].n += n + h->v[lo].n;
        heap_del(h, lo);
    } else if (merged_prev) {
        h->v[lo - 1].n += n;
    } else if (merged_next) {
        h->v[lo].a = a;
        h->v[lo].n += n;
    } else {
        heap_insert(h, lo, a, n);
    }
}

void mem_alloc_init(void)
{
    heaps[0].lo = 0x1000; heaps[0].hi = CHIP_BASE + CHIP_SIZE;
    heaps[1].lo = FAST_BASE; heaps[1].hi = FAST_BASE + g_fast_size;
    heap_insert(&heaps[0], 0, heaps[0].lo, heaps[0].hi - heaps[0].lo);
    heap_insert(&heaps[1], 0, heaps[1].lo, heaps[1].hi - heaps[1].lo);
}

static inline uint32_t round8(uint32_t n) { return (n + 7) & ~7u; }

/* ExecBase->MemList: a MemHeader per heap, mh_Free kept up to date (some
   programs read it there instead of calling AvailMem) */
static uint32_t memhdr[2], used[2];

static void mh_update(int i)
{
    if (memhdr[i]) wr32(memhdr[i] + 28, heaps[i].hi - heaps[i].lo - used[i]);
}

void mem_set_headers(uint32_t chip, uint32_t fast)
{
    memhdr[0] = chip; memhdr[1] = fast;
    mh_update(0); mh_update(1);
}

static int heap_of(uint32_t a) { return a >= heaps[1].lo && a < heaps[1].hi; }

/* Small blocks (up to QMAX bytes) are kept on per-size free lists when
 * freed and handed out again first: programs allocate and free lots of
 * small, equal-sized blocks, and the span list stays short.  The lists are
 * linked through the blocks themselves.  When a larger request finds no
 * room they are given back to the spans (and coalesced). */
#define QMAX 2048
#define QCLASSES (QMAX / 8 + 1)
static uint32_t qhead[2][QCLASSES];
static uint32_t qbytes[2];

static void q_drain(int hi)
{
    for (int k = 1; k < QCLASSES; k++)
        while (qhead[hi][k]) {
            uint32_t a = qhead[hi][k];
            qhead[hi][k] = rd32(a);
            heap_free(&heaps[hi], a, (uint32_t)k * 8);
        }
    qbytes[hi] = 0;
}

static uint32_t heap_take(int hi, uint32_t n, int rev)
{
    if (!rev && n <= QMAX && qhead[hi][n / 8]) {
        uint32_t a = qhead[hi][n / 8];
        qhead[hi][n / 8] = rd32(a);
        qbytes[hi] -= n;
        return a;
    }
    uint32_t a = heap_alloc(&heaps[hi], n, rev);
    if (!a && qbytes[hi]) { q_drain(hi); a = heap_alloc(&heaps[hi], n, rev); }
    return a;
}

uint32_t mem_alloc(uint32_t size, uint32_t flags)
{
    if (size == 0) return 0;
    if (size > 0xFFFFFFF0u) return 0;
    uint32_t n = round8(size), a = 0;
    int rev = (flags & MEMF_REVERSE) != 0;
    if (!(flags & MEMF_CHIP)) a = heap_take(1, n, rev);
    if (!a) a = heap_take(0, n, rev);
    if (a && (flags & MEMF_CLEAR)) memset(H(a), 0, n);
    if (a) { int i = heap_of(a); used[i] += n; mh_update(i); }
    return a;
}

void mem_free(uint32_t addr, uint32_t size)
{
    if (!addr || !size) return;
    uint32_t n = round8(size);
    for (int i = 0; i < 2; i++) {
        if (addr >= heaps[i].lo && addr + n <= heaps[i].hi) {
            used[i] -= n < used[i] ? n : used[i];
            mh_update(i);
            if (n <= QMAX && !(addr & 7)) {
                wr32(addr, qhead[i][n / 8]);
                qhead[i][n / 8] = addr;
                qbytes[i] += n;
            } else heap_free(&heaps[i], addr, n);
            return;
        }
    }
    warn("FreeMem($%08x, %u): not a heap address", addr, size);
}

uint32_t mem_avail(uint32_t flags)
{
    uint32_t total = 0, largest = 0;
    for (int i = 0; i < 2; i++) {
        if (i == 1 && (flags & MEMF_CHIP)) continue;
        if (i == 0 && (flags & MEMF_FAST)) continue;
        if (flags & MEMF_TOTAL) { total += heaps[i].hi - heaps[i].lo; continue; }
        total += qbytes[i];
        for (int j = 0; j < heaps[i].n; j++) {
            total += heaps[i].v[j].n;
            if (heaps[i].v[j].n > largest) largest = heaps[i].v[j].n;
        }
    }
    return (flags & MEMF_LARGEST) ? largest : total;
}

/* ------------------------------------------------------------------ */
/* Strings                                                             */

char *host_str(uint32_t a)
{
    if (!a) return strdup("");
    size_t n = 0;
    while (mem_valid(a + (uint32_t)n, 1) && g_mem[a + n]) n++;
    char *s = malloc(n + 1);
    memcpy(s, H(a), n);
    s[n] = 0;
    return s;
}

char *host_bstr(uint32_t bptr)
{
    uint32_t a = BADDR(bptr);
    if (!a) return strdup("");
    uint32_t n = rd8(a);
    char *s = malloc(n + 1);
    memcpy(s, H(a + 1), n);
    s[n] = 0;
    return s;
}

uint32_t guest_strdup(const char *s)
{
    uint32_t n = (uint32_t)strlen(s) + 1;
    uint32_t a = mem_alloc(n, MEMF_PUBLIC);
    if (a) memcpy(H(a), s, n);
    return a;
}

void guest_strncpy(uint32_t dst, const char *s, uint32_t max)
{
    if (!max) return;
    uint32_t n = (uint32_t)strlen(s);
    if (n > max - 1) n = max - 1;
    memcpy(H(dst), s, n);
    g_mem[dst + n] = 0;
}

uint32_t guest_bstr(const char *s)
{
    uint32_t n = (uint32_t)strlen(s);
    if (n > 255) n = 255;
    uint32_t a = mem_alloc(n + 2, MEMF_PUBLIC | MEMF_CLEAR);
    g_mem[a] = (uint8_t)n;
    memcpy(H(a + 1), s, n);
    return MKBADDR(a);
}

/* ------------------------------------------------------------------ */
/* exec lists                                                          */

void list_init(uint32_t l)
{
    wr32(l + LH_HEAD, l + LH_TAIL);
    wr32(l + LH_TAIL, 0);
    wr32(l + LH_TAILPRED, l);
}

void list_addtail(uint32_t l, uint32_t n)
{
    uint32_t tail = rd32(l + LH_TAILPRED);
    wr32(n + LN_SUCC, l + LH_TAIL);
    wr32(n + LN_PRED, tail);
    wr32(tail + LN_SUCC, n);
    wr32(l + LH_TAILPRED, n);
}

void list_addhead(uint32_t l, uint32_t n)
{
    uint32_t head = rd32(l + LH_HEAD);
    wr32(n + LN_SUCC, head);
    wr32(n + LN_PRED, l);
    wr32(head + LN_PRED, n);
    wr32(l + LH_HEAD, n);
}

void list_remove(uint32_t n)
{
    uint32_t succ = rd32(n + LN_SUCC), pred = rd32(n + LN_PRED);
    wr32(pred + LN_SUCC, succ);
    wr32(succ + LN_PRED, pred);
}

uint32_t list_remhead(uint32_t l)
{
    uint32_t n = rd32(l + LH_HEAD);
    if (!rd32(n + LN_SUCC)) return 0;
    list_remove(n);
    return n;
}

/* ------------------------------------------------------------------ */
/* Native calls                                                        */

typedef struct {
    const char *lib, *name, *args;
    native_fn fn;
    uint32_t stub;
    uint8_t warned;
} hle_entry_t;

#define MAX_HLE 0xFF0
static hle_entry_t hle[MAX_HLE];
static uint32_t nhle = 1;

typedef struct { const char *lib; const native_def_t *defs; } impl_t;
static impl_t impls[64];
static int nimpls;

static uint32_t stub_pool, stub_left;

void hle_register(const char *lib, const native_def_t *defs)
{
    impls[nimpls].lib = lib;
    impls[nimpls].defs = defs;
    nimpls++;
}

static native_fn find_impl(const char *lib, const char *name)
{
    for (int i = 0; i < nimpls; i++) {
        if (strcmp(impls[i].lib, lib)) continue;
        for (const native_def_t *d = impls[i].defs; d->name; d++)
            if (!strcmp(d->name, name)) return d->fn;
    }
    return NULL;
}

static uint32_t new_hle(const char *lib, const char *name, const char *args, native_fn fn)
{
    if (nhle >= MAX_HLE) fatal("too many native functions");
    uint32_t id = nhle++;
    if (stub_left < 2) {
        stub_pool = mem_alloc(1024, MEMF_PUBLIC);
        stub_left = 1024;
    }
    hle[id].lib = lib;
    hle[id].name = name;
    hle[id].args = args;
    hle[id].fn = fn;
    hle[id].stub = stub_pool;
    wr16_raw(stub_pool, LINEA_BASE | id);
    stub_pool += 2;
    stub_left -= 2;
    return id;
}

/* the stub of a line-A opcode (a library vector that is one, not a JMP) */
uint32_t hle_stub_of_op(uint32_t op)
{
    uint32_t id = op & 0x0FFF;
    return (op & 0xF000) == 0xA000 && id < nhle ? hle[id].stub : 0;
}

uint32_t hle_stub_for(const char *lib, const char *fn)
{
    native_fn f = find_impl(lib, fn);
    if (!f) fatal("internal: no native %s/%s", lib, fn);
    return hle[new_hle(lib, fn, "", f)].stub;
}

const char *hle_name(uint32_t id)
{
    static char buf[128];
    if (id >= nhle) return "?";
    snprintf(buf, sizeof buf, "%s/%s", hle[id].lib, hle[id].name);
    return buf;
}

NATIVE(lib_open)    { uint32_t b = A(6); wr16(b + LIB_OPENCNT, rd16(b + LIB_OPENCNT) + 1); D(0) = b; return 0; }
NATIVE(lib_close)   { uint32_t b = A(6); uint32_t n = rd16(b + LIB_OPENCNT); if (n) wr16(b + LIB_OPENCNT, n - 1); D(0) = 0; return 0; }
NATIVE(lib_expunge) { D(0) = 0; return 0; }
NATIVE(lib_null)    { D(0) = 0; return 0; }

static const lvo_lib_t *find_lvo(const char *name)
{
    for (const lvo_lib_t *l = lvo_libs; l->lib; l++)
        if (!strcmp(l->lib, name)) return l;
    return NULL;
}

typedef struct { char name[48]; uint32_t base; } libent_t;
static libent_t libs[64];
static int nlibs;

uint32_t lib_base(const char *name)
{
    for (int i = 0; i < nlibs; i++)
        if (!strcasecmp(libs[i].name, name)) return libs[i].base;
    return 0;
}

uint32_t make_library(const char *name, uint32_t possize, int version, int revision)
{
    const lvo_lib_t *t = find_lvo(name);
    int bias = t ? t->bias : 30;
    int nstd = bias / 6 - 1;
    int nfn = t ? t->n : 0;
    uint32_t negsize = (uint32_t)((nstd + nfn) * 6 + 3) & ~3u;
    possize = (possize + 3) & ~3u;
    uint32_t mem = mem_alloc(negsize + possize, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t base = mem + negsize;
    int is_dev = strstr(name, ".device") != NULL;

    static const char *stdnames[] = { "Open", "Close", "Expunge", "Reserved", "BeginIO", "AbortIO" };
    for (int i = 0; i < nstd + nfn; i++) {
        uint32_t slot = base - 6 * (uint32_t)(i + 1);
        const char *fname, *args = "";
        native_fn fn;
        if (i < nstd) {
            fname = i < 6 ? stdnames[i] : "Reserved";
            fn = find_impl(name, fname);
            if (!fn) fn = i == 0 ? lib_open : i == 1 ? lib_close : i == 2 ? lib_expunge : lib_null;
        } else {
            fname = t->fns[i - nstd].name;
            args = t->fns[i - nstd].args;
            if (!*fname) {                     /* named by its offset: "(private -0x1F8)" */
                char pn[32];
                snprintf(pn, sizeof pn, "(private -0x%X)", 6 * (i + 1));
                fn = find_impl(name, pn);
                fname = strdup(pn);
            } else fn = find_impl(name, fname);
        }
        uint32_t id = new_hle(name, fname, args, fn);
        if (i == nstd && !strcmp(name, "dos.library")) {
            /* Kickstart 1.x: each dos.library vector is MOVEQ #global,D0 ;
             * BRA.W to the BCPL call; MetaComCo's programs (ABasiC) enter
             * at -28, past the MOVEQ, with their own D0, to call a BCPL
             * routine of AmigaDOS. Open is a line-A here, the BCPL call
             * the next one; each returns by itself. */
            uint32_t bid = new_hle(name, "(BCPL -28)", "global/D0,arg1/D1,arg2/D2,arg3/D3,arg4/D4", find_impl(name, "(BCPL -28)"));
            wr16_raw(slot, LINEA_BASE | id);
            wr16_raw(slot + 2, LINEA_BASE | bid);
            wr16_raw(slot + 4, 0x4E75);
            continue;
        }
        wr16_raw(slot, 0x4EF9);                /* JMP abs.l */
        wr32_raw(slot + 2, hle[id].stub);
    }
    uint32_t nm = guest_strdup(name);
    char idstr[96];
    snprintf(idstr, sizeof idstr, "%s %d.%d (ami68x native)\r\n", name, version, revision);
    wr8(base + LN_TYPE, is_dev ? NT_DEVICE : NT_LIBRARY);
    wr32(base + LN_NAME, nm);
    wr8(base + LIB_FLAGS, 6);
    wr16(base + LIB_NEGSIZE, negsize);
    wr16(base + LIB_POSSIZE, possize);
    wr16(base + LIB_VERSION, version);
    wr16(base + LIB_REVISION, revision);
    wr32(base + LIB_IDSTRING, guest_strdup(idstr));

    if (nlibs < 64) {
        snprintf(libs[nlibs].name, sizeof libs[nlibs].name, "%s", name);
        libs[nlibs].base = base;
        nlibs++;
    }
    if (g_execbase) list_addtail(g_execbase + (is_dev ? 350 : 378), base);   /* DeviceList / LibList */
    return base;
}

/* ------------------------------------------------------------------ */
/* Dispatcher                                                          */

static int looks_like_string(const char *argname)
{
    static const char *keys[] = { "name", "Name", "str", "Str", "template", "format", "Format", "fmt", "string", "String", "path", "pattern", "command", 0 };
    for (int i = 0; keys[i]; i++) if (strstr(argname, keys[i])) return 1;
    return 0;
}

static void trace_args(cpu_t *c, const hle_entry_t *e)
{
    tracef("[%s] %s(", e->lib, e->name);
    const char *p = e->args;
    int first = 1;
    while (p && *p) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        char item[64];
        snprintf(item, sizeof item, "%.*s", (int)len, p);
        char *slash = strchr(item, '/');
        if (slash) {
            *slash = 0;
            int isa = slash[1] == 'A', r = slash[2] - '0';
            uint32_t v = isa ? c->a[r & 7] : c->d[r & 7];
            tracef("%s%s=", first ? "" : ", ", item);
            if (looks_like_string(item) && v && mem_valid(v, 1)) {
                char *s = host_str(v);
                tracef("\"%.60s\"", s);
                free(s);
            } else {
                tracef("$%x", v);
            }
            first = 0;
        }
        p = comma ? comma + 1 : NULL;
    }
    tracef(")");
}

/* WHDLoad mode: the resload tower's line-A opcodes, not the OS's */
int (*g_hle_hook)(cpu_t *c, uint32_t id);

int hle_dispatch(cpu_t *c, uint32_t id)
{
    if (g_hle_hook) return g_hle_hook(c, id);
    if (id == HLE_RET) { c->stop_run = 1; return 1; }
    if (id == HLE_EXIT) os_exit((int)c->d[0]);
    if (id >= nhle) guru(c, "unknown line-A opcode $%04x at $%08x", LINEA_BASE | id, c->cur ? c->cur->pc : 0);

    exec_maybe_yield();                 /* time slice: another task may run first */
    gfx_keepalive();                    /* the host's windows stay drawn and responsive */
    hle_entry_t *e = &hle[id];
    if (!e->fn) {
        if (g_strict) {
            if (g_trace_calls) { trace_args(c, e); tracef("\n"); }
            guru(c, "unimplemented library function %s/%s", e->lib, e->name);
        }
        if (!e->warned || g_trace_calls) {
            warn("unimplemented: %s/%s (returns 0)", e->lib, e->name);
            e->warned = 1;
        }
        c->d[0] = 0;
        return 0;
    }
    if (g_trace_calls) {
        trace_args(c, e);
        tracef("\n");
        int r = e->fn(c);
        tracef("[%s]   = $%x\n", e->lib, c->d[0]);
        return r;
    }
    return e->fn(c);
}
