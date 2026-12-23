/* utility.library, the math libraries, timer.device, and library opening.
 *
 * The math libraries are where "translate the CPU, run the OS natively"
 * pays off most: a 68000 program calling mathieeedoubtrans/IEEEDPSin runs
 * the host's libm at full speed instead of an emulated software FPU. */
#include "os.h"
#include "gfx.h"
#include <math.h>
#include <stdlib.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>

/* ------------------------------------------------------------------ */
/* utility.library                                                     */

#define TAG_DONE   0
#define TAG_IGNORE 1
#define TAG_MORE   2
#define TAG_SKIP   3
#define TAG_USER   0x80000000u

NATIVE(ut_SMult32)   { D(0) = (uint32_t)((int32_t)D(0) * (int32_t)D(1)); return 0; }
NATIVE(ut_UMult32)   { D(0) = D(0) * D(1); return 0; }
NATIVE(ut_SMult64)   { int64_t r = (int64_t)(int32_t)D(0) * (int32_t)D(1); D(0) = (uint32_t)((uint64_t)r >> 32); D(1) = (uint32_t)r; return 0; }
NATIVE(ut_UMult64)   { uint64_t r = (uint64_t)D(0) * D(1); D(0) = (uint32_t)(r >> 32); D(1) = (uint32_t)r; return 0; }

NATIVE(ut_SDivMod32)
{
    int32_t a = (int32_t)D(0), b = (int32_t)D(1);
    if (b == 0) guru(c, "utility.library/SDivMod32: division by zero");
    if (a == INT32_MIN && b == -1) { D(0) = (uint32_t)a; D(1) = 0; return 0; }
    D(0) = (uint32_t)(a / b);
    D(1) = (uint32_t)(a % b);
    return 0;
}

NATIVE(ut_UDivMod32)
{
    if (D(1) == 0) guru(c, "utility.library/UDivMod32: division by zero");
    uint32_t q = D(0) / D(1), r = D(0) % D(1);
    D(0) = q; D(1) = r;
    return 0;
}

static int l1_upper(int ch)
{
    ch &= 0xFF;
    if (ch >= 'a' && ch <= 'z') return ch - 32;
    if (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7) return ch - 32;
    return ch;
}

static int l1_lower(int ch)
{
    ch &= 0xFF;
    if (ch >= 'A' && ch <= 'Z') return ch + 32;
    if (ch >= 0xC0 && ch <= 0xDE && ch != 0xD7) return ch + 32;
    return ch;
}

NATIVE(ut_ToUpper) { D(0) = (uint32_t)l1_upper((int)D(0)); return 0; }
NATIVE(ut_ToLower) { D(0) = (uint32_t)l1_lower((int)D(0)); return 0; }

static int32_t stricmp_n(uint32_t a, uint32_t b, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        int x = l1_upper((int)rd8(a + i)), y = l1_upper((int)rd8(b + i));
        if (x != y) return x < y ? -1 : 1;
        if (!x) break;
    }
    return 0;
}

NATIVE(ut_Stricmp)  { D(0) = (uint32_t)stricmp_n(A(0), A(1), 0xFFFFFFFFu); return 0; }
NATIVE(ut_Strnicmp) { D(0) = (uint32_t)stricmp_n(A(0), A(1), D(0)); return 0; }

/* Walk a tag list, following TAG_MORE / TAG_SKIP. */
static uint32_t next_tag(uint32_t *pp)
{
    uint32_t p = *pp;
    while (p) {
        uint32_t tag = rd32(p);
        switch (tag) {
        case TAG_DONE:   *pp = 0; return 0;
        case TAG_MORE:   p = rd32(p + 4); continue;
        case TAG_IGNORE: p += 8; continue;
        case TAG_SKIP:   p += 8 * (rd32(p + 4) + 1); continue;
        default:         *pp = p + 8; return p;
        }
    }
    *pp = 0;
    return 0;
}

static uint32_t find_tag(uint32_t tag, uint32_t list)
{
    uint32_t t;
    while ((t = next_tag(&list))) if (rd32(t) == tag) return t;
    return 0;
}

NATIVE(ut_FindTagItem) { D(0) = find_tag(D(0), A(0)); return 0; }
NATIVE(ut_GetTagData)  { uint32_t t = find_tag(D(0), A(0)); D(0) = t ? rd32(t + 4) : D(1); return 0; }

NATIVE(ut_NextTagItem)
{
    uint32_t pp = A(0), p = rd32(pp);
    uint32_t t = next_tag(&p);
    wr32(pp, p);
    D(0) = t;
    return 0;
}

NATIVE(ut_TagInArray)
{
    for (uint32_t p = A(0); rd32(p) != TAG_DONE; p += 4)
        if (rd32(p) == D(0)) { D(0) = DOSTRUE; return 0; }
    D(0) = 0;
    return 0;
}

static int in_array(uint32_t arr, uint32_t tag)
{
    for (uint32_t p = arr; p && rd32(p) != TAG_DONE; p += 4) if (rd32(p) == tag) return 1;
    return 0;
}

/* FilterTagItems(tagList, filterArray, logic): TAGFILTER_AND keeps the tags in the array,
 * TAGFILTER_NOT drops them; a dropped tag becomes TAG_IGNORE */
NATIVE(ut_FilterTagItems)
{
    uint32_t tl = A(0), n = 0, t;
    while ((t = next_tag(&tl))) {
        int keep = in_array(A(1), rd32(t)) == (D(0) == 0);
        if (keep) n++; else wr32(t, 1);
    }
    D(0) = n;
    return 0;
}

NATIVE(ut_PackBoolTags)
{
    uint32_t flags = D(0), t, tl = A(0);
    while ((t = next_tag(&tl))) {
        uint32_t m = find_tag(rd32(t), A(1));
        if (!m) continue;
        if (rd32(t + 4)) flags |= rd32(m + 4); else flags &= ~rd32(m + 4);
    }
    D(0) = flags;
    return 0;
}

/* Pack/UnpackStructureTags: a pack table (utility/pack.h) maps tags to fields of a structure.
 * Entry: bit31 signed (flip for bits), bit30 no-unpack, bit29 no-pack, bits27-28 size
 * (byte/word/long/bit), bits16-25 tag - tagbase, bits13-15 bit number, bits0-12 offset */
static uint32_t pack_find(uint32_t table, uint32_t tag)
{
    if (!table) return 0;
    uint32_t base = rd32(table), p = table + 4, e;
    for (int guard = 0; guard < 4096 && (e = rd32(p)) != 0; guard++, p += 4) {
        if (e == 0xFFFFFFFFu) { base = rd32(p + 4); p += 4; continue; }
        if (base + ((e >> 16) & 0x3FF) == tag) return p;
    }
    return 0;
}

static int pack_tags(uint32_t pack, uint32_t table, uint32_t tl, int unpack)
{
    uint32_t t;
    int n = 0;
    while ((t = next_tag(&tl))) {
        uint32_t ep = pack_find(table, rd32(t));
        if (!ep) continue;
        uint32_t e = rd32(ep), a = pack + (e & 0x1FFF), v = rd32(t + 4);
        int sz = (int)((e >> 27) & 3), sgn = (int)(e >> 31), bit = (int)((e >> 13) & 7);
        if (unpack ? (e & 0x40000000u) : (e & 0x20000000u)) continue;
        if (unpack) {
            uint32_t r;
            switch (sz) {
            case 0:  r = rd8(a);  if (sgn) r = (uint32_t)(int32_t)(int8_t)r; break;
            case 1:  r = rd16(a); if (sgn) r = (uint32_t)(int32_t)(int16_t)r; break;
            case 2:  r = rd32(a); break;
            default: r = (rd8(a) >> bit) & 1; if (sgn) r ^= 1; break;
            }
            wr32(t + 4, r);
        } else {
            switch (sz) {
            case 0:  wr8(a, v); break;
            case 1:  wr16(a, v); break;
            case 2:  wr32(a, v); break;
            default: { int on = (v != 0) ^ sgn; uint32_t b = rd8(a); wr8(a, on ? b | (1u << bit) : b & ~(1u << bit)); break; }
            }
        }
        n++;
    }
    return n;
}

NATIVE(ut_PackStructureTags)   { D(0) = (uint32_t)pack_tags(A(0), A(1), A(2), 0); return 0; }
NATIVE(ut_UnpackStructureTags) { D(0) = (uint32_t)pack_tags(A(0), A(1), A(2), 1); return 0; }

NATIVE(ut_AllocateTagItems)
{
    uint32_t n = D(0);
    uint32_t a = mem_alloc(n * 8 + 8, MEMF_PUBLIC | MEMF_CLEAR);
    if (a) { wr32(a, n * 8 + 8); a += 8; }
    D(0) = a;
    return 0;
}

NATIVE(ut_FreeTagItems) { if (A(0)) mem_free(A(0) - 8, rd32(A(0) - 8)); return 0; }

NATIVE(ut_CloneTagItems)
{
    uint32_t n = 0, p = A(0), t;
    while ((t = next_tag(&p))) n++;
    uint32_t a = mem_alloc(n * 8 + 16, MEMF_PUBLIC | MEMF_CLEAR);
    if (!a) { D(0) = 0; return 0; }
    wr32(a, n * 8 + 16);
    a += 8;
    p = A(0);
    for (uint32_t i = 0; (t = next_tag(&p)); i++) { wr32(a + 8 * i, rd32(t)); wr32(a + 8 * i + 4, rd32(t + 4)); }
    D(0) = a;
    return 0;
}

/* RefreshTagItemClones(clone, original): the clone takes the original's items again */
NATIVE(ut_RefreshTagItemClones)
{
    uint32_t p = A(1), t, a = A(0), i = 0;
    if (!a) return 0;
    for (; (t = next_tag(&p)); i++) { wr32(a + 8 * i, rd32(t)); wr32(a + 8 * i + 4, rd32(t + 4)); }
    wr32(a + 8 * i, TAG_DONE);
    return 0;
}

/* MapTags(tagList, mapList, mapType): rename tags; MAP_REMOVE_NOT_FOUND drops the unmapped ones */
NATIVE(ut_MapTags)
{
    uint32_t p = A(0), t;
    while ((t = next_tag(&p))) {
        uint32_t m = find_tag(rd32(t), A(1));
        if (m) wr32(t, rd32(m + 4));
        else if (D(0) == 0) wr32(t, 1);
    }
    return 0;
}

/* FilterTagChanges(changeList, originalList, apply): drop the items that change nothing */
NATIVE(ut_FilterTagChanges)
{
    uint32_t p = A(0), t;
    while ((t = next_tag(&p))) {
        uint32_t o = find_tag(rd32(t), A(1));
        if (!o) continue;
        if (rd32(o + 4) == rd32(t + 4)) wr32(t, 1);
        else if (D(0)) wr32(o + 4, rd32(t + 4));
    }
    return 0;
}

NATIVE(ut_CallHookPkt)
{
    uint32_t hook = A(0);
    /* struct Hook: h_MinNode(8), h_Entry(8), h_SubEntry(12), h_Data(16) */
    uint32_t entry = rd32(hook + 8);
    cpu_call(c, entry);
    return 0;
}

