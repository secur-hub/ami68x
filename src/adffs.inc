/* ------------------------------------------------------------------ */
/* Amiga disk images: OFS and FFS in ADF and HDF files                 */
/* (included by os_dos.c, after dos_handler.inc)
 *
 * "-M DF0=disk.adf" (or Mount DF0: FROM disk.adf) mounts an image.  Its
 * file system is served by a handler of ami68x: a process like the ones of
 * the handlers loaded from disk, whose code is one native call that takes
 * the packets from its port and answers them, so that every dos.library
 * call, and the programs that send packets themselves, find a handler that
 * behaves as the FastFileSystem does.  Blocks are read and written in the
 * image file directly: what a program writes is in the file as soon as the
 * packet is answered.
 *
 * Supported: OFS and FFS (DOS\0 - DOS\3), with the international names;
 * the directory caches of DOS\4/5 are read but not updated, so those disks
 * are mounted write protected; the long names of DOS\6/7 are not supported.
 * An HDF is either one partition or a disk with a Rigid Disk Block: then the
 * partition named as the device, or else the first one, is mounted.
 */

#define T_HEADER   2
#define T_DATA     8
#define T_LIST     16
#define ST_ROOT     1
#define ST_USERDIR  2
#define ST_SOFTLINK 3
#define ST_LINKDIR  4
#define ST_FILE     (-3)
#define ST_LINKFILE (-4)

#define AFS_MAXBS 8192
#ifndef ERROR_NOT_A_DOS_DISK
#define ERROR_NOT_A_DOS_DISK 225
#endif
#ifndef ERROR_INVALID_COMPONENT_NAME
#define ERROR_INVALID_COMPONENT_NAME 210
#endif
#ifndef ERROR_IS_SOFT_LINK
#define ERROR_IS_SOFT_LINK 233
#endif
#define ACTION_CURRENT_VOLUME 7
#define ACTION_RENAME_DISK    9
#define ACTION_FLUSH          27
#define ACTION_INHIBIT        31
#define ACTION_SAME_LOCK      40
#define ACTION_WRITE_PROTECT  1023
#define ACTION_SET_FILE_SIZE  1022
#define ACTION_CHANGE_MODE    1028
#define ACTION_FORMAT         1020

typedef struct {
    int fd, ro;
    uint8_t *img;          /* the whole image, read once when it is not too big */
    uint64_t imgsize;
    char *path;
    uint64_t off;          /* the partition in the image, bytes */
    uint32_t bs, nblocks, reserved, root, dostype, ht, dsz;
    int ffs, intl, dc;
    uint32_t *bm;          /* the bitmap blocks' longs, without their checksums: bit set = free */
    uint32_t bmlongs;      /* longs of bitmap per block */
    uint32_t *bmblk;       /* the bitmap blocks */
    uint8_t *bmdirty;
    uint32_t nbm;
    int changed;           /* write the root (and the bitmap) at the end of the packet */
    int ioerr;             /* a block could not be read or written */
} afs_t;

/* The image is read into memory once (up to 64 MB: every floppy and small
 * hard disks): blocks then come from memory, which keeps the Workbench
 * fluid while it reads a drawer's icons, also where every file access is
 * slow (an antivirus scanning it). Writes go to the file as well, at once. */
#define AFS_PRELOAD_MAX (64u << 20)

static ssize_t img_pread(afs_t *fs, void *buf, size_t n, off_t off)
{
    if (fs->img) {
        if (off < 0 || (uint64_t)off >= fs->imgsize) return 0;
        if ((uint64_t)off + n > fs->imgsize) n = (size_t)(fs->imgsize - (uint64_t)off);
        memcpy(buf, fs->img + off, n);
        return (ssize_t)n;
    }
    return pread(fs->fd, buf, n, off);
}

static ssize_t img_pwrite(afs_t *fs, const void *buf, size_t n, off_t off)
{
    ssize_t r = pwrite(fs->fd, buf, n, off);
    if (r > 0 && fs->img && off >= 0 && (uint64_t)off < fs->imgsize) {
        size_t k = (uint64_t)off + (uint64_t)r > fs->imgsize ? (size_t)(fs->imgsize - (uint64_t)off) : (size_t)r;
        memcpy(fs->img + off, buf, k);
    }
    return r;
}

static uint32_t ab32(const uint8_t *p, uint32_t o) { return (uint32_t)p[o] << 24 | (uint32_t)p[o + 1] << 16 | (uint32_t)p[o + 2] << 8 | p[o + 3]; }
static void as32(uint8_t *p, uint32_t o, uint32_t v) { p[o] = (uint8_t)(v >> 24); p[o + 1] = (uint8_t)(v >> 16); p[o + 2] = (uint8_t)(v >> 8); p[o + 3] = (uint8_t)v; }

/* offsets counted from the end of a block */
#define BO(x) (fs->bs - (x))
#define O_PROTECT  BO(192)
#define O_SIZE     BO(188)
#define O_COMMENT  BO(184)
#define O_DAYS     BO(92)
#define O_NAME     BO(80)
#define O_REAL     BO(44)
#define O_CHAIN    BO(16)
#define O_PARENT   BO(12)
#define O_EXT      BO(8)
#define O_SECTYPE  BO(4)
#define O_BMFLAG   BO(200)
#define O_BMPAGES  BO(196)
#define O_BMEXT    BO(96)
#define O_VDAYS    BO(40)
#define O_CDAYS    BO(28)

static int afs_rd(afs_t *fs, uint32_t b, uint8_t *buf)
{
    if (b >= fs->nblocks ||
        img_pread(fs, buf, fs->bs, (off_t)(fs->off + (uint64_t)b * fs->bs)) != (ssize_t)fs->bs) {
        memset(buf, 0, fs->bs);
        fs->ioerr = 1;
        return -1;
    }
    return 0;
}

static int afs_wr(afs_t *fs, uint32_t b, const uint8_t *buf)
{
    if (fs->ro || b >= fs->nblocks ||
        img_pwrite(fs, buf, fs->bs, (off_t)(fs->off + (uint64_t)b * fs->bs)) != (ssize_t)fs->bs) {
        fs->ioerr = 1;
        return -1;
    }
    return 0;
}

/* the checksum of header, list and OFS data blocks: the longs add up to 0 */
static void afs_sum(afs_t *fs, uint8_t *b)
{
    as32(b, 20, 0);
    uint32_t s = 0;
    for (uint32_t o = 0; o < fs->bs; o += 4) s += ab32(b, o);
    as32(b, 20, (uint32_t)-s);
}

static int afs_sum_ok(afs_t *fs, const uint8_t *b)
{
    uint32_t s = 0;
    for (uint32_t o = 0; o < fs->bs; o += 4) s += ab32(b, o);
    return s == 0;
}

static void afs_wrsum(afs_t *fs, uint32_t key, uint8_t *b) { afs_sum(fs, b); afs_wr(fs, key, b); }

static void afs_now(uint8_t *b, uint32_t o)
{
    uint32_t d, m, k;
    struct timeval tv;
    gettimeofday(&tv, NULL);
    unix_to_ds(tv.tv_sec, &d, &m, &k, tv.tv_usec);
    as32(b, o, d); as32(b, o + 4, m); as32(b, o + 8, k);
}

/* ---- names ---- */

static int afs_upper(afs_t *fs, int ch)
{
    ch &= 0xFF;
    if (ch >= 'a' && ch <= 'z') return ch - 32;
    if (fs->intl && ch >= 224 && ch <= 254 && ch != 247) return ch - 32;
    return ch;
}

static uint32_t afs_hash(afs_t *fs, const char *name)
{
    uint32_t n = (uint32_t)strlen(name), h = n;
    for (uint32_t i = 0; i < n; i++) h = (h * 13 + (uint32_t)afs_upper(fs, (unsigned char)name[i])) & 0x7FF;
    return h % fs->ht;
}

static int afs_name_eq(afs_t *fs, const char *a, const char *b)
{
    for (;; a++, b++) {
        if (afs_upper(fs, (unsigned char)*a) != afs_upper(fs, (unsigned char)*b)) return 0;
        if (!*a) return 1;
    }
}

static void afs_getname(afs_t *fs, const uint8_t *b, char *out)   /* out: 32 bytes */
{
    uint32_t n = b[O_NAME];
    if (n > 30) n = 30;
    memcpy(out, b + O_NAME + 1, n);
    out[n] = 0;
}

static void afs_setname(afs_t *fs, uint8_t *b, const char *name)
{
    size_t n = strlen(name);
    if (n > 30) n = 30;
    memset(b + O_NAME, 0, 31);
    b[O_NAME] = (uint8_t)n;
    memcpy(b + O_NAME + 1, name, n);
}

static int afs_valid_name(const char *n)
{
    size_t l = strlen(n);
    if (!l || l > 30) return 0;
    for (; *n; n++) if (*n == ':' || *n == '/') return 0;
    return 1;
}

/* ---- the bitmap ---- */

static int afs_isfree(afs_t *fs, uint32_t b)
{
    uint32_t n = b - fs->reserved;
    return fs->bm[n >> 5] >> (n & 31) & 1;
}

static void afs_setbit(afs_t *fs, uint32_t b, int free)
{
    if (b < fs->reserved || b >= fs->nblocks) return;
    uint32_t n = b - fs->reserved;
    if (free) fs->bm[n >> 5] |= 1u << (n & 31);
    else fs->bm[n >> 5] &= ~(1u << (n & 31));
    fs->bmdirty[(n >> 5) / fs->bmlongs] = 1;
    fs->changed = 1;
}

static uint32_t afs_free_count(afs_t *fs)
{
    uint32_t n = 0;
    for (uint32_t b = fs->reserved; b < fs->nblocks; b++) n += (uint32_t)afs_isfree(fs, b);
    return n;
}

/* a free block, near 'hint' */
static uint32_t afs_alloc(afs_t *fs, uint32_t hint)
{
    if (hint < fs->reserved || hint >= fs->nblocks) hint = fs->root;
    for (uint32_t b = hint; b < fs->nblocks; b++)
        if (afs_isfree(fs, b)) { afs_setbit(fs, b, 0); return b; }
    for (uint32_t b = fs->reserved; b < hint; b++)
        if (afs_isfree(fs, b)) { afs_setbit(fs, b, 0); return b; }
    return 0;
}

static void afs_release(afs_t *fs, uint32_t b) { if (b) afs_setbit(fs, b, 1); }

