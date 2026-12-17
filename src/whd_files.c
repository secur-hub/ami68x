/* WHDLoad mode: the resload file functions (autodoc entries of each one).
 *
 * The files are those of the game's data directory on the host, and only
 * those: a name must be relative and plain (autodoc, --Overview--: no '/'
 * at the start or at the end, no "//", no ':'), and ami68x also refuses
 * "." and ".." parts and backslashes, so that nothing outside the directory
 * can be read or written. Amiga names are case-insensitive: each part is
 * looked up ignoring case. With SavePath, files written go to the save
 * directory, and files are read from there first.
 *
 * Protection bits: a file the host does not let its owner write is an Amiga
 * file without 'w' (ERROR_WRITE_PROTECTED), one the owner cannot read has
 * no 'r'; the 'd' bit (and the others) are kept with the file
 * (host_prot_get: an extended attribute): without 'd' a file cannot be
 * deleted nor written anew (ERROR_DELETE_PROTECTED).
 *
 * The write cache: with PreLoad (and without NoWriteCache) WHDLoad keeps
 * what the program writes and deletes in its cache and does it on the disk
 * when the program ends; an error then ends it with TDREASON_FCFLUSH. ami68x
 * writes at once, but what the host refuses is kept here (the data in a
 * host temp file), the program goes on as if it had worked and reads it
 * back, and the error comes at the end (whd_files_flush). With SavePath, a
 * file to delete that is not in an existing save directory is such an
 * error (ERROR_OBJECT_NOT_FOUND), as in WHDLoad's QA suite. */
#define _GNU_SOURCE
#include "whd.h"
#include "decrunch.h"
#include "cpu.h"
#include "util.h"
#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FIB_SIZE 260
#define FIB_FILLED 228          /* up to fib_Reserved: WHDLoad leaves those 32 bytes alone, and
                                 * kickemu's kickfs.s keeps its lock (position, cache) right
                                 * after them */

static void name_check(const char *n)
{
    size_t l = strlen(n);
    int bad = n[0] == '/' || (l && n[l - 1] == '/') || strstr(n, "//") || strchr(n, ':') || strchr(n, '\\');
    for (const char *p = n; !bad && *p; ) {      /* "." and ".." parts: not Amiga names, and a way out on the host */
        const char *e = strchr(p, '/');
        size_t k = e ? (size_t)(e - p) : strlen(p);
        if ((k == 1 && p[0] == '.') || (k == 2 && p[0] == '.' && p[1] == '.')) bad = 1;
        p += k + (e ? 1 : 0);
    }
    if (bad) whd_fail(TDREASON_ILLEGALNAME, g_whd.it ? "nome di file non valido \"%s\"" : "illegal file name \"%s\"", n);
}

/* name inside dir, each part matched ignoring case. 1 = found (out is the
 * host path), 0 = not found (out: the path to create, the missing parts as
 * given), -1 = a part that should be a directory is not one. */
static int resolve(const char *dir, const char *name, char *out, size_t n)
{
    snprintf(out, n, "%s", dir);
    const char *p = name;
    int found = 1;
    while (*p) {
        const char *e = strchr(p, '/');
        size_t k = e ? (size_t)(e - p) : strlen(p);
        char part[256];
        if (k >= sizeof part) return 0;
        memcpy(part, p, k);
        part[k] = 0;
        size_t ol = strlen(out);
        if (found) {
            struct stat st;
            snprintf(out + ol, n - ol, "/%s", part);
            if (stat(out, &st) != 0) {
                out[ol] = 0;
                DIR *d = opendir(*out ? out : "/");
                found = 0;
                if (d) {
                    struct dirent *de;
                    while ((de = readdir(d)))
                        if (!strcasecmp(de->d_name, part)) { snprintf(out + ol, n - ol, "/%s", de->d_name); found = 1; break; }
                    closedir(d);
                }
                if (!found) snprintf(out + ol, n - ol, "/%s", part);
            }
            if (found && e && (stat(out, &st) != 0 || !S_ISDIR(st.st_mode))) return -1;
        } else snprintf(out + ol, n - ol, "/%s", part);
        p += k + (e ? 1 : 0);
    }
    return found;
}