static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
static int leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

NATIVE(ut_Amiga2Date)
{
    uint32_t s = D(0), cd = A(0);
    uint32_t days = s / 86400, rem = s % 86400;
    wr16(cd + 0, rem % 60);
    wr16(cd + 2, (rem / 60) % 60);
    wr16(cd + 4, rem / 3600);
    wr16(cd + 12, (days + 0) % 7);   /* 1978-01-01 was a Sunday */
    int y = 1978;
    while (days >= (uint32_t)(leap(y) ? 366 : 365)) { days -= leap(y) ? 366 : 365; y++; }
    int m = 0;
    while (m < 12) {
        int dm = mdays[m] + (m == 1 && leap(y));
        if (days < (uint32_t)dm) break;
        days -= (uint32_t)dm;
        m++;
    }
    wr16(cd + 6, days + 1);
    wr16(cd + 8, m + 1);
    wr16(cd + 10, y);
    return 0;
}

NATIVE(ut_Date2Amiga)
{
    uint32_t cd = A(0);
    int y = (int)rd16(cd + 10), m = (int)rd16(cd + 8), d = (int)rd16(cd + 6);
    uint32_t days = 0;
    for (int yy = 1978; yy < y; yy++) days += leap(yy) ? 366 : 365;
    for (int mm = 1; mm < m && mm <= 12; mm++) days += (uint32_t)(mdays[mm - 1] + (mm == 2 && leap(y)));
    days += (uint32_t)(d - 1);
    D(0) = days * 86400 + rd16(cd + 4) * 3600u + rd16(cd + 2) * 60u + rd16(cd + 0);
    return 0;
}

NATIVE(ut_CheckDate)
{
    uint32_t cd = A(0);
    int y = (int)rd16(cd + 10), m = (int)rd16(cd + 8), d = (int)rd16(cd + 6);
    if (m < 1 || m > 12 || d < 1 || d > mdays[m - 1] + (m == 2 && leap(y)) || rd16(cd + 4) > 23 ||
        rd16(cd + 2) > 59 || rd16(cd) > 59) { D(0) = 0; return 0; }
    return ut_Date2Amiga(c);
}

NATIVE(ut_GetUniqueID) { static uint32_t id = 1000; D(0) = ++id; return 0; }

/* Named objects (utility V39): AddDataTypes keeps its DataType list in a
 * "DataTypes" namespace.  The objects are guest memory (no_Object first,
 * then the user space); names, namespaces and counts are kept here. */
typedef struct { uint32_t obj, ns, user, size; char *name; int pri, added, uses; } nobj_t;
static nobj_t nobjs[512];
static int nnobjs;

static nobj_t *nobj_of(uint32_t o)
{
    for (int i = 0; i < nnobjs; i++) if (nobjs[i].obj == o) return &nobjs[i];
    return NULL;
}

NATIVE(ut_AllocNamedObjectA)
{
    char *name = A(0) ? host_str(A(0)) : strdup("");
    uint32_t user = 0, usize = 0, t = A(1);
    int pri = 0;
    for (int g = 0; t && g < 64; g++) {
        uint32_t tag = rd32(t), v = rd32(t + 4);
        if (tag == 0) break;
        if (tag == 2) { t = v; continue; }           /* TAG_MORE */
        if (tag == 4001) usize = v;                   /* ANO_UserSpace */
        else if (tag == 4002) pri = (int)(int32_t)v;  /* ANO_Priority */
        t += 8;
    }
    D(0) = 0;
    if (nnobjs >= 512) { free(name); return 0; }
    uint32_t o = mem_alloc(8, MEMF_PUBLIC | MEMF_CLEAR);
    if (usize) { user = mem_alloc(usize, MEMF_PUBLIC | MEMF_CLEAR); wr32(o, user); }
    nobjs[nnobjs++] = (nobj_t){ o, 0, user, usize, name, pri, 0, 0 };
    D(0) = o;
    return 0;
}