/* the data blocks and extension blocks of a file header */
static int afs_file_blocks(afs_t *fs, uint32_t key, uint32_t **blk, uint32_t *nblk, uint32_t **ext, uint32_t *next)
{
    uint8_t b[AFS_MAXBS];
    uint32_t cap = 0, capx = 0, n = 0, nx = 0, *v = NULL, *x = NULL;
    uint32_t cur = key;
    int guard = 0;
    while (cur && guard++ < 1000000) {
        if (afs_rd(fs, cur, b)) break;
        uint32_t hs = ab32(b, 8);
        if (hs > fs->ht) hs = fs->ht;
        for (uint32_t i = 0; i < hs; i++) {
            if (n == cap) { cap = cap ? cap * 2 : 64; v = realloc(v, cap * 4); }
            v[n++] = ab32(b, 24 + 4 * (fs->ht - 1 - i));
        }
        cur = ab32(b, O_EXT);
        if (cur) {
            if (nx == capx) { capx = capx ? capx * 2 : 8; x = realloc(x, capx * 4); }
            x[nx++] = cur;
        }
    }
    *blk = v; *nblk = n;
    if (ext) { *ext = x; *next = nx; } else free(x);
    return 0;
}

/* the validator: which blocks are in use, from the directory tree */
static void afs_mark_tree(afs_t *fs, uint32_t dir, uint8_t *seen, int depth)
{
    uint8_t b[AFS_MAXBS];
    if (depth > 100 || afs_rd(fs, dir, b)) return;
    uint32_t dc = ab32(b, O_EXT);
    int guard = 0;
    while (fs->dc && dc && dc < fs->nblocks && guard++ < 100000) {   /* the directory cache */
        uint8_t d[AFS_MAXBS];
        afs_setbit(fs, dc, 0);
        if (afs_rd(fs, dc, d)) break;
        dc = ab32(d, 16);
    }
    for (uint32_t i = 0; i < fs->ht; i++) {
        uint32_t k = ab32(b, 24 + 4 * i);
        guard = 0;
        while (k && k < fs->nblocks && !seen[k] && guard++ < 100000) {
            uint8_t e[AFS_MAXBS];
            seen[k] = 1;
            afs_setbit(fs, k, 0);
            if (afs_rd(fs, k, e)) break;
            int32_t st = (int32_t)ab32(e, O_SECTYPE);
            if (st == ST_USERDIR) afs_mark_tree(fs, k, seen, depth + 1);
            else if (st == ST_FILE) {
                uint32_t *v, n, *x, nx;
                afs_file_blocks(fs, k, &v, &n, &x, &nx);
                for (uint32_t j = 0; j < n; j++) afs_setbit(fs, v[j], 0);
                for (uint32_t j = 0; j < nx; j++) afs_setbit(fs, x[j], 0);
                free(v); free(x);
            }
            k = ab32(e, O_CHAIN);
        }
    }
}

static int afs_bitmap_rebuild(afs_t *fs, uint8_t *root)
{
    for (uint32_t b = fs->reserved; b < fs->nblocks; b++) afs_setbit(fs, b, 1);
    afs_setbit(fs, fs->root, 0);
    for (uint32_t i = 0; i < fs->nbm; i++) if (fs->bmblk[i]) afs_setbit(fs, fs->bmblk[i], 0);
    uint32_t e = ab32(root, O_BMEXT);
    int guard = 0;
    while (e && e < fs->nblocks && guard++ < 10000) {
        uint8_t x[AFS_MAXBS];
        afs_setbit(fs, e, 0);
        if (afs_rd(fs, e, x)) break;
        e = ab32(x, fs->bs - 4);
    }
    uint8_t *seen = calloc(fs->nblocks, 1);
    afs_mark_tree(fs, fs->root, seen, 0);
    free(seen);
    for (uint32_t i = 0; i < fs->nbm; i++) {
        if (fs->bmblk[i]) continue;
        if (fs->ro || !(i < 25)) return -1;        /* no place for the bitmap (a broken disk) */
        fs->bmblk[i] = afs_alloc(fs, fs->root);
        if (!fs->bmblk[i]) return -1;
        as32(root, O_BMPAGES + 4 * i, fs->bmblk[i]);
    }
    memset(fs->bmdirty, 1, fs->nbm);
    if (!fs->ro) {
        as32(root, O_BMFLAG, 0xFFFFFFFFu);
        afs_wrsum(fs, fs->root, root);
    }
    return 0;
}

static int afs_bitmap_load(afs_t *fs, uint8_t *root)
{
    uint32_t bits = fs->nblocks - fs->reserved;
    fs->bmlongs = fs->bs / 4 - 1;
    fs->nbm = (bits + fs->bmlongs * 32 - 1) / (fs->bmlongs * 32);
    fs->bm = calloc((size_t)fs->nbm * fs->bmlongs + 1, 4);
    fs->bmblk = calloc(fs->nbm, 4);
    fs->bmdirty = calloc(fs->nbm, 1);
    uint32_t i = 0;
    for (; i < fs->nbm && i < 25; i++) fs->bmblk[i] = ab32(root, O_BMPAGES + 4 * i);
    uint32_t e = ab32(root, O_BMEXT);
    while (i < fs->nbm && e && e < fs->nblocks) {
        uint8_t x[AFS_MAXBS];
        if (afs_rd(fs, e, x)) break;
        for (uint32_t k = 0; k < fs->bs / 4 - 1 && i < fs->nbm; k++) fs->bmblk[i++] = ab32(x, 4 * k);
        e = ab32(x, fs->bs - 4);
    }
    int ok = ab32(root, O_BMFLAG) == 0xFFFFFFFFu;
    for (i = 0; i < fs->nbm && ok; i++) {
        uint8_t x[AFS_MAXBS];
        if (!fs->bmblk[i] || fs->bmblk[i] >= fs->nblocks || afs_rd(fs, fs->bmblk[i], x)) { ok = 0; break; }
        uint32_t s = 0;
        for (uint32_t o = 0; o < fs->bs; o += 4) s += ab32(x, o);
        if (s) { ok = 0; break; }
        for (uint32_t k = 0; k < fs->bmlongs; k++) fs->bm[i * fs->bmlongs + k] = ab32(x, 4 + 4 * k);
    }
    if (ok) return 0;
    if (g_verbose) warn("%s: the bitmap is not valid: rebuilding it", fs->path);
    return afs_bitmap_rebuild(fs, root);
}

/* the end of a packet that changed the disk: the bitmap and the root's dates */
static void afs_flush(afs_t *fs)
{
    if (fs->ro || !fs->changed) return;
    uint8_t b[AFS_MAXBS];
    for (uint32_t i = 0; i < fs->nbm; i++) {
        if (!fs->bmdirty[i]) continue;
        memset(b, 0, fs->bs);
        uint32_t s = 0;
        for (uint32_t k = 0; k < fs->bmlongs; k++) {
            as32(b, 4 + 4 * k, fs->bm[i * fs->bmlongs + k]);
            s += fs->bm[i * fs->bmlongs + k];
        }
        as32(b, 0, (uint32_t)-s);
        afs_wr(fs, fs->bmblk[i], b);
        fs->bmdirty[i] = 0;
    }
    if (!afs_rd(fs, fs->root, b)) {
        afs_now(b, O_VDAYS);
        as32(b, O_BMFLAG, 0xFFFFFFFFu);
        afs_wrsum(fs, fs->root, b);
    }
    fs->changed = 0;
}

static void afs_close(afs_t *fs)
{
    if (!fs) return;
    afs_flush(fs);
    if (fs->fd >= 0) close(fs->fd);
    free(fs->bm); free(fs->bmblk); free(fs->bmdirty); free(fs->path); free(fs->img);
    free(fs);
}

/* the partition of a Rigid Disk Block named 'dev' (or the first one) */
static int afs_rdb(afs_t *fs, const char *dev, uint64_t size, char *err, size_t emax)
{
    uint8_t b[512];
    uint32_t rdb = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < 16; i++) {
        if (img_pread(fs, b, 512, (off_t)i * 512) != 512) break;
        if (!memcmp(b, "RDSK", 4)) { rdb = i; break; }
    }
    if (rdb == 0xFFFFFFFFu) return 0;
    uint32_t sec = ab32(b, 16) ? ab32(b, 16) : 512;
    uint32_t part = ab32(b, 28);
    int found = 0, guard = 0;
    uint64_t first_off = 0, first_n = 0;
    uint32_t first_bs = 0, first_res = 0;
    while (part != 0xFFFFFFFFu && part && guard++ < 64) {
        if (img_pread(fs, b, 512, (off_t)part * sec) != 512 || memcmp(b, "PART", 4)) break;
        char name[32];
        uint32_t nl = b[36] > 30 ? 30 : b[36];
        memcpy(name, b + 37, nl);
        name[nl] = 0;
        uint32_t szb = ab32(b, 132), surf = ab32(b, 140), spb = ab32(b, 144) ? ab32(b, 144) : 1,
                 bpt = ab32(b, 148), res = ab32(b, 152), lo = ab32(b, 164), hi = ab32(b, 168);
        uint64_t phys = (uint64_t)szb * 4;
        uint64_t off = (uint64_t)lo * surf * bpt * phys;
        uint64_t nb = (uint64_t)(hi - lo + 1) * surf * bpt / spb;
        if (!found || !strcasecmp(name, dev)) {
            first_off = off; first_n = nb; first_bs = (uint32_t)(phys * spb); first_res = res;
            if (!strcasecmp(name, dev)) { found = 2; break; }
            found = 1;
        }
        part = ab32(b, 16);
    }
    if (!found) { snprintf(err, emax, "the Rigid Disk Block has no partitions"); return -1; }
    fs->off = first_off;
    fs->bs = first_bs;
    fs->nblocks = (uint32_t)first_n;
    fs->reserved = first_res ? first_res : 2;
    if (fs->off + (uint64_t)fs->nblocks * fs->bs > size) { snprintf(err, emax, "the partition goes beyond the end of the file"); return -1; }
    return 1;
}