/* a host path whose parts are matched ignoring case, as AmigaDOS does: an
 * icon's "Slave=Game.slave" for a file "Game.Slave" (whd_resload.c) */
int whd_find_ci(const char *path, char *out, size_t n)
{
    return path[0] == '/' ? resolve("", path + 1, out, n) == 1 : resolve(".", path, out, n) == 1;
}

/* ---- the write cache's leftovers: what the host refused ---- */
static struct { char *name, *shadow; int deleted; } ov[64];
static int nov;
static uint32_t fc_err;                          /* the first refusal, for the end */
static char *fc_name;
static char ovdir[4096];

static int wcache(void) { return g_whd.preload && !g_whd.nowritecache; }

static int ov_find(const char *name)
{
    for (int i = 0; i < nov; i++) if (!strcasecmp(ov[i].name, name)) return i;
    return -1;
}

/* the entry for name, made if missing (-1: no room); its shadow file's path */
static int ov_entry(const char *name)
{
    int k = ov_find(name);
    if (k >= 0) return k;
    if (nov == (int)(sizeof ov / sizeof ov[0])) return -1;
    if (!ovdir[0]) {
        const char *td = getenv("TMPDIR");
        snprintf(ovdir, sizeof ovdir, "%s/ami68x-whdcache-%ld", td && *td ? td : "/tmp", (long)getpid());
        mkdir(ovdir, 0700);
    }
    char p[8192];
    snprintf(p, sizeof p, "%s/%d", ovdir, nov);
    ov[nov].name = strdup(name);
    ov[nov].shadow = strdup(p);
    ov[nov].deleted = 1;
    return nov++;
}

static void defer(uint32_t err, const char *name)
{
    if (!fc_err) { fc_err = err; fc_name = strdup(name); }
}

int whd_files_flush(void)
{
    if (ovdir[0]) { host_rm_tree(ovdir); ovdir[0] = 0; }
    if (!fc_err) return 0;
    fprintf(stderr, g_whd.it ? "WHDLoad: TDREASON_FCFLUSH: errore DOS #%u su \"%s\" scrivendo la cache\n"
                             : "WHDLoad: TDREASON_FCFLUSH: DOS error #%u on \"%s\" flushing the cache\n", fc_err, fc_name);
    return 1;
}

static int del_protected(const char *host)
{
    uint32_t b;
    return host_prot_get(host, &b) && (b & 1);
}

/* where a file is read from: the save directory first, then the data directory */
static int find_read(const char *name, char *out, size_t n)
{
    int k = ov_find(name);
    if (k >= 0) {                                /* kept by the write cache */
        if (ov[k].deleted) return 0;
        snprintf(out, n, "%s", ov[k].shadow);
        return 1;
    }
    if (*g_whd.save) {
        int r = resolve(g_whd.save, name, out, n);
        if (r == 1) return 1;
    }
    return resolve(g_whd.data, name, out, n);
}

static uint32_t dos_err(int e, int writing)
{
    switch (e) {
    case ENOENT: case ENOTDIR: return WERR_OBJECT_NOT_FOUND;
    case EISDIR: return WERR_OBJECT_WRONG_TYPE;
    case EACCES: case EPERM: return writing ? WERR_WRITE_PROTECTED : WERR_READ_PROTECTED;
    case ENOSPC: return WERR_DISK_FULL;
    case EROFS: return WERR_DISK_WRITE_PROT;
    case ENOTEMPTY: return WERR_DIR_NOT_EMPTY;
    case ENOMEM: return WERR_NO_FREE_STORE;
    }
    return WERR_SEEK;
}

/* the end of a function: d0/d1 and the IoErr, or the abort that
 * WHDLF_NoError asks for */
