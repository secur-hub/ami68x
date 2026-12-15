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
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <unistd.h>
#include <ctype.h>
#include <sys/stat.h>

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

/* parse a .info file held in memory into guest memory */
static uint32_t parse_icon(const uint8_t *f, size_t len)
{
    if (len < DO_SIZE || be16(f) != DO_MAGIC) return 0;
    arena_t a = { 0, 0, (uint32_t)len * 2 + 4096 };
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
    register_dobj(dob, a.size);
    if (dob != a.base) fatal("icon: arena");
    return dob;
bad:
    mem_free(a.base, a.size);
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
    uint32_t d = parse_icon(b, len);
    free(b);
    return d;
}

/* --- default icons: a simple framed picture, 2 planes --- */

static uint32_t default_icon(int type)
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
    if (dd) ob_guest(&o, dd, 56);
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
        if (dobjs[i].addr && dobjs[i].addr == A(0)) { mem_free(dobjs[i].addr, dobjs[i].size); dobjs[i].addr = 0; }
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
            if (rd32(ml + 16 + 8 * i)) mem_free(rd32(ml + 16 + 8 * i), rd32(ml + 20 + 8 * i));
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