/* open an image; err says why not */
static afs_t *afs_open(const char *path, const char *dev, char *err, size_t emax)
{
    afs_t *fs = calloc(1, sizeof *fs);
    fs->path = strdup(path);
    fs->fd = open(path, O_RDWR);
    if (fs->fd < 0) { fs->fd = open(path, O_RDONLY); fs->ro = 1; }
    if (fs->fd < 0) { snprintf(err, emax, "cannot open: %s", strerror(errno)); afs_close(fs); return NULL; }
    struct stat st;
    fstat(fs->fd, &st);
    uint64_t size = (uint64_t)st.st_size;
    if (size && size <= AFS_PRELOAD_MAX && (fs->img = malloc((size_t)size))) {
        size_t got = 0;
        while (got < size) {
            ssize_t r = pread(fs->fd, fs->img + got, (size_t)(size - got), (off_t)got);
            if (r <= 0) break;
            got += (size_t)r;
        }
        if (got == size) fs->imgsize = size;
        else { free(fs->img); fs->img = NULL; }
    }
    fs->bs = 512;
    fs->reserved = 2;
    fs->nblocks = (uint32_t)(size / 512);
    if (afs_rdb(fs, dev, size, err, emax) < 0) { afs_close(fs); return NULL; }
    if (fs->bs < 512 || fs->bs > AFS_MAXBS || fs->nblocks <= fs->reserved + 2) { snprintf(err, emax, "not a disk image"); afs_close(fs); return NULL; }
    uint8_t b[AFS_MAXBS];
    if (img_pread(fs, b, 4, (off_t)fs->off) != 4) { snprintf(err, emax, "cannot read it"); afs_close(fs); return NULL; }
    fs->dostype = ab32(b, 0);
    if ((fs->dostype >> 8) != 0x444F53u) {
        snprintf(err, emax, "not an AmigaDOS disk (type $%08x: a game or demo with its own loader needs a whole-machine emulator)", fs->dostype);
        afs_close(fs);
        return NULL;
    }
    int t = fs->dostype & 0xFF;
    if (t > 5) { snprintf(err, emax, "DOS\\%d (long file names) is not supported", t); afs_close(fs); return NULL; }
    fs->ffs = t & 1;
    fs->intl = (t & 2) || t >= 4;
    fs->dc = t >= 4;
    if (fs->dc) fs->ro = 1;                        /* the directory caches are not kept up to date */
    fs->ht = fs->bs / 4 - 56;
    fs->dsz = fs->ffs ? fs->bs : fs->bs - 24;
    /* the root is in the middle of the partition; for an HDF without a
     * Rigid Disk Block the tools count whole cylinders: try the usual ones */
    uint32_t n0 = fs->nblocks, cand[6] = { n0, n0 & ~31u, n0 - n0 % 63, n0 - n0 % (63 * 16), n0 - n0 % 22, n0 - n0 % 44 };
    int found = 0;
    for (int k = 0; k < 6 && !found; k++) {
        if (cand[k] <= fs->reserved + 2) continue;
        fs->nblocks = cand[k];
        fs->root = (fs->nblocks - 1 + fs->reserved) / 2;
        found = !afs_rd(fs, fs->root, b) && ab32(b, 0) == T_HEADER && (int32_t)ab32(b, O_SECTYPE) == ST_ROOT;
    }
    if (!found) {
        snprintf(err, emax, "no root block at %u", (n0 - 1 + fs->reserved) / 2);
        afs_close(fs);
        return NULL;
    }
    if (!afs_sum_ok(fs, b) && g_verbose) warn("%s: the root block's checksum is wrong", path);
    if (afs_bitmap_load(fs, b)) { snprintf(err, emax, "the bitmap cannot be rebuilt"); afs_close(fs); return NULL; }
    fs->ioerr = 0;
    return fs;
}

static void afs_volname(afs_t *fs, char *out)
{
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, fs->root, b);
    afs_getname(fs, b, out);
}

/* ---- directories ---- */

static int afs_is_dir(int32_t st) { return st == ST_ROOT || st == ST_USERDIR || st == ST_LINKDIR; }

/* a hard link stands for the object it points at */
static uint32_t afs_resolve(afs_t *fs, uint32_t key, uint8_t *b)
{
    for (int g = 0; g < 16; g++) {
        int32_t st = (int32_t)ab32(b, O_SECTYPE);
        if (st != ST_LINKFILE && st != ST_LINKDIR) return key;
        key = ab32(b, O_REAL);
        if (!key || afs_rd(fs, key, b)) return 0;
    }
    return 0;
}

/* the entry 'name' of directory 'dir', 0 if there is none */
static uint32_t afs_lookup(afs_t *fs, uint32_t dir, const char *name)
{
    uint8_t b[AFS_MAXBS];
    if (afs_rd(fs, dir, b)) return 0;
    uint32_t key = ab32(b, 24 + 4 * afs_hash(fs, name));
    int guard = 0;
    while (key && key < fs->nblocks && guard++ < 100000) {
        char n[32];
        if (afs_rd(fs, key, b)) return 0;
        afs_getname(fs, b, n);
        if (afs_name_eq(fs, n, name)) return key;
        key = ab32(b, O_CHAIN);
    }
    return 0;
}

/* Follow a path from directory 'dir': "DEV:" goes to the root, "/" up one
 * level.  Returns the object's block (0: *err says why).  With 'last' the
 * final name is not looked up: it is copied there and its directory returned. */
static uint32_t afs_walk(afs_t *fs, uint32_t dir, const char *path, char *last, int *err)
{
    /* "NAME:x" is relative to the lock (that of the assign NAME), ":x" to the root */
    const char *colon = strrchr(path, ':');
    if (colon) {
        if (colon == path) dir = fs->root;
        path = colon + 1;
    }
    if (!dir) dir = fs->root;
    uint8_t b[AFS_MAXBS];
    if (afs_rd(fs, dir, b)) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    dir = afs_resolve(fs, dir, b);
    if (last) *last = 0;
    const char *p = path;
    while (*p) {
        if (*p == '/') {
            if (afs_rd(fs, dir, b)) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
            uint32_t up = ab32(b, O_PARENT);
            if (dir == fs->root || !up) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
            dir = up;
            p++;
            continue;
        }
        char comp[256];
        size_t n = 0;
        while (*p && *p != '/') { if (n < sizeof comp - 1) comp[n++] = *p; p++; }
        comp[n] = 0;
        if (*p == '/') p++;                         /* the separator */
        int final = !*p;
        if (final && last) {
            if (n > 30) { *err = ERROR_INVALID_COMPONENT_NAME; return 0; }
            snprintf(last, 32, "%.30s", comp);
            return dir;
        }
        if (afs_rd(fs, dir, b) || !afs_is_dir((int32_t)ab32(b, O_SECTYPE))) { *err = ERROR_OBJECT_WRONG_TYPE; return 0; }
        uint32_t k = afs_lookup(fs, dir, comp);
        if (!k) { *err = final ? ERROR_OBJECT_NOT_FOUND : ERROR_DIR_NOT_FOUND; return 0; }
        if (afs_rd(fs, k, b)) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
        int32_t st = (int32_t)ab32(b, O_SECTYPE);
        if (st == ST_SOFTLINK) { *err = ERROR_IS_SOFT_LINK; return 0; }
        k = afs_resolve(fs, k, b);
        if (!k) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
        if (!final && !afs_is_dir((int32_t)ab32(b, O_SECTYPE))) { *err = ERROR_DIR_NOT_FOUND; return 0; }
        dir = k;
    }
    if (last) { *err = ERROR_OBJECT_WRONG_TYPE; return 0; }   /* no name to make */
    return dir;
}

/* put the header 'key' (its block in hdr, written here) into directory 'dir':
 * the hash chains stay sorted by block number, as the FFS keeps them */
static void afs_link(afs_t *fs, uint32_t dir, uint32_t key, uint8_t *hdr)
{
    uint8_t d[AFS_MAXBS], p[AFS_MAXBS];
    char name[32];
    afs_getname(fs, hdr, name);
    uint32_t h = afs_hash(fs, name);
    afs_rd(fs, dir, d);
    uint32_t first = ab32(d, 24 + 4 * h);
    as32(hdr, O_PARENT, dir);
    if (!first || first > key) {
        as32(hdr, O_CHAIN, first);
        afs_wrsum(fs, key, hdr);
        as32(d, 24 + 4 * h, key);
    } else {
        uint32_t prev = first;
        int guard = 0;
        for (;;) {
            afs_rd(fs, prev, p);
            uint32_t nx = ab32(p, O_CHAIN);
            if (!nx || nx > key || guard++ > 100000) {
                as32(hdr, O_CHAIN, nx);
                afs_wrsum(fs, key, hdr);
                as32(p, O_CHAIN, key);
                afs_wrsum(fs, prev, p);
                break;
            }
            prev = nx;
        }
    }
    afs_now(d, O_DAYS);
    afs_wrsum(fs, dir, d);
    fs->changed = 1;
}

/* take the header 'key' out of its directory */
static void afs_unlink(afs_t *fs, uint32_t dir, uint32_t key, const char *name)
{
    uint8_t d[AFS_MAXBS], p[AFS_MAXBS], e[AFS_MAXBS];
    uint32_t h = afs_hash(fs, name);
    afs_rd(fs, dir, d);
    afs_rd(fs, key, e);
    uint32_t next = ab32(e, O_CHAIN);
    if (ab32(d, 24 + 4 * h) == key) as32(d, 24 + 4 * h, next);
    else {
        uint32_t prev = ab32(d, 24 + 4 * h);
        int guard = 0;
        while (prev && guard++ < 100000) {
            afs_rd(fs, prev, p);
            uint32_t nx = ab32(p, O_CHAIN);
            if (nx == key) { as32(p, O_CHAIN, next); afs_wrsum(fs, prev, p); break; }
            prev = nx;
        }
    }
    afs_now(d, O_DAYS);
    afs_wrsum(fs, dir, d);
    fs->changed = 1;
}

static int afs_dir_empty(afs_t *fs, uint32_t dir)
{
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, dir, b);
    for (uint32_t i = 0; i < fs->ht; i++) if (ab32(b, 24 + 4 * i)) return 0;
    return 1;
}

/* a new header block in 'dir' */
static uint32_t afs_new_entry(afs_t *fs, uint32_t dir, const char *name, int32_t sectype, int *err)
{
    if (fs->ro) { *err = ERROR_DISK_WRITE_PROTECTED; return 0; }
    if (!afs_valid_name(name)) { *err = ERROR_INVALID_COMPONENT_NAME; return 0; }
    uint32_t key = afs_alloc(fs, dir);
    if (!key) { *err = ERROR_DISK_FULL; return 0; }
    uint8_t b[AFS_MAXBS];
    memset(b, 0, fs->bs);
    as32(b, 0, T_HEADER);
    as32(b, 4, key);
    as32(b, O_SECTYPE, (uint32_t)sectype);
    afs_setname(fs, b, name);
    afs_now(b, O_DAYS);
    afs_link(fs, dir, key, b);
    return key;
}

/* ---- files ---- */

typedef struct {
    uint32_t key;              /* the file header */
    uint32_t *blk, nblk;       /* the data blocks */
    uint32_t *ext, next;       /* the extension blocks */
    uint32_t size, pos;
    uint32_t meta_from;        /* the first data block whose pointer changed since the header was written */
    int lockidx;               /* its entry in the lock table */
} afile_t;

static void afs_file_load(afs_t *fs, afile_t *f)
{
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, f->key, b);
    f->size = ab32(b, O_SIZE);
    afs_file_blocks(fs, f->key, &f->blk, &f->nblk, &f->ext, &f->next);
    f->meta_from = 0xFFFFFFFFu;
}