static int done(cpu_t *c, uint32_t d0, uint32_t err, uint32_t reason, uint32_t name)
{
    g_whd.ioerr = err;
    if (err && (g_whd.s.flags & WHDLF_NoError)) whd_abort(reason, err, name);
    c->d[0] = err ? 0 : d0;
    c->d[1] = err;
    return 0;
}

static void to_guest(uint32_t a, const uint8_t *p, uint32_t n)
{
    memcpy(H(a), p, n);
    whd_wrote(a, n);
}

/* a file's bytes [off, off+len) into guest memory at dest; 0 or a DOS error */
static uint32_t read_part(const char *host, uint32_t off, uint32_t len, uint32_t dest)
{
    struct stat st;
    if (stat(host, &st) != 0) return dos_err(errno, 0);
    if (S_ISDIR(st.st_mode)) return WERR_OBJECT_WRONG_TYPE;
    if (!(st.st_mode & S_IRUSR)) return WERR_READ_PROTECTED;
    if ((uint64_t)off + len > (uint64_t)st.st_size) return WERR_SEEK;
    FILE *f = fopen(host, "rb");
    if (!f) return dos_err(errno, 0);
    uint8_t *b = malloc(len ? len : 1);
    if (!b) { fclose(f); return WERR_NO_FREE_STORE; }
    uint32_t err = 0;
    if (fseek(f, (long)off, SEEK_SET) != 0 || fread(b, 1, len, f) != len) err = WERR_SEEK;
    else to_guest(dest, b, len);
    free(b);
    fclose(f);
    return err;
}

int whd_LoadFile(cpu_t *c)
{
    uint32_t na = c->a[0], dest = c->a[1];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    uint32_t err = WERR_OBJECT_NOT_FOUND, size = 0;
    struct stat st;
    if (find_read(name, host, sizeof host) == 1 && stat(host, &st) == 0) {
        if (S_ISDIR(st.st_mode)) err = WERR_OBJECT_WRONG_TYPE;
        else {
            size = (uint32_t)st.st_size;
            whd_chk(c, dest, size, "A1", g_whd.it ? "lunghezza del file" : "file size", 2);   /* no size argument: the stacks are not checked */
            err = read_part(host, 0, size, dest);
        }
    }
    free(name);
    return done(c, size, err, TDREASON_DOSREAD, na);
}

/* ---- packed files (decrunch.c) ---- */

/* the whole file into a host buffer; 0 or a DOS error */
static uint32_t slurp(const char *host, uint8_t **buf, uint32_t *len)
{
    struct stat st;
    *buf = NULL; *len = 0;
    if (stat(host, &st) != 0) return dos_err(errno, 0);
    if (S_ISDIR(st.st_mode)) return WERR_OBJECT_WRONG_TYPE;
    if (!(st.st_mode & S_IRUSR)) return WERR_READ_PROTECTED;
    FILE *f = fopen(host, "rb");
    if (!f) return dos_err(errno, 0);
    uint8_t *b = malloc(st.st_size ? (size_t)st.st_size : 1);
    if (!b) { fclose(f); return WERR_NO_FREE_STORE; }
    uint32_t err = fread(b, 1, (size_t)st.st_size, f) == (size_t)st.st_size ? 0 : WERR_SEEK;
    fclose(f);
    if (err) { free(b); return err; }
    *buf = b; *len = (uint32_t)st.st_size;
    return 0;
}

/* unpacked data into guest memory, or the end: WHDLoad checks every format
 * and stops the program on damaged data */
static uint32_t unpack_to(cpu_t *c, const uint8_t *p, size_t n, uint32_t dest, const char *areg, int *packed)
{
    uint8_t *o;
    const char *why;
    long r = dc_unpack(p, n, &o, &why);
    *packed = r != 0;
    if (r < 0) whd_fail(TDREASON_DECRUNCH, g_whd.it ? "%s: dati compressi rovinati (%s)" : "%s: damaged packed data (%s)",
                        dc_format(p, n), why);
    if (!r) return 0;
    whd_chk(c, dest, (uint32_t)r, areg, g_whd.it ? "lunghezza decompressa" : "unpacked length", 2);
    to_guest(dest, o, (uint32_t)r);
    free(o);
    return (uint32_t)r;
}