NATIVE(ut_AddNamedObject)
{
    nobj_t *n = nobj_of(A(1));
    D(0) = 0;
    if (!n) return 0;
    for (int i = 0; i < nnobjs; i++)
        if (nobjs[i].added && nobjs[i].ns == A(0) && &nobjs[i] != n && !strcasecmp(nobjs[i].name, n->name)) return 0;
    n->ns = A(0);
    n->added = 1;
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(ut_FindNamedObject)
{
    char *name = A(1) ? host_str(A(1)) : NULL;
    int from = 0;
    if (A(2)) for (int i = 0; i < nnobjs; i++) if (nobjs[i].obj == A(2)) from = i + 1;
    D(0) = 0;
    for (int i = from; i < nnobjs; i++)
        if (nobjs[i].added && nobjs[i].ns == A(0) && (!name || !strcasecmp(nobjs[i].name, name))) {
            nobjs[i].uses++;
            D(0) = nobjs[i].obj;
            break;
        }
    free(name);
    return 0;
}

NATIVE(ut_ReleaseNamedObject) { nobj_t *n = nobj_of(A(0)); if (n && n->uses) n->uses--; return 0; }
NATIVE(ut_RemNamedObject) { nobj_t *n = nobj_of(A(0)); if (n) n->added = 0; if (A(1)) exec_reply_msg(A(1)); return 0; }
NATIVE(ut_AttemptRemNamedObject)
{
    nobj_t *n = nobj_of(A(0));
    D(0) = 0;
    if (n && !n->uses) { n->added = 0; D(0) = DOSTRUE; }
    return 0;
}
NATIVE(ut_NamedObjectName)
{
    nobj_t *n = nobj_of(A(0));
    static uint32_t buf;
    if (!buf) buf = mem_alloc(256, MEMF_PUBLIC | MEMF_CLEAR);
    D(0) = 0;
    if (n) { guest_strncpy(buf, n->name, 256); D(0) = buf; }
    return 0;
}
NATIVE(ut_FreeNamedObject)
{
    nobj_t *n = nobj_of(A(0));
    if (!n) return 0;
    if (n->user) mem_free(n->user, n->size);
    mem_free(n->obj, 8);
    free(n->name);
    *n = nobjs[--nnobjs];
    return 0;
}

static const native_def_t utility_natives[] = {
    { "AllocNamedObjectA", ut_AllocNamedObjectA }, { "AddNamedObject", ut_AddNamedObject },
    { "FindNamedObject", ut_FindNamedObject }, { "ReleaseNamedObject", ut_ReleaseNamedObject },
    { "RemNamedObject", ut_RemNamedObject }, { "AttemptRemNamedObject", ut_AttemptRemNamedObject },
    { "NamedObjectName", ut_NamedObjectName }, { "FreeNamedObject", ut_FreeNamedObject },
    { "SMult32", ut_SMult32 }, { "UMult32", ut_UMult32 }, { "SMult64", ut_SMult64 }, { "UMult64", ut_UMult64 },
    { "SDivMod32", ut_SDivMod32 }, { "UDivMod32", ut_UDivMod32 },
    { "ToUpper", ut_ToUpper }, { "ToLower", ut_ToLower }, { "Stricmp", ut_Stricmp }, { "Strnicmp", ut_Strnicmp },
    { "PackStructureTags", ut_PackStructureTags }, { "UnpackStructureTags", ut_UnpackStructureTags },
    { "FindTagItem", ut_FindTagItem }, { "GetTagData", ut_GetTagData }, { "NextTagItem", ut_NextTagItem },
    { "TagInArray", ut_TagInArray }, { "PackBoolTags", ut_PackBoolTags },
    { "FilterTagItems", ut_FilterTagItems }, { "RefreshTagItemClones", ut_RefreshTagItemClones },
    { "MapTags", ut_MapTags }, { "FilterTagChanges", ut_FilterTagChanges },
    { "AllocateTagItems", ut_AllocateTagItems }, { "FreeTagItems", ut_FreeTagItems }, { "CloneTagItems", ut_CloneTagItems },
    { "CallHookPkt", ut_CallHookPkt }, { "Amiga2Date", ut_Amiga2Date }, { "Date2Amiga", ut_Date2Amiga },
    { "CheckDate", ut_CheckDate }, { "GetUniqueID", ut_GetUniqueID },
    { 0, 0 }
};

/* ------------------------------------------------------------------ */
/* Math                                                                */

static double dbl(uint32_t hi, uint32_t lo) { uint64_t v = ((uint64_t)hi << 32) | lo; double d; memcpy(&d, &v, 8); return d; }
static void ret_dbl(cpu_t *c, double d)
{
    uint64_t v; memcpy(&v, &d, 8);
    D(0) = (uint32_t)(v >> 32); D(1) = (uint32_t)v;
    c->n = d < 0; c->z = d == 0; c->v = 0; c->c = 0;
}
static float flt(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static void ret_flt(cpu_t *c, float f)
{
    uint32_t v; memcpy(&v, &f, 4);
    D(0) = v;
    c->n = f < 0; c->z = f == 0; c->v = 0; c->c = 0;
}
static void ret_int(cpu_t *c, int32_t i) { D(0) = (uint32_t)i; c->n = i < 0; c->z = i == 0; c->v = 0; c->c = 0; }
static void ret_cmp(cpu_t *c, double a, double b) { ret_int(c, a < b ? -1 : a > b ? 1 : 0); }

static int32_t fix(double d)
{
    if (isnan(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;   /* truncates toward zero, like the Amiga libraries */
}

#define DP0 dbl(D(0), D(1))
#define DP2 dbl(D(2), D(3))

NATIVE(dp_Fix)   { ret_int(c, fix(DP0)); return 0; }
NATIVE(dp_Flt)   { ret_dbl(c, (double)(int32_t)D(0)); return 0; }
NATIVE(dp_Cmp)   { ret_cmp(c, DP0, DP2); return 0; }
NATIVE(dp_Tst)   { ret_cmp(c, DP0, 0.0); return 0; }
NATIVE(dp_Abs)   { ret_dbl(c, fabs(DP0)); return 0; }
NATIVE(dp_Neg)   { ret_dbl(c, -DP0); return 0; }
NATIVE(dp_Add)   { ret_dbl(c, DP0 + DP2); return 0; }
NATIVE(dp_Sub)   { ret_dbl(c, DP0 - DP2); return 0; }
NATIVE(dp_Mul)   { ret_dbl(c, DP0 * DP2); return 0; }
NATIVE(dp_Div)   { ret_dbl(c, DP0 / DP2); return 0; }
NATIVE(dp_Floor) { ret_dbl(c, floor(DP0)); return 0; }
NATIVE(dp_Ceil)  { ret_dbl(c, ceil(DP0)); return 0; }

NATIVE(dp_Atan)  { ret_dbl(c, atan(DP0)); return 0; }
NATIVE(dp_Sin)   { ret_dbl(c, sin(DP0)); return 0; }
NATIVE(dp_Cos)   { ret_dbl(c, cos(DP0)); return 0; }
NATIVE(dp_Tan)   { ret_dbl(c, tan(DP0)); return 0; }
NATIVE(dp_Sinh)  { ret_dbl(c, sinh(DP0)); return 0; }
NATIVE(dp_Cosh)  { ret_dbl(c, cosh(DP0)); return 0; }
NATIVE(dp_Tanh)  { ret_dbl(c, tanh(DP0)); return 0; }
NATIVE(dp_Exp)   { ret_dbl(c, exp(DP0)); return 0; }
NATIVE(dp_Log)   { ret_dbl(c, log(DP0)); return 0; }
NATIVE(dp_Log10) { ret_dbl(c, log10(DP0)); return 0; }
NATIVE(dp_Sqrt)  { ret_dbl(c, sqrt(DP0)); return 0; }
NATIVE(dp_Asin)  { ret_dbl(c, asin(DP0)); return 0; }
NATIVE(dp_Acos)  { ret_dbl(c, acos(DP0)); return 0; }
NATIVE(dp_Pow)   { ret_dbl(c, pow(DP0, DP2)); return 0; }   /* arg in d0/d1, exp in d2/d3 */
NATIVE(dp_Tieee) { ret_flt(c, (float)DP0); return 0; }
NATIVE(dp_Fieee) { ret_dbl(c, (double)flt(D(0))); return 0; }

NATIVE(dp_Sincos)
{
    double x = DP0, cs = cos(x);
    uint64_t v; memcpy(&v, &cs, 8);
    wr32(A(0), (uint32_t)(v >> 32));
    wr32(A(0) + 4, (uint32_t)v);
    ret_dbl(c, sin(x));
    return 0;
}

#define SP0 flt(D(0))
#define SP1 flt(D(1))
NATIVE(sp_Fix)   { ret_int(c, fix(SP0)); return 0; }
NATIVE(sp_Flt)   { ret_flt(c, (float)(int32_t)D(0)); return 0; }
NATIVE(sp_Cmp)   { ret_cmp(c, SP0, SP1); return 0; }
NATIVE(sp_Tst)   { ret_cmp(c, SP0, 0.0); return 0; }
NATIVE(sp_Abs)   { ret_flt(c, fabsf(SP0)); return 0; }
NATIVE(sp_Neg)   { ret_flt(c, -SP0); return 0; }
NATIVE(sp_Add)   { ret_flt(c, SP0 + SP1); return 0; }
NATIVE(sp_Sub)   { ret_flt(c, SP0 - SP1); return 0; }
NATIVE(sp_Mul)   { ret_flt(c, SP0 * SP1); return 0; }
NATIVE(sp_Div)   { ret_flt(c, SP0 / SP1); return 0; }
NATIVE(sp_Floor) { ret_flt(c, floorf(SP0)); return 0; }
NATIVE(sp_Ceil)  { ret_flt(c, ceilf(SP0)); return 0; }
NATIVE(sp_Atan)  { ret_flt(c, atanf(SP0)); return 0; }
NATIVE(sp_Sin)   { ret_flt(c, sinf(SP0)); return 0; }
NATIVE(sp_Cos)   { ret_flt(c, cosf(SP0)); return 0; }
NATIVE(sp_Tan)   { ret_flt(c, tanf(SP0)); return 0; }
NATIVE(sp_Sinh)  { ret_flt(c, sinhf(SP0)); return 0; }
NATIVE(sp_Cosh)  { ret_flt(c, coshf(SP0)); return 0; }
NATIVE(sp_Tanh)  { ret_flt(c, tanhf(SP0)); return 0; }
NATIVE(sp_Exp)   { ret_flt(c, expf(SP0)); return 0; }
NATIVE(sp_Log)   { ret_flt(c, logf(SP0)); return 0; }
NATIVE(sp_Log10) { ret_flt(c, log10f(SP0)); return 0; }
NATIVE(sp_Sqrt)  { ret_flt(c, sqrtf(SP0)); return 0; }
NATIVE(sp_Asin)  { ret_flt(c, asinf(SP0)); return 0; }
NATIVE(sp_Acos)  { ret_flt(c, acosf(SP0)); return 0; }
NATIVE(sp_Pow)   { ret_flt(c, powf(SP0, SP1)); return 0; }   /* arg d0, exp d1 */
NATIVE(sp_Tieee) { ret_flt(c, SP0); return 0; }
NATIVE(sp_Fieee) { ret_flt(c, SP0); return 0; }
NATIVE(sp_Sincos){ float x = SP0, cs = cosf(x); uint32_t v; memcpy(&v, &cs, 4); wr32(A(0), v); ret_flt(c, sinf(x)); return 0; }

/* Motorola Fast Floating Point: mmmmmmmm mmmmmmmm mmmmmmmm sEEEEEEE,
 * value = mantissa/2^24 * 2^(E-64) */
static double ffp_to_d(uint32_t f)
{
    if (!(f & 0xFFFFFF00u)) return 0.0;
    double m = (double)(f >> 8) / 16777216.0;
    double v = ldexp(m, (int)(f & 0x7F) - 64);
    return (f & 0x80) ? -v : v;
}

static uint32_t d_to_ffp(double d)
{
    if (d == 0 || isnan(d)) return 0;
    uint32_t sign = d < 0 ? 0x80 : 0;
    if (isinf(d)) return 0xFFFFFF7Fu | sign;
    int e;
    double m = frexp(fabs(d), &e);
    uint32_t mant = (uint32_t)llround(m * 16777216.0);
    if (mant >= 0x1000000) { mant >>= 1; e++; }
    int ex = e + 64;
    if (ex > 127) return 0xFFFFFF7Fu | sign;
    if (ex < 0) return 0;
    return (mant << 8) | sign | (uint32_t)ex;
}

static void ret_ffp(cpu_t *c, double d) { uint32_t f = d_to_ffp(d); D(0) = f; c->n = (f & 0x80) != 0; c->z = f == 0; c->v = 0; c->c = 0; }

NATIVE(ffp_Fix)   { ret_int(c, fix(ffp_to_d(D(0)))); return 0; }
NATIVE(ffp_Flt)   { ret_ffp(c, (double)(int32_t)D(0)); return 0; }
NATIVE(ffp_Cmp)   { ret_cmp(c, ffp_to_d(D(1)), ffp_to_d(D(0))); return 0; }
NATIVE(ffp_Tst)   { ret_cmp(c, ffp_to_d(D(1)), 0.0); return 0; }
NATIVE(ffp_Abs)   { ret_ffp(c, fabs(ffp_to_d(D(0)))); return 0; }
NATIVE(ffp_Neg)   { ret_ffp(c, -ffp_to_d(D(0))); return 0; }
NATIVE(ffp_Add)   { ret_ffp(c, ffp_to_d(D(0)) + ffp_to_d(D(1))); return 0; }
NATIVE(ffp_Sub)   { ret_ffp(c, ffp_to_d(D(0)) - ffp_to_d(D(1))); return 0; }
NATIVE(ffp_Mul)   { ret_ffp(c, ffp_to_d(D(0)) * ffp_to_d(D(1))); return 0; }
NATIVE(ffp_Div)   { ret_ffp(c, ffp_to_d(D(0)) / ffp_to_d(D(1))); return 0; }
NATIVE(ffp_Floor) { ret_ffp(c, floor(ffp_to_d(D(0)))); return 0; }
NATIVE(ffp_Ceil)  { ret_ffp(c, ceil(ffp_to_d(D(0)))); return 0; }
#define FFP1(nm, f) NATIVE(nm) { ret_ffp(c, f(ffp_to_d(D(0)))); return 0; }
FFP1(ffp_Atan, atan) FFP1(ffp_Sin, sin) FFP1(ffp_Cos, cos) FFP1(ffp_Tan, tan) FFP1(ffp_Sinh, sinh)
FFP1(ffp_Cosh, cosh) FFP1(ffp_Tanh, tanh) FFP1(ffp_Exp, exp) FFP1(ffp_Log, log) FFP1(ffp_Sqrt, sqrt)
FFP1(ffp_Asin, asin) FFP1(ffp_Acos, acos) FFP1(ffp_Log10, log10)
NATIVE(ffp_Pow)    { ret_ffp(c, pow(ffp_to_d(D(0)), ffp_to_d(D(1)))); return 0; }
NATIVE(ffp_Sincos) { double x = ffp_to_d(D(0)); wr32(D(1), d_to_ffp(cos(x))); ret_ffp(c, sin(x)); return 0; }
NATIVE(ffp_Tieee)  { float f = (float)ffp_to_d(D(0)); uint32_t v; memcpy(&v, &f, 4); D(0) = v; return 0; }
NATIVE(ffp_Fieee)  { ret_ffp(c, (double)flt(D(0))); return 0; }

static const native_def_t dpbas_natives[] = {
    { "IEEEDPFix", dp_Fix }, { "IEEEDPFlt", dp_Flt }, { "IEEEDPCmp", dp_Cmp }, { "IEEEDPTst", dp_Tst },
    { "IEEEDPAbs", dp_Abs }, { "IEEEDPNeg", dp_Neg }, { "IEEEDPAdd", dp_Add }, { "IEEEDPSub", dp_Sub },
    { "IEEEDPMul", dp_Mul }, { "IEEEDPDiv", dp_Div }, { "IEEEDPFloor", dp_Floor }, { "IEEEDPCeil", dp_Ceil },
    { 0, 0 }
};
static const native_def_t dptrans_natives[] = {
    { "IEEEDPAtan", dp_Atan }, { "IEEEDPSin", dp_Sin }, { "IEEEDPCos", dp_Cos }, { "IEEEDPTan", dp_Tan },
    { "IEEEDPSincos", dp_Sincos }, { "IEEEDPSinh", dp_Sinh }, { "IEEEDPCosh", dp_Cosh }, { "IEEEDPTanh", dp_Tanh },
    { "IEEEDPExp", dp_Exp }, { "IEEEDPLog", dp_Log }, { "IEEEDPPow", dp_Pow }, { "IEEEDPSqrt", dp_Sqrt },
    { "IEEEDPTieee", dp_Tieee }, { "IEEEDPFieee", dp_Fieee }, { "IEEEDPAsin", dp_Asin }, { "IEEEDPAcos", dp_Acos },
    { "IEEEDPLog10", dp_Log10 },
    { 0, 0 }
};
static const native_def_t spbas_natives[] = {
    { "IEEESPFix", sp_Fix }, { "IEEESPFlt", sp_Flt }, { "IEEESPCmp", sp_Cmp }, { "IEEESPTst", sp_Tst },
    { "IEEESPAbs", sp_Abs }, { "IEEESPNeg", sp_Neg }, { "IEEESPAdd", sp_Add }, { "IEEESPSub", sp_Sub },
    { "IEEESPMul", sp_Mul }, { "IEEESPDiv", sp_Div }, { "IEEESPFloor", sp_Floor }, { "IEEESPCeil", sp_Ceil },
    { 0, 0 }
};
static const native_def_t sptrans_natives[] = {
    { "IEEESPAtan", sp_Atan }, { "IEEESPSin", sp_Sin }, { "IEEESPCos", sp_Cos }, { "IEEESPTan", sp_Tan },
    { "IEEESPSincos", sp_Sincos }, { "IEEESPSinh", sp_Sinh }, { "IEEESPCosh", sp_Cosh }, { "IEEESPTanh", sp_Tanh },
    { "IEEESPExp", sp_Exp }, { "IEEESPLog", sp_Log }, { "IEEESPPow", sp_Pow }, { "IEEESPSqrt", sp_Sqrt },
    { "IEEESPTieee", sp_Tieee }, { "IEEESPFieee", sp_Fieee }, { "IEEESPAsin", sp_Asin }, { "IEEESPAcos", sp_Acos },
    { "IEEESPLog10", sp_Log10 },
    { 0, 0 }
};
static const native_def_t ffp_natives[] = {
    { "SPFix", ffp_Fix }, { "SPFlt", ffp_Flt }, { "SPCmp", ffp_Cmp }, { "SPTst", ffp_Tst },
    { "SPAbs", ffp_Abs }, { "SPNeg", ffp_Neg }, { "SPAdd", ffp_Add }, { "SPSub", ffp_Sub },
    { "SPMul", ffp_Mul }, { "SPDiv", ffp_Div }, { "SPFloor", ffp_Floor }, { "SPCeil", ffp_Ceil },
    { 0, 0 }
};
static const native_def_t ffptrans_natives[] = {
    { "SPAtan", ffp_Atan }, { "SPSin", ffp_Sin }, { "SPCos", ffp_Cos }, { "SPTan", ffp_Tan },
    { "SPSincos", ffp_Sincos }, { "SPSinh", ffp_Sinh }, { "SPCosh", ffp_Cosh }, { "SPTanh", ffp_Tanh },
    { "SPExp", ffp_Exp }, { "SPLog", ffp_Log }, { "SPPow", ffp_Pow }, { "SPSqrt", ffp_Sqrt },
    { "SPTieee", ffp_Tieee }, { "SPFieee", ffp_Fieee }, { "SPAsin", ffp_Asin }, { "SPAcos", ffp_Acos },
    { "SPLog10", ffp_Log10 },
    { 0, 0 }
};

/* ------------------------------------------------------------------ */
/* locale.library: just enough for programs to fall back to built-in
 * English strings. */

NATIVE(lo_GetCatalogStr) { D(0) = A(1); return 0; }
NATIVE(lo_Zero)          { D(0) = 0; return 0; }
NATIVE(lo_Nop)           { return 0; }
#define LO_CTYPE(name, test) NATIVE(lo_##name) { int ch = (int)(D(0) & 0xFF); D(0) = (test) ? DOSTRUE : 0; return 0; }
LO_CTYPE(IsAlNum, isalnum(ch) || (ch >= 0xC0 && ch != 0xD7 && ch != 0xF7))
LO_CTYPE(IsAlpha, isalpha(ch) || (ch >= 0xC0 && ch != 0xD7 && ch != 0xF7))
LO_CTYPE(IsCntrl, ch < 32 || (ch >= 127 && ch < 160))
LO_CTYPE(IsDigit, isdigit(ch))
LO_CTYPE(IsGraph, (ch > 32 && ch < 127) || ch > 160)
LO_CTYPE(IsLower, islower(ch) || (ch >= 0xDF && ch != 0xF7))
LO_CTYPE(IsPrint, (ch >= 32 && ch < 127) || ch >= 160)
LO_CTYPE(IsPunct, ispunct(ch) || (ch > 160 && ch < 0xC0) || ch == 0xD7 || ch == 0xF7)
LO_CTYPE(IsSpace, isspace(ch) || ch == 0xA0)
LO_CTYPE(IsUpper, isupper(ch) || (ch >= 0xC0 && ch <= 0xDE && ch != 0xD7))
LO_CTYPE(IsXDigit, isxdigit(ch))

static const native_def_t locale_natives[] = {
    { "GetCatalogStr", lo_GetCatalogStr }, { "OpenCatalogA", lo_Zero }, { "CloseCatalog", lo_Nop },
    { "OpenLocale", lo_Zero }, { "CloseLocale", lo_Nop },
    { "ConvToUpper", ut_ToUpper }, { "ConvToLower", ut_ToLower },
    { "IsAlNum", lo_IsAlNum }, { "IsAlpha", lo_IsAlpha }, { "IsCntrl", lo_IsCntrl }, { "IsDigit", lo_IsDigit },
    { "IsGraph", lo_IsGraph }, { "IsLower", lo_IsLower }, { "IsPrint", lo_IsPrint }, { "IsPunct", lo_IsPunct },
    { "IsSpace", lo_IsSpace }, { "IsUpper", lo_IsUpper }, { "IsXDigit", lo_IsXDigit },
    { 0, 0 }
};

/* ------------------------------------------------------------------ */
/* layers.library: windows are host surfaces, so there is nothing to lock */

NATIVE(ly_NewLayerInfo) { D(0) = mem_alloc(102, MEMF_PUBLIC | MEMF_CLEAR); return 0; }
NATIVE(ly_DisposeLayerInfo) { if (A(0)) mem_free(A(0), 102); return 0; }
static const native_def_t layers_natives[] = {
    { "LockLayer", lo_Nop }, { "UnlockLayer", lo_Nop }, { "LockLayers", lo_Nop }, { "UnlockLayers", lo_Nop },
    { "LockLayerInfo", lo_Nop }, { "UnlockLayerInfo", lo_Nop }, 

    { "NewLayerInfo", ly_NewLayerInfo }, { "DisposeLayerInfo", ly_DisposeLayerInfo },
    { "FattenLayerInfo", lo_Zero }, { "ThinLayerInfo", lo_Nop }, { "InitLayers", lo_Nop },
    { "SortLayerCR", lo_Nop }, { "LayerOccluded", lo_Zero }, { "InstallLayerHook", lo_Zero },
    { "InstallLayerInfoHook", lo_Zero },
    { 0, 0 }
};

/* ------------------------------------------------------------------ */
/* console.device opened as a library (unit CONU_LIBRARY = -1):        */
/* RawKeyConvert with a US keymap                                      */

static const char key_lo[0x41] = "`1234567890-=\\\0" "0" "qwertyuiop[]\0" "123" "asdfghjkl;'\0\0" "456" "\0zxcvbnm,./\0." "789";
static const char key_hi[0x41] = "~!@#$%^&*()_+|\0" "0" "QWERTYUIOP{}\0" "123" "ASDFGHJKL:\"\0\0" "456" "\0ZXCVBNM<>?\0." "789";

static int rawkey_to_ascii(int code, int qual, uint8_t *out)
{
    int shift = (qual & 3) != 0, caps = (qual & 4) != 0, ctrl = (qual & 8) != 0;
    if (code < 0x40) {
        int ch = (unsigned char)(shift ? key_hi[code] : key_lo[code]);
        if (!ch) return 0;
        if (caps && !shift && ch >= 'a' && ch <= 'z') ch -= 32;
        if (ctrl && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '@' || (ch >= '[' && ch <= '_'))) ch &= 0x1F;
        out[0] = (uint8_t)ch;
        return 1;
    }
    switch (code) {
    case 0x40: out[0] = ' '; return 1;
    case 0x41: out[0] = 8; return 1;
    case 0x42: out[0] = 9; return 1;
    case 0x43: case 0x44: out[0] = 13; return 1;
    case 0x45: out[0] = 27; return 1;
    case 0x46: out[0] = 127; return 1;
    case 0x4A: out[0] = '-'; return 1;
    case 0x5A: out[0] = '('; return 1;
    case 0x5B: out[0] = ')'; return 1;
    case 0x5C: out[0] = '/'; return 1;
    case 0x5D: out[0] = '*'; return 1;
    case 0x5E: out[0] = '+'; return 1;
    case 0x4C: case 0x4D: case 0x4E: case 0x4F: {       /* cursor keys: CSI A..D (shifted: CSI T/S/ A/ @) */
        static const char plain[4] = { 'A', 'B', 'C', 'D' };
        out[0] = 0x9B;
        if (shift) {
            if (code == 0x4C) { out[1] = 'T'; return 2; }
            if (code == 0x4D) { out[1] = 'S'; return 2; }
            out[1] = ' '; out[2] = code == 0x4E ? '@' : 'A'; return 3;
        }
        out[1] = (uint8_t)plain[code - 0x4C];
        return 2;
    }
    case 0x5F: out[0] = 0x9B; out[1] = '?'; out[2] = '~'; return 3;          /* Help */
    }
    if (code >= 0x50 && code <= 0x59) {                  /* F1-F10: CSI n~ (shifted: CSI 1n~) */
        int n = 0;
        out[n++] = 0x9B;
        if (shift) out[n++] = '1';
        out[n++] = (uint8_t)('0' + code - 0x50);
        out[n++] = '~';
        return n;
    }
    return 0;
}

int con_rawkey(int code, int qual, uint8_t *out) { return rawkey_to_ascii(code, qual, out); }

NATIVE(con_RawKeyConvert)
{
    uint32_t ie = A(0), buf = A(1);
    int32_t len = (int32_t)D(1), n = 0;
    for (; ie; ie = rd32(ie)) {
        if (rd8(ie + 4) != 1) continue;                  /* IECLASS_RAWKEY */
        int code = rd16(ie + 6);
        if (code & 0x80) continue;                       /* key up */
        uint8_t tmp[8];
        int k = rawkey_to_ascii(code, rd16(ie + 8), tmp);
        if (n + k > len) { D(0) = (uint32_t)-1; return 0; }
        for (int i = 0; i < k; i++) wr8(buf + (uint32_t)(n + i), tmp[i]);
        n += k;
    }
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(con_CDInputHandler) { D(0) = A(0); return 0; }

/* ------------------------------------------------------------------ */
/* keymap.library: the same US keymap, also as a struct KeyMap         */

static uint32_t keymap_default;

static uint32_t make_keymap(void)
{
    /* struct KeyMap: LoKeyMapTypes, LoKeyMap, LoCapsable, LoRepeatable, then the Hi ones */
    uint32_t km = mem_alloc(32 + 0x40 + 4 * 0x40 + 8 + 8 + 0x38 + 4 * 0x38 + 7 + 7, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t lot = km + 32, lom = lot + 0x40, loc = lom + 4 * 0x40, lor = loc + 8;
    uint32_t hit = lor + 8, him = hit + 0x38, hic = him + 4 * 0x38, hir = hic + 7;
    wr32(km, lot); wr32(km + 4, lom); wr32(km + 8, loc); wr32(km + 12, lor);
    wr32(km + 16, hit); wr32(km + 20, him); wr32(km + 24, hic); wr32(km + 28, hir);
    for (int k = 0; k < 0x40; k++) {
        int lo = (unsigned char)key_lo[k], hi = (unsigned char)key_hi[k];
        if (!lo) { wr8(lot + (uint32_t)k, 0x80); continue; }          /* KCF_NOP */
        wr8(lot + (uint32_t)k, 1);                                    /* KCF_SHIFT: (-, -, shifted, normal) */
        wr32(lom + 4 * (uint32_t)k, (uint32_t)hi << 8 | (uint32_t)lo);
        if (lo >= 'a' && lo <= 'z') wr8(loc + (uint32_t)(k >> 3), rd8(loc + (uint32_t)(k >> 3)) | (1u << (k & 7)));
        wr8(lor + (uint32_t)(k >> 3), rd8(lor + (uint32_t)(k >> 3)) | (1u << (k & 7)));
    }
    static const struct { int code, ch; } hk[] = { { 0x40, ' ' }, { 0x41, 8 }, { 0x42, 9 }, { 0x43, 13 }, { 0x44, 13 },
        { 0x45, 27 }, { 0x46, 127 }, { 0x4A, '-' }, { 0x5A, '(' }, { 0x5B, ')' }, { 0x5C, '/' }, { 0x5D, '*' }, { 0x5E, '+' } };
    for (int k = 0; k < 0x38; k++) wr8(hit + (uint32_t)k, 0x80);
    for (unsigned i = 0; i < sizeof hk / sizeof *hk; i++) {
        uint32_t k = (uint32_t)(hk[i].code - 0x40);
        wr8(hit + k, 0);                                              /* KC_NOQUAL */
        wr32(him + 4 * k, (uint32_t)hk[i].ch);
    }
    return km;
}

static uint32_t keymap_get(void) { if (!keymap_default) keymap_default = make_keymap(); return keymap_default; }
uint32_t keymap_struct(void) { return keymap_get(); }

NATIVE(km_AskKeyMapDefault) { D(0) = keymap_get(); return 0; }
NATIVE(km_SetKeyMapDefault) { if (A(0)) keymap_default = A(0); return 0; }

/* MapRawKey(event, buffer, length, keymap): one InputEvent */
NATIVE(km_MapRawKey)
{
    uint32_t ie = A(0), buf = A(1);
    int32_t len = (int32_t)D(1);
    D(0) = 0;
    if (!ie || rd8(ie + 4) != 1) return 0;                            /* IECLASS_RAWKEY */
    int code = rd16(ie + 6);
    if (code & 0x80) return 0;                                        /* key up: nothing */
    uint8_t tmp[8];
    int k = rawkey_to_ascii(code, rd16(ie + 8), tmp);
    if (k > len) { D(0) = (uint32_t)-1; return 0; }
    for (int i = 0; i < k; i++) wr8(buf + (uint32_t)i, tmp[i]);
    D(0) = (uint32_t)k;
    return 0;
}

/* MapANSI(string, count, buffer, length, keymap): code/qualifier pairs that type the string */
NATIVE(km_MapANSI)
{
    uint32_t str = A(0), buf = A(1);
    int32_t count = (int32_t)D(0), len = (int32_t)D(1), n = 0;
    for (int32_t i = 0; i < count; i++) {
        int ch = rd8(str + (uint32_t)i), code = -1, qual = 0;
        for (int k = 0; k < 0x40 && code < 0; k++) {
            if ((unsigned char)key_lo[k] == ch) code = k;
            else if ((unsigned char)key_hi[k] == ch) { code = k; qual = 1; }   /* IEQUALIFIER_LSHIFT */
        }
        if (code < 0) {
            static const int hc[][2] = { { ' ', 0x40 }, { 8, 0x41 }, { 9, 0x42 }, { 13, 0x44 }, { 10, 0x44 }, { 27, 0x45 }, { 127, 0x46 } };
            for (unsigned j = 0; j < sizeof hc / sizeof *hc; j++) if (hc[j][0] == ch) code = hc[j][1];
        }
        if (code < 0 && ch >= 1 && ch <= 26) { code = (int)(strchr(key_lo, ch + 96) - key_lo); qual = 8; }  /* Ctrl */
        if (code < 0) { D(0) = 0; return 0; }
        if ((n + 1) * 2 > len) { D(0) = (uint32_t)-1; return 0; }
        wr8(buf + (uint32_t)(2 * n), (uint32_t)code);
        wr8(buf + (uint32_t)(2 * n + 1), (uint32_t)qual);
        n++;
    }
    D(0) = (uint32_t)n;
    return 0;
}

/* ------------------------------------------------------------------ */
/* commodities.library: objects exist and can be linked, but no input  */
/* reaches them (no hotkeys). Brokers are known by name: Exchange lists */
/* them and sends them commands. InvertKeyMap, ParseIX, MatchIX work.  */

#define CXO_SIZE 32                    /* Node, type, error, pri, the head of a child list, active */
#define CXO_ACTIVE 30
#define CXM_SIZE 32                    /* Message, type, ID, data */
#define CXM_COMMAND 0x40
#define CXCMD_UNIQUE 25
#define CXCMD_LIST_CHG 27

typedef struct { uint32_t obj, port, task; int flags; char name[25], title[41], descr[41]; } broker_t;
static broker_t brokers[64];

static broker_t *broker_find(const char *name)
{
    for (int i = 0; i < 64; i++) if (brokers[i].obj && !strcmp(brokers[i].name, name)) return &brokers[i];
    return NULL;
}

static broker_t *broker_of(uint32_t obj)
{
    for (int i = 0; obj && i < 64; i++) if (brokers[i].obj == obj) return &brokers[i];
    return NULL;
}

/* "Magic Menu" is the name of its broker, "MagicMenu" that of its port */
static int is_magicmenu(const broker_t *b)
{
    return !strncmp(b->name, "Magic", 5) && !strncmp(b->name + 5 + (b->name[5] == ' '), "Menu", 4);
}

int cx_magicmenu_active(void)
{
    for (int i = 0; i < 64; i++)
        if (brokers[i].obj && is_magicmenu(&brokers[i]) && rd8(brokers[i].obj + CXO_ACTIVE)) return 1;
    return 0;
}

/* a command for a commodity, as a CxMsg on its port: 0, or -1 no such
   commodity, -2 it has no port, -3 no memory */
static int broker_command(broker_t *b, uint32_t id)
{
    static uint32_t sent[32];                          /* replied to nobody: freed here once they are */
    if (!b) return -1;
    if (!b->port) return -2;
    int k = -1;
    for (int i = 0; i < 32; i++) {
        if (sent[i] && rd8(sent[i] + LN_TYPE) == NT_FREEMSG) { mem_free(sent[i], CXM_SIZE); sent[i] = 0; }
        if (!sent[i]) k = i;
    }
    uint32_t m = k < 0 ? 0 : mem_alloc(CXM_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m) return -3;
    sent[k] = m;
    wr16(m + MN_LENGTH, CXM_SIZE);
    wr32(m + 20, CXM_COMMAND);
    wr32(m + 24, id);
    exec_put_msg(b->port, m);
    return 0;
}

static void brokers_changed(void) { broker_command(broker_find("Exchange"), CXCMD_LIST_CHG); }

static void broker_gone(uint32_t obj)
{
    broker_t *b = broker_of(obj);
    if (!b) return;
    if (is_magicmenu(b)) mm_broker(MM_GONE);
    memset(b, 0, sizeof *b);
    brokers_changed();
}

NATIVE(cx_CreateCxObj)
{
    uint32_t o = mem_alloc(CXO_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    if (o) { wr32(o + 14, D(0)); list_init(o + 18); wr8(o + CXO_ACTIVE, 1); }
    D(0) = o;
    return 0;
}

static void copy_str(uint32_t a, char *d, size_t max)
{
    char *s = a ? host_str(a) : NULL;
    snprintf(d, max, "%s", s ? s : "");
    free(s);
}

/* CxBroker(NewBroker, error): with NBU_UNIQUE a name can be there once, and
   with NBU_NOTIFY the one there is told; a broker starts inactive */
NATIVE(cx_CxBroker)
{
    uint32_t nb = A(0), err = D(0), o = 0, e = 1;                       /* CBERR_SYSERR */
    broker_t n, *b = NULL;
    memset(&n, 0, sizeof n);
    if (nb) {
        copy_str(rd32(nb + 2), n.name, sizeof n.name);
        copy_str(rd32(nb + 6), n.title, sizeof n.title);
        copy_str(rd32(nb + 10), n.descr, sizeof n.descr);
        n.flags = rd16(nb + 16) & 4;                                    /* COF_SHOW_HIDE */
        n.port = rd8(nb) >= 5 ? rd32(nb + 20) : 0;
        n.task = g_this_task;
        broker_t *old = broker_find(n.name);
        int unique = rd16(nb + 14);
        if (old && (unique & 2)) broker_command(old, CXCMD_UNIQUE);
        if (old && (unique & 1)) e = 2;                                 /* CBERR_DUP */
        else o = mem_alloc(CXO_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    }
    if (o) {
        wr32(o + 14, 6);                                                /* CX_BROKER */
        list_init(o + 18);
        for (int i = 0; i < 64 && !b; i++) if (!brokers[i].obj) b = &brokers[i];
        if (b) { *b = n; b->obj = o; }
        e = 0;
        if (b && is_magicmenu(b)) mm_broker(MM_MADE);
        brokers_changed();
    }
    if (err) wr32(err, e);
    D(0) = o;
    return 0;
}

static void cx_free_all(uint32_t o)
{
    if (!o) return;
    for (uint32_t c; (c = list_remhead(o + 18));) cx_free_all(c);
    broker_gone(o);
    mem_free(o, CXO_SIZE);
}

NATIVE(cx_DeleteCxObj) { if (A(0)) { if (rd32(A(0)) && rd32(A(0) + 4)) list_remove(A(0)); broker_gone(A(0)); mem_free(A(0), CXO_SIZE); } return 0; }
NATIVE(cx_DeleteCxObjAll) { if (A(0)) { if (rd32(A(0)) && rd32(A(0) + 4)) list_remove(A(0)); cx_free_all(A(0)); } return 0; }
NATIVE(cx_AttachCxObj) { if (A(0) && A(1)) list_addtail(A(0) + 18, A(1)); return 0; }
NATIVE(cx_RemoveCxObj) { if (A(0) && rd32(A(0)) && rd32(A(0) + 4)) { list_remove(A(0)); wr32(A(0), 0); wr32(A(0) + 4, 0); } return 0; }
NATIVE(cx_CxObjType) { D(0) = A(0) ? rd32(A(0) + 14) : 0; return 0; }
NATIVE(cx_Zero) { D(0) = 0; return 0; }

/* ActivateCxObj(object, active): whether it was */
NATIVE(cx_ActivateCxObj)
{
    uint32_t o = A(0), on = D(0) != 0;
    D(0) = 0;
    if (!o) return 0;
    D(0) = rd8(o + CXO_ACTIVE);
    wr8(o + CXO_ACTIVE, on);
    broker_t *b = broker_of(o);
    if (b && on && is_magicmenu(b)) mm_broker(MM_ACTIVE);
    if (b && on != D(0)) brokers_changed();
    return 0;
}

/* the private calls of Exchange: a copy of the list of brokers (nodes of 132
   bytes: name, title, description, task, port, flags) and commands by name */
#define BC_SIZE 132

static void free_broker_list(uint32_t list) { for (uint32_t n; (n = list_remhead(list));) mem_free(n, BC_SIZE); }

NATIVE(cx_CopyBrokerList)
{
    uint32_t list = A(0);
    int n = 0;
    free_broker_list(list);
    for (int i = 0; i < 64; i++) {
        broker_t *b = &brokers[i];
        uint32_t c = b->obj ? mem_alloc(BC_SIZE, MEMF_PUBLIC | MEMF_CLEAR) : 0;
        if (!c) continue;
        guest_strncpy(c + 14, b->name, 24);
        guest_strncpy(c + 38, b->title, 40);
        guest_strncpy(c + 78, b->descr, 40);
        wr32(c + 118, b->task);
        wr32(c + 122, b->port);
        wr32(c + 128, (uint32_t)b->flags | (rd8(b->obj + CXO_ACTIVE) ? 2 : 0));     /* COF_ACTIVE */
        wr32(c + LN_NAME, c + 14);
        list_addtail(list, c);
        n++;
    }
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(cx_FreeBrokerList) { free_broker_list(A(0)); return 0; }

NATIVE(cx_BrokerCommand)
{
    char name[64];
    copy_str(A(0), name, sizeof name);
    D(0) = (uint32_t)broker_command(broker_find(A(0) ? name : "Exchange"), D(0));
    return 0;
}

NATIVE(cx_CxMsgType) { D(0) = A(0) ? rd32(A(0) + 20) : 0; return 0; }
NATIVE(cx_CxMsgID) { D(0) = A(0) ? rd32(A(0) + 24) : 0; return 0; }
NATIVE(cx_CxMsgData) { D(0) = A(0) ? rd32(A(0) + 28) : 0; return 0; }

/* InvertKeyMap(ansi, event, keymap): the raw key that types a character */
NATIVE(cx_InvertKeyMap)
{
    uint32_t ie = A(0);
    int ch = (int)(D(0) & 0xFF), code = -1, qual = 0;
    for (int k = 0; k < 0x40 && code < 0; k++) {
        if ((unsigned char)key_lo[k] == ch) code = k;
        else if ((unsigned char)key_hi[k] == ch) { code = k; qual = 1; }
    }
    if (ch == ' ') code = 0x40;
    if (ch == 13 || ch == 10) code = 0x44;
    if (ch == 9) code = 0x42;
    if (ch == 27) code = 0x45;
    D(0) = 0;
    if (code < 0 || !ie) return 0;
    wr8(ie + 4, 1);                                   /* IECLASS_RAWKEY */
    wr16(ie + 6, (uint32_t)code);
    wr16(ie + 8, (uint32_t)qual);
    D(0) = 1;
    return 0;
}

/* Input expressions: "[class] {[-]qualifier} [[-]upstroke] [key]", as in
 * "control f1" or "-repeat shift up". A qualifier not named must be up, one
 * after a dash does not matter. The IX is 12 bytes, often on the caller's
 * stack: version (the caller's), class, code, code mask, qualifiers, their
 * mask, and the synonyms (either Shift, either Alt...) */
enum { IXSYM_SHIFT = 1, IXSYM_CAPS = 2, IXSYM_ALT = 4 };
typedef struct { const char *name; uint16_t v; uint8_t same; } ixword_t;

static const ixword_t ix_classes[] = {
    { "rawkey", 1, 0 }, { "rawmouse", 2, 0 }, { "event", 3, 0 }, { "pointerpos", 4, 0 }, { "timer", 6, 0 },
    { "newprefs", 14, 0 }, { "diskremoved", 15, 0 }, { "diskinserted", 16, 0 }, { 0, 0, 0 }
};
static const ixword_t ix_quals[] = {
    { "lshift", 1, 0 }, { "rshift", 2, 0 }, { "capslock", 4, 0 }, { "control", 8, 0 }, { "ctrl", 8, 0 },
    { "lalt", 0x10, 0 }, { "ralt", 0x20, 0 }, { "lcommand", 0x40, 0 }, { "rcommand", 0x80, 0 },
    { "lamiga", 0x40, 0 }, { "ramiga", 0x80, 0 }, { "numericpad", 0x100, 0 }, { "repeat", 0x200, 0 },
    { "midbutton", 0x1000, 0 }, { "rbutton", 0x2000, 0 }, { "leftbutton", 0x4000, 0 }, { "relativemouse", 0x8000, 0 },
    { "shift", 3, IXSYM_SHIFT }, { "caps", 7, IXSYM_CAPS }, { "alt", 0x30, IXSYM_ALT }, { 0, 0, 0 }
};
static const ixword_t ix_keys[] = {
    { "space", 0x40, 0 }, { "backspace", 0x41, 0 }, { "tab", 0x42, 0 }, { "enter", 0x43, 0 }, { "return", 0x44, 0 },
    { "esc", 0x45, 0 }, { "escape", 0x45, 0 }, { "del", 0x46, 0 }, { "delete", 0x46, 0 }, { "help", 0x5F, 0 },
    { "up", 0x4C, 0 }, { "down", 0x4D, 0 }, { "right", 0x4E, 0 }, { "left", 0x4F, 0 },
    { "cursor_up", 0x4C, 0 }, { "cursor_down", 0x4D, 0 }, { "cursor_right", 0x4E, 0 }, { "cursor_left", 0x4F, 0 },
    { "f1", 0x50, 0 }, { "f2", 0x51, 0 }, { "f3", 0x52, 0 }, { "f4", 0x53, 0 }, { "f5", 0x54, 0 },
    { "f6", 0x55, 0 }, { "f7", 0x56, 0 }, { "f8", 0x57, 0 }, { "f9", 0x58, 0 }, { "f10", 0x59, 0 },
    { "comma", 0x38, 0 }, { 0, 0, 0 }
};

static const ixword_t *ix_find(const ixword_t *t, const char *w)
{
    for (; t->name; t++) if (!strcmp(t->name, w)) return t;
    return NULL;
}

typedef struct { int cls, code, cmask, qual, qmask, same; } ix_t;

/* 0, or -1 for a word that is none of those */
static int ix_parse(const char *s, ix_t *ix)
{
    int cls = 1, code = 0, cmask = 0, qual = 0, qmask = 0x7FFF, same = 0, key = 0, updown = 0, err = 0;
    for (int first = 1; !err; first = 0) {
        int ch, dash = 0, n = 0;
        char raw[32], w[32];
        while ((ch = (uint8_t)*s) == ' ' || ch == 9) s++;
        if (!ch) break;
        if (ch == '-' && s[1] && s[1] != ' ') { dash = 1; s++; }
        while ((ch = (uint8_t)*s) && ch != ' ' && ch != 9) { if (n < 31) { raw[n] = (char)ch; w[n++] = (char)tolower(ch); } s++; }
        raw[n] = w[n] = 0;
        const ixword_t *k;
        if (key) err = -1;                                     /* words after the key */
        else if (first && !dash && (k = ix_find(ix_classes, w))) cls = k->v;
        else if ((k = ix_find(ix_quals, w))) {
            if (dash) qmask &= ~k->v;
            else { qual |= k->v; qmask |= k->v; same |= k->same; }
        } else if (!strcmp(w, "upstroke")) {
            if (dash) updown = 1; else code |= 0x80;
        } else if (!dash && (k = ix_find(ix_keys, w))) { code |= k->v; key = 1; }
        else if (!dash && n == 1) {                            /* the key that types it */
            static const char pad[] = "0123456789.-()/*+";
            static const uint8_t padc[] = { 0x0F, 0x1D, 0x1E, 0x1F, 0x2D, 0x2E, 0x2F, 0x3D, 0x3E, 0x3F, 0x3C, 0x4A, 0x5A, 0x5B, 0x5C, 0x5D, 0x5E };
            const char *p = qual & 0x100 ? strchr(pad, raw[0]) : NULL;
            int c0 = p ? padc[p - pad] : -1;
            for (int i = 0; i < 0x40 && c0 < 0; i++) {
                if (key_lo[i] == raw[0]) c0 = i;
                else if (key_hi[i] == raw[0]) { c0 = i; if (!(qual & 3)) { qual |= 3; qmask |= 3; same |= IXSYM_SHIFT; } }
            }
            if (c0 < 0) err = -1;
            else { code |= c0; key = 1; }
        } else err = -1;
    }
    if (key) cmask = 0xFF7F;                                   /* without a key, any one */
    if ((key && !updown) || (code & 0x80)) cmask |= 0x80;      /* "-upstroke": pressed or let go */
    *ix = (ix_t){ cls, code, cmask, qual, qmask, same };
    return err;
}

/* ParseIX(description, ix): also -2 without a description */
NATIVE(cx_ParseIX)
{
    uint32_t ix = A(1);
    ix_t v;
    if (!A(0) || !ix) { D(0) = (uint32_t)-2; return 0; }
    char *s = host_str(A(0));
    D(0) = (uint32_t)ix_parse(s, &v);
    free(s);
    wr8(ix + 1, (uint32_t)v.cls);
    wr16(ix + 2, (uint32_t)v.code);
    wr16(ix + 4, (uint32_t)v.cmask);
    wr16(ix + 6, (uint32_t)v.qual);
    wr16(ix + 8, (uint32_t)v.qmask);
    wr16(ix + 10, (uint32_t)v.same);
    return 0;
}

static int ix_match(const ix_t *v, int code, int q)
{
    if ((v->same & IXSYM_SHIFT) && (q & 3)) q |= 3;
    if ((v->same & IXSYM_CAPS) && (q & 7)) q |= 7;
    if ((v->same & IXSYM_ALT) && (q & 0x30)) q |= 0x30;
    return !((code ^ v->code) & v->cmask) && !((q ^ v->qual) & v->qmask);
}

/* a host key: AltGr also stands for Right Amiga, as in the menu shortcuts
   (on some keyboards it comes with a Control of its own) */
int cx_key_match(const char *descr, int rawkey, int qual)
{
    ix_t v;
    if (ix_parse(descr, &v) || v.cls != 1 || !v.cmask) return 0;
    return ix_match(&v, rawkey, qual) || ((qual & 0x20) && ix_match(&v, rawkey, (qual & ~0x28) | 0x80));
}

/* MatchIX(event, ix) */
NATIVE(cx_MatchIX)
{
    uint32_t ie = A(0), ix = A(1);
    D(0) = 0;
    if (!ie || !ix || rd8(ie + 4) != rd8(ix + 1)) return 0;
    ix_t v = { rd8(ix + 1), rd16(ix + 2), rd16(ix + 4), rd16(ix + 6), rd16(ix + 8), rd16(ix + 10) };
    D(0) = (uint32_t)ix_match(&v, rd16(ie + 6), rd16(ie + 8));
    return 0;
}

static const native_def_t cx_natives[] = {
    { "CreateCxObj", cx_CreateCxObj }, { "CxBroker", cx_CxBroker }, { "ActivateCxObj", cx_ActivateCxObj },
    { "DeleteCxObj", cx_DeleteCxObj }, { "DeleteCxObjAll", cx_DeleteCxObjAll }, { "CxObjType", cx_CxObjType },
    { "CxObjError", cx_Zero }, { "ClearCxObjError", cx_Zero }, { "SetCxObjPri", cx_Zero },
    { "AttachCxObj", cx_AttachCxObj }, { "EnqueueCxObj", cx_AttachCxObj }, { "InsertCxObj", cx_AttachCxObj },
    { "RemoveCxObj", cx_RemoveCxObj }, { "SetTranslate", cx_Zero }, { "SetFilter", cx_Zero }, { "SetFilterIX", cx_Zero },
    { "ParseIX", cx_ParseIX }, { "CxMsgType", cx_CxMsgType }, { "CxMsgData", cx_CxMsgData }, { "CxMsgID", cx_CxMsgID },
    { "DivertCxMsg", cx_Zero }, { "RouteCxMsg", cx_Zero }, { "DisposeCxMsg", cx_Zero },
    { "InvertKeyMap", cx_InvertKeyMap }, { "AddIEvents", cx_Zero }, { "MatchIX", cx_MatchIX },
    { "CopyBrokerList", cx_CopyBrokerList }, { "FreeBrokerList", cx_FreeBrokerList }, { "BrokerCommand", cx_BrokerCommand },
    { 0, 0 }
};

/* workbench.library: AppWindows, AppIcons and AppMenuItems are accepted (a
 * handle the program can remove later); with no Workbench, no message comes. */
NATIVE(wb_AddApp) { uint32_t h = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR); if (h) { wr32(h, D(0)); wr32(h + 4, D(1)); } D(0) = h; return 0; }
NATIVE(wb_RemoveApp) { if (A(0)) mem_free(A(0), 16); D(0) = DOSTRUE; return 0; }
NATIVE(wb_True) { D(0) = DOSTRUE; return 0; }
static const native_def_t wb_natives[] = {
    { "AddAppWindowA", wb_AddApp }, { "RemoveAppWindow", wb_RemoveApp }, { "AddAppIconA", wb_AddApp },
    { "RemoveAppIcon", wb_RemoveApp }, { "AddAppMenuItemA", wb_AddApp }, { "RemoveAppMenuItem", wb_RemoveApp },
    { "AddAppWindowDropZoneA", wb_AddApp }, { "RemoveAppWindowDropZone", wb_True },
    { 0, 0 }
};

static const native_def_t keymap_natives[] = {
    { "AskKeyMapDefault", km_AskKeyMapDefault }, { "SetKeyMapDefault", km_SetKeyMapDefault },
    { "MapRawKey", km_MapRawKey }, { "MapANSI", km_MapANSI }, { 0, 0 }
};
static const native_def_t console_natives[] = {
    { "RawKeyConvert", con_RawKeyConvert }, { "CDInputHandler", con_CDInputHandler },
    { 0, 0 }
};
static uint32_t console_base;

/* ------------------------------------------------------------------ */
/* timer.device                                                        */

static uint32_t timer_base, input_base;

static void get_systime(uint32_t tv)
{
    struct timeval t;
    gettimeofday(&t, NULL);
    wr32(tv, (uint32_t)(t.tv_sec + host_gmtoff(t.tv_sec) - 252460800L));
    wr32(tv + 4, (uint32_t)t.tv_usec);
}

NATIVE(tm_GetSysTime) { get_systime(A(0)); return 0; }

NATIVE(tm_AddTime)
{
    uint64_t us = (uint64_t)rd32(A(0) + 4) + rd32(A(1) + 4);
    wr32(A(0), rd32(A(0)) + rd32(A(1)) + (uint32_t)(us / 1000000));
    wr32(A(0) + 4, (uint32_t)(us % 1000000));
    return 0;
}

NATIVE(tm_SubTime)
{
    int64_t a = (int64_t)rd32(A(0)) * 1000000 + rd32(A(0) + 4);
    int64_t b = (int64_t)rd32(A(1)) * 1000000 + rd32(A(1) + 4);
    int64_t r = a - b;
    wr32(A(0), (uint32_t)(r / 1000000));
    wr32(A(0) + 4, (uint32_t)(r % 1000000));
    return 0;
}

NATIVE(tm_CmpTime)
{
    int64_t a = (int64_t)rd32(A(0)) * 1000000 + rd32(A(0) + 4);
    int64_t b = (int64_t)rd32(A(1)) * 1000000 + rd32(A(1) + 4);
    D(0) = a == b ? 0 : a < b ? 1 : (uint32_t)-1;   /* +1 if dest < src */
    return 0;
}

NATIVE(tm_ReadEClock)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t ticks = (uint64_t)ts.tv_sec * 709379 + (uint64_t)ts.tv_nsec * 709379 / 1000000000;
    wr32(A(0), (uint32_t)(ticks >> 32));
    wr32(A(0) + 4, (uint32_t)ticks);
    D(0) = 709379;
    return 0;
}

NATIVE(in_PeekQualifier) { D(0) = 0; return 0; }
static const native_def_t input_natives[] = { { "PeekQualifier", in_PeekQualifier }, { 0, 0 } };

static const native_def_t timer_natives[] = {
    { "AddTime", tm_AddTime }, { "SubTime", tm_SubTime }, { "CmpTime", tm_CmpTime },
    { "ReadEClock", tm_ReadEClock }, { "GetSysTime", tm_GetSysTime },
    { 0, 0 }
};

/* printer.device: a printer that prints to files on the host, in
 * $AMI68X_PRINTDIR (else the current directory): text (CMD_WRITE,
 * PRD_RAWWRITE) goes to ami68x-print.txt, a RastPort dumped with
 * PRD_DUMPRPORT to ami68x-print-NNN.png. The device base is a PrinterData
 * whose PrinterExtendedData tells a 300 dpi colour printer, 8 x 11 inches,
 * which programs read to size their pictures (Deluxe Paint IV's Print). */
static uint32_t printer_base;
#define PD_SEGMENTDATA 92
#define PD_PREFS 2488
#define PED 12                       /* in the PrinterSegment */
#define PRT_DPI 300
#define PRT_MAXX (8 * PRT_DPI)
#define PRT_MAXY (11 * PRT_DPI)

static uint32_t printer_make(void)
{
    uint32_t b = make_library("printer.device", 2800, 40, 0);
    uint32_t seg = mem_alloc(100, MEMF_PUBLIC | MEMF_CLEAR), name = mem_alloc(8, MEMF_PUBLIC);
    for (int i = 0; i < 7; i++) wr8(name + (uint32_t)i, (unsigned char)"ami68x"[i]);
    wr32(b + PD_SEGMENTDATA, seg);
    wr16(seg + 8, 40);                               /* ps_Version */
    wr32(seg + PED, name);                           /* ped_PrinterName */
    wr8(seg + PED + 20, 3);                          /* ped_PrinterClass: PPC_COLORGFX */
    wr8(seg + PED + 21, 3);                          /* ped_ColorClass: PCC_YMCB */
    wr8(seg + PED + 22, 80);                         /* ped_MaxColumns */
    wr16(seg + PED + 24, 0);                         /* ped_NumRows */
    wr32(seg + PED + 26, PRT_MAXX);                  /* ped_MaxXDots */
    wr32(seg + PED + 30, PRT_MAXY);                  /* ped_MaxYDots */
    wr16(seg + PED + 34, PRT_DPI);                   /* ped_XDotsInch */
    wr16(seg + PED + 36, PRT_DPI);                   /* ped_YDotsInch */
    wr16(seg + PED + 50, 30);                        /* ped_TimeoutSecs */
    wr8(b + PD_PREFS + 222, 1);                      /* pd_Preferences.PrintShade: PRINT_GREYSCALE? no: colour */
    return b;
}

static void printer_path(char *out, size_t n, const char *file)
{
    const char *d = getenv("AMI68X_PRINTDIR");
    snprintf(out, n, "%s/%s", d && *d ? d : ".", file);
}

static void printer_text(uint32_t data, int32_t len)
{
    char path[1024];
    printer_path(path, sizeof path, "ami68x-print.txt");
    FILE *f = fopen(path, "ab");
    if (!f) return;
    for (int32_t i = 0; len < 0 ? rd8(data + (uint32_t)i) != 0 : i < len; i++) {
        int c = rd8(data + (uint32_t)i);
        if (c == 0x1B || c == 0x9B) {                 /* a printer command: ESC[...letter */
            if (c == 0x1B && rd8(data + (uint32_t)i + 1) == '[') i++;
            while ((len < 0 || i + 1 < len) && (rd8(data + (uint32_t)i + 1) < 0x40 || rd8(data + (uint32_t)i + 1) > 0x7E)) i++;
            i++;
            continue;
        }
        if (c != '\r') fputc(c, f);
    }
    fclose(f);
}

/* io_Special's sizes, in printer dots */
static void printer_size(uint32_t io, int sw, int sh, int32_t *cols, int32_t *rows)
{
    uint32_t sp = rd16(io + 60);
    int32_t c = (int32_t)rd32(io + 52), r = (int32_t)rd32(io + 56);
    if (sp & 4) c = PRT_MAXX;                                        /* SPECIAL_FULLCOLS */
    else if (sp & 1) c = (int32_t)((int64_t)c * PRT_DPI / 1000);     /* SPECIAL_MILCOLS */
    else if (sp & 0x10) c = (int32_t)(((uint64_t)(uint32_t)c * PRT_MAXX) >> 32);   /* SPECIAL_FRACCOLS */
    if (sp & 8) r = PRT_MAXY;
    else if (sp & 2) r = (int32_t)((int64_t)r * PRT_DPI / 1000);
    else if (sp & 0x20) r = (int32_t)(((uint64_t)(uint32_t)r * PRT_MAXY) >> 32);
    if (c <= 0 && r <= 0) { c = sw; r = sh; }
    else if (c <= 0) c = (int32_t)((int64_t)r * sw / (sh ? sh : 1));
    else if (r <= 0 || (sp & 0x80)) {                                 /* SPECIAL_ASPECT */
        int32_t r2 = (int32_t)((int64_t)c * sh / (sw ? sw : 1));
        if (r <= 0 || r2 <= r) r = r2;
        else c = (int32_t)((int64_t)r * sw / (sh ? sh : 1));
    }
    *cols = c;
    *rows = r;
}

static void printer_dump(uint32_t io)
{
    uint32_t rp = rd32(io + 32), cm = rd32(io + 36);
    int x = (int16_t)rd16(io + 44), y = (int16_t)rd16(io + 46), w = rd16(io + 48), h = rd16(io + 50);
    int32_t cols, rows;
    printer_size(io, w, h, &cols, &rows);
    wr32(io + 52, (uint32_t)cols);
    wr32(io + 56, (uint32_t)rows);
    if (rd16(io + 60) & 0x2000) return;              /* SPECIAL_NOPRINT: the sizes only */
    if (!rp || w <= 0 || h <= 0 || w > 8192 || h > 8192) { wr8(io + IO_ERROR, 3); return; }   /* PDERR_INVERTHAM? no: bad dimensions */
    uint32_t *px = malloc((size_t)w * h * 4);
    if (!px || !gfx_rp_rgb(rp, cm, x, y, w, h, px)) { free(px); wr8(io + IO_ERROR, 3); return; }
    char name[64], path[1024];
    for (int n = 1; n < 1000; n++) {
        snprintf(name, sizeof name, "ami68x-print-%03d.png", n);
        printer_path(path, sizeof path, name);
        FILE *f = fopen(path, "rb");
        if (!f) break;
        fclose(f);
    }
    if (png_write_rgb(path, w, h, px)) warn(host_italian() ? "stampato in %s" : "printed to %s", path);
    else wr8(io + IO_ERROR, 3);
    free(px);
}

/* 1 when the request was printer.device's */
static int printer_beginio(uint32_t io)
{
    if (!printer_base || rd32(io + IO_DEVICE) != printer_base) return 0;
    wr8(io + IO_ERROR, 0);
    switch (rd16(io + IO_COMMAND)) {
    case 3: case 9:                                  /* CMD_WRITE, PRD_RAWWRITE */
        printer_text(rd32(io + IO_DATA), (int32_t)rd32(io + IO_LENGTH));
        wr32(io + IO_ACTUAL, rd32(io + IO_LENGTH));
        break;
    case 11: case 13: printer_dump(io); break;      /* PRD_DUMPRPORT(TAGS) */
    case 12:                                         /* PRD_QUERY: ready, on paper */
        if (rd32(io + IO_DATA)) { wr8(rd32(io + IO_DATA), 0); wr8(rd32(io + IO_DATA) + 1, 0); }
        wr32(io + IO_ACTUAL, 1);                     /* parallel */
        break;
    default: break;                                  /* PRD_PRTCOMMAND, CMD_RESET... done */
    }
    return 1;
}

uint32_t dev_open(const char *name, uint32_t unit, uint32_t io, uint32_t flags)
{
    (void)flags;
    if (!strcasecmp(name, "timer.device")) {
        if (!timer_base) timer_base = make_library("timer.device", 34, 40, 0);
        wr32(io + IO_DEVICE, timer_base);
        wr32(io + IO_UNIT, unit);
        wr8(io + IO_ERROR, 0);
        return 0;
    }
    if (!strcasecmp(name, "console.device") && unit == 0xFFFFFFFFu) {     /* CONU_LIBRARY */
        if (!console_base) console_base = make_library("console.device", 34, 40, 0);
        wr32(io + IO_DEVICE, console_base);
        wr32(io + IO_UNIT, 0);
        wr8(io + IO_ERROR, 0);
        return 0;
    }
    if (!strcasecmp(name, "console.device") && (unit == 0 || unit == 1 || unit == 3)) {   /* on a window */
        if (!console_base) console_base = make_library("console.device", 34, 40, 0);
        wr32(io + IO_DEVICE, console_base);
        if (!condev_open(io)) { wr8(io + IO_ERROR, 0xFF); wr32(io + IO_DEVICE, 0); return (uint32_t)(int8_t)0xFF; }
        wr8(io + IO_ERROR, 0);
        return 0;
    }
    if (!strcasecmp(name, "input.device")) {
        /* accepted: input handlers are taken but never called, events go
         * to windows directly (intuition.c) */
        if (!input_base) input_base = make_library("input.device", 34, 40, 0);
        wr32(io + IO_DEVICE, input_base);
        wr32(io + IO_UNIT, unit);
        wr8(io + IO_ERROR, 0);
        return 0;
    }
    if (!strcasecmp(name, "printer.device")) {
        if (!printer_base) printer_base = printer_make();
        wr32(io + IO_DEVICE, printer_base);
        wr32(io + IO_UNIT, unit);
        wr8(io + IO_ERROR, 0);
        return 0;
    }
    if (!strcasecmp(name, "audio.device") || !strcasecmp(name, "ahi.device") || !strcasecmp(name, "devs:ahi.device"))
        return audio_open(strcasecmp(name, "audio.device") ? "ahi.device" : "audio.device", unit, io);
    if (g_verbose) warn("OpenDevice(\"%s\", %u): device not available", name, unit);
    wr8(io + IO_ERROR, 0xFF);   /* IOERR_OPENFAIL */
    return (uint32_t)-1;
}

void dev_beginio(cpu_t *c, uint32_t io)
{
    (void)c;
    uint32_t dev = rd32(io + IO_DEVICE);
    uint32_t cmd = rd16(io + IO_COMMAND);
    if (audio_owns(dev)) { audio_beginio(io); return; }
    if (dev && dev == console_base && condev_beginio(io)) return;
    if (printer_beginio(io)) return;
    wr8(io + IO_ERROR, 0);
    if (dev && dev == timer_base) {
        uint32_t tv = io + 32;   /* struct timerequest: tr_time */
        switch (cmd) {
        case 9: {   /* TR_ADDREQUEST */
            uint32_t unit = rd32(io + IO_UNIT);
            uint64_t us = (uint64_t)rd32(tv) * 1000000 + rd32(tv + 4);
            if (unit == 3 || unit == 4) {   /* UNIT_WAITUNTIL / WAITECLOCK: absolute */
                struct timeval now;
                gettimeofday(&now, NULL);
                uint64_t cur = (uint64_t)(now.tv_sec + host_gmtoff(now.tv_sec) - 252460800L) * 1000000 + (uint64_t)now.tv_usec;
                us = us > cur ? us - cur : 0;
            }
            if (!(rd8(io + IO_FLAGS) & 1)) {   /* SendIO: replied when it expires */
                wr8(io + LN_TYPE, NT_MESSAGE);
                exec_timer_add(io, us);
                return;
            }
            dos_flush_all();
            exec_sleep_us(us);                 /* DoIO: other tasks and windows keep running */
            return;
        }
        case 10: get_systime(tv); return;   /* TR_GETSYSTIME */
        case 11: return;                     /* TR_SETSYSTIME */
        }
    }
    if (dev && dev == input_base) {
        /* IND_ADDHANDLER, IND_REMHANDLER, IND_WRITEEVENT, IND_SETTHRESH,
         * IND_SETPERIOD, IND_SETMPORT, IND_SETMTYPE, IND_SETMTRIG */
        if (cmd >= 9 && cmd <= 16) return;
        if (cmd == 4 || cmd == 5 || cmd == 8 || cmd == 1) return;   /* CMD_UPDATE/CLEAR/FLUSH/RESET */
    }
    wr8(io + IO_ERROR, 0xFD);   /* IOERR_NOCMD */
}

/* ------------------------------------------------------------------ */
/* Library opening                                                     */

typedef struct { const char *name; uint32_t possize; int version; void (*init)(uint32_t base); } libspec_t;

/* expansion.library: no Zorro boards; eb_MountList (offset 74) holds the
 * hard disks, as after autoboot */
static void expansion_lib_init(uint32_t base)
{
    list_init(base + 74);
    list_init(base + 60);
    dos_boot_nodes(base + 74);
}
NATIVE(exp_Zero) { D(0) = 0; return 0; }
NATIVE(exp_True) { D(0) = DOSTRUE; return 0; }
static const native_def_t expansion_natives[] = {
    { "FindConfigDev", exp_Zero }, { "AllocConfigDev", exp_Zero }, { "MakeDosNode", exp_Zero },
    { "AddBootNode", exp_True }, { "AddDosNode", exp_True }, { "ObtainConfigBinding", exp_Zero },
    { "ReleaseConfigBinding", exp_Zero }, { "GetCurrentBinding", exp_Zero }, { "SetCurrentBinding", exp_Zero },
    { 0, 0 }
};

/* Libraries a program may open.  intuition and graphics are implemented
 * (intuition.c, gfx.c); gadtools, asl, icon and workbench are stubs (every
 * call returns 0) because many tools open them just in case. */
static const libspec_t known[] = {
    { "dos.library", 70, 40, dos_root_init },
    { "utility.library", 34, 40, NULL },
    { "mathieeedoubbas.library", 34, 40, NULL },
    { "mathieeedoubtrans.library", 34, 40, NULL },
    { "mathieeesingbas.library", 34, 40, NULL },
    { "mathieeesingtrans.library", 34, 40, NULL },
    { "mathffp.library", 34, 40, NULL },
    { "mathtrans.library", 34, 40, NULL },
    { "intuition.library", 1024, 40, intui_lib_init },   /* 80 public bytes; the rest is private, and
                                                            the Workbench 3.1 of a disk writes there (+$5C) */
    { "graphics.library", 552, 40, gfx_lib_init },
    { "gadtools.library", 64, 40, NULL },
    { "asl.library", 64, 40, NULL },
    { "locale.library", 64, 40, NULL },
    { "layers.library", 64, 40, NULL },
    { "diskfont.library", 64, 40, NULL },
    { "icon.library", 64, 40, NULL },
    { "workbench.library", 64, 40, NULL },
    { "cybergraphics.library", 64, 41, NULL },
    { "iffparse.library", 64, 40, NULL },
    { "datatypes.library", 64, 44, NULL },
    { "keymap.library", 64, 40, NULL },
    { "lowlevel.library", 64, 40, NULL },
    { "commodities.library", 64, 40, NULL },
    { "expansion.library", 92, 40, expansion_lib_init },
    { "colorwheel.gadget", 40, 40, intui_class_library_init },
    { "gradientslider.gadget", 40, 40, intui_class_library_init },
    { 0, 0, 0, NULL }
};

/* -L name: the library comes from disk (LIBS:), not from ami68x */
static char *prefer_disk[16];
static int nprefer_disk;
void os_prefer_disk(const char *name) { if (nprefer_disk < 16) prefer_disk[nprefer_disk++] = strdup(name); }
int os_is_prefer_disk(const char *name)
{
    for (int i = 0; i < nprefer_disk; i++) if (!strcasecmp(prefer_disk[i], name)) return 1;
    return 0;
}

uint32_t os_open_library(const char *name, uint32_t version)
{
    const char *base = strrchr(name, '/');
    base = base ? base + 1 : name;
    if (strchr(base, ':')) base = strchr(base, ':') + 1;
    for (int i = 0; i < nprefer_disk; i++) if (!strcasecmp(prefer_disk[i], base)) return 0;
    uint32_t b = lib_base(base);
    if (!b) {
        for (int i = 0; known[i].name; i++) {
            if (strcasecmp(known[i].name, base)) continue;
            b = make_library(known[i].name, known[i].possize, known[i].version, 0);
            if (!strcmp(known[i].name, "dos.library")) g_dosbase = b;
            if (known[i].init) known[i].init(b);
            break;
        }
    }
    if (!b) {
        if (g_verbose || g_trace_calls) warn("OpenLibrary(\"%s\", %u): not available", name, version);
        return 0;
    }
    if (rd16(b + LIB_VERSION) < version) return 0;
    if (b == g_dosbase) dos_root_refresh();
    wr16(b + LIB_OPENCNT, rd16(b + LIB_OPENCNT) + 1);
    return b;
}

void misc_init(void)
{
    hle_register("utility.library", utility_natives);
    hle_register("mathieeedoubbas.library", dpbas_natives);
    hle_register("mathieeedoubtrans.library", dptrans_natives);
    hle_register("mathieeesingbas.library", spbas_natives);
    hle_register("mathieeesingtrans.library", sptrans_natives);
    hle_register("mathffp.library", ffp_natives);
    hle_register("mathtrans.library", ffptrans_natives);
    hle_register("locale.library", locale_natives);
    hle_register("timer.device", timer_natives);
    hle_register("input.device", input_natives);
    hle_register("console.device", console_natives);
    hle_register("keymap.library", keymap_natives);
    hle_register("workbench.library", wb_natives);
    hle_register("commodities.library", cx_natives);
    hle_register("layers.library", layers_natives);
    hle_register("expansion.library", expansion_natives);
}