/* write the header and the extension blocks whose pointers changed */
static int afs_file_meta(afs_t *fs, afile_t *f)
{
    uint32_t ht = fs->ht;
    uint32_t need = f->nblk > ht ? (f->nblk - ht + ht - 1) / ht : 0;
    while (f->next < need) {
        uint32_t e = afs_alloc(fs, f->next ? f->ext[f->next - 1] : f->key);
        if (!e) return ERROR_DISK_FULL;
        f->ext = realloc(f->ext, (f->next + 1) * 4);
        f->ext[f->next++] = e;
        uint32_t from = ht * f->next;
        if (from < f->meta_from) f->meta_from = from;
        if (f->next > 1) { uint32_t from2 = ht * (f->next - 1); if (from2 < f->meta_from) f->meta_from = from2; }
    }
    if (f->next > need) {
        while (f->next > need) afs_release(fs, f->ext[--f->next]);
        uint32_t from = need ? ht * need : 0;                  /* the last kept one loses its link */
        if (from < f->meta_from) f->meta_from = from;
    }
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, f->key, b);
    as32(b, O_SIZE, f->size);
    afs_now(b, O_DAYS);
    if (f->meta_from < ht || f->meta_from == 0) {
        memset(b + 24, 0, 4 * ht);
        uint32_t n = f->nblk < ht ? f->nblk : ht;
        for (uint32_t i = 0; i < n; i++) as32(b, 24 + 4 * (ht - 1 - i), f->blk[i]);
        as32(b, 8, n);
    }
    as32(b, 16, f->nblk ? f->blk[0] : 0);
    as32(b, O_EXT, f->next ? f->ext[0] : 0);
    afs_wrsum(fs, f->key, b);
    if (f->meta_from != 0xFFFFFFFFu) {
        uint32_t j0 = f->meta_from < ht ? 0 : (f->meta_from - ht) / ht;
        for (uint32_t j = j0; j < f->next; j++) {
            memset(b, 0, fs->bs);
            as32(b, 0, T_LIST);
            as32(b, 4, f->ext[j]);
            uint32_t base = ht * (j + 1), n = f->nblk - base < ht ? f->nblk - base : ht;
            for (uint32_t i = 0; i < n; i++) as32(b, 24 + 4 * (ht - 1 - i), f->blk[base + i]);
            as32(b, 8, n);
            as32(b, O_PARENT, f->key);
            as32(b, O_EXT, j + 1 < f->next ? f->ext[j + 1] : 0);
            as32(b, O_SECTYPE, (uint32_t)ST_FILE);
            afs_wrsum(fs, f->ext[j], b);
        }
    }
    f->meta_from = 0xFFFFFFFFu;
    fs->changed = 1;
    return 0;
}

/* an OFS data block's header */
static void afs_ofs_head(afs_t *fs, afile_t *f, uint32_t i, uint8_t *b)
{
    as32(b, 0, T_DATA);
    as32(b, 4, f->key);
    as32(b, 8, i + 1);
    uint32_t left = f->size > i * fs->dsz ? f->size - i * fs->dsz : 0;
    as32(b, 12, left < fs->dsz ? left : fs->dsz);
    as32(b, 16, i + 1 < f->nblk ? f->blk[i + 1] : 0);
    afs_sum(fs, b);
}

static int32_t afs_read(afs_t *fs, afile_t *f, uint8_t *dst, uint32_t n)
{
    if (f->pos >= f->size) return 0;
    if (n > f->size - f->pos) n = f->size - f->pos;
    uint32_t done = 0, hd = fs->ffs ? 0 : 24;
    uint8_t b[AFS_MAXBS];
    while (done < n) {
        uint32_t i = f->pos / fs->dsz, o = f->pos % fs->dsz, k = fs->dsz - o;
        if (k > n - done) k = n - done;
        if (i >= f->nblk) break;
        if (fs->ffs && !o && k == fs->bs) {
            /* whole blocks: as many neighbours at once as there are */
            uint32_t run = 1;
            while (i + run < f->nblk && f->blk[i + run] == f->blk[i] + run && (run + 1) * fs->bs <= n - done) run++;
            if (img_pread(fs, dst + done, (size_t)run * fs->bs, (off_t)(fs->off + (uint64_t)f->blk[i] * fs->bs)) != (ssize_t)(run * fs->bs)) return done ? (int32_t)done : -1;
            k = run * fs->bs;
        } else {
            if (afs_rd(fs, f->blk[i], b)) return done ? (int32_t)done : -1;
            memcpy(dst + done, b + hd + o, k);
        }
        f->pos += k;
        done += k;
    }
    return (int32_t)done;
}

static int32_t afs_write(afs_t *fs, afile_t *f, const uint8_t *src, uint32_t n, int *err)
{
    uint32_t hd = fs->ffs ? 0 : 24, oldn = f->nblk, oldsize = f->size;
    uint8_t b[AFS_MAXBS];
    /* first the blocks it needs, so that each OFS block knows its successor */
    uint64_t end = (uint64_t)f->pos + n;
    uint32_t need = (uint32_t)((end + fs->dsz - 1) / fs->dsz);
    while (f->nblk < need) {
        uint32_t nb = afs_alloc(fs, f->nblk ? f->blk[f->nblk - 1] + 1 : f->key + 1);
        if (!nb) { *err = ERROR_DISK_FULL; break; }
        f->blk = realloc(f->blk, (f->nblk + 1) * 4);
        f->blk[f->nblk++] = nb;
    }
    if (f->nblk > oldn && oldn < f->meta_from) f->meta_from = oldn;
    if ((uint64_t)f->pos + n > (uint64_t)f->nblk * fs->dsz) n = f->nblk * fs->dsz - f->pos;
    if (f->pos + n > f->size) f->size = f->pos + n;
    if (!fs->ffs && oldn && f->nblk > oldn) {      /* the old last block gets a successor */
        afs_rd(fs, f->blk[oldn - 1], b);
        afs_ofs_head(fs, f, oldn - 1, b);
        afs_wr(fs, f->blk[oldn - 1], b);
    }
    uint32_t done = 0;
    while (done < n) {
        uint32_t i = f->pos / fs->dsz, o = f->pos % fs->dsz, k = fs->dsz - o;
        if (k > n - done) k = n - done;
        if (i >= oldn || (!o && k == fs->dsz)) memset(b, 0, fs->bs);
        else afs_rd(fs, f->blk[i], b);
        memcpy(b + hd + o, src + done, k);
        if (!fs->ffs) afs_ofs_head(fs, f, i, b);
        if (afs_wr(fs, f->blk[i], b)) { *err = ERROR_SEEK_ERROR; break; }
        f->pos += k;
        done += k;
    }
    if (f->size > oldsize && f->pos < f->size && done < n) f->size = f->pos > oldsize ? f->pos : oldsize;
    int e = afs_file_meta(fs, f);
    if (e && !*err) *err = e;
    return (int32_t)done;
}

static int afs_truncate(afs_t *fs, afile_t *f, uint32_t size)
{
    uint32_t n = (size + fs->dsz - 1) / fs->dsz;
    if (size > f->size) {                          /* longer: zeros */
        uint32_t pos = f->pos, add = size - f->size;
        uint8_t z[4096] = { 0 };
        f->pos = f->size;
        int err = 0;
        while (add && !err) {
            uint32_t k = add > sizeof z ? sizeof z : add;
            int32_t w = afs_write(fs, f, z, k, &err);
            if (w <= 0) break;
            add -= (uint32_t)w;
        }
        f->pos = pos;
        return err;
    }
    for (uint32_t i = n; i < f->nblk; i++) afs_release(fs, f->blk[i]);
    if (n < f->nblk) { f->nblk = n; if (n < f->meta_from) f->meta_from = n; if (!n) f->meta_from = 0; }
    f->size = size;
    if (f->pos > size) f->pos = size;
    if (!fs->ffs && n) {
        uint8_t b[AFS_MAXBS];
        afs_rd(fs, f->blk[n - 1], b);
        afs_ofs_head(fs, f, n - 1, b);
        afs_wr(fs, f->blk[n - 1], b);
    }
    return afs_file_meta(fs, f);
}

/* free everything of a file or an (empty) directory, after afs_unlink */
static void afs_free_object(afs_t *fs, uint32_t key)
{
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, key, b);
    if ((int32_t)ab32(b, O_SECTYPE) == ST_FILE) {
        uint32_t *v, n, *x, nx;
        afs_file_blocks(fs, key, &v, &n, &x, &nx);
        for (uint32_t i = 0; i < n; i++) afs_release(fs, v[i]);
        for (uint32_t i = 0; i < nx; i++) afs_release(fs, x[i]);
        free(v); free(x);
    }
    afs_release(fs, key);
}

/* ------------------------------------------------------------------ */
/* The handler: packets in, answers out                                */

typedef struct {
    uint32_t addr;             /* the FileLock in guest memory, 0 for an open file */
    uint32_t key;
    int excl;
    void *file;                /* the open file that holds it */
} alock_t;

typedef struct {
    afile_t f;
    uint32_t id;
} aopen_t;

typedef struct {
    afs_t *fs;
    uint32_t port, dn, vol;
    alock_t *lk;
    int nlk, caplk;
    aopen_t **fl;
    int nfl;
    uint32_t nextid;
} asrv_t;

static int as_conflict(asrv_t *s, uint32_t key, int excl)
{
    for (int i = 0; i < s->nlk; i++)
        if (s->lk[i].key == key && (excl || s->lk[i].excl)) return 1;
    return 0;
}

static int as_in_use(asrv_t *s, uint32_t key)
{
    for (int i = 0; i < s->nlk; i++) if (s->lk[i].key == key) return 1;
    return 0;
}

static void as_addlock(asrv_t *s, uint32_t addr, uint32_t key, int excl, void *file)
{
    if (s->nlk == s->caplk) { s->caplk = s->caplk ? s->caplk * 2 : 32; s->lk = realloc(s->lk, (size_t)s->caplk * sizeof *s->lk); }
    s->lk[s->nlk++] = (alock_t){ addr, key, excl, file };
}

static uint32_t as_newlock(asrv_t *s, uint32_t key, int excl, int check, int *err)
{
    if (check && as_conflict(s, key, excl)) { *err = ERROR_OBJECT_IN_USE; return 0; }
    uint32_t a = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
    if (!a) { *err = ERROR_NO_FREE_STORE; return 0; }
    wr32(a + 4, key);
    wr32(a + 8, excl ? (uint32_t)EXCLUSIVE_LOCK : (uint32_t)SHARED_LOCK);
    wr32(a + 12, s->port);
    wr32(a + 16, MKBADDR(s->vol));
    as_addlock(s, a, key, excl, NULL);
    return MKBADDR(a);
}

static int as_findlock(asrv_t *s, uint32_t bptr)
{
    uint32_t a = BADDR(bptr);
    for (int i = 0; i < s->nlk; i++) if (s->lk[i].addr == a && a) return i;
    return -1;
}

static void as_droplock(asrv_t *s, int i)
{
    if (s->lk[i].addr) mem_free(s->lk[i].addr, 20);
    s->lk[i] = s->lk[--s->nlk];
}