/* resload_Decrunch(source a0, destination a1): the unpacked size, 0 if
 * the data is not packed; source and destination may overlap in any way
 * (the data is unpacked on the host, then copied) */
int whd_Decrunch(cpu_t *c)
{
    uint32_t src = c->a[0], dest = c->a[1], s, e;
    whd_chk(c, src, 4, "A0", "A0", 0);
    whd_area(src, &s, &e);
    size_t n = e - src;
    uint8_t *copy = malloc(n ? n : 1);
    memcpy(copy, H(src), n);
    size_t packed = dc_packedsize(copy, n);
    int was;
    uint32_t r = unpack_to(c, copy, packed ? packed : n, dest, "A1", &was);
    free(copy);
    c->d[0] = r;
    return 0;
}

/* resload_LoadFileDecrunch(name a0, address a1): a file, unpacked if it is */
int whd_LoadFileDecrunch(cpu_t *c)
{
    uint32_t na = c->a[0], dest = c->a[1];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    uint32_t err = WERR_OBJECT_NOT_FOUND, size = 0;
    uint8_t *buf;
    if (find_read(name, host, sizeof host) == 1 && !(err = slurp(host, &buf, &size))) {
        int packed;
        uint32_t r = unpack_to(c, buf, size, dest, "A1", &packed);
        if (packed) size = r;
        else {
            whd_chk(c, dest, size, "A1", g_whd.it ? "lunghezza del file" : "file size", 2);
            to_guest(dest, buf, size);
        }
        free(buf);
    }
    free(name);
    return done(c, size, err, TDREASON_DOSREAD, na);
}

/* resload_GetFileSizeDec(name a0): the unpacked size of a file, 0 if missing */
int whd_GetFileSizeDec(cpu_t *c)
{
    uint32_t na = c->a[0];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    uint32_t size = 0, err = WERR_OBJECT_NOT_FOUND;
    uint8_t *buf;
    if (find_read(name, host, sizeof host) == 1 && !(err = slurp(host, &buf, &size))) {
        uint32_t raw = dc_rawsize(buf, size);
        if (raw) size = raw;
        free(buf);
    }
    if (err) size = 0;
    free(name);
    g_whd.ioerr = err;
    c->d[0] = size;
    c->d[1] = err;
    return 0;
}

int whd_LoadFileOffset(cpu_t *c)
{
    uint32_t size = c->d[0], off = c->d[1], na = c->a[0], dest = c->a[1];
    if ((int32_t)size < 0) whd_fail(TDREASON_ILLEGALARGS, "D0 = $%X", size);
    if ((int32_t)off < 0) whd_fail(TDREASON_ILLEGALARGS, "D1 = $%X", off);
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    whd_chk(c, dest, size, "A1", "D0", 1);
    uint32_t err = find_read(name, host, sizeof host) == 1 ? read_part(host, off, size, dest) : WERR_OBJECT_NOT_FOUND;
    free(name);
    return done(c, 0xFFFFFFFFu, err, TDREASON_DOSREAD, na);
}

int whd_GetFileSize(cpu_t *c)
{
    uint32_t na = c->a[0];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    struct stat st;
    uint32_t size = 0, err = WERR_OBJECT_NOT_FOUND;
    if (find_read(name, host, sizeof host) == 1 && stat(host, &st) == 0) {
        if (!S_ISDIR(st.st_mode)) { size = (uint32_t)st.st_size; err = 0; }
        else if (!g_whd.preload) {
            /* a directory: WHDLoad without its file cache opens it and fails
             * (ERROR_OBJECT_WRONG_TYPE, an error for WHDLF_NoError); with the
             * cache of PreLoad it is a name not found (QA _filecache4) */
            free(name);
            return done(c, 0, WERR_OBJECT_WRONG_TYPE, TDREASON_DOSREAD, na);
        }
    }
    free(name);
    g_whd.ioerr = err;          /* a missing file is not an error here: size 0 and the IoErr */
    c->d[0] = size;
    c->d[1] = err;
    return 0;
}

/* where a file is written: the save directory (made if missing) or the data directory */
static uint32_t write_path(const char *name, char *out, size_t n, int *exists)
{
    const char *dir = *g_whd.save ? g_whd.save : g_whd.data;
    if (!*g_whd.save && g_whd.data_ro) return WERR_DISK_WRITE_PROT;   /* an archive (VFS), as in WHDLoad */
    if (*g_whd.save) {
        char tmp[8192];
        snprintf(tmp, sizeof tmp, "%s", g_whd.save);
        for (char *p = tmp + 1; *p; p++) if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
        mkdir(tmp, 0755);
    }
    int r = resolve(dir, name, out, n);
    if (r < 0) return WERR_OBJECT_WRONG_TYPE;
    *exists = r == 1;
    if (!*exists && *g_whd.save) {                /* SavePath: the missing directories are made */
        char tmp[8192];
        snprintf(tmp, sizeof tmp, "%s", out);
        char *last = strrchr(tmp, '/');
        for (char *p = tmp + strlen(dir) + 1; p < last; p++) if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
        if (last > tmp + strlen(dir)) { *last = 0; mkdir(tmp, 0755); }
    }
    return 0;
}

static uint32_t write_part(const char *host, int exists, uint32_t off, uint32_t len, uint32_t src, int trunc)
{
    struct stat st;
    if (exists && stat(host, &st) == 0) {
        if (S_ISDIR(st.st_mode)) return WERR_OBJECT_WRONG_TYPE;
        if (!(st.st_mode & S_IWUSR)) return WERR_WRITE_PROTECTED;
    }
    FILE *f = fopen(host, trunc || !exists ? "wb" : "r+b");
    if (!f) return dos_err(errno, 1);
    uint32_t err = 0;
    if (fseek(f, 0, SEEK_END) != 0) err = WERR_SEEK;
    long end = err ? 0 : ftell(f);
    for (long p = end; !err && p < (long)off; p++) if (fputc(0xDD, f) == EOF) err = WERR_DISK_FULL;   /* the gap: $DD */
    if (!err && fseek(f, (long)off, SEEK_SET) != 0) err = WERR_SEEK;
    if (!err && len && fwrite(H(src), 1, len, f) != len) err = WERR_DISK_FULL;
    if (fclose(f) != 0 && !err) err = WERR_DISK_FULL;
    return err;
}

int whd_SaveFile(cpu_t *c)
{
    uint32_t size = c->d[0], na = c->a[0], src = c->a[1];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    whd_chk(c, src, size, "A1", "D0", 0);
    int exists = 0, k = wcache() ? ov_find(name) : -1;
    uint32_t err;
    if (k >= 0) {                                 /* already refused once: kept here */
        ov[k].deleted = 0;
        err = write_part(ov[k].shadow, 0, 0, size, src, 1);
    } else {
        err = write_path(name, host, sizeof host, &exists);
        if (!err && exists && del_protected(host)) err = WERR_DELETE_PROTECTED;   /* written anew: deleted first */
        if (!err) err = write_part(host, exists, 0, size, src, 1);
        if (err && wcache() && (k = ov_entry(name)) >= 0) {
            defer(err, name);
            ov[k].deleted = 0;
            err = write_part(ov[k].shadow, 0, 0, size, src, 1);
        }
    }
    free(name);
    return done(c, 0xFFFFFFFFu, err, TDREASON_DOSWRITE, na);
}

static uint32_t copy_file(const char *from, const char *to)
{
    FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
    uint32_t err = 0;
    if (!a || !b) err = dos_err(errno, !!a);
    char buf[65536];
    size_t k;
    while (!err && (k = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, k, b) != k) err = WERR_DISK_FULL;
    if (a) fclose(a);
    if (b) fclose(b);
    return err;
}