/* the block a lock stands for: lock 0 is the root */
static int as_lockkey(asrv_t *s, uint32_t lock, uint32_t *key)
{
    if (!lock) { *key = s->fs->root; return 1; }
    int i = as_findlock(s, lock);
    if (i < 0) return 0;
    *key = s->lk[i].key;
    return 1;
}

static aopen_t *as_file(asrv_t *s, uint32_t id)
{
    for (int i = 0; i < s->nfl; i++) if (s->fl[i]->id == id) return s->fl[i];
    return NULL;
}

static int as_lock_of_file(asrv_t *s, aopen_t *o)
{
    for (int i = 0; i < s->nlk; i++) if (s->lk[i].file == o) return i;
    return -1;
}

static void as_bstr(uint32_t at, const char *str, uint32_t max)
{
    uint32_t n = (uint32_t)strlen(str);
    if (n > max - 1) n = max - 1;
    wr8(at, n);
    for (uint32_t i = 0; i < n; i++) wr8(at + 1 + i, (unsigned char)str[i]);
    wr8(at + 1 + n, 0);
}

/* fill a FileInfoBlock (names as BSTRs, as handlers give them) */
static void as_fib(asrv_t *s, uint32_t key, uint32_t fib)
{
    afs_t *fs = s->fs;
    uint8_t b[AFS_MAXBS], r[AFS_MAXBS];
    afs_rd(fs, key, b);
    int32_t st = (int32_t)ab32(b, O_SECTYPE);
    char name[32];
    afs_getname(fs, b, name);
    memcpy(r, b, fs->bs);
    if (st == ST_LINKFILE || st == ST_LINKDIR) afs_resolve(fs, key, r);
    memset(H(fib), 0, FIB_SIZE);
    wr32(fib, key);
    wr32(fib + 4, (uint32_t)st);
    as_bstr(fib + 8, name, 108);
    int32_t rst = (int32_t)ab32(r, O_SECTYPE);
    uint32_t size = rst == ST_FILE ? ab32(r, O_SIZE) : 0;
    wr32(fib + 116, st == ST_ROOT ? 0 : ab32(r, O_PROTECT));
    wr32(fib + 120, (uint32_t)st);
    wr32(fib + 124, size);
    wr32(fib + 128, (size + fs->dsz - 1) / fs->dsz);
    wr32(fib + 132, ab32(r, O_DAYS)); wr32(fib + 136, ab32(r, O_DAYS + 4)); wr32(fib + 140, ab32(r, O_DAYS + 8));
    if (st != ST_ROOT) {
        char cm[80];
        uint32_t n = r[O_COMMENT] > 79 ? 79 : r[O_COMMENT];
        memcpy(cm, r + O_COMMENT + 1, n);
        cm[n] = 0;
        as_bstr(fib + 144, cm, 80);
        wr16(fib + 224, (uint32_t)(r[BO(196)] << 8 | r[BO(195)]));
        wr16(fib + 226, (uint32_t)(r[BO(194)] << 8 | r[BO(193)]));
    }
}

static int as_exnext(asrv_t *s, uint32_t dir, uint32_t fib, int *err)
{
    afs_t *fs = s->fs;
    uint8_t d[AFS_MAXBS], e[AFS_MAXBS];
    if (afs_rd(fs, dir, d) || !afs_is_dir((int32_t)ab32(d, O_SECTYPE))) { *err = ERROR_OBJECT_WRONG_TYPE; return 0; }
    uint32_t cur = rd32(fib), next = 0, slot = 0;
    if (cur && cur != dir && cur < fs->nblocks) {
        afs_rd(fs, cur, e);
        next = ab32(e, O_CHAIN);
        if (!next) {
            char n[32];
            afs_getname(fs, e, n);
            slot = afs_hash(fs, n) + 1;
        }
    }
    while (!next && slot < fs->ht) next = ab32(d, 24 + 4 * slot++);
    if (!next) { *err = ERROR_NO_MORE_ENTRIES; return 0; }
    as_fib(s, next, fib);
    return 1;
}

static void as_info(asrv_t *s, uint32_t id)
{
    afs_t *fs = s->fs;
    uint32_t total = fs->nblocks - fs->reserved;
    memset(H(id), 0, 36);
    wr32(id + 8, fs->ro ? 80 : 82);               /* ID_WRITE_PROTECTED / ID_VALIDATED */
    wr32(id + 12, total);
    wr32(id + 16, total - afs_free_count(fs));
    wr32(id + 20, fs->dsz);
    wr32(id + 24, fs->dostype);
    wr32(id + 28, MKBADDR(s->vol));
    wr32(id + 32, s->nlk ? DOSTRUE : 0);
}

/* open a file: FINDINPUT, FINDOUTPUT, FINDUPDATE */
static int as_open(asrv_t *s, uint32_t fh, uint32_t lock, const char *name, uint32_t action, int *err)
{
    afs_t *fs = s->fs;
    uint32_t dir, k;
    if (!as_lockkey(s, lock, &dir)) { *err = ERROR_INVALID_LOCK; return 0; }
    uint8_t b[AFS_MAXBS];
    int excl = action == ACTION_FINDOUTPUT, created = 0;
    if (action == ACTION_FINDINPUT) {
        k = afs_walk(fs, dir, name, NULL, err);
        if (!k) return 0;
    } else {
        char last[32];
        uint32_t d = afs_walk(fs, dir, name, last, err);
        if (!d) return 0;
        k = afs_lookup(fs, d, last);
        if (k) {
            afs_rd(fs, k, b);
            if ((int32_t)ab32(b, O_SECTYPE) == ST_SOFTLINK) { *err = ERROR_IS_SOFT_LINK; return 0; }
            k = afs_resolve(fs, k, b);
        } else {
            k = afs_new_entry(fs, d, last, ST_FILE, err);
            if (!k) return 0;
            created = 1;
        }
    }
    afs_rd(fs, k, b);
    if ((int32_t)ab32(b, O_SECTYPE) != ST_FILE) { *err = ERROR_OBJECT_WRONG_TYPE; return 0; }
    uint32_t prot = ab32(b, O_PROTECT);
    if (!created) {
        if (as_conflict(s, k, excl)) { *err = ERROR_OBJECT_IN_USE; return 0; }
        if (action == ACTION_FINDINPUT && (prot & 8)) { *err = ERROR_READ_PROTECTED; return 0; }
        if (action != ACTION_FINDINPUT && fs->ro) { *err = ERROR_DISK_WRITE_PROTECTED; return 0; }
        if (action == ACTION_FINDOUTPUT && (prot & 4)) { *err = ERROR_WRITE_PROTECTED; return 0; }
    }
    aopen_t *o = calloc(1, sizeof *o);
    o->f.key = k;
    afs_file_load(fs, &o->f);
    if (action == ACTION_FINDOUTPUT && !created && (o->f.size || o->f.nblk)) afs_truncate(fs, &o->f, 0);
    o->id = ++s->nextid;
    s->fl = realloc(s->fl, (size_t)(s->nfl + 1) * sizeof *s->fl);
    s->fl[s->nfl++] = o;
    as_addlock(s, 0, k, excl, o);
    wr32(BADDR(fh) + 36, o->id);
    return 1;
}

static void as_close(asrv_t *s, aopen_t *o)
{
    int i = as_lock_of_file(s, o);
    if (i >= 0) as_droplock(s, i);
    for (int j = 0; j < s->nfl; j++) if (s->fl[j] == o) { s->fl[j] = s->fl[--s->nfl]; break; }
    free(o->f.blk);
    free(o->f.ext);
    free(o);
}

/* resolve "lock + name" of a packet to the object, or its directory and last name */
static uint32_t as_obj(asrv_t *s, uint32_t lock, uint32_t bname, char *last, int *err)
{
    uint32_t dir;
    if (!as_lockkey(s, lock, &dir)) { *err = ERROR_INVALID_LOCK; return 0; }
    char *name = bname ? host_bstr(bname) : strdup("");
    uint32_t k = afs_walk(s->fs, dir, name, last, err);
    free(name);
    return k;
}

static int as_delete(asrv_t *s, uint32_t lock, uint32_t bname, int *err)
{
    afs_t *fs = s->fs;
    char last[32];
    uint32_t d = as_obj(s, lock, bname, last, err);
    if (!d) return 0;
    if (fs->ro) { *err = ERROR_DISK_WRITE_PROTECTED; return 0; }
    uint32_t k = afs_lookup(fs, d, last);
    if (!k) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, k, b);
    int32_t st = (int32_t)ab32(b, O_SECTYPE);
    if (st == ST_USERDIR && !afs_dir_empty(fs, k)) { *err = ERROR_DIRECTORY_NOT_EMPTY; return 0; }
    if (as_in_use(s, k)) { *err = ERROR_OBJECT_IN_USE; return 0; }
    if (ab32(b, O_PROTECT) & 1) { *err = ERROR_DELETE_PROTECTED; return 0; }
    char n[32];
    afs_getname(fs, b, n);
    afs_unlink(fs, d, k, n);
    afs_free_object(fs, k);
    return 1;
}