int whd_SaveFileOffset(cpu_t *c)
{
    uint32_t size = c->d[0], off = c->d[1], na = c->a[0], src = c->a[1];
    if ((int32_t)off < 0) whd_fail(TDREASON_ILLEGALARGS, "D1 = $%X", off);
    char *name = whd_gstr(na), host[8192], orig[8192];
    name_check(name);
    whd_chk(c, src, size, "A1", "D0", 0);
    int exists = 0, k = wcache() ? ov_find(name) : -1;
    uint32_t err;
    if (k >= 0) {                                 /* already refused once: kept here */
        err = write_part(ov[k].shadow, !ov[k].deleted, off, size, src, 0);
        ov[k].deleted = 0;
    } else {
        err = write_path(name, host, sizeof host, &exists);
        /* SavePath: a file still only in the data directory is copied first */
        if (!err && !exists && *g_whd.save && resolve(g_whd.data, name, orig, sizeof orig) == 1) {
            err = copy_file(orig, host);
            exists = !err;
        }
        if (!err) err = write_part(host, exists, off, size, src, 0);
        if (err && wcache() && (k = ov_entry(name)) >= 0) {
            defer(err, name);
            int had = find_read(name, orig, sizeof orig) == 1 && copy_file(orig, ov[k].shadow) == 0;
            ov[k].deleted = 0;
            err = write_part(ov[k].shadow, had, off, size, src, 0);
        }
    }
    free(name);
    return done(c, 0xFFFFFFFFu, err, TDREASON_DOSWRITE, na);
}

int whd_DeleteFile(cpu_t *c)
{
    uint32_t na = c->a[0];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    uint32_t err;
    struct stat st;
    int k = wcache() ? ov_find(name) : -1;
    if (k >= 0) {                                 /* kept by the write cache */
        err = ov[k].deleted ? WERR_OBJECT_NOT_FOUND : 0;
        ov[k].deleted = 1;
        if (err) defer(err, name);
        free(name);
        return done(c, 0xFFFFFFFFu, 0, TDREASON_DELETEFILE, na);
    }
    int r = resolve(*g_whd.save ? g_whd.save : g_whd.data, name, host, sizeof host);
    if (!*g_whd.save && g_whd.data_ro) err = WERR_DISK_WRITE_PROT;
    else if (r != 1 || stat(host, &st) != 0) {
        /* SavePath: nothing to delete is fine, but for the write cache when
         * the save directory is there */
        err = !*g_whd.save ? WERR_OBJECT_NOT_FOUND : wcache() && stat(g_whd.save, &st) == 0 ? WERR_OBJECT_NOT_FOUND : 0;
    }
    else if (S_ISDIR(st.st_mode))
        /* directories are not deleted; the error is the one WHDLoad's QA
         * suite expects, with the directory cache of WHDLF_Examine or without */
        err = g_whd.s.flags & WHDLF_Examine ? WERR_DIR_NOT_EMPTY : WERR_OBJECT_WRONG_TYPE;
    else if (del_protected(host)) err = WERR_DELETE_PROTECTED;
    else err = unlink(host) == 0 ? 0 : dos_err(errno, 1);
    if (err && wcache() && (k = ov_entry(name)) >= 0) {   /* the error at the end; the file gone for the program */
        defer(err, name);
        ov[k].deleted = 1;
        err = 0;
    }
    free(name);
    return done(c, 0xFFFFFFFFu, err, TDREASON_DELETEFILE, na);
}

/* ---- Examine / ExNext ---- */

static struct scan { char dir[8192]; char **names; int n, next; } scans[64];
static int nscans;

static int cmp_names(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

static void fib_fill(uint32_t fib, const char *host, const char *name, const struct stat *st, uint32_t key)
{
    for (uint32_t i = 0; i < FIB_FILLED; i++) wr8(fib + i, 0);
    int dir = S_ISDIR(st->st_mode);
    wr32(fib + 0, key);
    wr32(fib + 4, dir ? 2 : (uint32_t)-3);           /* ST_USERDIR / ST_FILE */
    size_t l = strlen(name);
    if (l > 107) l = 107;
    for (size_t i = 0; i < l; i++) wr8(fib + 8 + (uint32_t)i, (uint8_t)name[i]);
    uint32_t prot = 0;                               /* RWED, a set bit forbids; D and HSPA kept with the file */
    if (host_prot_get(host, &prot)) prot &= ~12u;
    if (!(st->st_mode & S_IRUSR)) prot |= 8;
    if (!(st->st_mode & S_IWUSR)) prot |= 4;
    wr32(fib + 116, prot);
    wr32(fib + 120, dir ? 2 : (uint32_t)-3);
    wr32(fib + 124, dir ? 0 : (uint32_t)st->st_size);
    wr32(fib + 128, dir ? 0 : (uint32_t)((st->st_size + 487) / 488));
    long long t = (long long)st->st_mtime + host_gmtoff((long long)st->st_mtime) - 252460800LL;   /* since 1978 */
    if (t < 0) t = 0;
    wr32(fib + 132, (uint32_t)(t / 86400));
    wr32(fib + 136, (uint32_t)(t % 86400 / 60));
    wr32(fib + 140, (uint32_t)(t % 60 * 50));
    whd_wrote(fib, FIB_FILLED);
    (void)host;
}

static void need_examine(void)
{
    /* autodoc: without WHDLF_Examine WHDLoad 18.6+ stops the program */
    if (!(g_whd.s.flags & WHDLF_Examine))
        whd_fail(TDREASON_NOEXAMINE, g_whd.it ? "lo Slave non ha il flag WHDLF_Examine" : "the Slave has no WHDLF_Examine flag");
}

int whd_Examine(cpu_t *c)
{
    uint32_t na = c->a[0], fib = c->a[1];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    need_examine();
    whd_chk(c, fib, FIB_SIZE, "A1", "fib_SIZEOF", 1);
    struct stat st;
    uint32_t err = 0;
    if (find_read(name, host, sizeof host) != 1 || stat(host, &st) != 0) err = WERR_OBJECT_NOT_FOUND;
    else {
        const char *base = *name ? (strrchr(host, '/') ? strrchr(host, '/') + 1 : host) : "";
        uint32_t key = 0;
        if (S_ISDIR(st.st_mode)) {                   /* a scan for ExNext: its index is the key */
            int k = nscans < 64 ? nscans++ : (int)(c->a[1] % 64);
            struct scan *s = &scans[k];
            for (int i = 0; i < s->n; i++) free(s->names[i]);
            free(s->names);
            memset(s, 0, sizeof *s);
            snprintf(s->dir, sizeof s->dir, "%s", host);
            DIR *d = opendir(host);
            struct dirent *de;
            while (d && (de = readdir(d))) {
                if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
                s->names = realloc(s->names, sizeof *s->names * (size_t)(s->n + 1));
                s->names[s->n++] = strdup(de->d_name);
            }
            if (d) closedir(d);
            if (s->n) qsort(s->names, (size_t)s->n, sizeof *s->names, cmp_names);
            key = 0xA3000000u | (uint32_t)k;
        }
        fib_fill(fib, host, base, &st, key);
    }
    free(name);
    g_whd.ioerr = err;
    c->d[0] = err ? 0 : 0xFFFFFFFFu;
    c->d[1] = err;
    return 0;
}

int whd_ExNext(cpu_t *c)
{
    uint32_t fib = c->a[0];
    need_examine();
    whd_chk(c, fib, FIB_SIZE, "A0", "fib_SIZEOF", 1);
    uint32_t key = rd32(fib), err = WERR_NO_MORE_ENTRIES;
    if ((key & 0xFFFFFF00u) == 0xA3000000u && (int)(key & 0xFF) < nscans) {
        struct scan *s = &scans[key & 0xFF];
        while (s->next < s->n) {
            char host[16384];
            struct stat st;
            const char *nm = s->names[s->next++];
            snprintf(host, sizeof host, "%s/%s", s->dir, nm);
            if (stat(host, &st) != 0) continue;
            fib_fill(fib, host, nm, &st, key);
            err = 0;
            break;
        }
    } else err = WERR_OBJECT_WRONG_TYPE;
    g_whd.ioerr = err;
    c->d[0] = err ? 0 : 0xFFFFFFFFu;
    c->d[1] = err;
    return 0;
}

int whd_ListFiles(cpu_t *c)
{
    uint32_t cap = c->d[0], na = c->a[0], buf = c->a[1];
    char *name = whd_gstr(na), host[8192];
    name_check(name);
    whd_chk(c, buf, cap, "A1", "D0", 1);
    struct stat st;
    if (resolve(g_whd.data, name, host, sizeof host) != 1 || stat(host, &st) != 0 || !S_ISDIR(st.st_mode)) {
        uint32_t e = stat(host, &st) == 0 ? WERR_OBJECT_WRONG_TYPE : WERR_OBJECT_NOT_FOUND;
        free(name);
        return done(c, 0, e, TDREASON_DOSLIST, na);
    }
    DIR *d = opendir(host);
    char **names = NULL;
    int n = 0;
    struct dirent *de;
    while (d && (de = readdir(d))) {
        char p[16384];
        snprintf(p, sizeof p, "%s/%s", host, de->d_name);
        if (de->d_name[0] == '.' && (!de->d_name[1] || (de->d_name[1] == '.' && !de->d_name[2]))) continue;
        if (stat(p, &st) != 0 || S_ISDIR(st.st_mode)) continue;       /* only files */
        names = realloc(names, sizeof *names * (size_t)(n + 1));
        names[n++] = strdup(de->d_name);
    }
    if (d) closedir(d);
    if (n) qsort(names, (size_t)n, sizeof *names, cmp_names);
    uint32_t pos = 0, count = 0, err = 0;
    for (int i = 0; i < n; i++) {
        uint32_t l = (uint32_t)strlen(names[i]) + 1;
        if (pos + l > cap) { err = WERR_NO_FREE_STORE; break; }   /* filled as far as it goes */
        to_guest(buf + pos, (const uint8_t *)names[i], l);
        pos += l;
        count++;
    }
    for (int i = 0; i < n; i++) free(names[i]);
    free(names);
    free(name);
    g_whd.ioerr = err;
    c->d[0] = count;
    c->d[1] = err;
    return 0;
}

/* ---- disk images ---- */

int whd_DiskLoad(cpu_t *c)
{
    uint32_t off = c->d[0], size = c->d[1], disk = c->d[2] & 0xFF, dest = c->a[0];
    whd_chk(c, dest, size, "A0", "D1", 1);
    char name[16], host[8192];
    snprintf(name, sizeof name, "disk.%u", disk);
    uint32_t err = find_read(name, host, sizeof host) == 1 ? read_part(host, off, size, dest) : WERR_OBJECT_NOT_FOUND;
    g_whd.ioerr = err;
    if (err && (g_whd.s.flags & WHDLF_NoError)) whd_abort(TDREASON_DISKLOAD, err, disk);
    c->d[0] = err ? 0 : 0xFFFFFFFFu;
    c->d[1] = err;
    return 0;
}

int whd_DiskLoadDev(cpu_t *c)
{
    /* a real floppy drive: there is none here. TDERR_DiskChanged (29): no disk in the drive */
    uint32_t err = 29;
    g_whd.ioerr = err;
    if (g_whd.s.flags & WHDLF_NoError) whd_abort(TDREASON_DISKLOADDEV, err, 0);
    c->d[0] = 0;
    c->d[1] = err;
    return 0;
}