static int as_rename(asrv_t *s, uint32_t l1, uint32_t n1, uint32_t l2, uint32_t n2, int *err)
{
    afs_t *fs = s->fs;
    char a[32], bn[32];
    uint32_t d1 = as_obj(s, l1, n1, a, err);
    if (!d1) return 0;
    uint32_t d2 = as_obj(s, l2, n2, bn, err);
    if (!d2) return 0;
    if (fs->ro) { *err = ERROR_DISK_WRITE_PROTECTED; return 0; }
    if (!afs_valid_name(bn)) { *err = ERROR_INVALID_COMPONENT_NAME; return 0; }
    uint32_t k = afs_lookup(fs, d1, a);
    if (!k) { *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    uint32_t t = afs_lookup(fs, d2, bn);
    if (t && t != k) { *err = ERROR_OBJECT_EXISTS; return 0; }
    uint8_t b[AFS_MAXBS];
    for (uint32_t p = d2; p; ) {                   /* not into itself */
        if (p == k) { *err = ERROR_OBJECT_IN_USE; return 0; }
        if (p == fs->root || afs_rd(fs, p, b)) break;
        p = ab32(b, O_PARENT);
    }
    afs_rd(fs, k, b);
    char old[32];
    afs_getname(fs, b, old);
    afs_unlink(fs, d1, k, old);
    afs_rd(fs, k, b);
    afs_setname(fs, b, bn);
    afs_link(fs, d2, k, b);
    return 1;
}

/* SetProtection, SetComment, SetFileDate: change a field of the header */
static int as_setfield(asrv_t *s, uint32_t lock, uint32_t bname, int what, uint32_t val, int *err)
{
    afs_t *fs = s->fs;
    uint32_t k = as_obj(s, lock, bname, NULL, err);
    if (!k) return 0;
    if (fs->ro) { *err = ERROR_DISK_WRITE_PROTECTED; return 0; }
    uint8_t b[AFS_MAXBS];
    afs_rd(fs, k, b);
    k = afs_resolve(fs, k, b);
    if (what != 2 && (int32_t)ab32(b, O_SECTYPE) == ST_ROOT) { *err = ERROR_OBJECT_WRONG_TYPE; return 0; }
    if (what == 0) as32(b, O_PROTECT, val);
    else if (what == 1) {
        char *cm = val ? host_bstr(val) : strdup("");
        size_t n = strlen(cm);
        if (n > 79) { free(cm); *err = 220; return 0; }   /* ERROR_COMMENT_TOO_BIG */
        memset(b + O_COMMENT, 0, 80);
        b[O_COMMENT] = (uint8_t)n;
        memcpy(b + O_COMMENT + 1, cm, n);
        free(cm);
    } else {
        as32(b, O_DAYS, rd32(val)); as32(b, O_DAYS + 4, rd32(val + 4)); as32(b, O_DAYS + 8, rd32(val + 8));
    }
    afs_wrsum(fs, k, b);
    fs->changed = 1;
    return 1;
}

/* answer one packet: returns 1 for ACTION_DIE */
static int as_packet(asrv_t *s, uint32_t dp)
{
    afs_t *fs = s->fs;
    uint32_t type = rd32(dp + 8), a1 = rd32(dp + 20), a2 = rd32(dp + 24), a3 = rd32(dp + 28), a4 = rd32(dp + 32);
    int32_t r1 = 0;
    int err = 0, die = 0;
    uint32_t k;
    char last[32];
    switch (type) {
    case ACTION_LOCATE_OBJECT:
        k = as_obj(s, a1, a2, NULL, &err);
        if (k) r1 = (int32_t)as_newlock(s, k, (int32_t)a3 == EXCLUSIVE_LOCK, 1, &err);
        break;
    case ACTION_FREE_LOCK: {
        int i = as_findlock(s, a1);
        if (i >= 0) { as_droplock(s, i); r1 = DOSTRUE; }
        else if (!a1) r1 = DOSTRUE;
        else err = ERROR_INVALID_LOCK;
        break;
    }
    case ACTION_COPY_DIR: {
        if (!a1) { r1 = 0; break; }
        int i = as_findlock(s, a1);
        if (i < 0) { err = ERROR_INVALID_LOCK; break; }
        if (s->lk[i].excl) { err = ERROR_OBJECT_IN_USE; break; }
        r1 = (int32_t)as_newlock(s, s->lk[i].key, 0, 0, &err);
        break;
    }
    case ACTION_PARENT: case ACTION_PARENT_FH: {
        uint32_t key;
        if (type == ACTION_PARENT_FH) {
            aopen_t *o = as_file(s, a1);
            if (!o) { err = ERROR_INVALID_LOCK; break; }
            key = o->f.key;
        } else if (!as_lockkey(s, a1, &key)) { err = ERROR_INVALID_LOCK; break; }
        uint8_t b[AFS_MAXBS];
        afs_rd(fs, key, b);
        uint32_t up = key == fs->root ? 0 : ab32(b, O_PARENT);
        if (up) r1 = (int32_t)as_newlock(s, up, 0, 1, &err);
        break;
    }
    case ACTION_SAME_LOCK: {
        uint32_t x, y;
        if (as_lockkey(s, a1, &x) && as_lockkey(s, a2, &y)) r1 = x == y ? DOSTRUE : 0;
        else err = ERROR_INVALID_LOCK;
        break;
    }
    case ACTION_EXAMINE_OBJECT: {
        uint32_t key;
        if (!as_lockkey(s, a1, &key)) { err = ERROR_INVALID_LOCK; break; }
        as_fib(s, key, BADDR(a2));
        r1 = DOSTRUE;
        break;
    }
    case ACTION_EXAMINE_NEXT: {
        uint32_t key;
        if (!as_lockkey(s, a1, &key)) { err = ERROR_INVALID_LOCK; break; }
        uint8_t b[AFS_MAXBS];
        afs_rd(fs, key, b);
        key = afs_resolve(fs, key, b);
        r1 = as_exnext(s, key, BADDR(a2), &err) ? DOSTRUE : 0;
        break;
    }
    case ACTION_EXAMINE_FH: {
        aopen_t *o = as_file(s, a1);
        if (!o) { err = ERROR_INVALID_LOCK; break; }
        as_fib(s, o->f.key, BADDR(a2));
        r1 = DOSTRUE;
        break;
    }
    case ACTION_INFO: {
        uint32_t key;
        if (!as_lockkey(s, a1, &key)) { err = ERROR_INVALID_LOCK; break; }
        as_info(s, BADDR(a2));
        r1 = DOSTRUE;
        break;
    }
    case ACTION_DISK_INFO: as_info(s, BADDR(a1)); r1 = DOSTRUE; break;
    case ACTION_FINDINPUT: case ACTION_FINDOUTPUT: case ACTION_FINDUPDATE: {
        char *name = host_bstr(a3);
        r1 = as_open(s, a1, a2, name, type, &err) ? DOSTRUE : 0;
        free(name);
        break;
    }
    case ACTION_FH_FROM_LOCK: {
        int i = as_findlock(s, a2);
        if (i < 0) { err = ERROR_INVALID_LOCK; break; }
        uint8_t b[AFS_MAXBS];
        afs_rd(fs, s->lk[i].key, b);
        if ((int32_t)ab32(b, O_SECTYPE) != ST_FILE) { err = ERROR_OBJECT_WRONG_TYPE; break; }
        aopen_t *o = calloc(1, sizeof *o);
        o->f.key = s->lk[i].key;
        afs_file_load(fs, &o->f);
        o->id = ++s->nextid;
        s->fl = realloc(s->fl, (size_t)(s->nfl + 1) * sizeof *s->fl);
        s->fl[s->nfl++] = o;
        mem_free(s->lk[i].addr, 20);               /* the lock now belongs to the file */
        s->lk[i].addr = 0;
        s->lk[i].file = o;
        wr32(BADDR(a1) + 36, o->id);
        r1 = DOSTRUE;
        break;
    }
    case ACTION_COPY_DIR_FH: {
        aopen_t *o = as_file(s, a1);
        if (!o) { err = ERROR_INVALID_LOCK; break; }
        r1 = (int32_t)as_newlock(s, o->f.key, 0, 0, &err);
        break;
    }
    case ACTION_READ: {
        aopen_t *o = as_file(s, a1);
        if (!o) { r1 = -1; err = ERROR_INVALID_LOCK; break; }
        if (!a3) break;
        if (!mem_valid(a2, a3)) { r1 = -1; err = ERROR_BAD_NUMBER; break; }
        r1 = afs_read(fs, &o->f, H(a2), a3);
        if (r1 < 0) err = ERROR_SEEK_ERROR;
        break;
    }
    case ACTION_WRITE: {
        aopen_t *o = as_file(s, a1);
        if (!o) { r1 = -1; err = ERROR_INVALID_LOCK; break; }
        if (fs->ro) { r1 = -1; err = ERROR_DISK_WRITE_PROTECTED; break; }
        if (!a3) break;
        if (!mem_valid(a2, a3)) { r1 = -1; err = ERROR_BAD_NUMBER; break; }
        r1 = afs_write(fs, &o->f, H(a2), a3, &err);
        if (err && !r1) r1 = -1;
        break;
    }
    case ACTION_SEEK: case ACTION_SET_FILE_SIZE: {
        aopen_t *o = as_file(s, a1);
        if (!o) { r1 = -1; err = ERROR_INVALID_LOCK; break; }
        int32_t mode = (int32_t)a3;
        int64_t base = mode == -1 ? 0 : mode == 1 ? (int64_t)o->f.size : (int64_t)o->f.pos;
        int64_t to = base + (int32_t)a2;
        if (type == ACTION_SEEK) {
            if (mode < -1 || mode > 1 || to < 0 || to > (int64_t)o->f.size) { r1 = -1; err = ERROR_SEEK_ERROR; break; }
            r1 = (int32_t)o->f.pos;
            o->f.pos = (uint32_t)to;
        } else {
            if (fs->ro) { r1 = -1; err = ERROR_DISK_WRITE_PROTECTED; break; }
            if (to < 0) { r1 = -1; err = ERROR_SEEK_ERROR; break; }
            err = afs_truncate(fs, &o->f, (uint32_t)to);
            r1 = err ? -1 : (int32_t)o->f.size;
        }
        break;
    }
    case ACTION_END: {
        aopen_t *o = as_file(s, a1);
        if (o) as_close(s, o);
        r1 = DOSTRUE;
        break;
    }
    case ACTION_CREATE_DIR: {
        uint32_t d = as_obj(s, a1, a2, last, &err);
        if (!d) break;
        if (afs_lookup(fs, d, last)) { err = ERROR_OBJECT_EXISTS; break; }
        k = afs_new_entry(fs, d, last, ST_USERDIR, &err);
        if (k) r1 = (int32_t)as_newlock(s, k, 1, 0, &err);
        break;
    }
    case ACTION_DELETE_OBJECT: r1 = as_delete(s, a1, a2, &err) ? DOSTRUE : 0; break;
    case ACTION_RENAME_OBJECT: r1 = as_rename(s, a1, a2, a3, a4, &err) ? DOSTRUE : 0; break;
    case ACTION_SET_PROTECT: r1 = as_setfield(s, a2, a3, 0, a4, &err) ? DOSTRUE : 0; break;
    case ACTION_SET_COMMENT: r1 = as_setfield(s, a2, a3, 1, a4, &err) ? DOSTRUE : 0; break;
    case ACTION_SET_DATE: r1 = as_setfield(s, a2, a3, 2, a4, &err) ? DOSTRUE : 0; break;
    case ACTION_CHANGE_MODE: {
        int i = -1;
        if (a1 == 1) { aopen_t *o = as_file(s, rd32(BADDR(a2) + 36)); if (o) i = as_lock_of_file(s, o); }
        else i = as_findlock(s, a2);
        if (i < 0) { err = ERROR_INVALID_LOCK; break; }
        int excl = (int32_t)a3 == EXCLUSIVE_LOCK || a3 == MODE_NEWFILE;
        s->lk[i].excl = 0;
        if (excl && as_conflict(s, s->lk[i].key, 1)) { err = ERROR_OBJECT_IN_USE; break; }
        s->lk[i].excl = excl;
        if (s->lk[i].addr) wr32(s->lk[i].addr + 8, excl ? (uint32_t)EXCLUSIVE_LOCK : (uint32_t)SHARED_LOCK);
        r1 = DOSTRUE;
        break;
    }
    case ACTION_IS_FILESYSTEM: case ACTION_FLUSH: case ACTION_INHIBIT: r1 = DOSTRUE; break;
    case ACTION_CURRENT_VOLUME: r1 = (int32_t)MKBADDR(s->vol); break;
    case ACTION_RENAME_DISK: {
        if (fs->ro) { err = ERROR_DISK_WRITE_PROTECTED; break; }
        char *n = host_bstr(a1);
        if (!afs_valid_name(n)) { free(n); err = ERROR_INVALID_COMPONENT_NAME; break; }
        uint8_t b[AFS_MAXBS];
        afs_rd(fs, fs->root, b);
        afs_setname(fs, b, n);
        afs_now(b, O_DAYS);
        afs_wrsum(fs, fs->root, b);
        fs->changed = 1;
        if (s->vol && rd32(s->vol + 40) == MKBADDR(s->vol + DOL_SIZE)) as_bstr(s->vol + DOL_SIZE, n, 255);
        free(n);
        r1 = DOSTRUE;
        break;
    }
    case ACTION_DIE:
        if (s->nlk) { err = ERROR_OBJECT_IN_USE; break; }
        r1 = DOSTRUE;
        die = 1;
        break;
    default:
        err = ERROR_ACTION_NOT_KNOWN;
        break;
    }
    afs_flush(fs);
    wr32(dp + 12, (uint32_t)r1);
    wr32(dp + 16, (uint32_t)err);                  /* also for a short Read or Write */
    return die;
}

/* reply to a packet as ReplyPkt() does */
static void as_reply(uint32_t port, uint32_t dp)
{
    uint32_t msg = rd32(dp), rp = rd32(dp + 4);
    wr32(dp + 4, port);
    exec_put_msg(rp, msg);
}

static int hd_find_dn(uint32_t dn)
{
    for (int i = 0; i < nmounts; i++) if (mounts[i].dn == dn) return i;
    return -1;
}

/* the volume entry of a disk */
static uint32_t as_volume(asrv_t *s, const char *name)
{
    for (int i = 0; i < nmounts; i++)
        if (mounts[i].devdn == s->dn && (int32_t)rd32(mounts[i].dn + 4) == DLT_VOLUME) return mounts[i].dn;
    uint32_t v = hd_make_entry(name, DLT_VOLUME);
    if (!hd_add(v, NULL)) { mem_free(v, DOE_SIZE); return 0; }
    mounts[nmounts - 1].devdn = s->dn;
    return v;
}

/* the code of the handler process: one call that serves the packets until ACTION_DIE */
NATIVE(afs_server)
{
    (void)c;
    uint32_t port = g_this_task + PR_MSGPORT;
    asrv_t *s = calloc(1, sizeof *s);
    s->port = port;
    for (;;) {
        uint32_t m = list_remhead(port + MP_MSGLIST);
        if (!m) { exec_wait(&g_cpu, 1u << rd8(port + MP_SIGBIT)); continue; }
        uint32_t dp = rd32(m + LN_NAME);
        if (!s->fs) {
            /* the first one is the startup packet: arg3 is our DeviceNode */
            uint32_t dn = BADDR(rd32(dp + 28));
            int i = hd_find_dn(dn);
            char err[200] = "not mounted";
            if (rd32(dp + 8) == ACTION_STARTUP && i >= 0 && mounts[i].image) {
                char *dev = dn_name(dn);
                s->fs = afs_open(mounts[i].image, dev, err, sizeof err);
                free(dev);
            }
            if (!s->fs) {
                warn("%s: %s", i >= 0 && mounts[i].image ? mounts[i].image : "disk", err);
                wr32(dp + 12, 0);
                wr32(dp + 16, ERROR_NOT_A_DOS_DISK);
                as_reply(port, dp);
                free(s);
                D(0) = 0;
                return 0;
            }
            s->dn = dn;
            char vn[32];
            afs_volname(s->fs, vn);
            s->vol = as_volume(s, vn);
            if (s->vol) {
                uint8_t b[AFS_MAXBS];
                afs_rd(s->fs, s->fs->root, b);
                afs_t *fs = s->fs;
                wr32(s->vol + 8, port);
                wr32(s->vol + 16, ab32(b, O_CDAYS)); wr32(s->vol + 20, ab32(b, O_CDAYS + 4)); wr32(s->vol + 24, ab32(b, O_CDAYS + 8));
                wr32(s->vol + 32, s->fs->dostype);
            }
            wr32(dn + 8, port);
            if (g_verbose) warn("%s: volume %s, %s%s, %u blocks of %u bytes%s", mounts[i].image, vn,
                                s->fs->ffs ? "FFS" : "OFS", s->fs->intl ? " international" : "",
                                s->fs->nblocks, s->fs->bs, s->fs->ro ? ", write protected" : "");
            wr32(dp + 12, DOSTRUE);
            wr32(dp + 16, 0);
            as_reply(port, dp);
            continue;
        }
        int die = as_packet(s, dp);
        as_reply(port, dp);
        if (die) break;
    }
    if (s->vol) wr32(s->vol + 8, 0);
    wr32(s->dn + 8, 0);
    afs_close(s->fs);
    free(s->lk);
    free(s->fl);
    free(s);
    D(0) = 0;
    return 0;
}

static const native_def_t afs_natives[] = { { "Server", afs_server }, { 0, 0 } };

/* the seglist of the handler processes: jsr <Server>; moveq #0,d0; rts */
static uint32_t afs_seglist(void)
{
    static uint32_t seg;
    if (seg) return seg;
    uint32_t stub = hle_stub_for("ami68x-fs", "Server");
    uint32_t a = mem_alloc(24, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(a, 24);                                   /* the segment's size, before it */
    wr32(a + 4, 0);                                /* no next segment */
    wr16(a + 8, 0x4EB9); wr32(a + 10, stub);       /* jsr stub.l */
    wr16(a + 14, 0x7000);                          /* moveq #0,d0 */
    wr16(a + 16, 0x4E75);                          /* rts */
    seg = MKBADDR(a + 4);
    return seg;
}

/* is this file a disk image?  (by its contents) */
static int afs_is_image(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t b[512];
    int r = 0;
    for (int i = 0; i < 16 && !r; i++) {
        if (fread(b, 1, 512, f) != 512) break;
        if (i == 0 && b[0] == 'D' && b[1] == 'O' && b[2] == 'S' && b[3] < 8) r = 1;
        if (!memcmp(b, "RDSK", 4)) r = 1;
    }
    fclose(f);
    return r;
}

/* the name of the disk in an image, or 0 if it cannot be read (said why) */
static int afs_image_volname(const char *file, char *vn, size_t max)
{
    char err[200], v[32];
    afs_t *fs = afs_open(file, "disk", err, sizeof err);
    if (!fs) { warn("%s: %s", file, err); return 0; }
    afs_volname(fs, v);
    afs_close(fs);
    snprintf(vn, max, "%s", v);
    return 1;
}

/* what a disk image holds, for a double click on it (launcher.c): -1 not an
 * AmigaDOS disk (a game that boots by itself, or not an image), 0 a disk of
 * files, 1 a system disk (it has C/LoadWB); its volume's name in vn */
int dos_image_probe(const char *file, char *vn, size_t max)
{
    if (vn && max) *vn = 0;
    if (!afs_is_image(file)) return -1;
    char err[200], v[32];
    afs_t *fs = afs_open(file, "disk", err, sizeof err);
    if (!fs) return -1;
    afs_volname(fs, v);
    if (vn) snprintf(vn, max, "%s", v);
    int e = 0;
    int sys = afs_walk(fs, 0, "C/LoadWB", NULL, &e) != 0 && !e;
    afs_close(fs);
    return sys;
}

/* mount an image: the device, and its volume right away so that its name works */
static int afs_mount(const char *name, const char *file)
{
    char err[200];
    afs_t *fs = afs_open(file, name, err, sizeof err);
    if (!fs) { warn("Mount %s: %s: %s", name, file, err); return ERROR_NOT_A_DOS_DISK; }
    char vn[32];
    afs_volname(fs, vn);
    uint32_t dostype = fs->dostype;
    uint64_t off = fs->off;
    afs_close(fs);
    char *real = realpath(file, NULL);
    for (int i = 0; i < nmounts; i++)
        if (mounts[i].image && real && !strcmp(mounts[i].image, real) && mounts[i].imgoff == off) {
            char *other = dn_name(mounts[i].dn);
            warn("Mount %s: %s is already mounted as %s:", name, file, other);
            free(other);
            free(real);
            return ERROR_OBJECT_IN_USE;
        }
    uint32_t dn = hd_make_entry(name, DLT_DEVICE);
    wr32(dn + 16, guest_bstr("ami68x-fs"));      /* dn_Handler */
    wr32(dn + 20, 8192);
    wr32(dn + 24, 10);
    wr32(dn + 36, (uint32_t)-1);
    if (!hd_add(dn, NULL)) { free(real); return (int)rd32(cur_proc() + PR_RESULT2); }
    mounts[nmounts - 1].image = real ? real : strdup(file);
    mounts[nmounts - 1].imgoff = off;
    if (hd_find(vn, strlen(vn)) < 0) {
        uint32_t v = hd_make_entry(vn, DLT_VOLUME);
        wr32(v + 32, dostype);
        if (hd_add(v, NULL)) mounts[nmounts - 1].devdn = dn;
    } else warn("Mount %s: a volume named %s is already mounted", name, vn);
    return 0;
}

/* ------------------------------------------------------------------ */
/* Reading and loading files wherever they are: on the host or on a
 * handler's device (an ADF, a handler loaded from disk)               */

uint8_t *dos_read_file(const char *aname, size_t *len, int *err)
{
    int handled = 0;
    *err = 0;
    if (nmounts) {
        uint8_t *b = hd_slurp(aname, len, &handled, err);
        if (handled) return b;
    }
    char *h = amiga_to_host(aname, cur_dir_host());
    FILE *fp = h && is_file(h) ? fopen(h, "rb") : NULL;
    free(h);
    if (!fp) { *err = ERROR_OBJECT_NOT_FOUND; return NULL; }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *b = malloc(sz > 0 ? (size_t)sz : 1);
    *len = fread(b, 1, sz > 0 ? (size_t)sz : 0, fp);
    fclose(fp);
    return b;
}

int dos_write_file(const char *aname, const void *p, size_t n)
{
    if (nmounts) {
        int r = hd_spill(aname, p, n);
        if (r >= 0) return r;
    }
    char *h = amiga_to_host(aname, cur_dir_host());
    FILE *fp = h ? fopen(h, "wb") : NULL;
    free(h);
    int ok = fp && fwrite(p, 1, n, fp) == n;
    if (fp && fclose(fp)) ok = 0;
    return ok;
}

/* LoadSeg() of a file a handler serves: *handled = 0 if it is not one */
uint32_t dos_load_seg_handler(const char *aname, int *err, int *handled)
{
    size_t len = 0;
    *handled = 0;
    if (!nmounts) return 0;
    uint8_t *b = hd_slurp(aname, &len, handled, err);
    if (!*handled || !b) return 0;
    uint32_t seg = load_seg_mem(b, len, err);
    free(b);
    return seg;
}

uint32_t dos_load_seg_any(const char *aname, int *err)
{
    int handled = 0;
    uint32_t seg = dos_load_seg_handler(aname, err, &handled);
    if (handled) return seg;
    char *h = amiga_to_host(aname, cur_dir_host());
    if (!h || !is_file(h)) { free(h); *err = ERROR_OBJECT_NOT_FOUND; return 0; }
    seg = load_seg(h, err);
    free(h);
    return seg;
}

/* the main program was loaded from a handler's device: PROGDIR: is its directory there */
void dos_home_from(const char *aname)
{
    uint32_t pr = cur_proc(), l = hd_parent_lock(aname);
    if (!l) return;
    uint32_t old = rd32(pr + PR_HOMEDIR);
    if (old) any_unlock(old);
    wr32(pr + PR_HOMEDIR, l);
}

/* The main program on a mounted device (ami68x -M DF0=disk.adf DF0:c/Dir):
 * its handler can answer only once the 68k code runs, so the program
 * starts with "jsr <Boot>", and Boot loads the real one and jumps into it
 * with the registers and the stack AmigaDOS gives a program. */
static char *boot_prog;

static uint32_t boot_seg;                          /* a program already loaded from the host */
static char *defer_name[32], *defer_target[32];
static int defer_quiet[32];
static int ndefer;

/* -A NAME=DEV:path to a mounted device: made once its handler can answer */
void dos_defer_assign(const char *name, const char *target, int quiet)
{
    if (ndefer < 32) { defer_quiet[ndefer] = quiet; defer_name[ndefer] = strdup(name); defer_target[ndefer++] = strdup(target); }
}
int dos_deferred_assigns(void) { return ndefer; }

/* ami68x -w DF0:Installer DF0:Install/Italiano: the WBArg locks on the disk */
static uint32_t wbl_at[16];
static char *wbl_dir[16];
static int nwbl;
static void boot_wb_lock(uint32_t at, const char *dir)
{
    if (nwbl < 16) { wbl_at[nwbl] = at; wbl_dir[nwbl++] = strdup(dir); }
}

NATIVE(afs_boot)
{
    for (int i = 0; i < ndefer; i++) {
        uint32_t l = dos_lock_amiga(defer_target[i]);
        int ok = l && hd_assign_lock(defer_name[i], l);
        if (ok && !strcasecmp(defer_name[i], "SYS")) sys_on_disk = 1;
        if (!ok) {
            if (l) any_unlock(l);
            if (!defer_quiet[i]) fprintf(stderr, "ami68x: -A %s=%s: %s\n", defer_name[i], defer_target[i], l ? "not on a mounted device" : "not found");
        }
    }
    for (int i = 0; i < nwbl; i++) {
        uint32_t l = dos_lock_amiga(wbl_dir[i]);
        if (!l) fprintf(stderr, "ami68x: -w: %s: not found\n", wbl_dir[i]);
        wr32(wbl_at[i], l);
    }
    size_t bl = boot_prog ? strlen(boot_prog) : 0;
    if (bl && boot_prog[bl - 1] == ':') {         /* "DH0:": the disk boots, as an Amiga does */
        /* the Workbench and the locale (catalogs, dates, the language) of
           the disk itself: ami68x's own are only stand-ins for these */
        static const char *const own[] = { "workbench.library", "locale.library" };
        for (unsigned k = 0; sys_on_disk && k < sizeof own / sizeof *own; k++) {
            char ln[64];
            snprintf(ln, sizeof ln, "LIBS:%s", own[k]);
            uint32_t l = os_is_prefer_disk(own[k]) ? 0 : dos_lock_amiga(ln);
            if (l) { any_unlock(l); os_prefer_disk(own[k]); }
        }
        char ss[300];
        snprintf(ss, sizeof ss, "%sS/Startup-Sequence", boot_prog);
        D(0) = (uint32_t)dos_boot_script(ss);
        return 0;                                  /* back to the stub: rts, the end of the boot process */
    }
    uint32_t seg = boot_seg;
    if (!seg) {
        int err = 0;
        seg = dos_load_seg_any(boot_prog, &err);
        if (!seg) {
            fprintf(stderr, "ami68x: %s: %s (error %d)\n", boot_prog,
                    err == 121 ? "not an AmigaOS executable" : "cannot load", err);
            os_exit(20);
        }
        dos_home_from(boot_prog);                  /* PROGDIR: is its directory on the device */
    }
    uint32_t pr = cur_proc(), cli = BADDR(rd32(pr + PR_CLI));
    if (cli) wr32(cli + CLI_MODULE, seg);
    c->a[7] += 4;                                  /* the jsr's return address */
    c->pc = BADDR(seg) + 4;
    return 1;                                      /* go on at the new pc, d0/a0 as they were */
}

static const native_def_t afs_boot_natives[] = { { "Boot", afs_boot }, { 0, 0 } };

uint32_t dos_boot_seglist(const char *aname, uint32_t seg)
{
    boot_prog = aname ? strdup(aname) : NULL;
    boot_seg = seg;
    hle_register("ami68x-boot", afs_boot_natives);
    uint32_t stub = hle_stub_for("ami68x-boot", "Boot");
    uint32_t a = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(a, 16);
    wr32(a + 4, 0);
    wr16(a + 8, 0x4EB9);                           /* jsr Boot */
    wr32(a + 10, stub);
    wr16(a + 14, 0x4E75);                          /* rts: a booted disk's script ended */
    return MKBADDR(a + 4);
}

int dos_handler_list(const char *aname, void (*cb)(void *ud, const char *name, int dir, long long size), void *ud)
{
    uint32_t port = 0, lock = 0;
    if (!nmounts || hd_route(aname, &port, &lock) <= 0) return -1;
    uint32_t l = hd_lock_name_of(aname, &port);
    if (!l) return 0;
    uint32_t fib = mem_alloc(FIB_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    int n = 0;
    if (hd_pkt(port, ACTION_EXAMINE_OBJECT, l, MKBADDR(fib), 0, 0, NULL) && (int32_t)rd32(fib + 4) > 0) {
        while (hd_pkt(port, ACTION_EXAMINE_NEXT, l, MKBADDR(fib), 0, 0, NULL)) {
            char nm[108];
            uint32_t k = rd8(fib + 8);
            if (k > 107) k = 107;
            for (uint32_t i = 0; i < k; i++) nm[i] = (char)rd8(fib + 9 + i);
            nm[k] = 0;
            cb(ud, nm, (int32_t)rd32(fib + 4) > 0, (long long)rd32(fib + 124));
            n++;
        }
    }
    mem_free(fib, FIB_SIZE);
    hd_pkt(port, ACTION_FREE_LOCK, l, 0, 0, 0, NULL);
    return n;
}

/* expansion.library's eb_MountList: a BootNode for each disk that is not
 * a floppy (DF0:...), as the autoboot hard disks of an Amiga; GuessBootDev
 * (the Workbench Installer) looks there for the hard disk */
void dos_boot_nodes(uint32_t list)
{
    int pri = 0;
    for (int k = 0; k < nmounts; k++) {
        uint32_t dn = mounts[k].dn;
        if ((int32_t)rd32(dn + 4) != DLT_DEVICE || (!mounts[k].image && !mounts[k].handler)) continue;
        char *n = dn_name(dn);
        int floppy = (n[0] == 'D' || n[0] == 'd') && (n[1] == 'F' || n[1] == 'f') && isdigit((unsigned char)n[2]);
        free(n);
        if (floppy) continue;
        uint32_t bn = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
        wr8(bn + LN_TYPE, 16);                     /* NT_BOOTNODE */
        wr8(bn + LN_PRI, (uint32_t)(pri-- & 0xFF));
        wr32(bn + 16, dn);                         /* bn_DeviceNode */
        list_addtail(list, bn);
    }
}

const char *dos_handler_volume(int i)
{
    static char name[64];
    for (int k = 0; k < nmounts; k++) {
        int t = (int32_t)rd32(mounts[k].dn + 4);
        if (t == DLT_DIRECTORY || i-- > 0) continue;
        char *n = dn_name(mounts[k].dn);
        snprintf(name, sizeof name, "%s", n);
        free(n);
        return name;
    }
    return NULL;
}

uint32_t dos_lock_amiga(const char *aname)
{
    uint32_t port = 0, lock = 0;
    if (nmounts && hd_route(aname, &port, &lock) > 0) return hd_lock_name_of(aname, &port);
    char *h = amiga_to_host(aname, cur_dir_host());
    uint32_t l = h ? lk_new(h, SHARED_LOCK) : 0;
    free(h);
    return l;
}

/* the name of the k-th mounted disk image device (DH0, DF1...), NULL after
 * the last: for -I, which looks for icon sets on them */
const char *dos_mount_name(int k)
{
    static char name[64];
    for (int i = 0; i < nmounts; i++) {
        if (!mounts[i].image || (int32_t)rd32(mounts[i].dn + 4) != DLT_DEVICE || k--) continue;
        char *n = dn_name(mounts[i].dn);
        snprintf(name, sizeof name, "%s", n);
        free(n);
        return name;
    }
    return NULL;
}

/* a whole file of a mounted disk image read straight from the image, before
 * any task runs (for -I DH0:Icone/NewIcons46.lha): "DEV:path", DEV the
 * device of the -M; NULL if it is not there */
uint8_t *dos_image_slurp(const char *aname, size_t *len)
{
    const char *colon = strchr(aname, ':');
    if (!colon) return NULL;
    for (int i = 0; i < nmounts; i++) {
        if (!mounts[i].image || (int32_t)rd32(mounts[i].dn + 4) != DLT_DEVICE) continue;
        char *n = dn_name(mounts[i].dn);
        int same = strlen(n) == (size_t)(colon - aname) && !strncasecmp(n, aname, (size_t)(colon - aname));
        char err[256];
        afs_t *fs = same ? afs_open(mounts[i].image, n, err, sizeof err) : NULL;
        free(n);
        if (!fs) continue;
        int e = 0;
        uint8_t b[AFS_MAXBS], *out = NULL;
        uint32_t key = afs_walk(fs, 0, colon + 1, NULL, &e);
        if (key && !afs_rd(fs, key, b) && (int32_t)ab32(b, O_SECTYPE) == ST_FILE) {
            afile_t f;
            memset(&f, 0, sizeof f);
            f.key = key;
            f.lockidx = -1;
            afs_file_load(fs, &f);
            out = malloc(f.size ? f.size : 1);
            int32_t got = afs_read(fs, &f, out, f.size);
            if (got != (int32_t)f.size) { free(out); out = NULL; }
            else *len = f.size;
            free(f.blk); free(f.ext);
        }
        afs_close(fs);
        return out;
    }
    return NULL;
}
