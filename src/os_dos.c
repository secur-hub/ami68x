/* dos.library, implemented natively on top of the host file system.
 *
 * Amiga paths ("Work:src/main.c", "/parent", ":root") are mapped onto host
 * directories through assigns (SYS:, RAM:, T:, ENV:, PROGDIR:, HOST: ...).
 * Lookups are case-insensitive, like the Amiga file systems. */
#include "os.h"
#include <stdlib.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/statvfs.h>
#include <sys/select.h>
#include <setjmp.h>

uint32_t g_dosbase;

/* error codes */
/* dos.library state kept per process (multitasking: os_task.c switches it) */
typedef struct childctx childctx_t;
typedef struct {
    char *pname;
    char *aline;                 /* "args\n" as passed to the program */
    childctx_t *cstack[16];      /* synchronous children (SystemTagList) */
    int cdepth;
    /* processes from CreateNewProc */
    uint32_t in, out, err;       /* handles to close at exit, or 0 */
    uint32_t curdir, homedir;    /* locks to free at exit */
    uint32_t seglist;            /* NP_FreeSeglist */
    uint32_t stack, stacksize;
    uint32_t exitcode, exitdata; /* NP_ExitCode */
} dosctx_t;
static dosctx_t dc_main, *dc = &dc_main;
#define prog_name (dc->pname)
#define arg_line (dc->aline)
#define child_stack (dc->cstack)
#define child_depth (dc->cdepth)

#define ERROR_NO_FREE_STORE        103
#define ERROR_BAD_TEMPLATE         114
#define ERROR_BAD_NUMBER           115
#define ERROR_REQUIRED_ARG_MISSING 116
#define ERROR_KEY_NEEDS_ARG        117
#define ERROR_TOO_MANY_ARGS        118
#define ERROR_UNMATCHED_QUOTES     119
#define ERROR_LINE_TOO_LONG        120
#define ERROR_OBJECT_IN_USE        202
#define ERROR_OBJECT_EXISTS        203
#define ERROR_DIR_NOT_FOUND        204
#define ERROR_OBJECT_NOT_FOUND     205
#define ERROR_ACTION_NOT_KNOWN     209
#define ERROR_INVALID_LOCK         211
#define ERROR_OBJECT_WRONG_TYPE    212
#define ERROR_DISK_WRITE_PROTECTED 214
#define ERROR_RENAME_ACROSS_DEVICES 215
#define ERROR_DIRECTORY_NOT_EMPTY  216
#define ERROR_DEVICE_NOT_MOUNTED   218
#define ERROR_SEEK_ERROR           219
#define ERROR_DISK_FULL            221
#define ERROR_DELETE_PROTECTED     222
#define ERROR_WRITE_PROTECTED      223
#define ERROR_READ_PROTECTED       224
#define ERROR_NO_MORE_ENTRIES      232
#define ERROR_NOT_IMPLEMENTED      236
#define ERROR_BREAK                304

#define MODE_READWRITE 1004
#define MODE_OLDFILE   1005
#define MODE_NEWFILE   1006
#define SHARED_LOCK    (-2)
#define EXCLUSIVE_LOCK (-1)

static uint32_t cur_proc(void) { return g_this_task; }

uint32_t dos_ioerr_set(uint32_t err)
{
    if (g_this_task) wr32(g_this_task + PR_RESULT2, err);
    return err;
}

static uint32_t errno_to_dos(int e)
{
    switch (e) {
    case ENOENT:    return ERROR_OBJECT_NOT_FOUND;
    case EEXIST:    return ERROR_OBJECT_EXISTS;
    case ENOTDIR:   return ERROR_OBJECT_WRONG_TYPE;
    case EISDIR:    return ERROR_OBJECT_WRONG_TYPE;
    case EACCES:    case EPERM: return ERROR_WRITE_PROTECTED;
    case EROFS:     return ERROR_DISK_WRITE_PROTECTED;
    case ENOSPC:    return ERROR_DISK_FULL;
    case ENOTEMPTY: return ERROR_DIRECTORY_NOT_EMPTY;
    case EBUSY:     return ERROR_OBJECT_IN_USE;
    case EXDEV:     return ERROR_RENAME_ACROSS_DEVICES;
    case ENOMEM:    return ERROR_NO_FREE_STORE;
    default:        return ERROR_OBJECT_NOT_FOUND;
    }
}

static uint32_t fail(cpu_t *c, uint32_t err) { dos_ioerr_set(err); D(0) = DOSFALSE; return 0; }

/* ------------------------------------------------------------------ */
/* Assigns and path mapping                                            */

typedef struct { char name[32]; char *host; } assign_t;
static assign_t assigns[64];
static int nassigns;

void dos_add_assign(const char *name, const char *hostpath)
{
    char buf[PATH_MAX];
    const char *p = realpath(hostpath, buf) ? buf : hostpath;
    for (int i = 0; i < nassigns; i++) {
        if (!strcasecmp(assigns[i].name, name)) {
            free(assigns[i].host);
            assigns[i].host = strdup(p);
            return;
        }
    }
    if (nassigns == 64) return;
    snprintf(assigns[nassigns].name, sizeof assigns[nassigns].name, "%s", name);
    assigns[nassigns].host = strdup(p);
    nassigns++;
}

static const char *assign_lookup(const char *name)
{
    for (int i = 0; i < nassigns; i++)
        if (!strcasecmp(assigns[i].name, name)) return assigns[i].host;
    return NULL;
}

/* Append one component to a host path, matching case-insensitively when
 * the exact name does not exist. */
static void path_push(char *path, const char *comp)
{
    size_t n = strlen(path);
    if (n == 0 || path[n - 1] != '/') strcat(path, "/");
    n = strlen(path);
    strcat(path, comp);
    struct stat st;
    if (lstat(path, &st) == 0) return;
    path[n] = 0;
    DIR *d = opendir(n > 1 ? path : "/");
    int found = 0;
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!strcasecmp(e->d_name, comp)) { strcat(path, e->d_name); found = 1; break; }
        }
        closedir(d);
    }
    if (!found) strcat(path, comp);
}

static void path_pop(char *path)
{
    char *s = strrchr(path, '/');
    if (!s) return;
    if (s == path) path[1] = 0;
    else *s = 0;
}

static const char *sys_root(void) { const char *s = assign_lookup("SYS"); return s ? s : "/"; }

/* Map an Amiga path, relative to the host directory 'base', to a host path.
 * Returns malloc'd string or NULL (IoErr set). */
static char *amiga_to_host(const char *apath, const char *base)
{
    char out[PATH_MAX * 2];
    const char *rest = apath;
    const char *colon = strchr(apath, ':');
    if (colon) {
        char vol[64];
        size_t vl = (size_t)(colon - apath);
        if (vl >= sizeof vol) { dos_ioerr_set(ERROR_DEVICE_NOT_MOUNTED); return NULL; }
        memcpy(vol, apath, vl);
        vol[vl] = 0;
        const char *h;
        if (vl == 0) {
            /* ":" = root of the current volume: the assign that holds base */
            h = NULL;
            size_t best = 0;
            for (int i = 0; i < nassigns; i++) {
                size_t l = strlen(assigns[i].host);
                if (l > best && !strncmp(base, assigns[i].host, l) && (base[l] == '/' || !base[l])) {
                    best = l;
                    h = assigns[i].host;
                }
            }
            if (!h) h = sys_root();
        } else {
            h = assign_lookup(vol);
            if (!h) { dos_ioerr_set(ERROR_DEVICE_NOT_MOUNTED); return NULL; }
        }
        snprintf(out, sizeof out, "%s", h);
        rest = colon + 1;
    } else {
        snprintf(out, sizeof out, "%s", base);
    }
    /* components: an empty component means "parent" */
    while (*rest) {
        const char *sl = strchr(rest, '/');
        size_t n = sl ? (size_t)(sl - rest) : strlen(rest);
        if (n == 0) path_pop(out);
        else {
            char comp[NAME_MAX + 1];
            if (n > NAME_MAX) n = NAME_MAX;
            memcpy(comp, rest, n);
            comp[n] = 0;
            if (strlen(out) + n + 2 >= PATH_MAX) { dos_ioerr_set(ERROR_LINE_TOO_LONG); return NULL; }
            path_push(out, comp);
        }
        if (!sl) break;
        rest = sl + 1;
    }
    /* Disk.info at the root of SYS: or RAM:, when the directory has none */
    const char *sl = strrchr(out, '/');
    if (sl && !strcasecmp(sl + 1, "Disk.info") && access(out, F_OK) != 0) {
        const char *sys = assign_lookup("SYS"), *ram = assign_lookup("RAM");
        size_t dl = (size_t)(sl - out);
        int isram = ram && strlen(ram) == dl && !strncmp(out, ram, dl);
        int issys = sys && strlen(sys) == dl && !strncmp(out, sys, dl);
        const char *vi = isram || issys ? icon_volume_path(isram) : NULL;
        if (vi) return strdup(vi);
    }
    return strdup(out);
}

/* Host path back to an Amiga path, using the most specific assign. */
static int sys_on_disk;                    /* booted from a disk: SYS: is there, the host directory is Work: */

static void host_to_amiga(const char *host, char *out, size_t max)
{
    const assign_t *best = NULL;
    size_t bl = 0;
    for (int i = 0; i < nassigns; i++) {
        if (!strcasecmp(assigns[i].name, "PROGDIR") || !strcasecmp(assigns[i].name, "HOST")) continue;
        if (sys_on_disk && !strcasecmp(assigns[i].name, "SYS")) continue;
        size_t l = strlen(assigns[i].host);
        if (l >= bl && !strncmp(host, assigns[i].host, l) && (host[l] == '/' || !host[l] || l == 1)) {
            if (l == bl && best && strcasecmp(best->name, "SYS") == 0) continue;
            best = &assigns[i];
            bl = l;
        }
    }
    if (!best) {
        snprintf(out, max, "HOST:%s", host + 1);
        return;
    }
    const char *rest = host + bl;
    if (*rest == '/') rest++;
    snprintf(out, max, "%s:%s", best->name, rest);
}

/* ------------------------------------------------------------------ */
/* File handles                                                        */

#define MAXF 256
#define BUFSZ 4096

typedef struct {
    int used;
    int rfd, wfd;
    int tty_out, interactive, own, nil;
    uint32_t fh;               /* guest FileHandle */
    uint8_t rbuf[BUFSZ];
    uint32_t rpos, rlen;
    uint8_t wbuf[BUFSZ];
    uint32_t wlen;
    char *path;
    int last_ch;               /* for UnGetC(-1) */
    void *con;                 /* a console window (CON:/RAW:) */
    int idx;                   /* in files[] */
    uint32_t port, arg1;       /* served by a handler: its port and fh_Arg1 */
    uint32_t gbuf;             /* guest buffer for its packets */
    char *aname;               /* the name it was opened with */
    uint32_t opener;           /* the task that opened a console */
    int wrote;                 /* written to (or made new): notifications at Close */
    int con_shared;            /* "*" on a console that outlives the handle */
} hfile_t;

static hfile_t *files[MAXF];
static uint32_t dummy_port;
void dos_packets_init(void);
static uint32_t fh_stdin, fh_stdout, fh_stderr;

static hfile_t *hf_get(uint32_t bptr)
{
    uint32_t a = BADDR(bptr);
    if (!a || !mem_valid(a, 44)) return NULL;
    uint32_t idx = rd32(a + 36) - 1;
    if (idx < MAXF && files[idx] && files[idx]->fh == a) return files[idx];
    /* a handler's file: fh_Arg1 is the handler's own */
    for (int i = 0; i < MAXF; i++) if (files[i] && files[i]->port && files[i]->fh == a) return files[i];
    return NULL;
}

/* handlers loaded from disk (dos_handler.inc) */
static int32_t hd_read_raw(hfile_t *h, uint8_t *dst, uint32_t n);
static void hd_write_host(hfile_t *h, const uint8_t *p, size_t n);
static void hd_close(hfile_t *h);
static uint32_t hd_parent_lock(const char *aname);
static void any_unlock(uint32_t l);
static uint32_t hd_duplock(uint32_t lock);
static uint32_t hd_lock_port(uint32_t lock);
static uint32_t hd_lock_name_of(const char *aname, uint32_t *port);
static int hd_examine_in(uint32_t port, uint32_t dir, const char *name, uint32_t fib);

static uint32_t hf_new(int rfd, int wfd, int own, const char *path)
{
    int i;
    for (i = 0; i < MAXF; i++) if (!files[i]) break;
    if (i == MAXF) return 0;
    hfile_t *h = calloc(1, sizeof *h);
    h->used = 1;
    h->rfd = rfd;
    h->wfd = wfd;
    h->own = own;
    h->last_ch = -1;
    h->idx = i;
    h->path = path ? strdup(path) : NULL;
    h->interactive = (rfd >= 0 && isatty(rfd)) || (wfd >= 0 && isatty(wfd));
    h->tty_out = wfd >= 0 && isatty(wfd);
    uint32_t fh = mem_alloc(44, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(fh + 4, h->interactive ? DOSTRUE : 0);    /* fh_Port: interactive flag */
    wr32(fh + 8, dummy_port);                      /* fh_Type: handler port */
    wr32(fh + 36, (uint32_t)i + 1);                /* fh_Args: our handle */
    h->fh = fh;
    files[i] = h;
    return MKBADDR(fh);
}

/* Write raw bytes to the host, converting Amiga console output (ISO-8859-1,
 * CSI = $9B) for a UTF-8 ANSI terminal. */
static void host_write(hfile_t *h, const uint8_t *p, size_t n)
{
    if (h->con) { con_write(h->con, p, n); return; }
    if (h->port) { hd_write_host(h, p, n); return; }
    if (h->wfd < 0) return;
    h->wrote = 1;
    if (!h->tty_out) {
        while (n) {
            ssize_t w = write(h->wfd, p, n);
            if (w <= 0) return;
            p += w; n -= (size_t)w;
        }
        return;
    }
    uint8_t out[BUFSZ * 3];
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t ch = p[i];
        if (o > sizeof out - 4) {
            if (write(h->wfd, out, o) < 0) return;
            o = 0;
        }
        if (ch == 0x9B) { out[o++] = 0x1B; out[o++] = '['; }
        else if (ch < 0x80) out[o++] = ch;
        else if (ch < 0xA0) { /* C1 controls: drop */ }
        else { out[o++] = 0xC0 | (ch >> 6); out[o++] = 0x80 | (ch & 0x3F); }
    }
    if (o && write(h->wfd, out, o) < 0) return;
}

static void hf_flush(hfile_t *h)
{
    if (h->wlen) {
        host_write(h, h->wbuf, h->wlen);
        h->wlen = 0;
    }
}

void dos_flush_all(void)
{
    for (int i = 0; i < MAXF; i++) if (files[i]) hf_flush(files[i]);
}

static void hf_putc(hfile_t *h, int ch)
{
    h->wbuf[h->wlen++] = (uint8_t)ch;
    if (h->wlen == BUFSZ || (h->interactive && ch == '\n')) hf_flush(h);
}

/* Unbuffered read: whatever is buffered first, then one host read for an
 * interactive handle (a line), or until 'n' bytes / EOF for a file. */
static int32_t hf_read(hfile_t *h, uint8_t *dst, uint32_t n)
{
    if (h->con) {
        hf_flush(h);
        if (h->rpos < h->rlen) {
            uint32_t k = h->rlen - h->rpos;
            if (k > n) k = n;
            memcpy(dst, h->rbuf + h->rpos, k);
            h->rpos += k;
            return (int32_t)k;
        }
        return con_read(h->con, dst, (int)n);
    }
    if (h->port) {
        hf_flush(h);
        uint32_t got = 0;
        if (h->rpos < h->rlen) {
            uint32_t k = h->rlen - h->rpos;
            if (k > n) k = n;
            memcpy(dst, h->rbuf + h->rpos, k);
            h->rpos += k;
            got = k;
            if (h->interactive || got == n) return (int32_t)got;
        }
        int32_t r = hd_read_raw(h, dst + got, n - got);
        return r < 0 ? (got ? (int32_t)got : -1) : (int32_t)(got + (uint32_t)r);
    }
    if (h->rfd < 0) return h->nil ? 0 : -1;
    if (h->interactive) dos_flush_all();
    uint32_t got = 0;
    if (h->rpos < h->rlen) {
        uint32_t k = h->rlen - h->rpos;
        if (k > n) k = n;
        memcpy(dst, h->rbuf + h->rpos, k);
        h->rpos += k;
        got = k;
        if (h->interactive) return (int32_t)got;
    }
    while (got < n) {
        ssize_t r = read(h->rfd, dst + got, n - got);
        if (r < 0) { if (errno == EINTR) { if (got) break; continue; } return got ? (int32_t)got : -1; }
        if (r == 0) break;
        got += (uint32_t)r;
        if (h->interactive) break;
    }
    return (int32_t)got;
}

static int hf_getc(hfile_t *h)
{
    if (h->rpos >= h->rlen && h->con) {
        hf_flush(h);
        int r = con_read(h->con, h->rbuf, BUFSZ);
        if (r <= 0) return -1;
        h->rpos = 0;
        h->rlen = (uint32_t)r;
    }
    if (h->rpos >= h->rlen && h->port) {
        hf_flush(h);
        int32_t r = hd_read_raw(h, h->rbuf, BUFSZ);
        if (r <= 0) return -1;
        h->rpos = 0;
        h->rlen = (uint32_t)r;
    }
    if (h->rpos >= h->rlen) {
        if (h->rfd < 0) return -1;
        if (h->interactive) dos_flush_all();
        ssize_t r;
        do r = read(h->rfd, h->rbuf, BUFSZ); while (r < 0 && errno == EINTR);
        if (r <= 0) return -1;
        h->rpos = 0;
        h->rlen = (uint32_t)r;
    }
    return h->last_ch = h->rbuf[h->rpos++];
}

static void notify_changed(const char *hostpath);

static void hf_close(hfile_t *h)
{
    hf_flush(h);
    if (h->wrote && h->path && !h->port) notify_changed(h->path);
    if (h->con && !h->con_shared) con_close(h->con);
    h->con = NULL;
    if (h->own) {
        if (h->rfd >= 0) close(h->rfd);
        if (h->wfd >= 0 && h->wfd != h->rfd) close(h->wfd);
    }
    if (h->port || h->gbuf) hd_close(h);
    uint32_t idx = (uint32_t)h->idx;
    mem_free(h->fh, 44);
    files[idx] = NULL;
    free(h->path);
    free(h);
}

/* ------------------------------------------------------------------ */
/* Locks                                                               */

#define MAXL 1024

typedef struct {
    char *path;
    int access;
    uint32_t fl;
    DIR *dir;              /* Examine/ExNext state */
    char **ents;           /* ExAll snapshot */
    int nents;
} hlock_t;

static hlock_t *locks[MAXL];

static hlock_t *lk_get(uint32_t bptr)
{
    uint32_t a = BADDR(bptr);
    if (!a || !mem_valid(a, 20)) return NULL;
    uint32_t idx = rd32(a + 4) - 1;
    if (idx >= MAXL || !locks[idx] || locks[idx]->fl != a) return NULL;
    return locks[idx];
}

/* Host directory a lock BPTR stands for (0 = SYS:) */
static const char *lk_path(uint32_t bptr)
{
    if (!bptr) return sys_root();
    hlock_t *l = lk_get(bptr);
    return l ? l->path : sys_root();
}

static uint32_t lk_new(const char *path, int access)
{
    int i;
    for (i = 0; i < MAXL; i++) if (!locks[i]) break;
    if (i == MAXL) { dos_ioerr_set(ERROR_NO_FREE_STORE); return 0; }
    hlock_t *l = calloc(1, sizeof *l);
    l->path = strdup(path);
    l->access = access;
    uint32_t fl = mem_alloc(20, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(fl + 4, (uint32_t)i + 1);
    wr32(fl + 8, (uint32_t)access);
    wr32(fl + 12, dummy_port);
    l->fl = fl;
    locks[i] = l;
    return MKBADDR(fl);
}

static void lk_free_snapshot(hlock_t *l)
{
    for (int i = 0; i < l->nents; i++) free(l->ents[i]);
    free(l->ents);
    l->ents = NULL;
    l->nents = 0;
}

static void lk_free(uint32_t bptr)
{
    hlock_t *l = lk_get(bptr);
    if (!l) return;
    uint32_t idx = rd32(l->fl + 4) - 1;
    if (l->dir) closedir(l->dir);
    lk_free_snapshot(l);
    mem_free(l->fl, 20);
    free(l->path);
    free(l);
    locks[idx] = NULL;
}

static const char *cur_dir_host(void)
{
    return lk_path(rd32(cur_proc() + PR_CURRENTDIR));
}

/* Resolve a guest C-string path relative to the current directory. */
static char *resolve(uint32_t name)
{
    char *a = host_str(name);
    char *h = amiga_to_host(a, cur_dir_host());
    free(a);
    return h;
}

/* ------------------------------------------------------------------ */
/* Date conversion                                                     */

#define AMIGA_EPOCH 252460800L    /* 1978-01-01 00:00:00 UTC */

static void unix_to_ds(time_t t, uint32_t *days, uint32_t *mins, uint32_t *ticks, long usec)
{
    long local = (long)t + host_gmtoff(t) - AMIGA_EPOCH;
    if (local < 0) local = 0;
    *days = (uint32_t)(local / 86400);
    *mins = (uint32_t)((local % 86400) / 60);
    *ticks = (uint32_t)((local % 60) * 50 + usec / 20000);
}

static time_t ds_to_unix(uint32_t days, uint32_t mins, uint32_t ticks)
{
    time_t local = AMIGA_EPOCH + (time_t)days * 86400 + (time_t)mins * 60 + ticks / 50;
    return local - host_gmtoff(local);
}

static void write_ds(uint32_t ds, time_t t, long usec)
{
    uint32_t d, m, k;
    unix_to_ds(t, &d, &m, &k, usec);
    wr32(ds, d); wr32(ds + 4, m); wr32(ds + 8, k);
}

/* ------------------------------------------------------------------ */
/* FileInfoBlock                                                       */

/* the protection bits: R and W from the host's permissions, the others
 * (D, and H S P A) kept with the file (host_prot_get) */
static uint32_t prot_bits(const char *path, mode_t m)
{
    uint32_t p = 0;   /* Amiga RWED bits are "set = forbidden" */
    if (path && host_prot_get(path, &p)) p &= ~((1u << 3) | (1u << 2));
    if (!(m & S_IRUSR)) p |= 1u << 3;
    if (!(m & S_IWUSR)) p |= (1u << 2) | (1u << 0);
    return p;
}

static int is_volume_root(const char *path)
{
    for (int i = 0; i < nassigns; i++) if (!strcmp(assigns[i].host, path)) return 1;
    return 0;
}

static void fill_fib(uint32_t fib, const char *path, const char *name, const struct stat *st)
{
    memset(H(fib), 0, 260);
    int dir = S_ISDIR(st->st_mode);
    int32_t type = dir ? (is_volume_root(path) ? 1 : 2) : -3;
    wr32(fib + 0, (uint32_t)st->st_ino);
    wr32(fib + 4, (uint32_t)type);
    char nm[108];
    if (type == 1) {
        /* a volume root reports the volume name */
        const char *v = "SYS";
        for (int i = 0; i < nassigns; i++) if (!strcmp(assigns[i].host, path)) { v = assigns[i].name; break; }
        snprintf(nm, sizeof nm, "%s", v);
    } else {
        snprintf(nm, sizeof nm, "%s", name);
    }
    guest_strncpy(fib + 8, nm, 108);
    wr32(fib + 116, prot_bits(path, st->st_mode));
    wr32(fib + 120, (uint32_t)type);
    wr32(fib + 124, dir ? 0 : (uint32_t)st->st_size);
    wr32(fib + 128, dir ? 0 : (uint32_t)((st->st_size + 511) / 512));
    write_ds(fib + 132, st->st_mtime, 0);
}

static const char *base_name(const char *p)
{
    const char *s = strrchr(p, '/');
    return s && s[1] ? s + 1 : p;
}

/* ------------------------------------------------------------------ */
/* Open / Close / Read / Write / Seek                                  */

static int nmounts;
static uint32_t hd_open_name(const char *aname, int mode, int *handled);
static int32_t hd_write_guest(hfile_t *h, uint32_t src, uint32_t n);
static void hd_unread(hfile_t *h);
static int32_t hd_seek(hfile_t *h, int32_t off, int32_t mode);
static uint32_t hd_lock_port(uint32_t lock);
static uint32_t hd_duplock(uint32_t lock);
static int32_t hd_pkt(uint32_t port, uint32_t type, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, int32_t *res2);
static int32_t hd_pkt5(uint32_t port, uint32_t type, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5, int32_t *res2);
static int hd_assign_lock(const char *name, uint32_t lock);
static void hd_unassign(const char *name);
static int32_t builtin_mount(const char *args, uint32_t out);
static int hd_Lock(cpu_t *c), hd_UnLock(cpu_t *c), hd_DupLock(cpu_t *c), hd_ParentDir(cpu_t *c), hd_SameLock(cpu_t *c),
    hd_Examine(cpu_t *c), hd_ExNext(cpu_t *c), hd_ExAll(cpu_t *c), hd_ExAllEnd(cpu_t *c), hd_Info(cpu_t *c),
    hd_NameFromLock(cpu_t *c), hd_NameFromFH(cpu_t *c, hfile_t *h), hd_ExamineFH(cpu_t *c, hfile_t *h),
    hd_fh_call(cpu_t *c, hfile_t *h, uint32_t action, uint32_t a2, uint32_t a3), hd_OpenFromLock(cpu_t *c),
    hd_CreateDir(cpu_t *c), hd_DeleteFile(cpu_t *c), hd_Rename(cpu_t *c), hd_SetProtection(cpu_t *c),
    hd_SetComment(cpu_t *c), hd_SetFileDate(cpu_t *c), hd_IsFileSystem(cpu_t *c);
#define ACTION_COPY_DIR_FH 1030
#define ACTION_PARENT_FH 1031
#define ACTION_SCREEN_MODE 994
#define ACTION_WAIT_CHAR 20
#define ACTION_SET_FILE_SIZE 1022

static uint32_t open_special(const char *name, int mode)
{
    if (!strcasecmp(name, "NIL:")) {
        int fd = open("/dev/null", O_RDWR);
        uint32_t b = hf_new(fd, fd, 1, NULL);
        hfile_t *h = hf_get(b);
        if (h) { h->nil = 1; wr32(h->fh + 8, 0); }
        return b;
    }
    if (!strncasecmp(name, "CON:", 4) || !strncasecmp(name, "RAW:", 4)) {   /* a console window, if possible */
        const char *mode_env = getenv("AMI68X_CONSOLE");
        void *con = mode_env && !strcasecmp(mode_env, "terminal") ? NULL : con_open(name + 4, !strncasecmp(name, "RAW:", 4));
        if (con) {
            uint32_t b = hf_new(-1, -1, 0, NULL);
            hfile_t *h = hf_get(b);
            if (h) { h->con = con; h->interactive = 1; h->opener = g_this_task; wr32(h->fh + 4, DOSTRUE); }
            return b;
        }
    }
    if (!strcmp(name, "*") || !strcasecmp(name, "CONSOLE:")) {
        uint32_t pr = cur_proc();
        void *con = rd8(pr + LN_TYPE) == NT_PROCESS ? con_of_port(rd32(pr + PR_CONSOLETASK)) : NULL;
        if (con) {                                 /* pr_ConsoleTask: a console on a program's window */
            uint32_t b = hf_new(-1, -1, 0, NULL);
            hfile_t *h = hf_get(b);
            if (h) {
                h->con = con; h->con_shared = 1; h->interactive = 1; h->opener = g_this_task;
                wr32(h->fh + 4, DOSTRUE); wr32(h->fh + 8, rd32(pr + PR_CONSOLETASK));
            }
            return b;
        }
    }
    if (!strcmp(name, "*") || !strcasecmp(name, "CONSOLE:") ||
        !strncasecmp(name, "CON:", 4) || !strncasecmp(name, "RAW:", 4)) {
        (void)mode;
        int in = dup(0), out = dup(isatty(1) ? 1 : 2);
        return hf_new(in, out, 1, NULL);
    }
    return 0;
}

/* Open an Amiga path; returns a FileHandle BPTR or 0 (IoErr set). */
static uint32_t open_amiga(const char *aname, int mode)
{
    uint32_t sp = open_special(aname, mode);
    if (sp) return sp;
    if (nmounts) {
        int handled;
        uint32_t fh = hd_open_name(aname, mode, &handled);
        if (handled) return fh;
    }
    char *path = amiga_to_host(aname, cur_dir_host());
    if (!path) return 0;
    int fl = mode == MODE_NEWFILE ? O_RDWR | O_CREAT | O_TRUNC :
             mode == MODE_READWRITE ? O_RDWR | O_CREAT : O_RDWR;
    int fd = open(path, fl, 0644);
    if (fd < 0 && mode == MODE_OLDFILE && (errno == EACCES || errno == EROFS || errno == EISDIR))
        fd = open(path, O_RDONLY);
    struct stat st;
    if (fd >= 0 && fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) { close(fd); fd = -1; errno = EISDIR; }
    if (fd < 0) { dos_ioerr_set(errno_to_dos(errno)); free(path); return 0; }
    uint32_t fh = hf_new(fd, fd, 1, path);
    free(path);
    if (fh && mode == MODE_NEWFILE) { hfile_t *h = hf_get(fh); if (h) h->wrote = 1; }
    return fh;
}

NATIVE(dos_Open)
{
    char *aname = host_str(D(1));
    D(0) = open_amiga(aname, (int)D(2));
    free(aname);
    return 0;
}

NATIVE(dos_Close)
{
    hfile_t *h = hf_get(D(1));
    if (!h) { D(0) = DOSTRUE; return 0; }
    if (D(1) == fh_stdin || D(1) == fh_stdout || D(1) == fh_stderr) { hf_flush(h); D(0) = DOSTRUE; return 0; }
    hf_close(h);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_Read)
{
    hfile_t *h = hf_get(D(1));
    if (!h) { dos_ioerr_set(ERROR_OBJECT_WRONG_TYPE); D(0) = (uint32_t)-1; return 0; }
    if (!D(3)) { D(0) = 0; return 0; }
    if (!mem_valid(D(2), D(3))) guru(c, "Read() into invalid buffer $%08x (%u bytes)", D(2), D(3));
    int32_t r = hf_read(h, H(D(2)), D(3));
    if (r > 0) {
        for (uint32_t pg = D(2) >> SMC_SHIFT; pg <= (D(2) + (uint32_t)r - 1) >> SMC_SHIFT; pg++)
            if (g_codepage[pg]) { smc_write(D(2), (uint32_t)r); break; }
    }
    if (r < 0) dos_ioerr_set(errno_to_dos(errno));
    D(0) = (uint32_t)r;
    return 0;
}

NATIVE(dos_Write)
{
    hfile_t *h = hf_get(D(1));
    if (!h) { dos_ioerr_set(ERROR_OBJECT_WRONG_TYPE); D(0) = (uint32_t)-1; return 0; }
    if (h->port) {
        hd_unread(h);
        hf_flush(h);
        D(0) = (uint32_t)hd_write_guest(h, D(2), D(3));
        return 0;
    }
    if (h->rpos < h->rlen && h->rfd == h->wfd && !h->interactive) {
        lseek(h->rfd, -(off_t)(h->rlen - h->rpos), SEEK_CUR);
        h->rpos = h->rlen = 0;
    }
    hf_flush(h);
    host_write(h, H(D(2)), D(3));
    D(0) = D(3);
    return 0;
}

NATIVE(dos_Seek)
{
    hfile_t *h = hf_get(D(1));
    if (h && h->port) { D(0) = (uint32_t)hd_seek(h, (int32_t)D(2), (int32_t)D(3)); return 0; }
    if (!h || h->interactive || h->rfd < 0) { dos_ioerr_set(ERROR_SEEK_ERROR); D(0) = (uint32_t)-1; return 0; }
    hf_flush(h);
    off_t cur = lseek(h->rfd, 0, SEEK_CUR) - (off_t)(h->rlen - h->rpos);
    int whence = (int32_t)D(3) == -1 ? SEEK_SET : (int32_t)D(3) == 1 ? SEEK_END : SEEK_CUR;
    off_t target = (int32_t)D(2);
    if (whence == SEEK_CUR) target += cur;
    else if (whence == SEEK_END) target += lseek(h->rfd, 0, SEEK_END);
    h->rpos = h->rlen = 0;
    if (target < 0 || lseek(h->rfd, target, SEEK_SET) < 0) {
        lseek(h->rfd, cur, SEEK_SET);
        dos_ioerr_set(ERROR_SEEK_ERROR);
        D(0) = (uint32_t)-1;
        return 0;
    }
    D(0) = (uint32_t)cur;
    return 0;
}

NATIVE(dos_Input)  { D(0) = rd32(cur_proc() + PR_CIS); return 0; }
NATIVE(dos_Output) { D(0) = rd32(cur_proc() + PR_COS); return 0; }
NATIVE(dos_SelectInput)  { uint32_t o = rd32(cur_proc() + PR_CIS); wr32(cur_proc() + PR_CIS, D(1)); D(0) = o; return 0; }
NATIVE(dos_SelectOutput) { uint32_t o = rd32(cur_proc() + PR_COS); wr32(cur_proc() + PR_COS, D(1)); D(0) = o; return 0; }
NATIVE(dos_SelectError)  { uint32_t o = rd32(cur_proc() + PR_CES); wr32(cur_proc() + PR_CES, D(1)); D(0) = o; return 0; }
NATIVE(dos_IsInteractive) { hfile_t *h = hf_get(D(1)); D(0) = h && h->interactive ? DOSTRUE : 0; return 0; }

NATIVE(dos_FGetC)
{
    hfile_t *h = hf_get(D(1));
    D(0) = h ? (uint32_t)hf_getc(h) : (uint32_t)-1;
    return 0;
}

NATIVE(dos_UnGetC)
{
    hfile_t *h = hf_get(D(1));
    int32_t ch = (int32_t)D(2);
    if (!h) { D(0) = 0; return 0; }
    if (ch == -1) ch = h->last_ch;
    if (ch < 0) { D(0) = 0; return 0; }
    if (h->rpos > 0) h->rbuf[--h->rpos] = (uint8_t)ch;
    else {
        memmove(h->rbuf + 1, h->rbuf, h->rlen < BUFSZ ? h->rlen : BUFSZ - 1);
        h->rbuf[0] = (uint8_t)ch;
        if (h->rlen < BUFSZ) h->rlen++;
    }
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_FPutC)
{
    hfile_t *h = hf_get(D(1));
    if (!h) { D(0) = (uint32_t)-1; return 0; }
    hf_putc(h, (int)(D(2) & 0xFF));
    D(0) = D(2) & 0xFF;
    return 0;
}

NATIVE(dos_FRead)
{
    hfile_t *h = hf_get(D(1));
    uint32_t bs = D(3), n = D(4), buf = D(2), done = 0;
    if (!h || !bs) { D(0) = 0; return 0; }
    for (; done < n; done++) {
        uint32_t k;
        for (k = 0; k < bs; k++) {
            int ch = hf_getc(h);
            if (ch < 0) break;
            wr8(buf + done * bs + k, ch);
        }
        if (k < bs) break;
    }
    D(0) = done;
    return 0;
}

NATIVE(dos_FWrite)
{
    hfile_t *h = hf_get(D(1));
    uint32_t bs = D(3), n = D(4), buf = D(2);
    if (!h) { D(0) = 0; return 0; }
    for (uint32_t i = 0; i < bs * n; i++) hf_putc(h, rd8(buf + i));
    D(0) = n;
    return 0;
}

NATIVE(dos_FGets)
{
    hfile_t *h = hf_get(D(1));
    uint32_t buf = D(2), len = D(3), i = 0;
    if (!h || len == 0) { D(0) = 0; return 0; }
    while (i + 1 < len) {
        int ch = hf_getc(h);
        if (ch < 0) break;
        wr8(buf + i++, ch);
        if (ch == '\n') break;
    }
    wr8(buf + i, 0);
    D(0) = i ? buf : 0;
    return 0;
}

NATIVE(dos_FPuts)
{
    hfile_t *h = hf_get(D(1));
    if (!h) { D(0) = (uint32_t)-1; return 0; }
    for (uint32_t p = D(2); rd8(p); p++) hf_putc(h, rd8(p));
    D(0) = 0;
    return 0;
}

NATIVE(dos_Flush) { hfile_t *h = hf_get(D(1)); if (h) hf_flush(h); D(0) = DOSTRUE; return 0; }
NATIVE(dos_SetVBuf) { D(0) = 0; return 0; }

NATIVE(dos_PutStr)
{
    hfile_t *h = hf_get(rd32(cur_proc() + PR_COS));
    if (!h) { D(0) = (uint32_t)-1; return 0; }
    for (uint32_t p = D(1); rd8(p); p++) hf_putc(h, rd8(p));
    D(0) = 0;
    return 0;
}

NATIVE(dos_WriteChars)
{
    hfile_t *h = hf_get(rd32(cur_proc() + PR_COS));
    if (!h) { D(0) = (uint32_t)-1; return 0; }
    for (uint32_t i = 0; i < D(2); i++) hf_putc(h, rd8(D(1) + i));
    D(0) = D(2);
    return 0;
}

/* --- formatted output --- */

typedef struct { hfile_t *h; uint32_t count; } pctx_t;
static void put_hf(void *ctx, int ch) { pctx_t *p = ctx; if (p->h) hf_putc(p->h, ch); p->count++; }

static void put_pad(putch_fn put, void *ctx, int n, int ch) { while (n-- > 0) put(ctx, ch); }

uint32_t raw_do_fmt(uint32_t fmt, uint32_t data, putch_fn put, void *ctx)
{
    static const char hex[] = "0123456789ABCDEF";
    for (uint32_t p = fmt; rd8(p); p++) {
        int ch = (int)rd8(p);
        if (ch != '%') { put(ctx, ch); continue; }
        uint32_t start = p;
        p++;
        int left = 0, zero = 0, width = 0, limit = -1, islong = 0;
        if (rd8(p) == '-') { left = 1; p++; }
        if (rd8(p) == '0') { zero = 1; p++; }
        while (isdigit((int)rd8(p))) width = width * 10 + (int)(rd8(p++) - '0');
        if (rd8(p) == '.') {
            p++;
            limit = 0;
            while (isdigit((int)rd8(p))) limit = limit * 10 + (int)(rd8(p++) - '0');
        }
        if (rd8(p) == 'l' || rd8(p) == 'L') { islong = 1; p++; }
        int type = (int)rd8(p);
        char num[40];
        const char *s = num;
        char *str = NULL;
        size_t len;
        int isnum = 1;
        switch (type) {
        case 'd': case 'D': case 'u': case 'U': case 'x': case 'X': {
            uint32_t v;
            if (islong) { v = rd32(data); data += 4; }
            else { v = rd16(data); data += 2; if (type == 'd' || type == 'D' || type == 'u' || type == 'U') v = (uint32_t)(int32_t)(int16_t)v; }
            if (type == 'x' || type == 'X') {
                char tmp[16]; int k = 0;
                do { tmp[k++] = hex[v & 15]; v >>= 4; } while (v);
                for (int j = 0; j < k; j++) num[j] = tmp[k - 1 - j];
                num[k] = 0;
            } else if (type == 'd' || type == 'D') snprintf(num, sizeof num, "%d", (int32_t)v);
            else snprintf(num, sizeof num, "%u", v);
            break;
        }
        case 's': {
            uint32_t a = rd32(data); data += 4;
            str = host_str(a);
            s = str;
            isnum = 0;
            break;
        }
        case 'b': {
            uint32_t b = rd32(data); data += 4;
            str = host_bstr(b);
            s = str;
            isnum = 0;
            break;
        }
        case 'c': {
            uint32_t v;
            if (islong) { v = rd32(data); data += 4; } else { v = rd16(data); data += 2; }
            num[0] = (char)v; num[1] = 0;
            isnum = 0;
            break;
        }
        case '%': put(ctx, '%'); continue;
        case 0: p--; continue;
        default:
            for (uint32_t q = start; q <= p; q++) put(ctx, (int)rd8(q));
            continue;
        }
        len = (type == 'c') ? 1 : strlen(s);
        if (!isnum && limit >= 0 && len > (size_t)limit) len = (size_t)limit;
        int pad = width > (int)len ? width - (int)len : 0;
        if (!left) {
            if (zero && isnum && s[0] == '-') { put(ctx, '-'); s++; len--; put_pad(put, ctx, pad, '0'); }
            else put_pad(put, ctx, pad, zero && isnum ? '0' : ' ');
        }
        for (size_t i = 0; i < len; i++) put(ctx, (unsigned char)s[i]);
        if (left) put_pad(put, ctx, pad, ' ');
        free(str);
    }
    return data;
}

NATIVE(dos_VFPrintf)
{
    pctx_t p = { hf_get(D(1)), 0 };
    if (!p.h) { D(0) = (uint32_t)-1; return 0; }
    raw_do_fmt(D(2), D(3), put_hf, &p);
    D(0) = p.count;
    return 0;
}

NATIVE(dos_VPrintf)
{
    pctx_t p = { hf_get(rd32(cur_proc() + PR_COS)), 0 };
    if (!p.h) { D(0) = (uint32_t)-1; return 0; }
    raw_do_fmt(D(1), D(2), put_hf, &p);
    D(0) = p.count;
    return 0;
}

/* BCPL-style VFWritef: %S string, %N decimal, %C char, %X/%O hex/octal, %U unsigned */
NATIVE(dos_VFWritef)
{
    hfile_t *h = hf_get(D(1));
    uint32_t data = D(3);
    if (!h) { D(0) = (uint32_t)-1; return 0; }
    for (uint32_t p = D(2); rd8(p); p++) {
        int ch = (int)rd8(p);
        if (ch != '%') { hf_putc(h, ch); continue; }
        int t = toupper((int)rd8(++p));
        if (!t) break;
        int width = 0;
        if (t == 'T' || t == 'I' || t == 'X' || t == 'O' || t == 'U') {
            int nx = (int)rd8(p + 1);
            if (isdigit(nx)) { width = nx - '0'; p++; }
            else if (isalpha(nx)) { width = toupper(nx) - 'A' + 10; p++; }
        }
        char buf[64];
        switch (t) {
        case 'S': { char *s = host_str(rd32(data)); data += 4; for (char *q = s; *q; q++) hf_putc(h, *q); free(s); continue; }
        case 'C': hf_putc(h, (int)(rd32(data) & 0xFF)); data += 4; continue;
        case 'N': case 'I': snprintf(buf, sizeof buf, "%*d", width, (int32_t)rd32(data)); data += 4; break;
        case 'U': snprintf(buf, sizeof buf, "%*u", width, rd32(data)); data += 4; break;
        case 'X': snprintf(buf, sizeof buf, "%0*X", width, rd32(data)); data += 4; break;
        case 'O': snprintf(buf, sizeof buf, "%0*o", width, rd32(data)); data += 4; break;
        case '$': data += 4; continue;
        default: hf_putc(h, t); continue;
        }
        for (char *q = buf; *q; q++) hf_putc(h, *q);
    }
    D(0) = 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Locks and directories                                               */

NATIVE(dos_Lock)
{
    if (nmounts && hd_Lock(c)) return 0;
    char *path = resolve(D(1));
    if (!path) { D(0) = 0; return 0; }
    struct stat st;
    if (stat(path, &st) != 0) { dos_ioerr_set(errno_to_dos(errno)); free(path); D(0) = 0; return 0; }
    D(0) = lk_new(path, (int32_t)D(2) == EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK);
    free(path);
    return 0;
}

NATIVE(dos_UnLock) { if (nmounts && hd_UnLock(c)) return 0; lk_free(D(1)); return 0; }

/* --- helpers for asl.library --- */
char *dos_to_host(const char *apath) { return amiga_to_host(apath, cur_dir_host()); }
void dos_to_amiga(const char *host, char *out, size_t max) { host_to_amiga(host, out, max); }
uint32_t dos_lock_host(const char *host) { return lk_new(host, SHARED_LOCK); }
void dos_unlock(uint32_t bptr) { any_unlock(bptr); }
int dos_assign_get(int i, const char **name, const char **host)
{
    if (i < 0 || i >= nassigns) return 0;
    *name = assigns[i].name;
    *host = assigns[i].host;
    return 1;
}

NATIVE(dos_Inhibit) { D(0) = DOSTRUE; return 0; }   /* no disk changes to hold off */

NATIVE(dos_DupLock)
{
    if (nmounts && hd_DupLock(c)) return 0;
    if (!D(1)) { D(0) = lk_new(sys_root(), SHARED_LOCK); return 0; }
    hlock_t *l = lk_get(D(1));
    D(0) = l ? lk_new(l->path, SHARED_LOCK) : 0;
    return 0;
}

NATIVE(dos_CurrentDir)
{
    uint32_t old = rd32(cur_proc() + PR_CURRENTDIR);
    wr32(cur_proc() + PR_CURRENTDIR, D(1));
    D(0) = old;
    return 0;
}

NATIVE(dos_ParentDir)
{
    if (nmounts && hd_ParentDir(c)) return 0;
    const char *p = lk_path(D(1));
    if (is_volume_root(p) || !strcmp(p, "/")) { dos_ioerr_set(0); D(0) = 0; return 0; }
    char buf[PATH_MAX];
    snprintf(buf, sizeof buf, "%s", p);
    path_pop(buf);
    D(0) = lk_new(buf, SHARED_LOCK);
    return 0;
}

NATIVE(dos_SameLock)
{
    if (nmounts && hd_SameLock(c)) return 0;
    const char *a = lk_path(D(1)), *b = lk_path(D(2));
    D(0) = !strcmp(a, b) ? 0 : (uint32_t)-1;   /* LOCK_SAME / LOCK_DIFFERENT */
    return 0;
}

NATIVE(dos_Examine)
{
    if (nmounts && hd_Examine(c)) return 0;
    hlock_t *l = lk_get(D(1));
    const char *path = l ? l->path : sys_root();
    struct stat st;
    if (stat(path, &st) != 0) return fail(c, errno_to_dos(errno));
    fill_fib(D(2), path, base_name(path), &st);
    if (l) {
        if (l->dir) closedir(l->dir);
        l->dir = S_ISDIR(st.st_mode) ? opendir(path) : NULL;
    }
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_ExNext)
{
    if (nmounts && hd_ExNext(c)) return 0;
    hlock_t *l = lk_get(D(1));
    if (!l || !l->dir) return fail(c, ERROR_NO_MORE_ENTRIES);
    struct dirent *e;
    while ((e = readdir(l->dir))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char full[PATH_MAX];
        snprintf(full, sizeof full, "%s/%s", l->path, e->d_name);
        struct stat st;
        if (stat(full, &st) != 0 && lstat(full, &st) != 0) continue;
        fill_fib(D(2), full, e->d_name, &st);
        D(0) = DOSTRUE;
        return 0;
    }
    closedir(l->dir);
    l->dir = NULL;
    return fail(c, ERROR_NO_MORE_ENTRIES);
}

NATIVE(dos_ExamineFH)
{
    hfile_t *h = hf_get(D(1));
    if (hd_ExamineFH(c, h)) return 0;
    struct stat st;
    if (!h || h->rfd < 0 || fstat(h->rfd, &st) != 0) return fail(c, ERROR_OBJECT_WRONG_TYPE);
    fill_fib(D(2), h->path ? h->path : "", h->path ? base_name(h->path) : "*", &st);
    D(0) = DOSTRUE;
    return 0;
}

static int cmpstr(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }

/* ExAll(lock, buffer, size, type, control) */
NATIVE(dos_ExAll)
{
    if (nmounts && hd_ExAll(c)) return 0;
    hlock_t *l = lk_get(D(1));
    uint32_t buf = D(2), size = D(3), type = D(4), eac = D(5);
    if (!l) return fail(c, ERROR_INVALID_LOCK);
    if (type < 1 || type > 7) return fail(c, ERROR_BAD_NUMBER);
    uint32_t key = rd32(eac + 4);
    if (key == 0) {
        lk_free_snapshot(l);
        DIR *d = opendir(l->path);
        if (!d) return fail(c, ERROR_OBJECT_WRONG_TYPE);
        struct dirent *e;
        int cap = 0;
        while ((e = readdir(d))) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (l->nents == cap) { cap = cap ? cap * 2 : 64; l->ents = realloc(l->ents, cap * sizeof(char *)); }
            l->ents[l->nents++] = strdup(e->d_name);
        }
        closedir(d);
        qsort(l->ents, l->nents, sizeof(char *), cmpstr);
    }
    static const uint32_t esize[8] = { 0, 8, 12, 16, 20, 32, 36, 40 };
    uint32_t matchstr = rd32(eac + 8);
    char *pat = matchstr ? host_str(matchstr) : NULL;
    uint32_t pos = buf, prev = 0, count = 0;
    uint32_t i = key;
    for (; i < (uint32_t)l->nents; i++) {
        const char *nm = l->ents[i];
        if (pat) {
            extern int amiga_match(const char *pat, const char *s, int nocase);
            if (!amiga_match(pat, nm, 1)) continue;
        }
        uint32_t need = esize[type] + (uint32_t)strlen(nm) + 2;
        need = (need + 3) & ~3u;
        if (pos + need > buf + size) break;
        char full[PATH_MAX];
        snprintf(full, sizeof full, "%s/%s", l->path, nm);
        struct stat st;
        if (stat(full, &st) != 0 && lstat(full, &st) != 0) continue;
        memset(H(pos), 0, need);
        uint32_t name = pos + esize[type];
        guest_strncpy(name, nm, (uint32_t)strlen(nm) + 1);
        wr32(pos + 4, name);
        if (type >= 2) wr32(pos + 8, S_ISDIR(st.st_mode) ? 2 : (uint32_t)-3);
        if (type >= 3) wr32(pos + 12, S_ISDIR(st.st_mode) ? 0 : (uint32_t)st.st_size);
        if (type >= 4) wr32(pos + 16, prot_bits(full, st.st_mode));
        if (type >= 5) write_ds(pos + 20, st.st_mtime, 0);
        if (type >= 6) wr32(pos + 32, name + (uint32_t)strlen(nm));   /* empty comment */
        if (prev) wr32(prev, pos);
        prev = pos;
        pos += need;
        count++;
    }
    free(pat);
    wr32(eac, count);
    wr32(eac + 4, i);
    if (i >= (uint32_t)l->nents) {
        lk_free_snapshot(l);
        dos_ioerr_set(ERROR_NO_MORE_ENTRIES);
        D(0) = DOSFALSE;
    } else {
        D(0) = DOSTRUE;
    }
    return 0;
}

NATIVE(dos_ExAllEnd) { if (nmounts && hd_ExAllEnd(c)) return 0; hlock_t *l = lk_get(D(1)); if (l) lk_free_snapshot(l); return 0; }

NATIVE(dos_Info)
{
    if (nmounts && hd_Info(c)) return 0;
    struct statvfs sv;
    const char *p = lk_path(D(1));
    uint32_t id = D(2);
    memset(H(id), 0, 36);
    if (statvfs(p, &sv) == 0) {
        uint64_t total = (uint64_t)sv.f_blocks * sv.f_frsize / 512, freeb = (uint64_t)sv.f_bavail * sv.f_frsize / 512;
        if (total > 0x7FFFFFFF) { freeb = freeb * 0x7FFFFFFF / total; total = 0x7FFFFFFF; }
        wr32(id + 12, (uint32_t)total);
        wr32(id + 16, (uint32_t)(total - freeb));
    }
    wr32(id + 8, 82);            /* ID_VALIDATED */
    wr32(id + 20, 512);
    wr32(id + 24, 0x444F5300);   /* ID_DOS_DISK */
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_NameFromLock)
{
    if (nmounts && hd_NameFromLock(c)) return 0;
    char out[PATH_MAX];
    host_to_amiga(lk_path(D(1)), out, sizeof out);
    if (strlen(out) + 1 > D(3)) return fail(c, 303);   /* ERROR_LINE_TOO_LONG-ish: buffer overflow */
    guest_strncpy(D(2), out, D(3));
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_NameFromFH)
{
    hfile_t *h = hf_get(D(1));
    if (hd_NameFromFH(c, h)) return 0;
    char out[PATH_MAX];
    if (!h || !h->path) { snprintf(out, sizeof out, "CONSOLE:"); }
    else host_to_amiga(h->path, out, sizeof out);
    guest_strncpy(D(2), out, D(3));
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_DupLockFromFH)
{
    hfile_t *h = hf_get(D(1));
    if (hd_fh_call(c, h, ACTION_COPY_DIR_FH, 0, 0)) return 0;
    D(0) = h && h->path ? lk_new(h->path, SHARED_LOCK) : 0;
    return 0;
}

NATIVE(dos_ParentOfFH)
{
    hfile_t *h = hf_get(D(1));
    if (hd_fh_call(c, h, ACTION_PARENT_FH, 0, 0)) return 0;
    if (!h || !h->path) { D(0) = 0; return 0; }
    char buf[PATH_MAX];
    snprintf(buf, sizeof buf, "%s", h->path);
    path_pop(buf);
    D(0) = lk_new(buf, SHARED_LOCK);
    return 0;
}

NATIVE(dos_OpenFromLock)
{
    if (nmounts && hd_OpenFromLock(c)) return 0;
    hlock_t *l = lk_get(D(1));
    if (!l) { D(0) = 0; return 0; }
    int fd = open(l->path, O_RDWR);
    if (fd < 0) fd = open(l->path, O_RDONLY);
    if (fd < 0) { dos_ioerr_set(errno_to_dos(errno)); D(0) = 0; return 0; }
    D(0) = hf_new(fd, fd, 1, l->path);
    if (D(0)) lk_free(D(1));
    return 0;
}

NATIVE(dos_CreateDir)
{
    if (nmounts && hd_CreateDir(c)) return 0;
    char *path = resolve(D(1));
    if (!path) { D(0) = 0; return 0; }
    if (mkdir(path, 0755) != 0) { dos_ioerr_set(errno_to_dos(errno)); free(path); D(0) = 0; return 0; }
    D(0) = lk_new(path, EXCLUSIVE_LOCK);
    free(path);
    return 0;
}

NATIVE(dos_DeleteFile)
{
    if (nmounts && hd_DeleteFile(c)) return 0;
    char *path = resolve(D(1));
    if (!path) { D(0) = 0; return 0; }
    struct stat st;
    uint32_t pb;
    if (host_prot_get(path, &pb) && (pb & 1)) { dos_ioerr_set(ERROR_DELETE_PROTECTED); free(path); D(0) = 0; return 0; }
    int r = lstat(path, &st) == 0 && S_ISDIR(st.st_mode) ? rmdir(path) : unlink(path);
    if (r != 0) { dos_ioerr_set(errno_to_dos(errno)); free(path); D(0) = 0; return 0; }
    notify_changed(path);
    free(path);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_Rename)
{
    if (nmounts && hd_Rename(c)) return 0;
    char *from = resolve(D(1)), *to = resolve(D(2));
    int ok = from && to && rename(from, to) == 0;
    if (!ok && from && to) dos_ioerr_set(errno_to_dos(errno));
    if (ok) { notify_changed(from); notify_changed(to); }
    free(from); free(to);
    D(0) = ok ? DOSTRUE : 0;
    return 0;
}

NATIVE(dos_SetProtection)
{
    if (nmounts && hd_SetProtection(c)) return 0;
    char *path = resolve(D(1));
    struct stat st;
    if (!path || stat(path, &st) != 0) { free(path); return fail(c, ERROR_OBJECT_NOT_FOUND); }
    mode_t m = st.st_mode & 07777;
    if (D(2) & (1u << 3)) m &= ~(mode_t)S_IRUSR; else m |= S_IRUSR;
    if (D(2) & (1u << 2)) m &= ~(mode_t)S_IWUSR; else m |= S_IWUSR;
    chmod(path, m);
    host_prot_set(path, D(2) & ~((1u << 3) | (1u << 2)));   /* D and the others: kept with the file */
    free(path);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_SetComment) { if (nmounts && hd_SetComment(c)) return 0; D(0) = DOSTRUE; return 0; }

NATIVE(dos_SetFileDate)
{
    if (nmounts && hd_SetFileDate(c)) return 0;
    char *path = resolve(D(1));
    uint32_t ds = D(2);
    if (!path) { D(0) = 0; return 0; }
    struct utimbuf ut;
    ut.actime = ut.modtime = ds_to_unix(rd32(ds), rd32(ds + 4), rd32(ds + 8));
    int ok = utime(path, &ut) == 0;
    free(path);
    D(0) = ok ? DOSTRUE : 0;
    return 0;
}

NATIVE(dos_SetFileSize)
{
    hfile_t *h = hf_get(D(1));
    if (h && h->port) { hd_unread(h); hd_fh_call(c, h, ACTION_SET_FILE_SIZE, D(2), D(3)); return 0; }
    if (!h || h->rfd < 0) { D(0) = (uint32_t)-1; return 0; }
    hf_flush(h);
    off_t cur = lseek(h->rfd, 0, SEEK_CUR);
    off_t target = (int32_t)D(2);
    if ((int32_t)D(3) == 0) target += cur;
    else if ((int32_t)D(3) == 1) target += lseek(h->rfd, 0, SEEK_END);
    if (ftruncate(h->rfd, target) != 0) { D(0) = (uint32_t)-1; return 0; }
    lseek(h->rfd, cur, SEEK_SET);
    D(0) = (uint32_t)target;
    return 0;
}

NATIVE(dos_IsFileSystem) { if (nmounts && hd_IsFileSystem(c)) return 0; D(0) = DOSTRUE; return 0; }

/* ------------------------------------------------------------------ */
/* Misc                                                                */

NATIVE(dos_IoErr)    { D(0) = rd32(cur_proc() + PR_RESULT2); return 0; }
NATIVE(dos_SetIoErr) { uint32_t o = rd32(cur_proc() + PR_RESULT2); wr32(cur_proc() + PR_RESULT2, D(1)); D(0) = o; return 0; }

NATIVE(dos_DateStamp)
{
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    write_ds(D(1), ts.tv_sec, ts.tv_nsec / 1000);
    D(0) = D(1);
    return 0;
}

NATIVE(dos_Delay)
{
    dos_flush_all();
    exec_sleep_us((uint64_t)D(1) * 20000u);   /* 1/50 s ticks; windows and other tasks keep running */
    return 0;
}

NATIVE(dos_WaitForChar)
{
    hfile_t *h = hf_get(D(1));
    if (h && h->con) { hf_flush(h); D(0) = (h->rpos < h->rlen || con_wait_char(h->con, D(2))) ? DOSTRUE : 0; return 0; }
    if (h && h->port) { if (h->rpos < h->rlen) D(0) = DOSTRUE; else hd_fh_call(c, h, ACTION_WAIT_CHAR, D(2), 0); return 0; }
    if (!h || h->rfd < 0) { D(0) = 0; return 0; }
    if (h->rpos < h->rlen) { D(0) = DOSTRUE; return 0; }
    dos_flush_all();
    fd_set fs;
    FD_ZERO(&fs);
    FD_SET(h->rfd, &fs);
    struct timeval tv = { (time_t)(D(2) / 1000000), (suseconds_t)(D(2) % 1000000) };
    D(0) = select(h->rfd + 1, &fs, NULL, NULL, &tv) > 0 ? DOSTRUE : 0;
    return 0;
}

/* SetMode(fh, 1): a console in raw mode, 0: back to line editing */
NATIVE(dos_SetMode)
{
    hfile_t *h = hf_get(D(1));
    if (h && h->port) { hd_pkt(h->port, ACTION_SCREEN_MODE, D(2), 0, 0, 0, NULL); D(0) = DOSTRUE; return 0; }
    if (h && h->con) con_set_raw(h->con, D(2) != 0);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_CheckSignal)
{
    os_check_break();
    uint32_t t = g_this_task, r = rd32(t + TC_SIGRECVD);
    wr32(t + TC_SIGRECVD, r & ~D(1));
    D(0) = r & D(1);
    return 0;
}

NATIVE(dos_Exit) { os_exit((int)D(1)); }

static const struct { uint32_t code; const char *msg; } errmsgs[] = {
    { 103, "not enough memory available" }, { 114, "bad template" }, { 115, "bad number" },
    { 116, "required argument missing" }, { 117, "value after keyword missing" },
    { 118, "wrong number of arguments" }, { 119, "unmatched quotes" }, { 120, "argument line invalid or too long" },
    { 121, "file is not executable" }, { 122, "invalid resident library" }, { 202, "object is in use" },
    { 203, "object already exists" }, { 204, "directory not found" }, { 205, "object not found" },
    { 206, "invalid window description" }, { 209, "packet request type unknown" }, { 210, "object name invalid" },
    { 211, "invalid object lock" }, { 212, "object is not of required type" }, { 213, "disk not validated" },
    { 214, "disk is write-protected" }, { 215, "rename across devices attempted" },
    { 216, "directory not empty" }, { 217, "too many levels" }, { 218, "device (or volume) is not mounted" },
    { 219, "seek error" }, { 220, "comment is too long" }, { 221, "disk is full" },
    { 222, "object is protected from deletion" }, { 223, "file is write protected" },
    { 224, "file is read protected" }, { 225, "not a valid DOS disk" }, { 226, "no disk in drive" },
    { 232, "no more entries in directory" }, { 233, "object is soft linked" }, { 236, "not implemented" },
    { 303, "buffer overflow" }, { 304, "***Break" }, { 305, "file not executable" }, { 0, 0 }
};

static void fault_text(uint32_t code, char *out, size_t n)
{
    for (int i = 0; errmsgs[i].msg; i++)
        if (errmsgs[i].code == code) { snprintf(out, n, "%s", errmsgs[i].msg); return; }
    snprintf(out, n, "Error %u", code);
}

NATIVE(dos_Fault)
{
    char msg[160], txt[96];
    char *hdr = D(2) ? host_str(D(2)) : NULL;
    fault_text(D(1), txt, sizeof txt);
    if (hdr && *hdr) snprintf(msg, sizeof msg, "%s: %s", hdr, txt); else snprintf(msg, sizeof msg, "%s", txt);
    free(hdr);
    guest_strncpy(D(3), msg, D(4));
    D(0) = (uint32_t)strlen(msg) < D(4) ? (uint32_t)strlen(msg) : D(4) - 1;
    return 0;
}

NATIVE(dos_PrintFault)
{
    char txt[96];
    hfile_t *h = hf_get(rd32(cur_proc() + PR_CES));
    if (!h) h = hf_get(rd32(cur_proc() + PR_COS));
    fault_text(D(1), txt, sizeof txt);
    if (h && D(1)) {
        char *hdr = D(2) ? host_str(D(2)) : NULL;
        char msg[256];
        if (hdr && *hdr) snprintf(msg, sizeof msg, "%s: %s\n", hdr, txt); else snprintf(msg, sizeof msg, "%s\n", txt);
        for (char *p = msg; *p; p++) hf_putc(h, *p);
        free(hdr);
    }
    D(0) = D(1) ? DOSTRUE : 0;
    return 0;
}

NATIVE(dos_FilePart)
{
    uint32_t p = D(1), last = p;
    for (uint32_t q = p; rd8(q); q++) if (rd8(q) == '/' || rd8(q) == ':') last = q + 1;
    D(0) = last;
    return 0;
}

NATIVE(dos_PathPart)
{
    uint32_t p = D(1), last = p;
    for (uint32_t q = p; rd8(q); q++) {
        if (rd8(q) == '/') last = q;
        else if (rd8(q) == ':') last = q + 1;
    }
    D(0) = last;
    return 0;
}

NATIVE(dos_AddPart)
{
    char *dir = host_str(D(1)), *file = host_str(D(2));
    char out[PATH_MAX * 2];
    if (strchr(file, ':')) snprintf(out, sizeof out, "%s", file);
    else {
        size_t n = strlen(dir);
        const char *f = file;
        /* leading slashes in 'file' climb up */
        char d2[PATH_MAX];
        snprintf(d2, sizeof d2, "%s", dir);
        while (*f == '/') {
            n = strlen(d2);
            if (n && d2[n - 1] != ':' ) {
                char *s = strrchr(d2, '/');
                char *col = strrchr(d2, ':');
                if (s && (!col || s > col)) *s = 0; else if (col) col[1] = 0; else d2[0] = 0;
            }
            f++;
        }
        n = strlen(d2);
        if (n == 0 || d2[n - 1] == ':' || d2[n - 1] == '/') snprintf(out, sizeof out, "%s%s", d2, f);
        else snprintf(out, sizeof out, "%s/%s", d2, f);
    }
    free(dir); free(file);
    if (strlen(out) + 1 > D(3)) { D(0) = 0; return 0; }
    guest_strncpy(D(1), out, D(3));
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_StrToLong)
{
    uint32_t p = D(1);
    uint32_t start = p;
    while (rd8(p) == ' ' || rd8(p) == '\t') p++;
    int neg = 0;
    if (rd8(p) == '-') { neg = 1; p++; } else if (rd8(p) == '+') p++;
    if (!isdigit((int)rd8(p))) { D(0) = (uint32_t)-1; return 0; }
    int64_t v = 0;
    while (isdigit((int)rd8(p))) v = v * 10 + (rd8(p++) - '0');
    wr32(D(2), (uint32_t)(neg ? -v : v));
    D(0) = p - start;
    return 0;
}

/* Environment variables: a host-side table, also visible in ENV: files. */
typedef struct { char *name, *value; } var_t;
static var_t vars[128];
static int nvars;

static var_t *var_find(const char *name)
{
    for (int i = 0; i < nvars; i++) if (!strcasecmp(vars[i].name, name)) return &vars[i];
    return NULL;
}

#define GVF_GLOBAL_ONLY 0x100
#define GVF_LOCAL_ONLY  0x200
#define GVF_BINARY_VAR  0x400
#define GVF_SAVE_VAR    0x1000

/* the whole file, NUL-terminated after *len bytes (binary variables may hold NULs) */
static char *env_file_read(const char *dirname, const char *name, size_t *len)
{
    const char *env = assign_lookup(dirname);
    if (!env) return NULL;
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", env, name);
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    char tmp[4096];
    size_t n = fread(tmp, 1, sizeof tmp - 1, f);
    fclose(f);
    char *r = malloc(n + 1);
    memcpy(r, tmp, n);
    r[n] = 0;
    if (len) *len = n;
    return r;
}

static void env_file_write(const char *dirname, const char *name, const char *val, size_t len)
{
    const char *env = assign_lookup(dirname);
    if (!env) return;
    char p[PATH_MAX];
    snprintf(p, sizeof p, "%s/%s", env, name);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    fwrite(val, 1, len, f);
    fclose(f);
    notify_changed(p);
}

NATIVE(dos_GetVar)
{
    char *name = host_str(D(1));
    uint32_t buf = D(2), size = D(3), flags = D(4);
    char *val = NULL;
    size_t len = 0;
    if (!(flags & GVF_GLOBAL_ONLY)) {
        var_t *v = var_find(name);
        if (v) { val = strdup(v->value); len = strlen(val); }
    }
    if (!val && !(flags & GVF_LOCAL_ONLY)) val = env_file_read("ENV", name, &len);
    free(name);
    if (!val) { dos_ioerr_set(ERROR_OBJECT_NOT_FOUND); D(0) = (uint32_t)-1; return 0; }
    if (flags & GVF_BINARY_VAR) {                      /* the bytes as they are, no terminator */
        uint32_t n = len < size ? (uint32_t)len : size;
        for (uint32_t i = 0; i < n; i++) wr8(buf + i, (uint8_t)val[i]);
        D(0) = n;
    } else {
        char *nl = strchr(val, '\n');
        if (nl) *nl = 0;
        len = strlen(val);
        if (size) guest_strncpy(buf, val, size);
        D(0) = size ? (len < size ? (uint32_t)len : size - 1) : 0;
    }
    dos_ioerr_set((uint32_t)len);
    free(val);
    return 0;
}

NATIVE(dos_SetVar)
{
    char *name = host_str(D(1));
    uint32_t len = D(3), flags = D(4);
    char *val;
    if (len == 0xFFFFFFFFu) { val = host_str(D(2)); len = (uint32_t)strlen(val); }
    else { val = malloc(len + 1); memcpy(val, H(D(2)), len); val[len] = 0; }
    if (flags & GVF_GLOBAL_ONLY) {
        env_file_write("ENV", name, val, len);
        if (flags & GVF_SAVE_VAR) env_file_write("ENVARC", name, val, len);
        free(name); free(val);
        D(0) = DOSTRUE;
        return 0;
    }
    var_t *v = var_find(name);
    if (v) { free(v->value); v->value = val; free(name); }
    else if (nvars < 128) { vars[nvars].name = name; vars[nvars].value = val; nvars++; }
    else { free(name); free(val); }
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_DeleteVar)
{
    char *name = host_str(D(1));
    var_t *v = var_find(name);
    free(name);
    if (!v) { D(0) = 0; return 0; }
    free(v->name); free(v->value);
    *v = vars[--nvars];
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_FindVar) { D(0) = 0; return 0; }


NATIVE(dos_GetProgramName)
{
    guest_strncpy(D(1), prog_name ? prog_name : "", D(2));
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_SetProgramName) { free(prog_name); prog_name = host_str(D(1)); D(0) = DOSTRUE; return 0; }

NATIVE(dos_GetCurrentDirName)
{
    char out[PATH_MAX];
    host_to_amiga(cur_dir_host(), out, sizeof out);
    guest_strncpy(D(1), out, D(2));
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_SetCurrentDirName) { D(0) = DOSTRUE; return 0; }
NATIVE(dos_GetProgramDir) { D(0) = rd32(cur_proc() + PR_HOMEDIR); return 0; }
NATIVE(dos_GetArgStr) { D(0) = rd32(cur_proc() + PR_ARGUMENTS); return 0; }
NATIVE(dos_SetArgStr) { uint32_t o = rd32(cur_proc() + PR_ARGUMENTS); wr32(cur_proc() + PR_ARGUMENTS, D(1)); D(0) = o; return 0; }
NATIVE(dos_Cli) { D(0) = BADDR(rd32(cur_proc() + PR_CLI)); return 0; }
NATIVE(dos_GetPrompt) { guest_strncpy(D(1), "1> ", D(2)); D(0) = DOSTRUE; return 0; }
NATIVE(dos_True) { D(0) = DOSTRUE; return 0; }
NATIVE(dos_Zero) { D(0) = 0; return 0; }
NATIVE(dos_MaxCli) { D(0) = 1; return 0; }
NATIVE(dos_FindCliProc) { D(0) = D(1) == 1 ? cur_proc() : 0; return 0; }
NATIVE(dos_GetConsoleTask)
{
    uint32_t pr = cur_proc();
    D(0) = rd8(pr + LN_TYPE) == NT_PROCESS ? rd32(pr + PR_CONSOLETASK) : dummy_port;
    return 0;
}

NATIVE(dos_SetConsoleTask)
{
    uint32_t pr = cur_proc(), old = 0;
    if (rd8(pr + LN_TYPE) == NT_PROCESS) { old = rd32(pr + PR_CONSOLETASK); wr32(pr + PR_CONSOLETASK, D(1)); }
    D(0) = old;
    return 0;
}
NATIVE(dos_GetFileSysTask) { D(0) = dummy_port; return 0; }

NATIVE(dos_CompareDates)
{
    uint32_t a = D(1), b = D(2);
    for (int i = 0; i < 3; i++) {
        uint32_t x = rd32(a + 4 * i), y = rd32(b + 4 * i);
        if (x != y) { D(0) = x < y ? 1 : (uint32_t)-1; return 0; }
    }
    D(0) = 0;
    return 0;
}

/* DateToStr(struct DateTime *) */
NATIVE(dos_DateToStr)
{
    uint32_t dt = D(1);
    time_t t = AMIGA_EPOCH + (time_t)rd32(dt) * 86400 + (time_t)rd32(dt + 4) * 60 + rd32(dt + 8) / 50;
    struct tm tm;
    gmtime_r(&t, &tm);
    int fmt = rd8(dt + 12);
    char date[32], time_s[32], day[16];
    static const char *mon[] = { "Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec" };
    static const char *wd[] = { "Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday" };
    switch (fmt) {
    case 1: snprintf(date, sizeof date, "%02d-%02d-%02d", tm.tm_year % 100, tm.tm_mon + 1, tm.tm_mday); break; /* FORMAT_INT */
    case 2: snprintf(date, sizeof date, "%02d-%02d-%02d", tm.tm_mon + 1, tm.tm_mday, tm.tm_year % 100); break; /* USA */
    case 3: snprintf(date, sizeof date, "%02d-%02d-%02d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year % 100); break; /* CDN */
    default: snprintf(date, sizeof date, "%02d-%s-%02d", tm.tm_mday, mon[tm.tm_mon], tm.tm_year % 100); break; /* DOS */
    }
    snprintf(time_s, sizeof time_s, "%02d:%02d:%02d", tm.tm_hour, tm.tm_min, tm.tm_sec);
    snprintf(day, sizeof day, "%s", wd[tm.tm_wday]);
    if ((rd8(dt + 13) & 1)) {   /* DTF_SUBST: Today/Yesterday */
        time_t now = time(NULL);
        int64_t dnow = (int64_t)((now - AMIGA_EPOCH) / 86400);
        int64_t dd = dnow - (int64_t)rd32(dt);
        if (dd == 0) snprintf(date, sizeof date, "Today");
        else if (dd == 1) snprintf(date, sizeof date, "Yesterday");
        else if (dd == -1) snprintf(date, sizeof date, "Tomorrow");
        else if (dd > 1 && dd < 7) snprintf(date, sizeof date, "%s", day);
    }
    if (rd32(dt + 14)) guest_strncpy(rd32(dt + 14), day, 16);
    if (rd32(dt + 18)) guest_strncpy(rd32(dt + 18), date, 16);
    if (rd32(dt + 22)) guest_strncpy(rd32(dt + 22), time_s, 16);
    D(0) = DOSTRUE;
    return 0;
}

/* StrToDate(struct DateTime *): the date and time strings back to a DateStamp */
NATIVE(dos_StrToDate)
{
    uint32_t dt = D(1);
    static const char *mon[] = { "jan","feb","mar","apr","may","jun","jul","aug","sep","oct","nov","dec" };
    static const char *wd[] = { "sunday","monday","tuesday","wednesday","thursday","friday","saturday" };
    int fmt = rd8(dt + 12), ok = 1;
    time_t now = time(NULL);
    int64_t days = (int64_t)rd32(dt), mins = (int64_t)rd32(dt + 4), ticks = (int64_t)rd32(dt + 8);
    if (rd32(dt + 18)) {
        char *s = host_str(rd32(dt + 18));
        int a = 0, b = 0, y = 0;
        char m[16] = "";
        int64_t today = (int64_t)((now - AMIGA_EPOCH) / 86400);
        if (!strcasecmp(s, "today")) days = today;
        else if (!strcasecmp(s, "yesterday")) days = today - 1;
        else if (!strcasecmp(s, "tomorrow")) days = today + 1;
        else {
            int w = -1;
            for (int i = 0; i < 7; i++) if (!strcasecmp(s, wd[i])) w = i;
            if (w >= 0) {                              /* the last such day */
                struct tm tm; time_t t = now; gmtime_r(&t, &tm);
                int back = (tm.tm_wday - w + 7) % 7;
                days = today - (back ? back : 7);
            } else {
                int mo = -1, d = 0, yr = 0;
                if (fmt == 0 && sscanf(s, "%d-%15[^-]-%d", &a, m, &y) == 3) {
                    for (int i = 0; i < 12; i++) if (!strncasecmp(m, mon[i], 3)) mo = i;
                    d = a; yr = y;
                } else if (sscanf(s, "%d-%d-%d", &a, &b, &y) == 3) {
                    if (fmt == 1) { yr = a; mo = b - 1; d = y; }        /* FORMAT_INT yy-mm-dd */
                    else if (fmt == 2) { mo = a - 1; d = b; yr = y; }   /* USA mm-dd-yy */
                    else { d = a; mo = b - 1; yr = y; }                 /* CDN dd-mm-yy */
                }
                if (mo < 0 || mo > 11 || d < 1 || d > 31) ok = 0;
                else {
                    if (yr < 100) yr += yr < 78 ? 2000 : 1900;
                    int64_t yy = yr - (mo < 2), era = yy / 400, yoe = yy - era * 400;   /* days from the civil date */
                    int64_t doy = (153 * (mo + (mo > 1 ? -2 : 10)) + 2) / 5 + d - 1, doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
                    days = era * 146097 + doe - 719468 - 2922;   /* 1970-01-01 = 0, the Amiga's 1978-01-01 = 2922 */
                }
            }
        }
        free(s);
    }
    if (ok && rd32(dt + 22)) {
        char *s = host_str(rd32(dt + 22));
        int h = 0, mi = 0, se = 0;
        int n = sscanf(s, "%d:%d:%d", &h, &mi, &se);
        if (n < 2 || h > 23 || mi > 59 || se > 59) ok = 0;
        else { mins = h * 60 + mi; ticks = (int64_t)se * 50; }
        free(s);
    }
    if (ok) { wr32(dt, (uint32_t)days); wr32(dt + 4, (uint32_t)mins); wr32(dt + 8, (uint32_t)ticks); }
    D(0) = ok ? DOSTRUE : 0;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Patterns: AmigaDOS wildcards, matched by backtracking                */

enum { PN_CHAR, PN_ANY, PN_STAR, PN_CLASS, PN_GROUP, PN_REP, PN_EMPTY };
typedef struct pseq pseq_t;
typedef struct pnode {
    int t;
    unsigned char c;                 /* PN_CHAR */
    unsigned char set[256];          /* PN_CLASS */
    pseq_t *alt[16];                 /* PN_GROUP: alternatives; PN_REP: alt[0] is the repeated item */
    int nalt;
} pnode_t;
struct pseq { pnode_t *n[64]; int len; };
typedef struct { pnode_t node[256]; pseq_t seq[128]; int nn, ns, nocase; } parena_t;

static int pfold(int ch, int nocase) { return nocase ? tolower((unsigned char)ch) : (unsigned char)ch; }
static pnode_t *pnew(parena_t *a, int t)
{
    if (a->nn >= 256) return NULL;
    pnode_t *n = &a->node[a->nn++];
    memset(n, 0, sizeof *n);
    n->t = t;
    return n;
}
static pseq_t *pseq_new(parena_t *a)
{
    if (a->ns >= 128) return NULL;
    pseq_t *q = &a->seq[a->ns++];
    q->len = 0;
    return q;
}
static pnode_t *p_alts(parena_t *a, const char **pp);

static pnode_t *p_item(parena_t *a, const char **pp)
{
    const char *p = *pp;
    pnode_t *n = NULL;
    switch (*p) {
    case '?': n = pnew(a, PN_ANY); p++; break;
    case '*': n = pnew(a, PN_STAR); p++; break;
    case '%': n = pnew(a, PN_EMPTY); p++; break;
    case '#':
        p++;
        if (*p == '?') { n = pnew(a, PN_STAR); p++; break; }
        {
            pnode_t *it = p_item(a, &p);
            pseq_t *q = pseq_new(a);
            if (!it || !q || !(n = pnew(a, PN_REP))) return NULL;
            q->n[q->len++] = it;
            n->alt[0] = q; n->nalt = 1;
        }
        break;
    case '(':
        p++;
        if (!(n = p_alts(a, &p)) || *p != ')') return NULL;
        p++;
        break;
    case '[': {
        p++;
        int neg = 0;
        if (*p == '~') { neg = 1; p++; }
        unsigned char set[256] = { 0 };
        for (; *p && *p != ']'; p++) {
            int lo = (unsigned char)*p, hi = lo;
            if (p[1] == '-' && p[2] && p[2] != ']') { hi = (unsigned char)p[2]; p += 2; }
            for (int ch = lo; ch <= hi; ch++) set[pfold(ch, a->nocase)] = 1;
        }
        if (!*p || !(n = pnew(a, PN_CLASS))) return NULL;
        p++;
        for (int ch = 0; ch < 256; ch++) n->set[ch] = (unsigned char)(set[ch] ^ neg);
        break;
    }
    case '\'':
        p++;
        if (!*p) return NULL;
        /* fall through */
    default:
        if (!*p || !(n = pnew(a, PN_CHAR))) return NULL;
        n->c = (unsigned char)pfold(*p, a->nocase);
        p++;
    }
    *pp = p;
    return n;
}

/* alternatives up to ')' or the end */
static pnode_t *p_alts(parena_t *a, const char **pp)
{
    pnode_t *g = pnew(a, PN_GROUP);
    if (!g) return NULL;
    for (;;) {
        pseq_t *q = pseq_new(a);
        if (!q || g->nalt >= 16) return NULL;
        g->alt[g->nalt++] = q;
        while (**pp && **pp != '|' && **pp != ')') {
            pnode_t *it = p_item(a, pp);
            if (!it || q->len >= 64) return NULL;
            q->n[q->len++] = it;
        }
        if (**pp != '|') return g;
        (*pp)++;
    }
}

typedef struct pcont { const pseq_t *q; int i; const char *start; int rep; const struct pcont *next; } pcont_t;

static int p_run(const pseq_t *q, int i, const char *s, const pcont_t *k, int nocase)
{
    if (i == q->len) {
        if (!k) return !*s;
        if (k->rep && s == k->start) return 0;     /* a repeat that matched nothing: no progress */
        return p_run(k->q, k->i, s, k->next, nocase);
    }
    const pnode_t *n = q->n[i];
    switch (n->t) {
    case PN_CHAR: return *s && pfold(*s, nocase) == n->c && p_run(q, i + 1, s + 1, k, nocase);
    case PN_ANY: return *s && p_run(q, i + 1, s + 1, k, nocase);
    case PN_CLASS: return *s && n->set[pfold(*s, nocase)] && p_run(q, i + 1, s + 1, k, nocase);
    case PN_EMPTY: return p_run(q, i + 1, s, k, nocase);
    case PN_STAR:
        for (const char *t = s;; t++) {
            if (p_run(q, i + 1, t, k, nocase)) return 1;
            if (!*t) return 0;
        }
    case PN_GROUP: {
        pcont_t c = { q, i + 1, NULL, 0, k };
        for (int j = 0; j < n->nalt; j++) if (p_run(n->alt[j], 0, s, &c, nocase)) return 1;
        return 0;
    }
    case PN_REP: {
        if (p_run(q, i + 1, s, k, nocase)) return 1;           /* none (more) */
        pcont_t c = { q, i, s, 1, k };                         /* one more, then the repeat again */
        return p_run(n->alt[0], 0, s, &c, nocase);
    }
    }
    return 0;
}

int amiga_match(const char *pat, const char *s, int nocase)
{
    int neg = 0;
    if (*pat == '~') { neg = 1; pat++; }
    parena_t *a = malloc(sizeof *a);
    if (!a) return 0;
    a->nn = a->ns = 0;
    a->nocase = nocase;
    const char *p = pat;
    pnode_t *g = p_alts(a, &p);
    int m = 0;
    if (g && !*p) {
        pseq_t top = { { g }, 1 };
        m = p_run(&top, 0, s, NULL, nocase);
    }
    free(a);
    if (!g || *p) return 0;                        /* a malformed pattern matches nothing */
    return neg ? !m : m;
}

static int has_wild(const char *p)
{
    for (; *p; p++) {
        if (*p == '\'') { if (p[1]) p++; continue; }
        if (strchr("?#*()|%[~", *p)) return 1;
    }
    return 0;
}

/* ParsePattern copies the pattern as it is (an empty pattern gives an empty
 * buffer, which reqtools takes for "no filter"); MatchPattern also takes
 * dos.library's compiled tokens (P_ANY = 0x80 for #?, P_SINGLE...), which
 * some programs build by hand, as Search does. */
static int do_parse_pattern(uint32_t src, uint32_t dst, uint32_t len)
{
    char *p = host_str(src);
    int wild = has_wild(p);
    if (strlen(p) + 1 > len) { free(p); return -1; }
    guest_strncpy(dst, p, len);
    free(p);
    return wild;
}

NATIVE(dos_ParsePattern)       { D(0) = (uint32_t)do_parse_pattern(D(1), D(2), D(3)); return 0; }
NATIVE(dos_ParsePatternNoCase) { D(0) = (uint32_t)do_parse_pattern(D(1), D(2), D(3)); return 0; }

static int match_tok(uint32_t tok, uint32_t str, int nocase)
{
    static const char *const tk[12] = { "#?", "?", "(", "|", ")", "~", "", "~", "[", "[", "]", "" };
    char p[1024], *s = host_str(str);
    size_t o = 0;
    for (uint32_t i = 0; o < sizeof p - 3; i++) {
        uint8_t ch = rd8(tok + i);
        if (!ch || ch == 0x8B) break;                 /* P_STOP */
        const char *t = ch >= 0x80 && ch <= 0x8A ? tk[ch - 0x80] : NULL;
        if (t) while (*t && o < sizeof p - 3) p[o++] = *t++;
        else p[o++] = (char)ch;
    }
    p[o] = 0;
    int r = amiga_match(p, s, nocase);
    free(s);
    return r;
}

NATIVE(dos_MatchPattern)       { D(0) = match_tok(D(1), D(2), 0) ? DOSTRUE : 0; return 0; }
NATIVE(dos_MatchPatternNoCase) { D(0) = match_tok(D(1), D(2), 1) ? DOSTRUE : 0; return 0; }

/* MatchFirst/MatchNext: wildcards in the last path component.  With
 * APF_DODIR set on a directory, MatchNext enters it; when that directory is
 * done it is returned once more with APF_DIDDIR (Dir, List ALL, Copy ALL). */
#define AP_FLAGS 16
#define AP_STRLEN 18
#define AP_INFO 20
#define AP_BUF 280
#define APF_ITSWILD 2
#define APF_DODIR 4
#define APF_DIDDIR 8
#define APF_DIRCHANGED 64
#define AN_SIZE 280

typedef struct {
    uint32_t achain, dirlock;
    uint32_t hport;          /* the directory is a handler's (its port), else 0 */
    char *dir_amiga;         /* directory part as given, e.g. "Work:src/" */
    char *pat;
    char **names;
    int n, pos;
} mlevel_t;

typedef struct {
    uint32_t anchor;
    mlevel_t lv[16];
    int depth;               /* levels in use */
} match_t;

static match_t *matches[32];

static match_t *match_find(uint32_t anchor)
{
    for (int i = 0; i < 32; i++) if (matches[i] && matches[i]->anchor == anchor) return matches[i];
    return NULL;
}

static void mlevel_free(mlevel_t *v)
{
    for (int i = 0; i < v->n; i++) free(v->names[i]);
    free(v->names);
    free(v->dir_amiga);
    free(v->pat);
    if (v->dirlock) any_unlock(v->dirlock);
    if (v->achain) mem_free(v->achain, AN_SIZE);
    memset(v, 0, sizeof *v);
}

static void match_free(match_t *m)
{
    for (int i = 0; i < 32; i++) if (matches[i] == m) matches[i] = NULL;
    while (m->depth > 0) mlevel_free(&m->lv[--m->depth]);
    free(m);
}

typedef struct { mlevel_t *v; const char *pat; int cap; } mfill_t;
static void mfill(void *ud, const char *name, int dir, long long size)
{
    mfill_t *f = ud;
    (void)dir; (void)size;
    if (!amiga_match(f->pat, name, 1)) return;
    if (f->v->n == f->cap) { f->cap = f->cap ? f->cap * 2 : 32; f->v->names = realloc(f->v->names, f->cap * sizeof(char *)); }
    f->v->names[f->v->n++] = strdup(name);
}

/* open a level: the directory dir_amiga ("" = current, "Work:", "a/b/"),
 * entries matching pat ("" = the directory itself); 0 or an error code */
static uint32_t mlevel_open(match_t *m, const char *dir_amiga, const char *pat)
{
    mlevel_t *v = &m->lv[m->depth];
    memset(v, 0, sizeof *v);
    char dirpart[PATH_MAX];
    snprintf(dirpart, sizeof dirpart, "%s", dir_amiga);
    size_t dl = strlen(dirpart);
    if (dl > 1 && dirpart[dl - 1] == '/' && dirpart[dl - 2] != '/' && dirpart[dl - 2] != ':') dirpart[dl - 1] = 0;
    int wild = has_wild(pat);
    mfill_t mf = { v, pat, 0 };
    uint32_t hl = 0;
    if (nmounts && (hl = hd_lock_name_of(dirpart, &v->hport)) == 0 && v->hport) {
        uint32_t e = rd32(cur_proc() + PR_RESULT2);
        return dos_ioerr_set(e ? e : ERROR_OBJECT_NOT_FOUND);
    }
    if (hl) {                                      /* a directory a handler serves */
        v->dirlock = hl;
        if (!wild) { v->names = malloc(sizeof(char *)); v->names[0] = strdup(pat); v->n = 1; }
        else dos_handler_list(dirpart, mfill, &mf);
    } else {
        char *dirhost = amiga_to_host(dirpart, cur_dir_host());
        if (!dirhost) return rd32(cur_proc() + PR_RESULT2);
        v->hport = 0;
        v->dirlock = lk_new(dirhost, SHARED_LOCK);
        if (!wild) {
            char tmp[PATH_MAX];
            struct stat st;
            snprintf(tmp, sizeof tmp, "%s", dirhost);
            if (*pat) path_push(tmp, pat);
            if (stat(tmp, &st) == 0) {
                v->names = malloc(sizeof(char *));
                v->names[0] = strdup(*pat ? base_name(tmp) : "");
                v->n = 1;
            }
        } else {
            DIR *d = opendir(dirhost);
            if (d) {
                struct dirent *e;
                while ((e = readdir(d)))
                    if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) mfill(&mf, e->d_name, 0, 0);
                closedir(d);
            }
        }
        free(dirhost);
    }
    if (v->n > 1) qsort(v->names, v->n, sizeof(char *), cmpstr);
    v->dir_amiga = strdup(dir_amiga);
    v->pat = strdup(pat);
    v->achain = mem_alloc(AN_SIZE, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(v->achain + 8, v->dirlock);               /* an_Lock */
    if (m->depth) {
        wr32(v->achain + 4, m->lv[m->depth - 1].achain);   /* an_Parent */
        wr32(m->lv[m->depth - 1].achain + 0, v->achain);   /* an_Child */
    } else wr32(m->anchor + 0, v->achain);                 /* ap_Base */
    m->depth++;
    wr32(m->anchor + 4, v->achain);                        /* ap_Current */
    return 0;
}

/* fill ap_Info, an_Info and ap_Buf for entry nm of level v */
static int match_fill(match_t *m, mlevel_t *v, const char *nm)
{
    uint32_t ap = m->anchor;
    if (v->hport) {                                /* examined by the handler */
        if (!hd_examine_in(v->hport, v->dirlock, nm, ap + AP_INFO)) return 0;
    } else {
        hlock_t *dl = lk_get(v->dirlock);
        char full[PATH_MAX];
        snprintf(full, sizeof full, "%s", dl ? dl->path : sys_root());
        if (*nm) path_push(full, nm);
        struct stat st;
        if (stat(full, &st) != 0 && lstat(full, &st) != 0) return 0;
        fill_fib(ap + AP_INFO, full, *nm ? nm : base_name(full), &st);
    }
    memcpy(H(v->achain + 12), H(ap + AP_INFO), 260);
    uint32_t slen = rd16(ap + AP_STRLEN);
    if (slen) {
        char out[PATH_MAX];
        snprintf(out, sizeof out, "%s%s", v->dir_amiga, nm);
        guest_strncpy(ap + AP_BUF, out, slen);
    }
    return 1;
}

static uint32_t match_emit(match_t *m)
{
    uint32_t ap = m->anchor;
    uint8_t fl = rd8(ap + AP_FLAGS) & ~APF_DIRCHANGED;
    if (fl & APF_DODIR) {                          /* enter the directory just returned */
        fl &= ~(APF_DODIR | APF_DIDDIR);
        mlevel_t *v = &m->lv[m->depth - 1];
        if (v->pos > 0 && m->depth < 16 && (int32_t)rd32(ap + AP_INFO + 4) > 0) {
            const char *nm = v->names[v->pos - 1];
            char sub[PATH_MAX];
            snprintf(sub, sizeof sub, "%s%s", v->dir_amiga, nm);
            size_t k = strlen(sub);
            if (k && sub[k - 1] != ':' && sub[k - 1] != '/') snprintf(sub + k, sizeof sub - k, "/");
            if (mlevel_open(m, sub, has_wild(v->pat) ? v->pat : "#?") == 0) fl |= APF_DIRCHANGED;
        }
    } else fl &= ~APF_DIDDIR;
    wr8(ap + AP_FLAGS, fl);
    for (;;) {
        mlevel_t *v = &m->lv[m->depth - 1];
        while (v->pos < v->n)
            if (match_fill(m, v, v->names[v->pos++])) return 0;
        if (m->depth == 1) return dos_ioerr_set(ERROR_NO_MORE_ENTRIES);
        mlevel_free(v);                            /* leave it: the directory once more */
        m->depth--;
        v = &m->lv[m->depth - 1];
        wr32(v->achain + 0, 0);
        wr32(ap + 4, v->achain);
        wr8(ap + AP_FLAGS, (rd8(ap + AP_FLAGS) | APF_DIDDIR | APF_DIRCHANGED) & ~APF_DODIR);
        if (match_fill(m, v, v->names[v->pos - 1])) return 0;
        wr8(ap + AP_FLAGS, rd8(ap + AP_FLAGS) & ~APF_DIDDIR);
    }
}

NATIVE(dos_MatchFirst)
{
    uint32_t ap = D(2);
    char *pat = host_str(D(1));
    match_t *old = match_find(ap);
    if (old) match_free(old);
    match_t *m = calloc(1, sizeof *m);
    m->anchor = ap;
    char *slash = strrchr(pat, '/'), *colon = strrchr(pat, ':');
    char *split = slash && (!colon || slash > colon) ? slash + 1 : colon ? colon + 1 : pat;
    char *dir = strndup(pat, (size_t)(split - pat));
    uint8_t fl = rd8(ap + AP_FLAGS) & ~(APF_ITSWILD | APF_DODIR | APF_DIDDIR | APF_DIRCHANGED);
    wr8(ap + AP_FLAGS, fl | (has_wild(split) ? APF_ITSWILD : 0));
    uint32_t r = mlevel_open(m, dir, split);
    free(dir);
    free(pat);
    if (r) { match_free(m); D(0) = r; return 0; }
    for (int i = 0; i < 32; i++) if (!matches[i]) { matches[i] = m; break; }
    r = match_emit(m);
    if (r == ERROR_NO_MORE_ENTRIES) r = dos_ioerr_set(ERROR_OBJECT_NOT_FOUND);
    D(0) = r;
    return 0;
}

NATIVE(dos_MatchNext)
{
    match_t *m = match_find(D(1));
    D(0) = m ? match_emit(m) : dos_ioerr_set(ERROR_NO_MORE_ENTRIES);
    return 0;
}

NATIVE(dos_MatchEnd)
{
    match_t *m = match_find(D(1));
    if (m) match_free(m);
    wr32(D(1) + 0, 0);
    wr32(D(1) + 4, 0);
    return 0;
}

/* ------------------------------------------------------------------ */
/* ReadArgs                                                            */

#define MAXITEMS 64
typedef struct {
    char names[8][48];
    int nnames;
    int A, K, S, N, M, T, F;
} titem_t;

typedef struct { char *s; int quoted, eq; size_t start; } tok_t;

static int parse_template(const char *t, titem_t *items)
{
    int n = 0;
    while (*t && n < MAXITEMS) {
        titem_t *it = &items[n];
        memset(it, 0, sizeof *it);
        const char *end = strchr(t, ',');
        size_t len = end ? (size_t)(end - t) : strlen(t);
        char buf[256];
        if (len >= sizeof buf) return -1;
        memcpy(buf, t, len); buf[len] = 0;
        char *mods = strchr(buf, '/');
        if (mods) {
            for (char *m = mods; *m; m++) {
                if (*m != '/') continue;
                switch (toupper((unsigned char)m[1])) {
                case 'A': it->A = 1; break;
                case 'K': it->K = 1; break;
                case 'S': it->S = 1; break;
                case 'N': it->N = 1; break;
                case 'M': it->M = 1; break;
                case 'T': it->T = 1; break;
                case 'F': it->F = 1; break;
                }
            }
            *mods = 0;
        }
        char *save = NULL;
        for (char *nm = strtok_r(buf, "=", &save); nm && it->nnames < 8; nm = strtok_r(NULL, "=", &save))
            snprintf(it->names[it->nnames++], 48, "%s", nm);
        n++;
        if (!end) break;
        t = end + 1;
    }
    return n;
}

static int tokenize(const char *line, tok_t *toks, int max, uint32_t *err)
{
    int n = 0;
    const char *p = line;
    for (;;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == '\n' || *p == '\r') break;
        if (n == max) { *err = ERROR_LINE_TOO_LONG; return -1; }
        tok_t *t = &toks[n];
        t->start = (size_t)(p - line);
        t->eq = 0;
        char buf[1024];
        size_t o = 0;
        if (*p == '"') {
            p++;
            t->quoted = 1;
            for (;;) {
                if (!*p || *p == '\n') { *err = ERROR_UNMATCHED_QUOTES; return -1; }
                if (*p == '"') { p++; break; }
                if (*p == '*' && p[1]) {
                    p++;
                    char e = *p == 'n' || *p == 'N' ? '\n' : *p == 'e' || *p == 'E' ? 0x1B : *p;
                    if (o < sizeof buf - 1) buf[o++] = e;
                    p++;
                    continue;
                }
                if (o < sizeof buf - 1) buf[o++] = *p;
                p++;
            }
        } else {
            t->quoted = 0;
            while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' && *p != '=') {
                if (o < sizeof buf - 1) buf[o++] = *p;
                p++;
            }
            if (*p == '=') { t->eq = 1; p++; }
        }
        buf[o] = 0;
        t->s = strdup(buf);
        n++;
    }
    return n;
}

static int find_item(titem_t *items, int n, const char *key)
{
    for (int i = 0; i < n; i++)
        for (int k = 0; k < items[i].nnames; k++)
            if (!strcasecmp(items[i].names[k], key)) return i;
    return -1;
}

/* host-side bookkeeping for FreeArgs */
typedef struct { uint32_t rda; uint32_t block, blocksize; int ours; } rdinfo_t;
static rdinfo_t rdinfos[32];

static uint32_t rd_alloc_block;   /* bump allocator inside the current block */
static uint32_t rd_alloc_left;
static uint32_t rd_alloc(uint32_t n)
{
    n = (n + 3) & ~3u;
    if (n > rd_alloc_left) return 0;
    uint32_t a = rd_alloc_block;
    rd_alloc_block += n;
    rd_alloc_left -= n;
    return a;
}

static uint32_t rd_strdup(const char *s)
{
    uint32_t a = rd_alloc((uint32_t)strlen(s) + 1);
    if (a) memcpy(H(a), s, strlen(s) + 1);
    return a;
}

static int parse_long(const char *s, int32_t *out)
{
    char *end;
    if (!*s) return 0;
    long v = strtol(s, &end, 10);
    if (*end) return 0;
    *out = (int32_t)v;
    return 1;
}

static char *read_line_from_input(void)
{
    hfile_t *h = hf_get(rd32(cur_proc() + PR_CIS));
    char buf[1024];
    size_t n = 0;
    if (!h) return strdup("\n");
    for (;;) {
        int ch = hf_getc(h);
        if (ch < 0 || ch == '\n') break;
        if (n < sizeof buf - 2) buf[n++] = (char)ch;
    }
    buf[n++] = '\n';
    buf[n] = 0;
    return strdup(buf);
}

/* ReadArgs(template, array, rdargs) */
NATIVE(dos_ReadArgs)
{
    char *tmpl = host_str(D(1));
    uint32_t array = D(2), rda = D(3);
    titem_t items[MAXITEMS];
    int ni = parse_template(tmpl, items);
    char *line;
    uint32_t err = 0;
    if (ni < 0) { free(tmpl); return fail(c, ERROR_BAD_TEMPLATE); }

    if (rda && rd32(rda + 0)) {   /* RDA_Source.CS_Buffer */
        uint32_t b = rd32(rda), len = rd32(rda + 4), cur = rd32(rda + 8);
        line = malloc(len - (cur < len ? cur : len) + 2);
        size_t k = 0;
        for (uint32_t i = cur; i < len; i++) line[k++] = (char)rd8(b + i);
        line[k] = 0;
    } else {
        line = strdup(arg_line ? arg_line : "\n");
    }

    /* "?" asks for the template interactively */
    {
        char *q = line;
        while (*q == ' ' || *q == '\t') q++;
        if (q[0] == '?' && (q[1] == '\n' || q[1] == 0 || q[1] == '\r')) {
            hfile_t *out = hf_get(rd32(cur_proc() + PR_COS));
            if (out) {
                for (const char *t = tmpl; *t; t++) hf_putc(out, *t);
                hf_putc(out, ':'); hf_putc(out, ' ');
                hf_flush(out);
            }
            free(line);
            line = read_line_from_input();
        }
    }

    tok_t toks[256];
    int nt = tokenize(line, toks, 256, &err);
    if (nt < 0) { free(line); free(tmpl); return fail(c, err); }
    int used[256] = { 0 };
    char *sval[MAXITEMS] = { 0 };     /* string values */
    int set[MAXITEMS] = { 0 };
    int32_t flag[MAXITEMS] = { 0 };
    char **mval[MAXITEMS] = { 0 };
    int mcount[MAXITEMS] = { 0 };

    /* pass 1: keywords */
    for (int i = 0; i < nt && !err; i++) {
        if (used[i] || toks[i].quoted) continue;
        int k = find_item(items, ni, toks[i].s);
        if (k < 0) continue;
        titem_t *it = &items[k];
        used[i] = 1;
        if (it->S) { set[k] = 1; flag[k] = -1; continue; }
        if (it->F) {
            size_t st = i + 1 < nt ? toks[i + 1].start : strlen(line);
            char *rest = strdup(line + st);
            char *nl = strchr(rest, '\n'); if (nl) *nl = 0;
            size_t rl = strlen(rest);
            while (rl && (rest[rl - 1] == ' ' || rest[rl - 1] == '\r')) rest[--rl] = 0;
            sval[k] = rest; set[k] = 1;
            for (int j = i + 1; j < nt; j++) used[j] = 1;
            break;
        }
        if (i + 1 >= nt) { err = ERROR_KEY_NEEDS_ARG; break; }
        used[i + 1] = 1;
        if (it->T) {
            const char *v = toks[i + 1].s;
            set[k] = 1;
            flag[k] = (!strcasecmp(v, "YES") || !strcasecmp(v, "ON")) ? -1 : 0;
            continue;
        }
        if (it->M) {
            mval[k] = realloc(mval[k], (mcount[k] + 1) * sizeof(char *));
            mval[k][mcount[k]++] = toks[i + 1].s;
            set[k] = 1;
            i++;
            continue;
        }
        sval[k] = toks[i + 1].s;
        set[k] = 1;
        i++;
    }

    /* pass 2: positional arguments */
    int ti = 0;
    for (int k = 0; k < ni && !err; k++) {
        titem_t *it = &items[k];
        if (it->S || it->K || it->T) continue;
        if (set[k] && !it->M) continue;
        while (ti < nt && used[ti]) ti++;
        if (ti >= nt) break;
        if (it->F) {
            char *rest = strdup(line + toks[ti].start);
            char *nl = strchr(rest, '\n'); if (nl) *nl = 0;
            size_t rl = strlen(rest);
            while (rl && (rest[rl - 1] == ' ' || rest[rl - 1] == '\r')) rest[--rl] = 0;
            sval[k] = rest; set[k] = 1;
            for (int j = ti; j < nt; j++) used[j] = 1;
            break;
        }
        if (it->M) {
            /* leave enough tokens for later required items */
            int need = 0;
            for (int j = k + 1; j < ni; j++) if (items[j].A && !set[j] && !items[j].K && !items[j].S) need++;
            int avail = 0;
            for (int j = ti; j < nt; j++) if (!used[j]) avail++;
            int take = avail - need;
            for (int j = ti; j < nt && take > 0; j++) {
                if (used[j]) continue;
                mval[k] = realloc(mval[k], (mcount[k] + 1) * sizeof(char *));
                mval[k][mcount[k]++] = toks[j].s;
                used[j] = 1;
                take--;
            }
            if (mcount[k]) set[k] = 1;
            continue;
        }
        sval[k] = toks[ti].s;
        used[ti] = 1;
        set[k] = 1;
    }
    for (int i = 0; i < nt && !err; i++) if (!used[i]) err = ERROR_TOO_MANY_ARGS;
    for (int k = 0; k < ni && !err; k++) if (items[k].A && !set[k]) err = ERROR_REQUIRED_ARG_MISSING;
    int32_t nums[MAXITEMS];
    for (int k = 0; k < ni && !err; k++) {
        if (!set[k] || !items[k].N) continue;
        if (items[k].M) {
            for (int j = 0; j < mcount[k]; j++) { int32_t dummy; if (!parse_long(mval[k][j], &dummy)) err = ERROR_BAD_NUMBER; }
        } else if (!parse_long(sval[k], &nums[k])) err = ERROR_BAD_NUMBER;
    }

    uint32_t result = 0;
    if (!err) {
        /* everything the program gets lives in one guest block */
        uint32_t size = 64;
        for (int k = 0; k < ni; k++) {
            if (sval[k]) size += (uint32_t)strlen(sval[k]) + 8;
            for (int j = 0; j < mcount[k]; j++) size += (uint32_t)strlen(mval[k][j]) + 16;
            size += 16;
        }
        uint32_t block = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
        rd_alloc_block = block;
        rd_alloc_left = size;
        int ours = 0;
        if (!rda) { rda = mem_alloc(32, MEMF_PUBLIC | MEMF_CLEAR); ours = 1; }
        wr32(rda + 12, block);   /* RDA_DAList */
        for (int k = 0; k < ni; k++) {
            if (!set[k]) continue;
            uint32_t slot = array + 4 * (uint32_t)k;
            if (items[k].S || items[k].T) { wr32(slot, (uint32_t)flag[k]); continue; }
            if (items[k].M) {
                uint32_t arr = rd_alloc(4 * (uint32_t)(mcount[k] + 1));
                for (int j = 0; j < mcount[k]; j++) {
                    uint32_t v;
                    if (items[k].N) { int32_t x = 0; parse_long(mval[k][j], &x); v = rd_alloc(4); wr32(v, (uint32_t)x); }
                    else v = rd_strdup(mval[k][j]);
                    wr32(arr + 4 * (uint32_t)j, v);
                }
                wr32(arr + 4 * (uint32_t)mcount[k], 0);
                wr32(slot, arr);
                continue;
            }
            if (items[k].N) { uint32_t v = rd_alloc(4); wr32(v, (uint32_t)nums[k]); wr32(slot, v); continue; }
            wr32(slot, rd_strdup(sval[k]));
        }
        for (int i = 0; i < 32; i++) {
            if (!rdinfos[i].rda) { rdinfos[i].rda = rda; rdinfos[i].block = block; rdinfos[i].blocksize = size; rdinfos[i].ours = ours; break; }
        }
        result = rda;
    }

    for (int k = 0; k < ni; k++) {
        if (items[k].F) free(sval[k]);
        free(mval[k]);
    }
    for (int i = 0; i < nt; i++) free(toks[i].s);
    free(line);
    free(tmpl);
    if (err) return fail(c, err);
    D(0) = result;
    return 0;
}

NATIVE(dos_FreeArgs)
{
    for (int i = 0; i < 32; i++) {
        if (rdinfos[i].rda && rdinfos[i].rda == D(1)) {
            mem_free(rdinfos[i].block, rdinfos[i].blocksize);
            if (rdinfos[i].ours) mem_free(rdinfos[i].rda, 32);
            else wr32(rdinfos[i].rda + 12, 0);
            rdinfos[i].rda = 0;
        }
    }
    return 0;
}

NATIVE(dos_FindArg)
{
    char *t = host_str(D(1)), *k = host_str(D(2));
    titem_t items[MAXITEMS];
    int n = parse_template(t, items);
    D(0) = n < 0 ? (uint32_t)-1 : (uint32_t)find_item(items, n, k);
    free(t); free(k);
    return 0;
}

/* ReadItem(buffer, maxchars, CSource) */
NATIVE(dos_ReadItem)
{
    uint32_t buf = D(1), max = D(2), cs = D(3);
    if (!cs) { D(0) = (uint32_t)-1; return 0; }
    uint32_t b = rd32(cs), len = rd32(cs + 4), cur = rd32(cs + 8);
#define PEEK() (cur < len ? (int)rd8(b + cur) : -1)
    while (PEEK() == ' ' || PEEK() == '\t') cur++;
    int ch = PEEK();
    uint32_t o = 0;
    int32_t ret;
    if (ch < 0 || ch == '\n' || ch == ';') { ret = 0; }
    else if (ch == '=') { cur++; ret = -2; }
    else if (ch == '"') {
        cur++;
        ret = 2;
        for (;;) {
            ch = PEEK();
            if (ch < 0 || ch == '\n') { ret = -1; break; }
            cur++;
            if (ch == '"') break;
            if (ch == '*') { int e = PEEK(); cur++; ch = e == 'n' || e == 'N' ? '\n' : e == 'e' || e == 'E' ? 0x1B : e; }
            if (o + 1 < max) wr8(buf + o++, ch);
        }
    } else {
        ret = 1;
        while ((ch = PEEK()) >= 0 && ch != ' ' && ch != '\t' && ch != '\n' && ch != '=' && ch != ';') {
            if (o + 1 < max) wr8(buf + o++, ch);
            cur++;
        }
    }
    if (max) wr8(buf + o, 0);
    wr32(cs + 8, cur);
#undef PEEK
    D(0) = (uint32_t)ret;
    return 0;
}

/* ------------------------------------------------------------------ */
/* DOS objects                                                         */

NATIVE(dos_AllocDosObject)
{
    uint32_t a = 0;
    switch (D(1)) {
    case 0: a = mem_alloc(44, MEMF_PUBLIC | MEMF_CLEAR); break;     /* DOS_FILEHANDLE */
    case 1: a = mem_alloc(68, MEMF_PUBLIC | MEMF_CLEAR); break;     /* DOS_STDPKT */
    case 2: a = mem_alloc(260, MEMF_PUBLIC | MEMF_CLEAR); break;    /* DOS_FIB */
    case 3: a = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR); break;     /* DOS_EXALLCONTROL */
    case 4: a = mem_alloc(1024, MEMF_PUBLIC | MEMF_CLEAR); break;   /* DOS_ANCHORPATH */
    case 5: a = mem_alloc(32, MEMF_PUBLIC | MEMF_CLEAR); break;     /* DOS_RDARGS */
    case 6: a = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR); break;     /* DOS_CLI */
    }
    D(0) = a;
    return 0;
}

NATIVE(dos_FreeDosObject)
{
    static const uint32_t sz[] = { 44, 68, 260, 16, 1024, 32, 64 };
    if (D(1) < 7 && D(2)) mem_free(D(2), sz[D(1)]);
    return 0;
}

NATIVE(dos_LoadSeg)
{
    int err = 0, handled = 0;
    char *an = host_str(D(1));
    if (dos_is_whdload_name(an)) { free(an); D(0) = dos_whdload_seglist(); return 0; }   /* the end of this file */
    uint32_t hs = dos_load_seg_handler(an, &err, &handled);
    free(an);
    if (handled) {
        if (!hs && err) dos_ioerr_set((uint32_t)err);
        D(0) = hs;
        return 0;
    }
    char *path = resolve(D(1));
    uint32_t sl = path ? load_seg(path, &err) : 0;
    if (!sl && err) dos_ioerr_set((uint32_t)err);
    free(path);
    D(0) = sl;
    return 0;
}

NATIVE(dos_UnLoadSeg) { unload_seg(D(1)); D(0) = DOSTRUE; return 0; }

/* RunCommand(seglist, stacksize, argptr, argsize): run another loaded
 * program in-process, as the shell would. */
NATIVE(dos_RunCommand)
{
    uint32_t seg = D(1), args = D(3), arglen = D(4);
    uint32_t entry = BADDR(seg) + 4;
    uint32_t save[16];
    memcpy(save, c->d, sizeof save);   /* d0-d7, a0-a7 */
    uint32_t oldargs = rd32(cur_proc() + PR_ARGUMENTS);
    char *oldline = arg_line;
    arg_line = malloc(arglen + 1);
    memcpy(arg_line, H(args), arglen);
    arg_line[arglen] = 0;
    wr32(cur_proc() + PR_ARGUMENTS, args);
    c->d[0] = arglen;
    c->a[0] = args;
    cpu_call(c, entry);
    uint32_t rc = c->d[0];
    memcpy(c->d, save, sizeof save);
    free(arg_line);
    arg_line = oldline;
    wr32(cur_proc() + PR_ARGUMENTS, oldargs);
    D(0) = rc;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Child programs: a minimal shell for SystemTagList() and Execute()   */
/*                                                                     */
/* A command runs synchronously inside the same emulated CPU: it is    */
/* loaded with LoadSeg, gets its own stack, arguments, name and        */
/* PROGDIR:, and the caller's process state is restored afterwards.    */
/* Exit() in the child unwinds back here with longjmp.                 */

struct childctx { jmp_buf jb; int code; };

static char *cmd_path[16];   /* host directories searched for commands */
static int ncmd_path;

void dos_add_cmd_path(const char *hostdir)
{
    char buf[PATH_MAX];
    if (ncmd_path < 16 && realpath(hostdir, buf)) cmd_path[ncmd_path++] = strdup(buf);
}

/* Called by os_exit(): ends only the innermost child program, if any. */
void dos_child_exit(int code)
{
    if (!child_depth) return;
    childctx_t *x = child_stack[child_depth - 1];
    x->code = code;
    longjmp(x->jb, 1);
}

static int is_file(const char *p)
{
    struct stat st;
    return p && stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int hd_exists(const char *aname);

/* a command on a handler's device: "\001" and its Amiga name */
static char *handler_command(const char *aname)
{
    if (!nmounts || !hd_exists(aname)) return NULL;
    size_t n = strlen(aname);
    char *r = malloc(n + 2);
    r[0] = 1;
    memcpy(r + 1, aname, n + 1);
    return r;
}

/* The resident list (Resident, AddSegment, FindSegment): struct Segment
 * { BPTR seg_Next; LONG seg_UC; BPTR seg_Seg; UBYTE seg_Name[] (BSTR) } */
static uint32_t seg_head;                          /* the first Segment, an address */

static int seg_name_eq(uint32_t s, const char *name)
{
    uint32_t n = rd8(s + 12);
    if (strlen(name) != n) return 0;
    for (uint32_t i = 0; i < n; i++)
        if (toupper(rd8(s + 13 + i)) != toupper((unsigned char)name[i])) return 0;
    return 1;
}

static uint32_t seg_find(const char *name, uint32_t start, int sys)
{
    uint32_t s = start ? BADDR(rd32(start)) : seg_head;
    for (; s; s = BADDR(rd32(s))) {
        int32_t uc = (int32_t)rd32(s + 4);
        if (seg_name_eq(s, name) && (sys ? uc < 0 : uc >= 0)) return s;
    }
    return 0;
}

NATIVE(dos_FindSegment)
{
    char *n = host_str(D(1));
    D(0) = seg_find(n, D(2), D(3) != 0);
    free(n);
    return 0;
}

NATIVE(dos_AddSegment)
{
    char *n = host_str(D(1));
    size_t l = strlen(n) > 255 ? 255 : strlen(n);
    uint32_t sz = (uint32_t)(13 + l + 3) & ~3u, s = mem_alloc(sz, MEMF_PUBLIC | MEMF_CLEAR);
    D(0) = 0;
    if (s) {
        wr32(s + 4, D(3) ? (uint32_t)-1 : 0);      /* CMD_SYSTEM or not in use */
        wr32(s + 8, D(2));
        wr8(s + 12, (uint32_t)l);
        for (size_t i = 0; i < l; i++) wr8(s + 13 + (uint32_t)i, (unsigned char)n[i]);
        if (seg_head) {                            /* at the end, as dos.library does */
            uint32_t t = seg_head;
            while (rd32(t)) t = BADDR(rd32(t));
            wr32(t, MKBADDR(s));
        } else seg_head = s;
        D(0) = DOSTRUE;
    }
    free(n);
    return 0;
}

NATIVE(dos_RemSegment)
{
    uint32_t s = D(1), *pp = &seg_head, prev = 0;
    D(0) = 0;
    if (!s || (int32_t)rd32(s + 4) > 0) return 0;  /* in use */
    for (uint32_t t = seg_head; t; prev = t, t = BADDR(rd32(t))) {
        if (t != s) continue;
        if (prev) wr32(prev, rd32(t)); else *pp = BADDR(rd32(t));
        mem_free(s, (uint32_t)(13 + rd8(s + 12) + 3) & ~3u);
        D(0) = DOSTRUE;
        break;
    }
    return 0;
}

static char *path_command(const char *name);
static char *find_command(const char *name)
{
    char *p;
    if (dos_is_whdload_name(name)) return strdup("\003");   /* ami68x's own WHDLoad (the end of this file) */
    if (strchr(name, ':') || strchr(name, '/')) {
        p = handler_command(name);
        if (p) return p;
        p = amiga_to_host(name, cur_dir_host());
        if (is_file(p)) return p;
        free(p);
        return NULL;
    }
    uint32_t rs = seg_find(name, 0, 0);
    if (rs) {                                      /* a resident command: "\002" + its Segment */
        char r[16];
        snprintf(r, sizeof r, "\002%x", rs);
        return strdup(r);
    }
    if ((p = handler_command(name))) return p;     /* the current directory is a handler's */
    p = amiga_to_host(name, cur_dir_host());
    if (is_file(p)) return p;
    free(p);
    for (int i = 0; i < ncmd_path; i++) {
        p = amiga_to_host(name, cmd_path[i]);
        if (is_file(p)) return p;
        free(p);
    }
    if ((p = path_command(name))) return p;       /* Path's directories */
    const char *cdir = assign_lookup("C");
    if (cdir) {
        p = amiga_to_host(name, cdir);
        if (is_file(p)) return p;
        free(p);
    }
    char cn[300];
    snprintf(cn, sizeof cn, "C:%.290s", name);    /* C: assigned to a handler's directory */
    return handler_command(cn);
}

static int32_t run_program(cpu_t *c, const char *hostpath, const char *name, const char *args,
                           uint32_t in, uint32_t out)
{
    int err = 0, onh = hostpath[0] == 1;           /* on a handler's device (find_command) */
    uint32_t res = hostpath[0] == 2 ? (uint32_t)strtoul(hostpath + 1, NULL, 16) : 0;   /* resident */
    uint32_t seg = res ? rd32(res + 8) : hostpath[0] == 3 ? dos_whdload_seglist()
                 : onh ? dos_load_seg_any(hostpath + 1, &err) : load_seg(hostpath, &err);
    if (res) wr32(res + 4, rd32(res + 4) + 1);     /* seg_UC: in use */
    if (!seg) { dos_ioerr_set(err ? (uint32_t)err : ERROR_OBJECT_NOT_FOUND); return -1; }
    if (child_depth >= 16) { if (!res) unload_seg(seg); dos_ioerr_set(ERROR_NO_FREE_STORE); return -1; }

    uint32_t pr = cur_proc(), cli = BADDR(rd32(pr + PR_CLI));
    /* save the caller's state */
    uint32_t regs[16];
    memcpy(regs, c->d, sizeof c->d);
    memcpy(regs + 8, c->a, sizeof c->a);
    uint32_t sr = get_sr(c), save_pc = c->pc;
    const insn_t *save_cur = c->cur;
    int save_depth = c->call_depth;
    char *old_line = arg_line, *old_name = prog_name;
    uint32_t old_args = rd32(pr + PR_ARGUMENTS), old_cis = rd32(pr + PR_CIS), old_cos = rd32(pr + PR_COS);
    uint32_t old_home = rd32(pr + PR_HOMEDIR), old_cd = rd32(pr + PR_CURRENTDIR);
    uint32_t old_lo = rd32(pr + TC_SPLOWER), old_hi = rd32(pr + TC_SPUPPER);
    uint32_t old_sigalloc = rd32(pr + TC_SIGALLOC), old_ret = rd32(pr + PR_RETURNADDR);
    uint32_t old_cmdname = cli ? rd32(cli + CLI_COMMANDNAME) : 0;
    uint32_t old_module = cli ? rd32(cli + CLI_MODULE) : 0;
    /* cli_Module: the command's seglist; a program that detaches (cback)
       takes its segments from there and clears it, so they stay loaded */
    if (cli && !res) wr32(cli + CLI_MODULE, seg);

    /* set up the child */
    size_t al = strlen(args);
    arg_line = malloc(al + 2);
    snprintf(arg_line, al + 2, "%s\n", args);
    uint32_t gargs = guest_strdup(arg_line);
    prog_name = strdup(name);
    wr32(pr + PR_ARGUMENTS, gargs);
    if (in) wr32(pr + PR_CIS, in);
    if (out) wr32(pr + PR_COS, out);
    uint32_t bname = guest_bstr(name);
    if (cli) wr32(cli + CLI_COMMANDNAME, bname);
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", hostpath);
    path_pop(dir);
    uint32_t home = res || hostpath[0] == 3 ? 0 : onh ? hd_parent_lock(hostpath + 1) : lk_new(dir, SHARED_LOCK);
    uint32_t cd = hd_lock_port(old_cd) ? hd_duplock(old_cd) : lk_new(cur_dir_host(), SHARED_LOCK);
    wr32(pr + PR_HOMEDIR, home);
    wr32(pr + PR_CURRENTDIR, cd);
    uint32_t stacksize = cli ? rd32(cli + CLI_DEFAULTSTACK) * 4 : 0;
    if (stacksize < 65536) stacksize = 65536;
    uint32_t stack = mem_alloc(stacksize, MEMF_PUBLIC);
    if (!stack) { if (!res) unload_seg(seg); dos_ioerr_set(ERROR_NO_FREE_STORE); return -1; }
    wr32(pr + TC_SPLOWER, stack);
    wr32(pr + TC_SPUPPER, stack + stacksize);
    wr32(pr + PR_RETURNADDR, stack + stacksize - 4);   /* entry sp + 4: startup codes unwind from it */

    if (g_verbose) warn("running %s %s", name, args);
    childctx_t ctx;
    child_stack[child_depth++] = &ctx;
    int32_t rc;
    if (setjmp(ctx.jb) == 0) {
        c->a[7] = stack + stacksize;
        push32(c, stacksize);                 /* 4(sp) = stack size */
        c->d[0] = (uint32_t)al + 1;
        c->a[0] = gargs;
        cpu_call(c, BADDR(seg) + 4);
        rc = (int32_t)c->d[0];
    } else {
        rc = ctx.code;                        /* Exit() */
        c->call_depth = save_depth;
        c->stop_run = 0;
        c->exit_req = 0;
        c->last_slot = NULL;
    }
    child_depth--;
    dos_flush_all();

    /* restore the caller */
    memcpy(c->d, regs, sizeof c->d);
    memcpy(c->a, regs + 8, sizeof c->a);
    set_sr(c, sr);
    c->pc = save_pc;
    c->cur = save_cur;
    wr32(pr + PR_ARGUMENTS, old_args);
    wr32(pr + PR_CIS, old_cis);
    wr32(pr + PR_COS, old_cos);
    wr32(pr + PR_HOMEDIR, old_home);
    wr32(pr + PR_CURRENTDIR, old_cd);
    wr32(pr + TC_SPLOWER, old_lo);
    wr32(pr + TC_SPUPPER, old_hi);
    wr32(pr + TC_SIGALLOC, old_sigalloc);
    wr32(pr + PR_RETURNADDR, old_ret);
    if (cli) wr32(cli + CLI_COMMANDNAME, old_cmdname);
    if (home) any_unlock(home);
    if (cd) any_unlock(cd);
    mem_free(BADDR(bname), (uint32_t)strlen(name) + 2);
    mem_free(gargs, (uint32_t)al + 2);
    mem_free(stack, stacksize);
    if (res) wr32(res + 4, rd32(res + 4) - 1);
    else if (!cli) unload_seg(seg);           /* also drops its translated code */
    else if (rd32(cli + CLI_MODULE)) unload_seg(rd32(cli + CLI_MODULE));   /* what the program left there */
    if (cli && !res) wr32(cli + CLI_MODULE, old_module);
    free(arg_line);
    arg_line = old_line;
    free(prog_name);
    prog_name = old_name;
    return rc;
}

static void out_str(uint32_t fh, const char *str)
{
    hfile_t *h = hf_get(fh ? fh : rd32(cur_proc() + PR_COS));
    if (!h) return;
    for (; *str; str++) hf_putc(h, (unsigned char)*str);
    hf_flush(h);
}

static int delete_one(const char *aname, int quiet, uint32_t out)
{
    char *p = amiga_to_host(aname, cur_dir_host());
    struct stat st;
    int ok = p && lstat(p, &st) == 0 && (S_ISDIR(st.st_mode) ? rmdir(p) : unlink(p)) == 0;
    if (!ok) dos_ioerr_set(p ? errno_to_dos(errno) : ERROR_OBJECT_NOT_FOUND);
    if (!quiet) {
        char msg[512];
        snprintf(msg, sizeof msg, ok ? "%s  Deleted\n" : "%s  Not Deleted - object not found\n", aname);
        out_str(out, msg);
    }
    free(p);
    return ok;
}

/* Built-in Delete: "Delete [QUIET] [ALL] [FORCE] file|pattern ..." */
static int32_t builtin_delete(const char *args, uint32_t out)
{
    tok_t toks[64];
    uint32_t err = 0;
    int n = tokenize(args, toks, 64, &err), quiet = 0, failed = 0;
    if (n < 0) return 20;
    for (int i = 0; i < n; i++) {
        if (!toks[i].quoted && (!strcasecmp(toks[i].s, "QUIET") || !strcasecmp(toks[i].s, "ALL") ||
                                !strcasecmp(toks[i].s, "FORCE"))) {
            if (!strcasecmp(toks[i].s, "QUIET")) quiet = 1;
            continue;
        }
    }
    for (int i = 0; i < n; i++) {
        const char *a = toks[i].s;
        if (!toks[i].quoted && (!strcasecmp(a, "QUIET") || !strcasecmp(a, "ALL") || !strcasecmp(a, "FORCE")))
            continue;
        if (!has_wild(a)) { failed |= !delete_one(a, quiet, out); continue; }
        /* pattern in the last component */
        const char *sl = strrchr(a, '/'), *co = strrchr(a, ':');
        const char *pat = sl && (!co || sl > co) ? sl + 1 : co ? co + 1 : a;
        char dirpart[PATH_MAX];
        snprintf(dirpart, sizeof dirpart, "%.*s", (int)(pat - a), a);
        size_t dl = strlen(dirpart);
        char *hd = amiga_to_host(dl && dirpart[dl - 1] == '/' ? (dirpart[dl - 1] = 0, dirpart) : dirpart, cur_dir_host());
        DIR *d = hd ? opendir(hd) : NULL;
        if (d) {
            struct dirent *e;
            while ((e = readdir(d))) {
                if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || !amiga_match(pat, e->d_name, 1)) continue;
                char full[PATH_MAX];
                snprintf(full, sizeof full, "%.*s%s", (int)(pat - a), a, e->d_name);
                failed |= !delete_one(full, quiet, out);
            }
            closedir(d);
        }
        free(hd);
    }
    for (int i = 0; i < n; i++) free(toks[i].s);
    return failed ? 10 : 0;
}

static int32_t spawn_shell(cpu_t *c, const char *text, uint32_t in, uint32_t out, int closeio);

/* Run one shell command line. Returns the command's return code, or -1. */
/* Resident [NAME] [FILE] [REMOVE] [ADD] [REPLACE] [PURE|FORCE] [SYSTEM]: a
 * command of the Shell itself on AmigaOS */
static int32_t builtin_resident(const char *args, uint32_t out)
{
    char buf[4096], *tok[8], *save = NULL, msg[400];
    int nt = 0, rem = 0, add = 0, sys = 0;
    snprintf(buf, sizeof buf, "%s", args);
    for (char *t = strtok_r(buf, " \t", &save); t; t = strtok_r(NULL, " \t", &save)) {
        if (*t == '"') { t++; size_t l = strlen(t); if (l && t[l - 1] == '"') t[l - 1] = 0; }
        if (!strcasecmp(t, "REMOVE")) rem = 1;
        else if (!strcasecmp(t, "ADD")) add = 1;
        else if (!strcasecmp(t, "SYSTEM")) sys = 1;
        else if (!strcasecmp(t, "REPLACE") || !strcasecmp(t, "PURE") || !strcasecmp(t, "FORCE")) ;
        else if (nt < 8) tok[nt++] = t;
    }
    if (!nt) {                                     /* the list */
        out_str(out, "NAME                          USECOUNT\n\n");
        for (uint32_t s = seg_head; s; s = BADDR(rd32(s))) {
            char nm[256];
            uint32_t n = rd8(s + 12);
            for (uint32_t k = 0; k < n; k++) nm[k] = (char)rd8(s + 13 + k);
            nm[n] = 0;
            int32_t uc = (int32_t)rd32(s + 4);
            if (uc >= 0) snprintf(msg, sizeof msg, "%-30s%d\n", nm, (int)uc);
            else snprintf(msg, sizeof msg, "%-30s%s\n", nm, uc == -2 ? "INTERNAL" : uc == -999 ? "DISABLED" : "SYSTEM");
            out_str(out, msg);
        }
        return 0;
    }
    const char *file = nt > 1 ? tok[1] : tok[0];
    const char *name = nt > 1 ? tok[0] : file;
    const char *fp = strrchr(name, '/') ? strrchr(name, '/') + 1 : strrchr(name, ':') ? strrchr(name, ':') + 1 : name;
    uint32_t old = seg_find(fp, 0, sys);
    if (rem) {
        if (!old) { snprintf(msg, sizeof msg, "Resident: %s not found\n", fp); out_str(out, msg); return 10; }
        if ((int32_t)rd32(old + 4) > 0) { snprintf(msg, sizeof msg, "Resident: %s is in use\n", fp); out_str(out, msg); return 10; }
        uint32_t seg = rd32(old + 8);
        wr32(old + 4, 0);
        uint32_t d1 = old;
        for (uint32_t *pp = &seg_head, prev = 0, t = seg_head; t; prev = t, t = BADDR(rd32(t)))
            if (t == d1) { if (prev) wr32(prev, rd32(t)); else *pp = BADDR(rd32(t)); break; }
        mem_free(old, (uint32_t)(13 + rd8(old + 12) + 3) & ~3u);
        unload_seg(seg);
        return 0;
    }
    if (old && !add && (int32_t)rd32(old + 4) > 0) { snprintf(msg, sizeof msg, "Resident: %s is in use\n", fp); out_str(out, msg); return 10; }
    char *host = find_command(file);
    int err = 0;
    uint32_t seg = !host || host[0] == 2 ? 0 : host[0] == 3 ? dos_whdload_seglist() : host[0] == 1 ? dos_load_seg_any(host + 1, &err) : load_seg(host, &err);
    free(host);
    if (!seg) { snprintf(msg, sizeof msg, "Resident: can't load %s\n", file); out_str(out, msg); dos_ioerr_set(err ? (uint32_t)err : ERROR_OBJECT_NOT_FOUND); return 20; }
    if (old && !add) {                             /* replace the old one */
        uint32_t oseg = rd32(old + 8);
        wr32(old + 8, seg);
        unload_seg(oseg);
        return 0;
    }
    char gname[256];
    snprintf(gname, sizeof gname, "%s", fp);
    uint32_t g = guest_strdup(gname);
    cpu_t dummy;
    memset(&dummy, 0, sizeof dummy);
    cpu_t *c = &dummy;
    D(1) = g; D(2) = seg; D(3) = sys;
    dos_AddSegment(c);
    mem_free(g, (uint32_t)strlen(gname) + 1);
    return 0;
}

/* ---- the Shell's internal commands (in ROM on AmigaOS 3.x) ---- */

static int32_t dos_call3(int (*fn)(cpu_t *), uint32_t d1, uint32_t d2, uint32_t d3);
static int32_t spawn_newshell(cpu_t *c, const char *window);

/* per process: the prompt and whether EndShell was given */
typedef struct { uint32_t pr; char prompt[80]; int end; } shellst_t;
static shellst_t shells[16];
static shellst_t *shell_state(void)
{
    uint32_t pr = cur_proc();
    shellst_t *f = NULL;
    for (int i = 0; i < 16; i++) {
        if (shells[i].pr == pr) return &shells[i];
        if (!f && !shells[i].pr) f = &shells[i];
    }
    if (!f) f = &shells[0];
    memset(f, 0, sizeof *f);
    f->pr = pr;
    snprintf(f->prompt, sizeof f->prompt, "%%N.%%S> ");
    return f;
}

/* the current directory's full name, "Workbench3.1:Utilities" */
static void cur_dir_name(char *out, size_t max)
{
    uint32_t l = rd32(cur_proc() + PR_CURRENTDIR), g = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR);
    if (dos_call3(dos_NameFromLock, l, g, 512)) { char *n = host_str(g); snprintf(out, max, "%s", n); free(n); }
    else snprintf(out, max, "SYS:");
    mem_free(g, 512);
}

void dos_cur_dir_name(char *out, size_t max) { cur_dir_name(out, max); }

static void unquote(char *t)
{
    size_t l = strlen(t);
    if (l >= 2 && t[0] == '"' && t[l - 1] == '"') { memmove(t, t + 1, l - 2); t[l - 2] = 0; }
}

/* 1 if cmd is an internal command (its return code in *rc) */
static int shell_internal(cpu_t *c, const char *cmd, const char *args, uint32_t out, int32_t *rc)
{
    char a[4096], msg[600];
    snprintf(a, sizeof a, "%s", args);
    *rc = 0;
    if (!strcasecmp(cmd, "cd")) {
        unquote(a);
        if (!*a) { cur_dir_name(msg, sizeof msg - 1); strcat(msg, "\n"); out_str(out, msg); return 1; }
        uint32_t l = dos_lock_amiga(a);
        int ok = l != 0;
        if (ok && !hd_lock_port(l)) { struct stat st; ok = stat(lk_path(l), &st) == 0 && S_ISDIR(st.st_mode); }
        if (!ok) {
            if (l) any_unlock(l);
            snprintf(msg, sizeof msg, "Can't find %s\n", a);
            out_str(out, msg);
            *rc = 10;
            return 1;
        }
        uint32_t pr = cur_proc(), old = rd32(pr + PR_CURRENTDIR);
        wr32(pr + PR_CURRENTDIR, l);
        if (old) any_unlock(old);
        return 1;
    }
    if (!strcasecmp(cmd, "echo")) {
        int noline = 0;
        size_t l = strlen(a);
        if (l >= 6 && !strcasecmp(a + l - 6, "NOLINE")) { noline = 1; a[l - 6] = 0; while (l > 6 && a[strlen(a) - 1] == ' ') a[strlen(a) - 1] = 0; }
        unquote(a);
        if (!noline) strcat(a, "\n");
        out_str(out, a);
        return 1;
    }
    if (!strcasecmp(cmd, "prompt")) {
        unquote(a);
        snprintf(shell_state()->prompt, sizeof shell_state()->prompt, "%.79s", *a ? a : "%N.%S> ");
        return 1;
    }
    if (!strcasecmp(cmd, "endcli") || !strcasecmp(cmd, "endshell")) { shell_state()->end = 1; return 1; }
    if (!strcasecmp(cmd, "why")) { out_str(out, "The last command did not set a return code\n"); return 1; }
    if (!strcasecmp(cmd, "newshell") || !strcasecmp(cmd, "newcli")) {
        const char *w = "CON:0/50//130/AmigaShell/CLOSE";
        char *k = NULL;
        for (char *q = a; *q && !k; q++) if (!strncasecmp(q, "WINDOW", 6)) k = q;
        char spec[256] = "";
        if (k) {
            k += 6;
            while (*k == ' ' || *k == '=') k++;
            size_t n = 0;
            int q = *k == '"';
            if (q) k++;
            while (*k && (q ? *k != '"' : *k != ' ') && n < sizeof spec - 1) spec[n++] = *k++;
            spec[n] = 0;
            if (*spec) w = spec;
        }
        *rc = spawn_newshell(c, w) > 0 ? 0 : 20;
        return 1;
    }
    return 0;
}

static int32_t shell_line(cpu_t *c, const char *line, uint32_t in, uint32_t out)
{
    const char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p || *p == ';' || *p == '\n') return 0;

    /* ">NIL: command": a redirection before the command goes after it */
    if (*p == '>' || *p == '<') {
        const char *q = p;
        while (*q == '>' || *q == '<') q++;
        while (*q == ' ') q++;
        while (*q && *q != ' ' && *q != '\t') q++;
        char moved[4096];
        const char *rest = q;
        while (*rest == ' ' || *rest == '\t') rest++;
        snprintf(moved, sizeof moved, "%s %.*s", rest, (int)(q - p), p);
        return shell_line(c, moved, in, out);
    }

    /* Run <command>: in a process of its own */
    if (!strncasecmp(p, "run", 3) && (p[3] == ' ' || p[3] == '\t')) {
        int32_t num = spawn_shell(c, p + 4, 0, out, 0);
        char msg[32];
        if (num > 0) { snprintf(msg, sizeof msg, "[CLI %d]\n", (int)num); out_str(out, msg); return 0; }
        return 20;
    }

    /* command name */
    char cmd[PATH_MAX];
    size_t n = 0;
    if (*p == '"') {
        p++;
        while (*p && *p != '"' && n < sizeof cmd - 1) cmd[n++] = *p++;
        if (*p == '"') p++;
    } else {
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && n < sizeof cmd - 1) cmd[n++] = *p++;
    }
    cmd[n] = 0;

    /* arguments, with I/O redirection taken out */
    char args[4096], rin[PATH_MAX] = "", rout[PATH_MAX] = "";
    int append = 0, inq = 0;
    size_t o = 0;
    while (*p == ' ' || *p == '\t') p++;
    while (*p && *p != '\n' && o < sizeof args - 1) {
        int tok_start = o == 0 || args[o - 1] == ' ' || args[o - 1] == '\t';
        if (!inq && tok_start && (*p == '>' || *p == '<')) {
            char *dst = *p == '<' ? rin : rout;
            if (*p == '>' && p[1] == '>') { append = 1; p++; }
            p++;
            while (*p == ' ') p++;
            size_t k = 0;
            int q = *p == '"';
            if (q) p++;
            while (*p && *p != '\n' && (q ? *p != '"' : (*p != ' ' && *p != '\t')) && k < PATH_MAX - 1) dst[k++] = *p++;
            dst[k] = 0;
            if (q && *p == '"') p++;
            while (*p == ' ' || *p == '\t') p++;
            continue;
        }
        if (*p == '"') inq = !inq;
        args[o++] = *p++;
    }
    while (o && (args[o - 1] == ' ' || args[o - 1] == '\t')) o--;
    args[o] = 0;

    uint32_t fin = 0, fout = 0;
    if (*rin && !(fin = open_amiga(rin, MODE_OLDFILE))) return -1;
    if (*rout) {
        fout = open_amiga(rout, append ? MODE_READWRITE : MODE_NEWFILE);
        if (!fout) { if (fin) hf_close(hf_get(fin)); return -1; }
        if (append) {
            hfile_t *h = hf_get(fout);
            if (h && h->port) hd_seek(h, 0, 1);
            else if (h && h->wfd >= 0) lseek(h->wfd, 0, SEEK_END);
        }
    }
    uint32_t use_in = fin ? fin : in, use_out = fout ? fout : out;

    int32_t rc;
    if (shell_internal(c, cmd, args, use_out, &rc)) {
        ;
    } else if (!strcasecmp(cmd, "delete")) {
        rc = builtin_delete(args, use_out);
    } else if (!strcasecmp(cmd, "mount")) {
        rc = builtin_mount(args, use_out);
    } else if (!strcasecmp(cmd, "resident")) {
        rc = builtin_resident(args, use_out);
    } else {
        char *host = find_command(cmd);
        if (!host) {
            char msg[PATH_MAX + 32];
            snprintf(msg, sizeof msg, "%s: Unknown command\n", cmd);
            out_str(use_out, msg);
            dos_ioerr_set(ERROR_OBJECT_NOT_FOUND);
            rc = 20;
        } else {
            rc = run_program(c, host, cmd, args, use_in, use_out);
            free(host);
        }
    }
    if (fin) { hfile_t *h = hf_get(fin); if (h) hf_close(h); }
    if (fout) { hfile_t *h = hf_get(fout); if (h) hf_close(h); }
    return rc;
}

/* ---- scripts: Execute, the Startup-Sequence ----
 * The Shell of AmigaOS 3.x runs these itself: If/Else/EndIf, Skip/Lab,
 * FailAt, Quit, Set/SetEnv and $variables, Path, Execute with its .KEY
 * template and <name$default> parameters. */

static int32_t sh_last_rc;                         /* the last command's return code */

/* the whole text of an Amiga file (malloc'd), NULL if it cannot be read */
static char *read_amiga_text(const char *aname)
{
    uint32_t fh = open_amiga(aname, MODE_OLDFILE);
    if (!fh) return NULL;
    hfile_t *h = hf_get(fh);
    size_t cap = 8192, n = 0;
    char *b = malloc(cap);
    for (;;) {
        if (n + 4097 > cap) { cap *= 2; b = realloc(b, cap); }
        int32_t r = hf_read(h, (uint8_t *)b + n, 4096);
        if (r <= 0) break;
        n += (size_t)r;
    }
    hf_close(h);
    b[n] = 0;
    return b;
}

/* a variable: the Shell's local ones first, then ENV: */
static char *sh_var(const char *name)
{
    var_t *v = var_find(name);
    if (v) return strdup(v->value);
    size_t len;
    char *e = env_file_read("ENV", name, &len);
    if (!e) {                                      /* ENV: on a handler's device */
        char an[300];
        snprintf(an, sizeof an, "ENV:%.290s", name);
        if (assign_lookup("ENV")) return NULL;
        e = read_amiga_text(an);
        if (!e) return NULL;
    }
    char *nl = strchr(e, '\n');
    if (nl) *nl = 0;
    return e;
}

static void sh_set_local(const char *name, const char *val)
{
    var_t *v = var_find(name);
    if (v) { free(v->value); v->value = strdup(val); }
    else if (nvars < 128) { vars[nvars].name = strdup(name); vars[nvars].value = strdup(val); nvars++; }
}

static void sh_unset_local(const char *name)
{
    var_t *v = var_find(name);
    if (!v) return;
    free(v->name); free(v->value);
    *v = vars[--nvars];
}

/* $name and ${name} replaced by their values (unknown ones stay) */
static void sh_expand(const char *in, char *out, size_t max)
{
    size_t o = 0;
    for (const char *p = in; *p && o < max - 1;) {
        if (*p == '*' && p[1] == '$') { out[o++] = '$'; p += 2; continue; }
        if (*p == '$' && (isalnum((unsigned char)p[1]) || p[1] == '_' || p[1] == '{')) {
            const char *q = p + 1;
            int br = *q == '{';
            if (br) q++;
            char nm[64];
            size_t k = 0;
            while ((isalnum((unsigned char)*q) || *q == '_' || *q == '.' ) && k < sizeof nm - 1) nm[k++] = *q++;
            nm[k] = 0;
            if (br && *q == '}') q++;
            char *v = sh_var(nm);
            if (v) {
                for (char *t = v; *t && o < max - 1; t++) out[o++] = *t;
                free(v);
                p = q;
                continue;
            }
        }
        out[o++] = *p++;
    }
    out[o] = 0;
}

/* the words of a line, quotes taken off */
static int sh_words(const char *line, char w[][256], int maxw)
{
    int n = 0;
    const char *p = line;
    while (*p && n < maxw) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p || *p == ';') break;
        size_t k = 0;
        if (*p == '"') {
            p++;
            while (*p && *p != '"') { if (*p == '*' && p[1]) { p++; if (*p == 'n' || *p == 'N') { if (k < 255) w[n][k++] = '\n'; p++; continue; } } if (k < 255) w[n][k++] = *p; p++; }
            if (*p == '"') p++;
        } else {
            while (*p && *p != ' ' && *p != '\t') { if (k < 255) w[n][k++] = *p; p++; }
        }
        w[n++][k] = 0;
    }
    return n;
}

static int sh_exists(const char *name)
{
    uint32_t l = dos_lock_amiga(name);
    if (!l) return 0;
    any_unlock(l);
    return 1;
}

/* If's condition */
static int sh_condition(char w[][256], int n)
{
    int neg = 0, val = 0, r = 0, i = 1;
    for (; i < n; i++) {
        if (!strcasecmp(w[i], "NOT")) neg = !neg;
        else if (!strcasecmp(w[i], "VAL")) val = 1;
        else break;
    }
    if (i >= n) return neg;
    if (!strcasecmp(w[i], "WARN")) r = sh_last_rc >= 5;
    else if (!strcasecmp(w[i], "ERROR")) r = sh_last_rc >= 10;
    else if (!strcasecmp(w[i], "FAIL")) r = sh_last_rc >= 20;
    else if (!strcasecmp(w[i], "EXISTS")) r = i + 1 < n && sh_exists(w[i + 1]);
    else if (i + 2 < n || (i + 2 <= n && i + 1 < n)) {
        const char *a = w[i], *op = i + 1 < n ? w[i + 1] : "", *b = i + 2 < n ? w[i + 2] : "";
        for (int k = i + 3; k < n; k++) if (!strcasecmp(w[k], "VAL")) val = 1;
        if (!strcasecmp(op, "NOT")) { neg = !neg; op = b; b = i + 3 < n ? w[i + 3] : ""; }
        long d = val ? strtol(a, NULL, 0) - strtol(b, NULL, 0) : strcasecmp(a, b);
        if (!strcasecmp(op, "EQ")) r = d == 0;
        else if (!strcasecmp(op, "GT")) r = d > 0;
        else if (!strcasecmp(op, "GE")) r = d >= 0;
    }
    return neg ? !r : r;
}

/* Path [dir ...] [ADD|SHOW|RESET|REMOVE]: directories on the disks too */
static char *sh_path[32];
static int nsh_path;

static char *path_command(const char *name)
{
    for (int i = 0; i < nsh_path; i++) {
        char an[600];
        size_t l = strlen(sh_path[i]);
        snprintf(an, sizeof an, "%s%s%s", sh_path[i], l && sh_path[i][l - 1] != ':' ? "/" : "", name);
        char *h = handler_command(an);
        if (h) return h;
        h = amiga_to_host(an, cur_dir_host());
        if (is_file(h)) return h;
        free(h);
    }
    return NULL;
}

static int32_t sh_path_cmd(char w[][256], int n, uint32_t out)
{
    int reset = 0, rem = 0, show = n == 1;
    for (int i = 1; i < n; i++) {
        if (!strcasecmp(w[i], "RESET")) reset = 1;
        else if (!strcasecmp(w[i], "REMOVE")) rem = 1;
        else if (!strcasecmp(w[i], "SHOW")) show = 1;
    }
    if (reset) { for (int i = 0; i < nsh_path; i++) free(sh_path[i]); nsh_path = 0; }
    for (int i = 1; i < n; i++) {
        if (!strcasecmp(w[i], "RESET") || !strcasecmp(w[i], "REMOVE") || !strcasecmp(w[i], "SHOW") ||
            !strcasecmp(w[i], "ADD") || !strcasecmp(w[i], "QUIET")) continue;
        int k = 0;
        while (k < nsh_path && strcasecmp(sh_path[k], w[i])) k++;
        if (rem) { if (k < nsh_path) { free(sh_path[k]); sh_path[k] = sh_path[--nsh_path]; } continue; }
        if (k == nsh_path && nsh_path < 32) sh_path[nsh_path++] = strdup(w[i]);
    }
    if (show) {
        out_str(out, "Current_Directory\n");
        for (int i = 0; i < nsh_path; i++) { out_str(out, sh_path[i]); out_str(out, "\n"); }
        out_str(out, "C:\n");
    }
    return 0;
}

static int32_t run_script_lines(cpu_t *c, char *text, const char *args, uint32_t in, uint32_t out, int as_file);

/* Execute file [args]: its .KEY template filled from the arguments */
static int32_t sh_execute(cpu_t *c, const char *file, const char *args, uint32_t in, uint32_t out)
{
    char *text = read_amiga_text(file);
    if (!text) {
        char s[400];
        snprintf(s, sizeof s, "S:%.390s", file);
        if (!strchr(file, ':')) text = read_amiga_text(s);
    }
    if (!text) {
        char msg[400];
        snprintf(msg, sizeof msg, "EXECUTE: can't open %.300s\n", file);
        out_str(out, msg);
        dos_ioerr_set(ERROR_OBJECT_NOT_FOUND);
        return 20;
    }
    int32_t rc = run_script_lines(c, text, args, in, out, 1);
    free(text);
    return rc;
}

/* the .KEY template's parameters: values from the arguments */
typedef struct { char name[32]; int sw, key, req; char val[256]; int set; } shkey_t;

static int sh_keys(const char *tmpl, const char *args, shkey_t *k, int maxk)
{
    int n = 0;
    char t[512];
    snprintf(t, sizeof t, "%s", tmpl);
    for (char *save = NULL, *it = strtok_r(t, ",", &save); it && n < maxk; it = strtok_r(NULL, ",", &save)) {
        while (*it == ' ') it++;
        memset(&k[n], 0, sizeof k[n]);
        char *sl = strchr(it, '/'), *eq = strchr(it, '=');
        if (eq && (!sl || eq < sl)) *eq = 0;          /* NAME=ALIAS/K: the first name */
        snprintf(k[n].name, sizeof k[n].name, "%.*s", sl ? (int)(sl - it) : (int)strlen(it), it);
        for (char *q = sl; q && *q; q++) {
            if (*q != '/') continue;
            char f = (char)toupper((unsigned char)q[1]);
            if (f == 'S') k[n].sw = 1; else if (f == 'K') k[n].key = 1; else if (f == 'A') k[n].req = 1;
        }
        n++;
    }
    char w[32][256];
    int nw = sh_words(args, w, 32), used[32] = { 0 };
    for (int i = 0; i < nw; i++)                      /* keywords and switches */
        for (int j = 0; j < n; j++) {
            size_t l = strlen(k[j].name);
            if (!l || strncasecmp(w[i], k[j].name, l)) continue;
            if (k[j].sw && !w[i][l]) { snprintf(k[j].val, sizeof k[j].val, "%s", k[j].name); k[j].set = used[i] = 1; break; }
            if (w[i][l] == '=') { snprintf(k[j].val, sizeof k[j].val, "%s", w[i] + l + 1); k[j].set = used[i] = 1; break; }
            if (!w[i][l] && i + 1 < nw && !k[j].sw) { snprintf(k[j].val, sizeof k[j].val, "%s", w[i + 1]); k[j].set = used[i] = used[i + 1] = 1; break; }
        }
    for (int i = 0, j = 0; i < nw; i++) {            /* the rest in order */
        if (used[i]) continue;
        while (j < n && (k[j].set || k[j].sw || k[j].key)) j++;
        if (j >= n) break;
        snprintf(k[j].val, sizeof k[j].val, "%.255s", w[i]);
        k[j].set = 1;
    }
    return n;
}

/* <name>, <name$default> (with the script's own brackets and dollar) */
static void sh_params(const char *in, char *out, size_t max, shkey_t *k, int nk, char bra, char ket, char dol, shkey_t *defs, int nd)
{
    size_t o = 0;
    for (const char *p = in; *p && o < max - 1;) {
        if (*p == bra) {
            const char *e = strchr(p + 1, ket);
            if (e) {
                char nm[128], def[256] = "";
                size_t l = (size_t)(e - p - 1);
                if (l >= sizeof nm) l = sizeof nm - 1;
                memcpy(nm, p + 1, l); nm[l] = 0;
                char *d = strchr(nm, dol);
                int hasdef = d != NULL;
                if (d) { *d = 0; snprintf(def, sizeof def, "%s", d + 1); }
                int known = 0;
                const char *v = NULL;
                for (int i = 0; i < nk; i++) if (!strcasecmp(k[i].name, nm)) { known = 1; if (k[i].set) v = k[i].val; }
                if (!v) for (int i = 0; i < nd; i++) if (!strcasecmp(defs[i].name, nm)) { known = 1; v = defs[i].val; }
                if (!strcmp(nm, "$$")) { known = 1; v = "1"; }
                if (known || hasdef) {
                    if (!v) v = def;
                    for (; *v && o < max - 1; v++) out[o++] = *v;
                    p = e + 1;
                    continue;
                }
            }
        }
        out[o++] = *p++;
    }
    out[o] = 0;
}

/* commands that would program the Amiga's hardware, done by ami68x already */
static int sh_skipped(const char *cmd)
{
    const char *b = cmd;
    for (const char *q = cmd; *q; q++) if (*q == ':' || *q == '/') b = q + 1;
    if (!strcasecmp(b, "SetPatch")) return 1;     /* patches for the ROM: ami68x's libraries need none */
    return !strncasecmp(cmd, "DEVS:Monitors/", 14); /* monitor drivers: the display is the host's */
}

static int32_t run_script_lines(cpu_t *c, char *text, const char *args, uint32_t in, uint32_t out, int as_file)
{
    char *lines[4096];
    int nl = 0;
    for (char *save = NULL, *l = strtok_r(text, "\n", &save); l && nl < 4096; l = strtok_r(NULL, "\n", &save)) {
        size_t k = strlen(l);
        if (k && l[k - 1] == '\r') l[k - 1] = 0;
        lines[nl++] = l;
    }
    shkey_t keys[32], defs[16];
    int nk = 0, nd = 0, first = 0;
    char bra = '<', ket = '>', dol = '$';
    if (as_file) {                                 /* the directives at the top */
        for (; first < nl && lines[first][0] == '.'; first++) {
            char w[4][256];
            int n = sh_words(lines[first], w, 4);
            if (!n) continue;
            if (!strcasecmp(w[0], ".KEY") || !strcasecmp(w[0], ".K")) {
                const char *t = lines[first] + strlen(w[0]);
                while (*t == ' ' || *t == '\t') t++;
                nk = sh_keys(t, args ? args : "", keys, 32);
            } else if ((!strcasecmp(w[0], ".BRA")) && n > 1) bra = w[1][0];
            else if ((!strcasecmp(w[0], ".KET")) && n > 1) ket = w[1][0];
            else if ((!strcasecmp(w[0], ".DOLLAR") || !strcasecmp(w[0], ".DOL")) && n > 1) dol = w[1][0];
            else if ((!strcasecmp(w[0], ".DEF") || !strcasecmp(w[0], ".DEFAULT")) && n > 2 && nd < 16) {
                snprintf(defs[nd].name, sizeof defs[nd].name, "%.31s", w[1]);
                snprintf(defs[nd].val, sizeof defs[nd].val, "%s", w[2]);
                nd++;
            }
        }
    }
    int failat = 10, depth = 0, off = 0;           /* off: If levels whose branch is not taken */
    int32_t rc = 0;
    unsigned char taken[64] = { 0 };
    for (int i = first; i < nl; i++) {
        if (shell_state()->end) break;
        char pl[4096], line[4096], w[16][256];
        if (as_file && nk + nd) sh_params(lines[i], pl, sizeof pl, keys, nk, bra, ket, dol, defs, nd);
        else snprintf(pl, sizeof pl, "%s", lines[i]);
        sh_expand(pl, line, sizeof line);
        int n = sh_words(line, w, 16);
        if (!n) continue;
        const char *cmd = w[0];
        if (!strcasecmp(cmd, "If")) {
            if (depth < 64) { taken[depth] = !off && sh_condition(w, n); if (!taken[depth] && !off) off = depth + 1; }
            depth++;
            continue;
        }
        if (!strcasecmp(cmd, "Else")) {
            if (depth && (!off || off == depth)) {
                if (off == depth) { off = 0; taken[depth - 1] = 1; }
                else off = depth;
            }
            continue;
        }
        if (!strcasecmp(cmd, "EndIf")) {
            if (depth) { if (off == depth) off = 0; depth--; }
            continue;
        }
        if (off) continue;
        if (!strcasecmp(cmd, "Lab")) continue;
        if (!strcasecmp(cmd, "Skip")) {
            const char *lab = n > 1 && strcasecmp(w[1], "BACK") ? w[1] : "";
            int back = n > 1 && !strcasecmp(w[n - 1], "BACK"), found = -1;
            for (int j = back ? first : i + 1; j < nl && found < 0; j++) {
                char lw[2][256];
                int m = sh_words(lines[j], lw, 2);
                if (m && !strcasecmp(lw[0], "Lab") && (!*lab || (m > 1 && !strcasecmp(lw[1], lab)))) found = j;
            }
            if (found < 0) { out_str(out, "SKIP: label not found\n"); rc = 10; break; }
            i = found;
            depth = 0; off = 0;
            continue;
        }
        if (!strcasecmp(cmd, "Quit")) { rc = n > 1 ? atoi(w[1]) : 0; break; }
        if (!strcasecmp(cmd, "FailAt")) {
            if (n > 1) failat = atoi(w[1]);
            else { char m[64]; snprintf(m, sizeof m, "Fail limit: %d\n", failat); out_str(out, m); }
            continue;
        }
        int32_t r = 0;
        if (!strcasecmp(cmd, "Set") || !strcasecmp(cmd, "SetEnv")) {
            int env = !strcasecmp(cmd, "SetEnv");
            if (n > 1) {
                const char *v = line;                  /* the value: the rest of the line as written */
                while (*v == ' ' || *v == '\t') v++;
                v += strlen(cmd); while (*v == ' ' || *v == '\t') v++;
                if (*v == '"') { v = w[2]; }
                else { v += strlen(w[1]); while (*v == ' ' || *v == '\t') v++; }
                char val[1024];
                snprintf(val, sizeof val, "%s", n > 2 ? v : "");
                size_t l = strlen(val);
                while (l && (val[l - 1] == ' ' || val[l - 1] == '\t')) val[--l] = 0;
                if (env) {
                    char an[300];
                    snprintf(an, sizeof an, "ENV:%.290s", w[1]);
                    if (assign_lookup("ENV")) env_file_write("ENV", w[1], val, l);
                    else { uint32_t fh = open_amiga(an, MODE_NEWFILE); if (fh) { out_str(fh, val); hf_close(hf_get(fh)); } }
                } else sh_set_local(w[1], val);
            }
        } else if (!strcasecmp(cmd, "UnSet")) { if (n > 1) sh_unset_local(w[1]); }
        else if (!strcasecmp(cmd, "UnSetEnv")) {
            if (n > 1) { char an[300]; snprintf(an, sizeof an, "ENV:%.290s", w[1]); char *h = amiga_to_host(an, cur_dir_host()); if (h) { unlink(h); free(h); } }
        } else if (!strcasecmp(cmd, "Get") || !strcasecmp(cmd, "GetEnv")) {
            char *v = n > 1 ? (!strcasecmp(cmd, "Get") && var_find(w[1]) ? strdup(var_find(w[1])->value) : sh_var(w[1])) : NULL;
            if (v) { out_str(out, v); out_str(out, "\n"); free(v); } else r = 5;
        } else if (!strcasecmp(cmd, "Path")) r = sh_path_cmd(w, n, out);
        else if (!strcasecmp(cmd, "Stack") || !strcasecmp(cmd, "Alias") || !strcasecmp(cmd, "UnAlias")) r = 0;
        else if (!strcasecmp(cmd, "Ask")) r = 0;
        else if (sh_skipped(cmd)) r = 0;
        else {
            const char *b = cmd;
            for (const char *q = cmd; *q; q++) if (*q == ':' || *q == '/') b = q + 1;
            if (!strcasecmp(b, "Execute") && n > 1) {
                const char *a = strstr(line, w[1]);       /* the arguments after the file's name */
                a = a ? a + strlen(w[1]) : "";
                if (*a == '"') a++;
                r = sh_execute(c, w[1], a, in, out);
            } else {
                r = shell_line(c, line, in, out);
                if (r < 0) r = 20;
            }
        }
        sh_last_rc = rc = r;
        if (r >= failat) {
            char m[300];
            snprintf(m, sizeof m, "%.200s failed returncode %d\n", cmd, (int)r);
            if (as_file) out_str(out, m);
            break;
        }
    }
    return rc;
}

static int32_t shell_script(cpu_t *c, const char *text, uint32_t in, uint32_t out)
{
    char *copy = strdup(text);
    int32_t rc = run_script_lines(c, copy, NULL, in, out, 0);
    free(copy);
    return rc;
}

/* ami68x -M DH0=disk.hdf DH0: boots the disk: its S:Startup-Sequence */
int dos_boot_script(const char *file)
{
    uint32_t pr = cur_proc();
    return sh_execute(&g_cpu, file, "", rd32(pr + PR_CIS), rd32(pr + PR_COS));
}

/* ------------------------------------------------------------------ */
/* File notification: StartNotify/EndNotify. A file closed after writing,
 * deleted or renamed through dos.library (or SetVar) notifies the requests
 * on it, or on the directory holding it, with a NotifyMessage or a signal.
 * IPrefs learns this way that a preferences editor saved. */

#define NRF_SEND_MESSAGE   1u
#define NRF_SEND_SIGNAL    2u
#define NRF_WAIT_REPLY     8u
#define NRF_NOTIFY_INITIAL 16u
#define NR_FLAGS 12
#define NR_PORT 16
#define NR_SIGNUM 20
#define NR_MSGCOUNT 40
#define MAXNOTIFY 128

typedef struct { uint32_t nr; char *path; uint32_t msg; int pending; } notify_t;
static notify_t notes[MAXNOTIFY];

/* a host path in one spelling: its directory made real, the name kept */
static char *canon_path(const char *p)
{
    char r[PATH_MAX];
    if (realpath(p, r)) return strdup(r);
    char d[PATH_MAX];
    snprintf(d, sizeof d, "%s", p);
    char *sl = strrchr(d, '/');
    if (!sl) return strdup(p);
    *sl = 0;
    if (!realpath(*d ? d : "/", r)) return strdup(p);
    size_t n = strlen(r);
    snprintf(r + n, sizeof r - n, "/%s", sl + 1);
    return strdup(r);
}

/* a message the owner replied (ReplyMsg with no reply port leaves NT_FREEMSG) */
static void notify_reap(notify_t *n)
{
    if (n->msg && rd8(n->msg + LN_TYPE) == NT_FREEMSG) {
        mem_free(n->msg, 38);
        n->msg = 0;
        if (rd32(n->nr + NR_MSGCOUNT)) wr32(n->nr + NR_MSGCOUNT, rd32(n->nr + NR_MSGCOUNT) - 1);
    }
}

static void notify_send(notify_t *n)
{
    uint32_t nr = n->nr, fl = rd32(nr + NR_FLAGS);
    if (fl & NRF_SEND_SIGNAL) { exec_signal(rd32(nr + NR_PORT), 1u << (rd8(nr + NR_SIGNUM) & 31)); return; }
    if (!(fl & NRF_SEND_MESSAGE) || !rd32(nr + NR_PORT)) return;
    notify_reap(n);
    if (n->msg) {                       /* the last one is not back yet */
        if (fl & NRF_WAIT_REPLY) { n->pending = 1; return; }
        n->msg = 0;                     /* left to its owner: freed by nobody */
    }
    uint32_t m = mem_alloc(38, MEMF_PUBLIC | MEMF_CLEAR);
    if (!m) return;
    wr16(m + 18, 38);                   /* mn_Length; mn_ReplyPort 0 */
    wr32(m + 20, 0x40000000);           /* nm_Class: NOTIFY_CLASS */
    wr16(m + 24, 0x1234);               /* nm_Code: NOTIFY_CODE */
    wr32(m + 26, nr);                   /* nm_NReq */
    wr32(nr + NR_MSGCOUNT, rd32(nr + NR_MSGCOUNT) + 1);
    n->msg = m;
    n->pending = 0;
    exec_put_msg(rd32(nr + NR_PORT), m);
}

static void notify_changed(const char *hostpath)
{
    static int any;
    if (!any) { for (int i = 0; i < MAXNOTIFY; i++) if (notes[i].nr) any = 1; if (!any) return; }
    char *c = canon_path(hostpath), *dir = strdup(c), *sl = strrchr(dir, '/');
    if (sl) *sl = 0;
    for (int i = 0; i < MAXNOTIFY; i++)
        if (notes[i].nr && notes[i].path && (!strcasecmp(notes[i].path, c) || !strcasecmp(notes[i].path, dir)))   /* Amiga names: any case */
            notify_send(&notes[i]);
    free(c);
    free(dir);
}

/* replies came back: what waited for them goes now */
static void notify_poll(void)
{
    for (int i = 0; i < MAXNOTIFY; i++)
        if (notes[i].nr && notes[i].pending) {
            notify_reap(&notes[i]);
            if (!notes[i].msg) notify_send(&notes[i]);
        }
}

NATIVE(dos_StartNotify)
{
    uint32_t nr = D(1);
    notify_t *n = NULL;
    for (int i = 0; i < MAXNOTIFY && !n; i++) if (!notes[i].nr) n = &notes[i];
    if (!n || !mem_valid(nr, 48) || !rd32(nr)) { dos_ioerr_set(ERROR_NO_FREE_STORE); D(0) = 0; return 0; }
    char *host = resolve(rd32(nr));
    n->nr = nr; n->msg = 0; n->pending = 0;
    n->path = host ? canon_path(host) : NULL;
    wr32(nr + NR_MSGCOUNT, 0);
    uint32_t fn = rd32(nr + 4);         /* nr_FullName: the name as given */
    if (!fn) wr32(nr + 4, guest_strdup((const char *)H(rd32(nr))));
    struct stat st;
    if ((rd32(nr + NR_FLAGS) & NRF_NOTIFY_INITIAL) && host && stat(host, &st) == 0) notify_send(n);
    free(host);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_EndNotify)
{
    for (int i = 0; i < MAXNOTIFY; i++)
        if (notes[i].nr == D(1)) {
            free(notes[i].path);
            notes[i] = (notify_t){ 0 };
        }
    return 0;
}

/* a command run before the program, as the Startup-Sequence runs IPrefs before LoadWB */
int dos_boot_command(const char *line)
{
    char *h = find_command(line);
    if (!h) return -1;
    free(h);
    return shell_line(&g_cpu, line, 0, rd32(cur_proc() + PR_COS));
}

/* SystemTagList(command, tags) */
NATIVE(dos_SystemTagList)
{
    uint32_t in = 0, out = 0, async = 0;
    for (uint32_t t = D(2); t;) {
        uint32_t tag = rd32(t), val = rd32(t + 4);
        if (tag == 0) break;                          /* TAG_DONE */
        if (tag == 2) { t = val; continue; }          /* TAG_MORE */
        if (tag == 3) { t += 8 * (val + 1); continue; } /* TAG_SKIP */
        if (tag == 0x80000021u) in = val;              /* SYS_Input */
        if (tag == 0x80000022u) out = val;             /* SYS_Output */
        if (tag == 0x80000023u) async = val;           /* SYS_Asynch */
        t += 8;
    }
    char *cmd = host_str(D(1));
    if (async) {                                       /* runs on: the handles are its own now */
        D(0) = spawn_shell(c, cmd, in, out, 1) > 0 ? 0 : (uint32_t)-1;
        free(cmd);
        return 0;
    }
    D(0) = (uint32_t)shell_script(c, cmd, in, out);
    free(cmd);
    return 0;
}

/* Execute(string, input, output) */
NATIVE(dos_Execute)
{
    char *cmd = host_str(D(1));
    shell_script(c, cmd, D(2), D(3));
    free(cmd);
    D(0) = DOSTRUE;
    return 0;
}
/* ------------------------------------------------------------------ */
/* Processes: CreateNewProc / CreateProc start a new exec task with a  */
/* Process structure; it runs concurrently (os_task.c).               */

#define NP_Seglist     0x800003E9u
#define NP_FreeSeglist 0x800003EAu
#define NP_Entry       0x800003EBu
#define NP_Input       0x800003ECu
#define NP_Output      0x800003EDu
#define NP_CloseInput  0x800003EEu
#define NP_CloseOutput 0x800003EFu
#define NP_Error       0x800003F0u
#define NP_CloseError  0x800003F1u
#define NP_CurrentDir  0x800003F2u
#define NP_StackSize   0x800003F3u
#define NP_Name        0x800003F4u
#define NP_Priority    0x800003F5u
#define NP_ConsoleTask 0x800003F6u
#define NP_WindowPtr   0x800003F7u
#define NP_HomeDir     0x800003F8u
#define NP_Cli         0x800003FAu
#define NP_CommandName 0x800003FCu
#define NP_Arguments   0x800003FDu
#define NP_ExitCode    0x80000400u
#define NP_ExitData    0x80000401u
#define PR_FLAGS 192
#define PR_EXITCODE 196
#define PR_EXITDATA 200

void *dos_ctx_new(void) { return calloc(1, sizeof(dosctx_t)); }
void dos_ctx_switch(void *ctx) { dc = ctx ? ctx : &dc_main; }
void dos_ctx_free(void *ctx)
{
    dosctx_t *x = ctx;
    if (!x) return;
    free(x->pname);
    free(x->aline);
    free(x);
}

static uint32_t next_tag_dos(uint32_t *pp)
{
    for (int guard = 0; guard < 1000; guard++) {
        uint32_t p = *pp;
        if (!p) return 0;
        uint32_t tag = rd32(p);
        switch (tag) {
        case 0: return 0;
        case 1: *pp = p + 8; continue;                      /* TAG_IGNORE */
        case 2: *pp = rd32(p + 4); continue;                /* TAG_MORE */
        case 3: *pp = p + 8 + 8 * rd32(p + 4); continue;    /* TAG_SKIP */
        default: *pp = p + 8; return p;
        }
    }
    return 0;
}

static uint32_t new_process(cpu_t *c, uint32_t tags, int *ok)
{
    (void)c;
    uint32_t parent = cur_proc();
    uint32_t seglist = 0, entry = 0, stacksize = 4000, name = 0, args = 0, cmdname = 0;
    uint32_t in = 0, out = 0, err = 0, curdir = 0, homedir = 0, exitcode = 0, exitdata = 0, winptr = rd32(parent + PR_WINDOWPTR);
    int have_in = 0, have_out = 0, have_err = 0, have_cd = 0, have_home = 0, have_free = 0;
    int closein = 1, closeout = 1, closeerr = 1, freeseg = 0, cli = 0, pri = 0;
    for (uint32_t p = tags, t; (t = next_tag_dos(&p));) {
        uint32_t v = rd32(t + 4);
        switch (rd32(t)) {
        case NP_Seglist: seglist = v; break;
        case NP_FreeSeglist: freeseg = v != 0; have_free = 1; break;
        case NP_Entry: entry = v; break;
        case NP_Input: in = v; have_in = 1; break;
        case NP_Output: out = v; have_out = 1; break;
        case NP_Error: err = v; have_err = 1; break;
        case NP_CloseInput: closein = v != 0; break;
        case NP_CloseOutput: closeout = v != 0; break;
        case NP_CloseError: closeerr = v != 0; break;
        case NP_CurrentDir: curdir = v; have_cd = 1; break;
        case NP_HomeDir: homedir = v; have_home = 1; break;
        case NP_StackSize: stacksize = v; break;
        case NP_Name: name = v; break;
        case NP_Priority: pri = (int)(int8_t)v; break;
        case NP_WindowPtr: winptr = v; break;
        case NP_Cli: cli = v != 0; break;
        case NP_CommandName: cmdname = v; break;
        case NP_Arguments: args = v; break;
        case NP_ExitCode: exitcode = v; break;
        case NP_ExitData: exitdata = v; break;
        }
    }
    *ok = 0;
    if (!seglist && !entry) return 0;
    if (seglist && !have_free) freeseg = 1;
    if (stacksize < 8192) stacksize = 8192;
    stacksize = (stacksize + 3) & ~3u;
    /* defaults: NIL: for input and output, as AmigaDOS does */
    if (!have_in) { in = open_special("NIL:", 1005); closein = 1; }
    if (!have_out) { out = open_special("NIL:", 1006); closeout = 1; }
    if (!have_err) { err = out; closeerr = 0; }
    if (!have_cd) {
        uint32_t pcd = rd32(parent + PR_CURRENTDIR);
        curdir = hd_lock_port(pcd) ? hd_duplock(pcd) : lk_new(lk_path(pcd), SHARED_LOCK);
    }
    if (!have_home && rd32(parent + PR_HOMEDIR)) homedir = lk_new(lk_path(rd32(parent + PR_HOMEDIR)), SHARED_LOCK);

    uint32_t pr = mem_alloc(228, MEMF_PUBLIC | MEMF_CLEAR);
    char *hname = name ? host_str(name) : strdup("New Process");
    wr8(pr + LN_TYPE, NT_PROCESS);
    wr8(pr + LN_PRI, (uint32_t)pri);
    wr32(pr + LN_NAME, guest_strdup(hname));
    wr32(pr + TC_SIGALLOC, 0x0000FFFF);
    list_init(pr + 74);
    wr8(pr + PR_MSGPORT + LN_TYPE, NT_MSGPORT);
    wr8(pr + PR_MSGPORT + MP_SIGBIT, 8);
    wr32(pr + PR_MSGPORT + MP_SIGTASK, pr);
    list_init(pr + PR_MSGPORT + MP_MSGLIST);
    list_init(pr + 208);
    wr32(pr + PR_STACKSIZE, stacksize);
    wr32(pr + PR_CONSOLETASK, rd32(parent + PR_CONSOLETASK));
    wr32(pr + PR_WINDOWPTR, winptr);
    wr32(pr + PR_CIS, in);
    wr32(pr + PR_COS, out);
    wr32(pr + PR_CES, err);
    wr32(pr + PR_CURRENTDIR, curdir);
    wr32(pr + PR_HOMEDIR, homedir);
    wr32(pr + PR_EXITCODE, exitcode);
    wr32(pr + PR_EXITDATA, exitdata);
    static int tasknum = 1;
    wr32(pr + 140, (uint32_t)++tasknum);
    char *hargs = args ? host_str(args) : strdup("");
    wr32(pr + PR_ARGUMENTS, guest_strdup(hargs));
    if (cli) {
        uint32_t pcli = BADDR(rd32(parent + PR_CLI)), ncli = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
        if (pcli) for (uint32_t i = 0; i < 64; i += 4) wr32(ncli + i, rd32(pcli + i));
        char *cn = cmdname ? host_str(cmdname) : strdup(hname);
        wr32(ncli + CLI_COMMANDNAME, guest_bstr(cn));
        free(cn);
        if (!pcli) { wr32(ncli + CLI_SETNAME, guest_bstr("SYS:")); wr32(ncli + CLI_DEFAULTSTACK, stacksize / 4); }
        wr32(ncli + CLI_STANDARDINPUT, in);
        wr32(ncli + CLI_CURRENTINPUT, in);
        wr32(ncli + CLI_STANDARDOUTPUT, out);
        wr32(ncli + CLI_CURRENTOUTPUT, out);
        wr32(ncli + CLI_MODULE, seglist);
        wr32(pr + PR_CLI, MKBADDR(ncli));
    }
    uint32_t stack = mem_alloc(stacksize, MEMF_PUBLIC);
    if (!stack) { free(hname); free(hargs); return 0; }
    uint32_t top = stack + stacksize;
    wr32(pr + TC_SPLOWER, stack);
    wr32(pr + TC_SPUPPER, top);
    static uint32_t exit_stub;
    if (!exit_stub) exit_stub = hle_stub_for("dos.library", "__process_exit");
    wr32(top - 8, exit_stub);                      /* return address */
    wr32(top - 4, stacksize);                      /* 4(sp) = stack size */
    wr32(pr + PR_RETURNADDR, top - 4);           /* entry sp + 4, as on an Amiga */

    dosctx_t *x = dos_ctx_new();
    x->pname = strdup(hname);
    size_t al = strlen(hargs);
    x->aline = malloc(al + 2);
    snprintf(x->aline, al + 2, "%s%s", hargs, al && hargs[al - 1] == '\n' ? "" : "\n");
    x->in = closein ? in : 0;
    x->out = closeout ? out : 0;
    x->err = closeerr && err != out ? err : 0;
    x->curdir = curdir;
    x->homedir = homedir;
    x->seglist = freeseg ? seglist : 0;
    x->stack = stack;
    x->stacksize = stacksize;
    x->exitcode = exitcode;
    x->exitdata = exitdata;

    cpu_t init;
    cpu_reset(&init);
    init.a[7] = top - 8;
    init.d[0] = (uint32_t)al;
    init.a[0] = rd32(pr + PR_ARGUMENTS);
    init.a[6] = g_execbase;
    init.pc = entry ? entry : BADDR(seglist) + 4;
    if (g_verbose) warn("CreateNewProc: \"%s\" at $%08x", hname, init.pc);
    free(hname);
    free(hargs);
    if (!exec_spawn(pr, &init, x)) { dos_ctx_free(x); return 0; }
    *ok = 1;
    return pr;
}

/* the end of a process: its code returned, or it called Exit() */
__attribute__((noreturn)) void dos_process_exit(int code)
{
    cpu_t *c = &g_cpu;
    dosctx_t *x = dc;
    if (x->exitcode) {                              /* NP_ExitCode(rc, data) */
        c->d[0] = (uint32_t)code;
        c->d[1] = x->exitdata;
        cpu_call(c, x->exitcode);
    }
    dos_flush_all();
    uint32_t hs[3] = { x->in, x->out, x->err };
    for (int i = 0; i < 3; i++) {
        hfile_t *h = hs[i] ? hf_get(hs[i]) : NULL;
        if (h && hs[i] != fh_stdin && hs[i] != fh_stdout && hs[i] != fh_stderr) hf_close(h);
    }
    if (x->curdir) lk_free(x->curdir);
    if (x->homedir) lk_free(x->homedir);
    if (x->seglist) unload_seg(x->seglist);
    x->in = x->out = x->err = x->curdir = x->homedir = x->seglist = 0;
    exec_task_exit();                               /* the guest stack goes with the task */
}

NATIVE(dos_ProcessExit) { dos_process_exit((int)D(0)); }

/* entry of a background shell process: run the command line it was given */
NATIVE(dos_ShellEntry)
{
    char *text = host_str(A(0));
    uint32_t pr = cur_proc();
    D(0) = (uint32_t)shell_script(c, text, rd32(pr + PR_CIS), rd32(pr + PR_COS));
    free(text);
    return 0;
}

/* NewShell: a process with a console window of its own, reading command
 * lines until EndShell or the window's close gadget */
NATIVE(dos_NewShellEntry)
{
    char *spec = host_str(A(0));
    uint32_t pr = cur_proc();
    uint32_t con = open_amiga(spec, MODE_NEWFILE);
    free(spec);
    if (!con) { D(0) = 20; return 0; }
    wr32(pr + PR_CIS, con);
    wr32(pr + PR_COS, con);
    uint32_t sys = dos_lock_amiga("SYS:"), old = rd32(pr + PR_CURRENTDIR);   /* a new Shell starts in SYS: */
    if (sys) { wr32(pr + PR_CURRENTDIR, sys); if (old) any_unlock(old); }
    hfile_t *h = hf_get(con);
    shellst_t *st = shell_state();
    int num = (int)rd32(pr + 140);
    while (!st->end) {
        char pr_txt[300], dir[256];
        cur_dir_name(dir, sizeof dir);
        size_t o = 0;
        for (const char *q = st->prompt; *q && o < sizeof pr_txt - 64; q++) {
            if (*q == '%' && (q[1] == 'N' || q[1] == 'n')) { o += (size_t)snprintf(pr_txt + o, sizeof pr_txt - o, "%d", num); q++; }
            else if (*q == '%' && (q[1] == 'S' || q[1] == 's')) { o += (size_t)snprintf(pr_txt + o, sizeof pr_txt - o, "%s", dir); q++; }
            else pr_txt[o++] = *q;
        }
        pr_txt[o] = 0;
        out_str(con, pr_txt);
        char line[1024];
        size_t n = 0;
        int got = 0;
        uint8_t ch;
        while (n < sizeof line - 1 && (got = hf_read(h, &ch, 1)) == 1 && ch != '\n') line[n++] = (char)ch;
        line[n] = 0;
        if (got <= 0 && !n) break;                   /* the window was closed */
        shell_line(c, line, con, con);
        st = shell_state();
    }
    st->pr = 0;
    wr32(pr + PR_CIS, 0);
    wr32(pr + PR_COS, 0);
    hf_close(h);
    D(0) = 0;
    return 0;
}

static int32_t spawn_newshell(cpu_t *c, const char *window)
{
    static uint32_t entry;
    if (!entry) entry = hle_stub_for("dos.library", "__newshell_entry");
    uint32_t gw = guest_strdup(window), name = guest_strdup("Shell Process");
    uint32_t nil = open_special("NIL:", 1005);
    uint32_t pairs[][2] = {
        { NP_Entry, entry }, { NP_Arguments, gw }, { NP_Name, name }, { NP_Cli, 1 },
        { NP_Input, nil }, { NP_Output, 0 }, { NP_CloseInput, 1 }, { NP_CloseOutput, 0 },
        { NP_StackSize, 65536 }, { 0, 0 } };
    uint32_t n = sizeof pairs / sizeof *pairs, t = mem_alloc(8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    for (uint32_t i = 0; i < n; i++) { wr32(t + 8 * i, pairs[i][0]); wr32(t + 8 * i + 4, pairs[i][1]); }
    int ok;
    uint32_t np = new_process(c, t, &ok);
    mem_free(t, 8 * n);
    return np ? (int32_t)rd32(np + 140) : 0;
}

/* SystemTagList(SYS_Asynch) and Run: returns the new process number, or 0 */
static int32_t spawn_shell(cpu_t *c, const char *text, uint32_t in, uint32_t out, int closeio)
{
    static uint32_t entry;
    if (!entry) entry = hle_stub_for("dos.library", "__shell_entry");
    uint32_t pr = cur_proc();
    if (!in) { in = open_special("NIL:", 1005); }
    int closein = closeio || !rd32(pr + PR_CIS) || in != rd32(pr + PR_CIS);
    if (!out) { out = rd32(pr + PR_COS); }
    uint32_t gtext = guest_strdup(text), name = guest_strdup("Background CLI");
    uint32_t pairs[][2] = {
        { NP_Entry, entry }, { NP_Arguments, gtext }, { NP_Name, name }, { NP_Cli, 1 },
        { NP_Input, in }, { NP_Output, out }, { NP_CloseInput, (uint32_t)closein }, { NP_CloseOutput, (uint32_t)closeio },
        { NP_StackSize, 65536 }, { 0, 0 } };
    uint32_t n = sizeof pairs / sizeof *pairs, t = mem_alloc(8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    for (uint32_t i = 0; i < n; i++) { wr32(t + 8 * i, pairs[i][0]); wr32(t + 8 * i + 4, pairs[i][1]); }
    int ok;
    uint32_t np = new_process(c, t, &ok);
    mem_free(t, 8 * n);
    return np ? (int32_t)rd32(np + 140) : 0;
}

NATIVE(dos_CreateNewProc)
{
    int ok;
    D(0) = new_process(c, D(1), &ok);
    if (!ok) dos_ioerr_set(ERROR_NO_FREE_STORE);
    return 0;
}

/* CreateProc(name, pri, seglist, stacksize): returns the process' MsgPort */
NATIVE(dos_CreateProc)
{
    uint32_t t = mem_alloc(5 * 8, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(t, NP_Name); wr32(t + 4, D(1));
    wr32(t + 8, NP_Priority); wr32(t + 12, D(2));
    wr32(t + 16, NP_Seglist); wr32(t + 20, D(3));
    wr32(t + 24, NP_StackSize); wr32(t + 28, D(4));
    wr32(t + 32, NP_FreeSeglist); wr32(t + 36, 0);
    int ok;
    uint32_t pr = new_process(c, t, &ok);
    mem_free(t, 5 * 8);
    D(0) = pr ? pr + PR_MSGPORT : 0;
    return 0;
}
/* The DosList: SYS: and RAM: as volumes, the other assigns as assign
 * entries, rebuilt at each LockDosList(); the returned head's dol_Next
 * leads to the entries, as on the Amiga. */
#define DOL_SIZE 44
static uint32_t dl_head;
static uint32_t dl_mem[64];
static int ndl_mem;

static void dl_free(void)
{
    for (int i = 0; i < ndl_mem; i++) {
        uint32_t e = dl_mem[i];
        if (rd32(e + 12)) lk_free(rd32(e + 12));
        mem_free(e, DOL_SIZE + 36);
    }
    ndl_mem = 0;
    dl_head = 0;
}

static void hd_dl_append(uint32_t prev);

static uint32_t hd_mount_dn(int i);
static int hd_find(const char *name, size_t n);
static char *dl_sig;                               /* what the list was built from */
static uint32_t dos_rootnode, dos_info;            /* dl_Root and its DosInfo */

static uint32_t dl_build(void)
{
    /* the same assigns and mounts: the same list, so that pointers into it
     * stay good (Workbench keeps them, LockDosList calls nest) */
    size_t cap = 256, len = 0;
    char *sig = malloc(cap);
    const char *name, *host;
    sig[0] = 0;
    for (int i = 0; dos_assign_get(i, &name, &host); i++) {
        size_t need = len + strlen(name) + strlen(host) + 4;
        if (need > cap) { cap = need * 2; sig = realloc(sig, cap); }
        len += (size_t)sprintf(sig + len, "%s=%s;", name, host);
    }
    for (int i = 0; i < nmounts; i++) {
        if (len + 16 > cap) { cap = cap * 2 + 32; sig = realloc(sig, cap); }
        len += (size_t)sprintf(sig + len, "%x;", hd_mount_dn(i));
    }
    if (dl_head && dl_sig && !strcmp(sig, dl_sig)) { free(sig); return dl_head; }
    free(dl_sig);
    dl_sig = sig;
    dl_free();
    uint32_t head = mem_alloc(DOL_SIZE + 36, MEMF_PUBLIC | MEMF_CLEAR), prev = head;
    dl_mem[ndl_mem++] = head;
    for (int i = 0; dos_assign_get(i, &name, &host) && ndl_mem < 64; i++) {
        if (!strcasecmp(name, "PROGDIR")) continue;
        if (!strcasecmp(name, "SYS") && hd_find("SYS", 3) >= 0) continue;   /* booted from a disk: SYS: is there */
        uint32_t e = mem_alloc(DOL_SIZE + 36, MEMF_PUBLIC | MEMF_CLEAR);
        dl_mem[ndl_mem++] = e;
        int vol = !strcasecmp(name, "SYS") || !strcasecmp(name, "RAM") || !strcasecmp(name, "Work");
        wr32(e + 4, vol ? 2 : 1);                     /* DLT_VOLUME / DLT_DIRECTORY */
        wr32(e + 8, !strcasecmp(name, "RAM") ? g_dos_ram_port : dummy_port);   /* dol_Task: the handler */
        if (!vol) wr32(e + 12, lk_new(host, SHARED_LOCK));
        else {
            struct stat st;
            uint32_t ds = e + 16;
            if (stat(host, &st) == 0) write_ds(ds, st.st_mtime, 0);
            wr32(e + 32, 0x444F5301);                 /* dol_DiskType: ID_DOS_DISK... DOS\1 */
        }
        uint32_t b = e + DOL_SIZE;                    /* the BSTR name */
        size_t n = strlen(name) > 30 ? 30 : strlen(name);
        wr8(b, (uint32_t)n);
        for (size_t k = 0; k < n; k++) wr8(b + 1 + (uint32_t)k, (unsigned char)name[k]);
        wr32(e + 40, MKBADDR(b));
        wr32(prev, MKBADDR(e));
        prev = e;
    }
    /* fl_Volume of the assigns' locks: the volume their directory is on */
    uint32_t sysv = 0, ramv = 0;
    const char *ramhost = NULL;
    for (int i = 1; i < ndl_mem; i++) {
        uint32_t e = dl_mem[i];
        if (rd32(e + 4) != 2) continue;
        uint32_t b = e + DOL_SIZE;
        if (rd8(b) == 3 && !strncasecmp((const char *)H(b + 1), "RAM", 3)) ramv = e; else sysv = e;
    }
    for (int i = 0; dos_assign_get(i, &name, &host); i++) if (!strcasecmp(name, "RAM")) ramhost = host;
    for (int i = 1; i < ndl_mem; i++) {
        uint32_t e = dl_mem[i], l = rd32(e + 12);
        hlock_t *hl = l ? lk_get(l) : NULL;
        if (!hl) continue;
        size_t rl = ramhost ? strlen(ramhost) : 0;
        int inram = ramv && rl && !strncmp(hl->path, ramhost, rl) && (hl->path[rl] == 0 || hl->path[rl] == '/');
        wr32(BADDR(l) + 16, MKBADDR(inram ? ramv : sysv));
    }
    hd_dl_append(prev);
    dl_head = head;
    if (dos_info) wr32(dos_info + 4, rd32(head));  /* di_DevInfo */
    return head;
}

/* dl_Root: programs written for 1.3 (Deluxe Paint IV's file requester among
 * them) walk DosBase->dl_Root->rn_Info->di_DevInfo themselves to list the
 * disks and assigns, without LockDosList */

void dos_root_init(uint32_t base)
{
    dos_rootnode = mem_alloc(56, MEMF_PUBLIC | MEMF_CLEAR);
    dos_info = mem_alloc(160, MEMF_PUBLIC | MEMF_CLEAR);
    list_init(dos_rootnode + 32);                     /* rn_CliList */
    wr32(dos_rootnode + 24, MKBADDR(dos_info));       /* rn_Info */
    wr32(base + 34, dos_rootnode);                    /* dl_Root */
}

void dos_root_refresh(void)
{
    if (!dos_info) return;
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    write_ds(dos_rootnode + 8, ts.tv_sec, 0);        /* rn_Time */
    wr32(dos_info + 4, rd32(dl_build()));             /* di_DevInfo */
}

static int dl_match(uint32_t e, uint32_t flags)
{
    int t = (int32_t)rd32(e + 4);
    /* LDF_DEVICES 4, LDF_VOLUMES 8, LDF_ASSIGNS 16 */
    return ((flags & 4) && t == 0) || ((flags & 8) && t == 2) || ((flags & 16) && (t == 1 || t == 3 || t == 4));
}

/* "Please insert volume..." and the like: no disk will come, so the answer is
   Cancel (DOSTRUE); a Retry (0) would have the caller ask again forever */
NATIVE(dos_ErrorReport)
{
    char ft[80];
    fault_text(D(1), ft, sizeof ft);
    char *v = NULL;
    if (D(2) == 3 && D(3)) v = host_bstr(rd32(BADDR(D(3)) + 40));   /* REPORT_VOLUME: its DosList entry */
    else if (D(2) == 4 && D(3)) v = host_str(D(3));                  /* REPORT_INSERT: its name */
    if (v) warn("%s: %s", v, ft); else warn("%s", ft);
    free(v);
    dos_ioerr_set(D(1));
    D(0) = (uint32_t)-1;
    return 0;
}

NATIVE(dos_LockDosList)    { if (D(1) & 8) dos_wake_disks(); D(0) = dl_build(); return 0; }   /* LDF_VOLUMES */
NATIVE(dos_UnLockDosList)  { return 0; }
NATIVE(dos_NextDosEntry)
{
    uint32_t e = D(1) ? BADDR(rd32(D(1))) : 0;
    while (e && !dl_match(e, D(2))) e = BADDR(rd32(e));
    D(0) = e;
    return 0;
}

NATIVE(dos_FindDosEntry)
{
    char *want = D(2) ? host_str(D(2)) : strdup("");
    size_t wl = strlen(want);
    if (wl && want[wl - 1] == ':') want[--wl] = 0;
    uint32_t e = D(1) ? BADDR(rd32(D(1))) : 0;
    D(0) = 0;
    for (; e; e = BADDR(rd32(e))) {
        if (!dl_match(e, D(3))) continue;
        uint32_t b = BADDR(rd32(e + 40));
        size_t n = rd8(b);
        if (n != wl) continue;
        int same = 1;
        for (size_t k = 0; k < n && same; k++) if (tolower(rd8(b + 1 + (uint32_t)k)) != tolower((unsigned char)want[k])) same = 0;
        if (same) { D(0) = e; break; }
    }
    free(want);
    return 0;
}

static void multi_clear(const char *name);

/* AssignLock(name, lock): instead of the directories it had; no lock: the
 * assign goes (what a program needs to work stays: SYS:, PROGDIR:...) */
NATIVE(dos_AssignLock)
{
    char *name = host_str(D(1));
    multi_clear(name);
    if (D(2) && hd_assign_lock(name, D(2))) { free(name); D(0) = DOSTRUE; return 0; }
    if (D(2)) {
        hlock_t *l = lk_get(D(2));
        if (l) { dos_add_assign(name, l->path); hd_unassign(name); }
        lk_free(D(2));
    } else {
        hd_unassign(name);
        for (int i = 0; i < nassigns; i++) {
            if (strcasecmp(assigns[i].name, name) || !strcasecmp(name, "SYS") || !strcasecmp(name, "PROGDIR") ||
                !strcasecmp(name, "HOST") || !strcasecmp(name, "RAM")) continue;
            free(assigns[i].host);
            memmove(&assigns[i], &assigns[i + 1], (size_t)(nassigns - i - 1) * sizeof assigns[0]);
            nassigns--;
            break;
        }
    }
    free(name);
    D(0) = DOSTRUE;
    return 0;
}

NATIVE(dos_AssignPath)
{
    char *name = host_str(D(1)), *path = resolve(D(2));
    if (path) dos_add_assign(name, path);
    free(name); free(path);
    D(0) = path ? DOSTRUE : 0;
    return 0;
}

/* Multi-directory assigns (Assign LIBS: SYS:Classes ADD): a name not
 * found in the first directory is looked for in the ones added */
typedef struct { char name[32]; char *dir[8]; int n; } multi_t;
static multi_t multis[16];
static int nmultis;

static void multi_clear(const char *name)
{
    for (int i = 0; i < nmultis; i++) {
        if (strcasecmp(multis[i].name, name)) continue;
        while (multis[i].n) free(multis[i].dir[--multis[i].n]);
    }
}

static void multi_add(const char *name, const char *dir)
{
    multi_t *m = NULL;
    for (int i = 0; i < nmultis && !m; i++) if (!strcasecmp(multis[i].name, name)) m = &multis[i];
    if (!m && nmultis < 16) { m = &multis[nmultis++]; memset(m, 0, sizeof *m); snprintf(m->name, sizeof m->name, "%.31s", name); }
    if (!m || m->n >= 8) return;
    for (int i = 0; i < m->n; i++) if (!strcasecmp(m->dir[i], dir)) return;
    m->dir[m->n++] = strdup(dir);
}

/* the k-th other spelling of an Amiga name through its assign's added directories */
static int multi_alt(const char *aname, int k, char *out, size_t max)
{
    const char *colon = strchr(aname, ':');
    if (!colon || colon == aname) return 0;
    for (int i = 0; i < nmultis; i++) {
        if (strlen(multis[i].name) != (size_t)(colon - aname) || strncasecmp(multis[i].name, aname, (size_t)(colon - aname))) continue;
        if (k >= multis[i].n) return 0;
        const char *d = multis[i].dir[k];
        size_t l = strlen(d);
        snprintf(out, max, "%s%s%s", d, l && d[l - 1] != ':' && colon[1] ? "/" : "", colon + 1);
        return 1;
    }
    return 0;
}

int dos_multi_alt(const char *aname, int k, char *out, size_t max) { return multi_alt(aname, k, out, max); }

/* a dos call taking a name in D1, tried again in the added directories */
static int multi_retry(cpu_t *c, int (*fn)(cpu_t *))
{
    uint32_t name = D(1), d2 = D(2), d3 = D(3);
    int r = fn(c);
    if (D(0) || !nmultis || !name) return r;
    char *n = host_str(name), alt[600];
    for (int k = 0; multi_alt(n, k, alt, sizeof alt); k++) {
        uint32_t g = guest_strdup(alt);
        D(1) = g; D(2) = d2; D(3) = d3;
        r = fn(c);
        mem_free(g, (uint32_t)strlen(alt) + 1);
        if (D(0)) break;
    }
    D(1) = name;
    free(n);
    return r;
}

NATIVE(dos_AssignAdd)
{
    char *name = host_str(D(1));
    uint32_t g = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR);
    D(0) = 0;
    if (D(2) && dos_call3(dos_NameFromLock, D(2), g, 512)) {
        char *dir = host_str(g);
        char an[40];
        snprintf(an, sizeof an, "%.30s:", name);
        uint32_t l = dos_lock_amiga(an);
        if (l) { any_unlock(l); multi_add(name, dir); any_unlock(D(2)); }
        else {                                  /* no such assign yet: this is the first directory */
            uint32_t gn = guest_strdup(name);
            dos_call3(dos_AssignLock, gn, D(2), 0);
            mem_free(gn, (uint32_t)strlen(name) + 1);
        }
        free(dir);
        D(0) = DOSTRUE;
    }
    mem_free(g, 512);
    free(name);
    return 0;
}

/* AssignLate/AssignPath to a handler's directory: a lock on it now */
NATIVE(dos_AssignLate)
{
    char *name = host_str(D(1)), *path = host_str(D(2));
    uint32_t l = dos_lock_amiga(path);
    D(0) = 0;
    if (l) {
        uint32_t gn = guest_strdup(name);
        D(0) = (uint32_t)dos_call3(dos_AssignLock, gn, l, 0);
        mem_free(gn, (uint32_t)strlen(name) + 1);
    }
    free(name); free(path);
    return 0;
}

static int dos_Open(cpu_t *c);
static int dos_Lock(cpu_t *c);
static int dos_LoadSeg(cpu_t *c);
NATIVE(dos_Open_m) { return multi_retry(c, dos_Open); }
NATIVE(dos_Lock_m) { return multi_retry(c, dos_Lock); }
NATIVE(dos_LoadSeg_m) { return multi_retry(c, dos_LoadSeg); }

NATIVE(dos_AddBuffers) { D(0) = DOSTRUE; dos_ioerr_set((uint32_t)(D(2) > 0 ? D(2) : 30)); return 0; }

#include "dos_handler.inc"
#include "adffs.inc"

/* Kickstart 1.x: a call into AmigaDOS's BCPL routines, entered at -28 in
 * dos.library with D0 = the routine's offset in the global vector and its
 * arguments in D1-D4. Only the ones programs of the time call:
 *  - $7C, the device node of a name (ABasiC: "CON");
 *  - $70, start that device's handler (ABasiC: CON: on its own window,
 *    passed in D2, with dn_Startup = -1 for raw): its port;
 *  - $30, sendpkt(-, port, action, ...): ACTION_END to that handler. */
NATIVE(dos_bcpl)
{
    static uint32_t con_node;
    switch (D(0)) {
    case 0x7C: {
        char *name = host_bstr(D(1));
        int con = !strcasecmp(name, "CON") || !strcasecmp(name, "RAW");
        free(name);
        if (con && !con_node) {                     /* a DeviceNode, dn_Name "CON" */
            con_node = mem_alloc(48, MEMF_PUBLIC | MEMF_CLEAR);
            wr32(con_node + 4, 0);                  /* dn_Type: DLT_DEVICE */
            wr32(con_node + 40, (con_node + 44) >> 2);
            wr8(con_node + 44, 3); wr8(con_node + 45, 'C'); wr8(con_node + 46, 'O'); wr8(con_node + 47, 'N');
        }
        D(0) = con ? con_node >> 2 : 0;
        return 0;
    }
    case 0x70:
        /* dn_Startup: 0 for CON:, else RAW: */
        D(0) = D(1) && BADDR(D(1)) == con_node && D(2) ? con_port_on_window(D(2), rd32(con_node + 28) != 0) : 0;
        if (!D(0)) dos_ioerr_set(ERROR_OBJECT_NOT_FOUND);
        return 0;
    case 0x30: {
        void *con = con_of_port(D(2));
        if (con && D(3) == 1007) con_close(con);    /* ACTION_END */
        D(0) = con ? DOSTRUE : 0;
        return 0;
    }
    }
    static uint32_t warned[64];
    if (D(0) < 256 && !(warned[D(0) / 4 / 32] & (1u << (D(0) / 4 % 32)))) {
        warned[D(0) / 4 / 32] |= 1u << (D(0) / 4 % 32);
        warn("dos.library -28: BCPL routine $%x not done (returns 0)", D(0));
    }
    D(0) = 0;
    return 0;
}

static const native_def_t dos_natives[] = {
    { "(BCPL -28)", dos_bcpl }, { "Open", dos_Open_m }, { "Close", dos_Close }, { "Read", dos_Read }, { "Write", dos_Write },
    { "Input", dos_Input }, { "Output", dos_Output }, { "Seek", dos_Seek },
    { "DeleteFile", dos_DeleteFile }, { "Rename", dos_Rename }, { "Lock", dos_Lock_m }, { "UnLock", dos_UnLock },
    { "DupLock", dos_DupLock }, { "Examine", dos_Examine }, { "ExNext", dos_ExNext }, { "Info", dos_Info }, { "Inhibit", dos_Inhibit },
    { "CreateDir", dos_CreateDir }, { "CurrentDir", dos_CurrentDir }, { "IoErr", dos_IoErr },
    { "Exit", dos_Exit }, { "LoadSeg", dos_LoadSeg_m }, { "NewLoadSeg", dos_LoadSeg_m }, { "UnLoadSeg", dos_UnLoadSeg },
{ "SetComment", dos_SetComment }, { "SetProtection", dos_SetProtection },
    { "DateStamp", dos_DateStamp }, { "Delay", dos_Delay }, { "WaitForChar", dos_WaitForChar },
    { "ParentDir", dos_ParentDir }, { "IsInteractive", dos_IsInteractive }, { "Execute", dos_Execute },
    { "AllocDosObject", dos_AllocDosObject }, { "FreeDosObject", dos_FreeDosObject },
    { "SelectInput", dos_SelectInput }, { "SelectOutput", dos_SelectOutput },
    { "FGetC", dos_FGetC }, { "FPutC", dos_FPutC }, { "UnGetC", dos_UnGetC }, { "FRead", dos_FRead },
    { "FWrite", dos_FWrite }, { "FGets", dos_FGets }, { "FPuts", dos_FPuts }, { "VFWritef", dos_VFWritef },
    { "VFPrintf", dos_VFPrintf }, { "Flush", dos_Flush }, { "SetVBuf", dos_SetVBuf },
    { "DupLockFromFH", dos_DupLockFromFH }, { "OpenFromLock", dos_OpenFromLock }, { "ParentOfFH", dos_ParentOfFH },
    { "ExamineFH", dos_ExamineFH }, { "SetFileDate", dos_SetFileDate }, { "NameFromLock", dos_NameFromLock },
    { "NameFromFH", dos_NameFromFH }, { "SameLock", dos_SameLock }, { "SetMode", dos_SetMode },
    { "ExAll", dos_ExAll }, { "ExAllEnd", dos_ExAllEnd }, { "SetFileSize", dos_SetFileSize },
    { "SetIoErr", dos_SetIoErr }, { "Fault", dos_Fault }, { "PrintFault", dos_PrintFault },
    { "Cli", dos_Cli }, { "CreateNewProc", dos_CreateNewProc }, { "CreateProc", dos_CreateProc },
    { "__process_exit", dos_ProcessExit }, { "__shell_entry", dos_ShellEntry }, { "__newshell_entry", dos_NewShellEntry }, { "RunCommand", dos_RunCommand },
    { "GetConsoleTask", dos_GetConsoleTask }, { "SetConsoleTask", dos_SetConsoleTask },
    { "GetFileSysTask", dos_GetFileSysTask }, { "SetFileSysTask", dos_Zero },
    { "GetArgStr", dos_GetArgStr }, { "SetArgStr", dos_SetArgStr }, { "FindCliProc", dos_FindCliProc },
    { "MaxCli", dos_MaxCli }, { "SetCurrentDirName", dos_SetCurrentDirName },
    { "GetCurrentDirName", dos_GetCurrentDirName }, { "SetProgramName", dos_SetProgramName },
    { "GetProgramName", dos_GetProgramName }, { "SetPrompt", dos_True }, { "GetPrompt", dos_GetPrompt },
    { "SetProgramDir", dos_Zero }, { "GetProgramDir", dos_GetProgramDir },
    { "StartNotify", dos_StartNotify }, { "EndNotify", dos_EndNotify },
    { "SystemTagList", dos_SystemTagList }, { "AssignLock", dos_AssignLock }, { "AssignPath", dos_AssignPath }, { "AssignAdd", dos_AssignAdd }, { "AssignLate", dos_AssignLate }, { "AddBuffers", dos_AddBuffers },
    { "ErrorReport", dos_ErrorReport }, { "LockDosList", dos_LockDosList }, { "UnLockDosList", dos_UnLockDosList }, { "AttemptLockDosList", dos_LockDosList },
    { "NextDosEntry", dos_NextDosEntry }, { "FindDosEntry", dos_FindDosEntry },
    { "IsFileSystem", dos_IsFileSystem }, { "CompareDates", dos_CompareDates }, { "DateToStr", dos_DateToStr }, { "StrToDate", dos_StrToDate },
    { "CheckSignal", dos_CheckSignal }, { "ReadArgs", dos_ReadArgs }, { "FindArg", dos_FindArg },
    { "ReadItem", dos_ReadItem }, { "StrToLong", dos_StrToLong }, { "MatchFirst", dos_MatchFirst },
    { "FindSegment", dos_FindSegment }, { "AddSegment", dos_AddSegment }, { "RemSegment", dos_RemSegment },
    { "MatchNext", dos_MatchNext }, { "MatchEnd", dos_MatchEnd }, { "ParsePattern", dos_ParsePattern },
    { "MatchPattern", dos_MatchPattern }, { "FreeArgs", dos_FreeArgs }, { "FilePart", dos_FilePart },
    { "PathPart", dos_PathPart }, { "AddPart", dos_AddPart }, { "SetVar", dos_SetVar },
    { "GetVar", dos_GetVar }, { "DeleteVar", dos_DeleteVar }, { "FindVar", dos_FindVar },
    { "WriteChars", dos_WriteChars }, { "PutStr", dos_PutStr }, { "VPrintf", dos_VPrintf },
    { "ParsePatternNoCase", dos_ParsePatternNoCase }, { "MatchPatternNoCase", dos_MatchPatternNoCase },
    { "SelectError", dos_SelectError },
    { 0, 0 }
};

void dos_init(void)
{
    hle_register("dos.library", dos_natives);
    hle_register("dos.library", dos_handler_natives);
    hle_register("ami68x-fs", afs_natives);
    dummy_port = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    g_dos_handler_port = dummy_port;
    g_dos_ram_port = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);   /* RAM:'s, so lock 0 means its root */
    wr8(g_dos_ram_port + LN_TYPE, NT_MSGPORT);
    list_init(g_dos_ram_port + MP_MSGLIST);
    dos_packets_init();
    wr8(dummy_port + LN_TYPE, NT_MSGPORT);
    list_init(dummy_port + MP_MSGLIST);
}

/* ------------------------------------------------------------------ */
/* The CLI process our program runs in                                 */

/* Started from Workbench (ami68x -w): no CLI, and a WBStartup message waits
 * on pr_MsgPort with one WBArg for the tool and one per project file. */
void dos_wb_start(uint32_t seglist, const char *progpath, int nfiles, char **files)
{
    uint32_t pr = cur_proc();
    wr32(pr + PR_CLI, 0);
    uint32_t n = 1 + (uint32_t)nfiles;
    uint32_t msg = mem_alloc(40 + 8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t rp = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);   /* Workbench's reply port */
    wr8(rp + LN_TYPE, NT_MSGPORT);
    wr8(rp + MP_FLAGS, 2);                                  /* PA_IGNORE */
    list_init(rp + MP_MSGLIST);
    wr8(msg + LN_TYPE, NT_MESSAGE);
    wr32(msg + MN_REPLYPORT, rp);
    wr16(msg + MN_LENGTH, 40);
    wr32(msg + 20, pr + PR_MSGPORT);                        /* sm_Process */
    wr32(msg + 24, seglist);                                /* sm_Segment */
    wr32(msg + 28, n);                                      /* sm_NumArgs */
    wr32(msg + 36, msg + 40);                               /* sm_ArgList */
    for (uint32_t k = 0; k < n; k++) {
        char full[PATH_MAX];
        const char *src = k ? files[k - 1] : progpath;
        const char *colon = strchr(src, ':');
        struct stat hst;
        if (colon && stat(src, &hst) != 0) {          /* DF0:Install/Italiano: on a mounted disk */
            const char *sl = strrchr(src, '/');
            size_t dl = sl ? (size_t)(sl - src) : (size_t)(colon - src + 1);
            char dir[PATH_MAX];
            snprintf(dir, sizeof dir, "%.*s", (int)dl, src);
            boot_wb_lock(msg + 40 + 8 * k, dir);       /* its handler answers once the program runs */
            wr32(msg + 44 + 8 * k, guest_strdup(sl ? sl + 1 : colon + 1));
            continue;
        }
        if (!realpath(src, full)) snprintf(full, sizeof full, "%s", src);
        char dir[PATH_MAX];
        snprintf(dir, sizeof dir, "%s", full);
        path_pop(dir);
        const char *base = strrchr(full, '/') ? strrchr(full, '/') + 1 : full;
        wr32(msg + 40 + 8 * k, lk_new(dir, SHARED_LOCK));
        wr32(msg + 44 + 8 * k, guest_strdup(base));
    }
    exec_put_msg(pr + PR_MSGPORT, msg);
}

void dos_setup_process(const char *progname, const char *args, uint32_t seglist,
                       uint32_t stacksize, const char *progdir)
{
    uint32_t pr = mem_alloc(228, MEMF_PUBLIC | MEMF_CLEAR);
    uint32_t cli = mem_alloc(64, MEMF_PUBLIC | MEMF_CLEAR);
    g_this_task = pr;
    wr32(g_execbase + 276, pr);              /* ThisTask */

    wr8(pr + LN_TYPE, NT_PROCESS);
    wr32(pr + LN_NAME, guest_strdup(progname));
    wr32(pr + TC_SIGALLOC, 0x0000FFFF);
    list_init(pr + 74);                      /* tc_MemEntry */
    wr8(pr + PR_MSGPORT + LN_TYPE, NT_MSGPORT);
    wr8(pr + PR_MSGPORT + MP_SIGBIT, 8);     /* SIGB_DOS */
    wr32(pr + PR_MSGPORT + MP_SIGTASK, pr);
    list_init(pr + PR_MSGPORT + MP_MSGLIST);
    list_init(pr + 208);                     /* pr_LocalVars */
    wr32(pr + PR_SEGLIST, 0);
    wr32(pr + PR_STACKSIZE, stacksize);
    wr32(pr + PR_CLI, MKBADDR(cli));
    wr32(pr + PR_CONSOLETASK, dummy_port);
    wr32(pr + 140, 1);                       /* pr_TaskNum */

    fh_stdin = hf_new(0, isatty(1) ? 1 : -1, 0, NULL);
    fh_stdout = hf_new(0, 1, 0, NULL);
    fh_stderr = hf_new(0, 2, 0, NULL);
    wr32(pr + PR_CIS, fh_stdin);
    wr32(pr + PR_COS, fh_stdout);
    wr32(pr + PR_CES, fh_stderr);

    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof cwd)) snprintf(cwd, sizeof cwd, "/");
    wr32(pr + PR_CURRENTDIR, lk_new(cwd, SHARED_LOCK));
    if (progdir) wr32(pr + PR_HOMEDIR, lk_new(progdir, SHARED_LOCK));

    wr32(cli + CLI_COMMANDNAME, guest_bstr(progname));
    wr32(cli + CLI_SETNAME, guest_bstr("SYS:"));
    wr32(cli + CLI_PROMPT, guest_bstr("%N> "));
    wr32(cli + CLI_DEFAULTSTACK, stacksize / 4);
    wr32(cli + CLI_STANDARDINPUT, fh_stdin);
    wr32(cli + CLI_CURRENTINPUT, fh_stdin);
    wr32(cli + CLI_STANDARDOUTPUT, fh_stdout);
    wr32(cli + CLI_CURRENTOUTPUT, fh_stdout);
    wr32(cli + CLI_INTERACTIVE, 0);
    wr32(cli + CLI_MODULE, seglist);

    prog_name = strdup(progname);
    arg_line = strdup(args);
    wr32(pr + PR_ARGUMENTS, guest_strdup(args));
}

/* filehandle access for host code (iffparse.library, datatypes) */
static int32_t dos_call3(int (*fn)(cpu_t *), uint32_t d1, uint32_t d2, uint32_t d3)
{
    cpu_t *c = &g_cpu;
    uint32_t sd[8];
    memcpy(sd, c->d, sizeof sd);
    D(1) = d1; D(2) = d2; D(3) = d3;
    fn(c);
    int32_t r = (int32_t)D(0);
    memcpy(c->d, sd, sizeof sd);
    return r;
}
int32_t dos_fh_read(uint32_t fh, uint32_t buf, int32_t n) { return dos_call3(dos_Read, fh, buf, (uint32_t)n); }
int32_t dos_fh_write(uint32_t fh, uint32_t buf, int32_t n) { return dos_call3(dos_Write, fh, buf, (uint32_t)n); }
int32_t dos_fh_seek(uint32_t fh, int32_t off, int32_t mode) { return dos_call3(dos_Seek, fh, (uint32_t)off, (uint32_t)mode); }
const char *dos_lock_path(uint32_t bptr) { return lk_path(bptr); }

/* ------------------------------------------------------------------ */
/* DOS packets: programs (asyncio.library, ...) talk to the handler port
 * of a filehandle (fh_Type) directly.  Every file and lock here points at
 * one port; a message put there is served at once and replied. */

#define ACTION_READ 82
#define ACTION_WRITE 87
#define ACTION_SEEK 1008
#define ACTION_END 1007
#define ACTION_FLUSH 27
#define ACTION_IS_FILESYSTEM 1027
#define ACTION_WAIT_CHAR 20
#define ACTION_SET_FILE_SIZE 1022

uint32_t g_dos_handler_port, g_dos_ram_port;

#define ACTION_CURRENT_VOLUME 7
#define ACTION_LOCATE_OBJECT 8
#define ACTION_FREE_LOCK 15
#define ACTION_DELETE_OBJECT 16
#define ACTION_COPY_DIR 19
#define ACTION_CREATE_DIR 22
#define ACTION_EXAMINE_OBJECT 23
#define ACTION_EXAMINE_NEXT 24
#define ACTION_DISK_INFO 25
#define ACTION_INFO 26
#define ACTION_PARENT 29
#define ACTION_SAME_LOCK 40

/* a BSTR packet argument as a C string in guest memory (free with mem_free) */
static uint32_t pkt_cstr(uint32_t bstr, uint32_t *size)
{
    uint32_t b = BADDR(bstr), n = b ? rd8(b) : 0;
    *size = n + 1;
    uint32_t g = mem_alloc(n + 1, MEMF_PUBLIC | MEMF_CLEAR);
    for (uint32_t i = 0; i < n; i++) wr8(g + i, rd8(b + 1 + i));
    return g;
}

/* a dos call on a name relative to a lock, as a handler sees it */
static int pkt_ram;                                 /* the packet came to RAM:'s port */

static int32_t pkt_named(int (*fn)(cpu_t *), uint32_t lock, uint32_t bname, uint32_t d2, int32_t *res2)
{
    uint32_t pr = cur_proc(), old = rd32(pr + PR_CURRENTDIR), sz;
    uint32_t g = pkt_cstr(bname, &sz);
    if (!lock && pkt_ram) {                         /* sent to RAM:'s dol_Task: its names */
        char *n = host_str(g), *c = strchr(n, ':');
        size_t l = strlen(c ? c + 1 : n) + 5;
        uint32_t g2 = mem_alloc((uint32_t)l, MEMF_PUBLIC);
        snprintf((char *)H(g2), l, "RAM:%s", c ? c + 1 : n);
        free(n); mem_free(g, sz); g = g2; sz = (uint32_t)l;
    }
    wr32(pr + PR_CURRENTDIR, lock);
    int32_t r = dos_call3(fn, g, d2, 0);
    wr32(pr + PR_CURRENTDIR, old);
    mem_free(g, sz);
    *res2 = r ? 0 : (int32_t)rd32(pr + PR_RESULT2);
    return r;
}

/* lock and directory packets to the host's port (Workbench sends them to
 * the dol_Task of SYS:, RAM:...): served by the dos calls themselves */
static int packet_lock(uint32_t type, uint32_t a1, uint32_t a2, uint32_t a3, int32_t *res1, int32_t *res2)
{
    uint32_t pr = cur_proc();
    *res2 = 0;
    switch (type) {
    case ACTION_LOCATE_OBJECT: *res1 = pkt_named(dos_Lock, a1, a2, a3 == (uint32_t)EXCLUSIVE_LOCK ? EXCLUSIVE_LOCK : SHARED_LOCK, res2); break;
    case ACTION_CREATE_DIR: *res1 = pkt_named(dos_CreateDir, a1, a2, 0, res2); break;
    case ACTION_DELETE_OBJECT: *res1 = pkt_named(dos_DeleteFile, a1, a2, 0, res2); break;
    case ACTION_FREE_LOCK: if (a1) dos_call3(dos_UnLock, a1, 0, 0); *res1 = DOSTRUE; break;
    case ACTION_COPY_DIR: *res1 = dos_call3(dos_DupLock, a1, 0, 0); break;
    case ACTION_PARENT: *res1 = dos_call3(dos_ParentDir, a1, 0, 0); if (!*res1) *res2 = (int32_t)rd32(pr + PR_RESULT2); break;
    case ACTION_SAME_LOCK: *res1 = dos_call3(dos_SameLock, a1, a2, 0) == 0 ? DOSTRUE : 0; break;
    case ACTION_EXAMINE_OBJECT:
        *res1 = dos_call3(dos_Examine, a1, BADDR(a2), 0);
        if (*res1) fib_to_b(BADDR(a2)); else *res2 = (int32_t)rd32(pr + PR_RESULT2);
        break;
    case ACTION_EXAMINE_NEXT:
        fib_to_c(BADDR(a2));
        *res1 = dos_call3(dos_ExNext, a1, BADDR(a2), 0);
        fib_to_b(BADDR(a2));
        if (!*res1) *res2 = (int32_t)rd32(pr + PR_RESULT2);
        break;
    case ACTION_INFO: *res1 = dos_call3(dos_Info, a1, BADDR(a2), 0); break;
    case ACTION_DISK_INFO: *res1 = dos_call3(dos_Info, 0, BADDR(a1), 0); break;
    default: return 0;
    }
    return 1;
}

/* ACTION_DISK_INFO sent to a console (Ed asks it so for its window, to put its
 * menus there): the console window the task opened last */
static int console_disk_info(uint32_t info)
{
    hfile_t *best = NULL;
    for (int i = 0; i < MAXF; i++)
        if (files[i] && files[i]->con && files[i]->opener == g_this_task && (!best || files[i]->idx > best->idx)) best = files[i];
    if (!best || !mem_valid(info, 36)) return 0;
    for (int i = 0; i < 36; i += 4) wr32(info + (uint32_t)i, 0);
    wr32(info + 8, 82);                                 /* id_DiskState: ID_VALIDATED */
    wr32(info + 20, 1);                                 /* id_BytesPerBlock */
    wr32(info + 24, 0x434F4E00);                        /* id_DiskType: 'CON\0' */
    wr32(info + 28, con_window(best->con));             /* id_VolumeNode: the Window */
    return 1;
}

static void packet_do(uint32_t dp)
{
    uint32_t type = rd32(dp + 8), a1 = rd32(dp + 20), a2 = rd32(dp + 24), a3 = rd32(dp + 28);
    int32_t res1 = 0, res2 = 0;
    hfile_t *h = a1 >= 1 && a1 <= MAXF ? files[a1 - 1] : NULL;
    uint32_t fh = h ? MKBADDR(h->fh) : 0;
    switch (type) {
    case ACTION_READ:
        if (!h) { res1 = -1; res2 = ERROR_OBJECT_WRONG_TYPE; break; }
        res1 = dos_fh_read(fh, a2, (int32_t)a3);
        if (res1 < 0) res2 = (int32_t)rd32(cur_proc() + PR_RESULT2);
        break;
    case ACTION_WRITE:
        if (!h) { res1 = -1; res2 = ERROR_OBJECT_WRONG_TYPE; break; }
        res1 = dos_fh_write(fh, a2, (int32_t)a3);
        break;
    case ACTION_SEEK:
        if (!h) { res1 = -1; res2 = ERROR_OBJECT_WRONG_TYPE; break; }
        res1 = dos_fh_seek(fh, (int32_t)a2, (int32_t)a3);
        if (res1 < 0) res2 = ERROR_SEEK_ERROR;
        break;
    case ACTION_FLUSH: dos_flush_all(); res1 = DOSTRUE; break;
    case ACTION_END: res1 = DOSTRUE; break;          /* Close() does the real work */
    case ACTION_IS_FILESYSTEM: res1 = DOSTRUE; break;
    case ACTION_WAIT_CHAR: res1 = DOSTRUE; break;
    case ACTION_DISK_INFO:
        if (console_disk_info(BADDR(a1))) { res1 = DOSTRUE; break; }
        /* fall through */
    default:
        if (!packet_lock(type, a1, a2, a3, &res1, &res2)) { res1 = 0; res2 = ERROR_ACTION_NOT_KNOWN; }
    }
    wr32(dp + 12, (uint32_t)res1);
    wr32(dp + 16, (uint32_t)res2);
}

/* a read sent with PutMsg to a console without input waits, as it does on the
 * Amiga: the program goes on (Ed loads its file, draws, puts up its menus) and
 * gets the reply when a key comes (dos_pending_poll, from the input loop) */
#define MAXPEND 16
static struct { uint32_t port, msg, dp; } pend[MAXPEND];

static void packet_reply(uint32_t port, uint32_t msg, uint32_t dp)
{
    uint32_t reply = rd32(dp + 4);
    wr32(dp + 4, port);
    if (reply && reply != g_dos_handler_port) exec_put_msg(reply, rd32(dp) ? rd32(dp) : msg);
}

static int packet_waits(uint32_t dp)
{
    uint32_t type = rd32(dp + 8), a1 = rd32(dp + 20);
    hfile_t *h = a1 >= 1 && a1 <= MAXF ? files[a1 - 1] : NULL;
    return type == ACTION_READ && h && h->con && h->rpos >= h->rlen && !con_ready(h->con);
}

void dos_pending_poll(void)
{
    notify_poll();
    for (int i = 0; i < MAXPEND; i++) {
        if (!pend[i].dp) continue;
        uint32_t dp = pend[i].dp, a1 = rd32(dp + 20);
        hfile_t *h = a1 >= 1 && a1 <= MAXF ? files[a1 - 1] : NULL;
        if (h && h->con && packet_waits(dp)) continue;
        pend[i].dp = 0;
        if (h) packet_do(dp);
        else { wr32(dp + 12, (uint32_t)-1); wr32(dp + 16, ERROR_OBJECT_WRONG_TYPE); }
        packet_reply(pend[i].port, pend[i].msg, dp);
    }
}

/* called by exec's PutMsg for the handler port */
void dos_packet(uint32_t port, uint32_t msg)
{
    uint32_t dp = rd32(msg + LN_NAME);
    if (!dp || !mem_valid(dp, 48)) return;
    if (packet_waits(dp))
        for (int i = 0; i < MAXPEND; i++)
            if (!pend[i].dp) { pend[i].port = port; pend[i].msg = msg; pend[i].dp = dp; return; }
    pkt_ram = port == g_dos_ram_port;
    packet_do(dp);
    pkt_ram = 0;
    packet_reply(port, msg, dp);
}

NATIVE(dos_DoPkt)
{
    uint32_t port = D(1);
    uint32_t sp = mem_alloc(68, MEMF_PUBLIC | MEMF_CLEAR), dp = sp + 20;
    wr32(sp + LN_NAME, dp);
    wr32(dp, sp);
    wr32(dp + 8, D(2));
    for (int i = 0; i < 5; i++) wr32(dp + 20 + 4 * (uint32_t)i, c->d[3 + i]);
    if (port == g_dos_handler_port || port == g_dos_ram_port || !port) {
        pkt_ram = port && port == g_dos_ram_port;
        packet_do(dp);
        pkt_ram = 0;
    }
    else {                                          /* a handler of its own: wait for its reply */
        int32_t r2;
        mem_free(sp, 68);
        D(0) = (uint32_t)hd_pkt5(port, D(2), D(3), D(4), D(5), D(6), D(7), &r2);
        D(1) = (uint32_t)r2;
        return 0;
    }
    D(0) = rd32(dp + 12);
    dos_ioerr_set(rd32(dp + 16));
    D(1) = rd32(dp + 16);
    mem_free(sp, 68);
    return 0;
}

NATIVE(dos_SendPkt)
{
    uint32_t dp = D(1), port = D(2), rp = D(3);
    wr32(dp + 4, rp);
    uint32_t msg = rd32(dp);
    wr32(msg + LN_NAME, dp);
    exec_put_msg(port, msg);
    return 0;
}

NATIVE(dos_WaitPkt)
{
    uint32_t port = cur_proc() + PR_MSGPORT;
    while (!rd32(rd32(port + MP_MSGLIST) + LN_SUCC)) exec_wait(c, 1u << (rd8(port + MP_SIGBIT) & 31));
    uint32_t msg = list_remhead(port + MP_MSGLIST);
    D(0) = msg ? rd32(msg + LN_NAME) : 0;
    return 0;
}

NATIVE(dos_ReplyPkt)
{
    uint32_t dp = D(1);
    wr32(dp + 12, D(2)); wr32(dp + 16, D(3));
    uint32_t reply = rd32(dp + 4);
    if (rd8(cur_proc() + LN_TYPE) == NT_PROCESS) wr32(dp + 4, cur_proc() + PR_MSGPORT);
    if (reply) exec_put_msg(reply, rd32(dp));
    return 0;
}

static const native_def_t dos_pkt_natives[] = {
    { "DoPkt", dos_DoPkt }, { "SendPkt", dos_SendPkt }, { "WaitPkt", dos_WaitPkt }, { "ReplyPkt", dos_ReplyPkt }, { 0, 0 }
};
void dos_packets_init(void) { hle_register("dos.library", dos_pkt_natives); }

/* ---- WHDLoad: an installed game's icon, from the Workbench or the Shell ----
 * ami68x does not run WHDLoad, a program of its own author: a LoadSeg of
 * any "WHDLoad" (C:WHDLoad, the default tool of the games' icons) gives
 * this one instead. It starts another ami68x, on the host, with --whdload
 * on the icon (whose tool types are WHDLoad's options) or on the Shell's
 * arguments; that ami68x has a machine for itself, as WHDLoad takes the
 * Amiga's, and this Workbench goes on. 68k glue around the native part:
 * from the Workbench (no pr_CLI) it takes the WBStartup message from
 * pr_MsgPort and replies to it at the end; while Run or Poll answer -2 (a
 * game copied from a disk image runs) it waits with Delay and asks Poll. */
#include "display.h"

int dos_is_whdload_name(const char *name)
{
    const char *b = name;
    for (const char *p = name; *p; p++) if (*p == ':' || *p == '/' || *p == '\\') b = p + 1;
    return !strcasecmp(b, "WHDLoad");
}

static void whdl_say(const char *it, const char *en)
{
    const char *t = host_italian() ? it : en, *ok = "OK";
    fprintf(stderr, "ami68x: WHDLoad: %s\n", t);
    if (!getenv("AMI68X_WHDNODISP")) disp_message_box("WHDLoad", t, &ok, 1);
}

/* the Shell's arguments, as words: "a b" in quotes is one */
static int whdl_words(char *s, const char **out, int max)
{
    int n = 0;
    while (*s && n < max) {
        while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') s++;
        if (!*s) break;
        char *w = s, *o = s;
        int q = 0;
        for (; *s && (q || (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r')); s++) {
            if (*s == '"') { q = !q; continue; }
            *o++ = *s;
        }
        if (*s) s++;
        *o = 0;
        out[n++] = w;
    }
    return n;
}

typedef struct { char name[108]; int dir; } whdl_ent_t;
typedef struct { whdl_ent_t *e; int n, cap; } whdl_list_t;
static void whdl_list_cb(void *ud, const char *name, int dir, long long size)
{
    (void)size;
    whdl_list_t *l = ud;
    if (l->n == l->cap) { l->cap = l->cap ? 2 * l->cap : 32; l->e = realloc(l->e, (size_t)l->cap * sizeof *l->e); }
    snprintf(l->e[l->n].name, sizeof l->e[l->n].name, "%s", name);
    l->e[l->n++].dir = dir;
}

/* kickemu: the other ami68x looks for the Kickstart images in this
 * Workbench's DEVS:Kickstarts too (AMI68X_KICKSTARTS, whd_kick.c); on a
 * disk image they are copied to a host directory for each game, which
 * that ami68x removes when it ends (AMI68X_KICKTMP): this one does not
 * wait for it from the Shell */
static void whdl_setenv(const char *k, const char *v)
{
#ifdef _WIN32
    _putenv_s(k, v);
#else
    if (*v) setenv(k, v, 1); else unsetenv(k);
#endif
}

static void whdl_kick_env(void)
{
    static char orig[PATH_MAX];
    static int saved;
    static unsigned seq;
    if (!saved) {
        const char *o = getenv("AMI68X_KICKSTARTS");
        snprintf(orig, sizeof orig, "%s", o ? o : "");
        saved = 1;
    }
    char dir[PATH_MAX] = "";
    int copied = 0;
    char *h = amiga_to_host("DEVS:Kickstarts", cur_dir_host());
    struct stat st;
    if (h && stat(h, &st) == 0 && S_ISDIR(st.st_mode)) {
        if (!realpath(h, dir)) snprintf(dir, sizeof dir, "%s", h);
    } else if (nmounts) {
        whdl_list_t l = { 0 };
        const char *td = getenv("TMPDIR");
        if (dos_handler_list("DEVS:Kickstarts", whdl_list_cb, &l) > 0) {
            snprintf(dir, sizeof dir, "%s/ami68x-kick-%ld-%u", td && *td ? td : "/tmp", (long)getpid(), seq++);
            if (mkdir(dir, 0700) != 0) *dir = 0;
            for (int i = 0; *dir && i < l.n; i++) {
                if (l.e[i].dir) continue;
                char an[300], hn[PATH_MAX + 120];
                snprintf(an, sizeof an, "DEVS:Kickstarts/%s", l.e[i].name);
                size_t len = 0;
                int err = 0;
                uint8_t *b = dos_read_file(an, &len, &err);
                if (!b) continue;
                snprintf(hn, sizeof hn, "%s/%s", dir, l.e[i].name);
                FILE *f = len <= (2u << 20) ? fopen(hn, "wb") : NULL;   /* images and rom.key, not much else */
                if (f) { if (len) fwrite(b, 1, len, f); fclose(f); }
                free(b);
            }
            copied = *dir != 0;
        }
        free(l.e);
    }
    free(h);
    char env[PATH_MAX * 2 + 8];
    snprintf(env, sizeof env, "%s%s%s", orig, *orig && *dir ? ";" : "", dir);
    whdl_setenv("AMI68X_KICKSTARTS", env);
    whdl_setenv("AMI68X_KICKTMP", copied ? dir : "");
}

static void whdl_spawn(const char **args, int n, const char *cwd)
{
    whdl_kick_env();
    if (host_spawn_self(args, n, cwd))
        whdl_say("non riesco ad avviare un altro ami68x per il gioco", "cannot start another ami68x for the game");
}

/* A game on a disk image (an HDF, an ADF): the other ami68x cannot reach
 * it, and two programs writing to one image would break it. Its drawer is
 * copied to a host temp directory, the game runs from there while this
 * command waits (Delay, so the Workbench goes on), and what the game wrote
 * or deleted there is put back on the image at the end. */
typedef struct { char *rel; uint64_t hash; long long size; } whdl_file_t;
typedef struct {
    uint32_t pr;                 /* the process waiting */
    intptr_t h;                  /* the other ami68x */
    char tmp[4096], adir[1024];  /* host copy, the drawer on the image */
    whdl_file_t *f;
    int nf, cap;
} whdl_job_t;
static whdl_job_t whdl_jobs[8];

static uint64_t whdl_hash(const uint8_t *p, size_t n)
{
    uint64_t h = 0xcbf29ce484222325ull;            /* FNV-1a */
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

static void whdl_ajoin(char *out, size_t n, const char *dir, const char *rel)
{
    size_t l = strlen(dir);
    snprintf(out, n, "%s%s%s", dir, !l || dir[l - 1] == ':' || !*rel ? "" : "/", rel);
}

/* the drawer adir/rel copied to tmp/rel: 0, or -1 */
static int whdl_copy_in(whdl_job_t *j, const char *rel, long long *total)
{
    char an[2048], hn[8192];
    whdl_ajoin(an, sizeof an, j->adir, rel);
    whdl_list_t l = { 0 };
    if (dos_handler_list(an, whdl_list_cb, &l) < 0) { free(l.e); return -1; }
    int r = 0;
    for (int i = 0; i < l.n && !r; i++) {
        char sub[1024];
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", l.e[i].name);
        snprintf(hn, sizeof hn, "%s/%s", j->tmp, sub);
        if (l.e[i].dir) {
            mkdir(hn, 0755);
            r = whdl_copy_in(j, sub, total);
            continue;
        }
        char fa[2048];
        whdl_ajoin(fa, sizeof fa, j->adir, sub);
        size_t len = 0;
        int err = 0;
        uint8_t *b = dos_read_file(fa, &len, &err);
        if (!b) { r = -1; break; }
        *total += (long long)len;
        FILE *f = *total < (512LL << 20) ? fopen(hn, "wb") : NULL;
        if (!f || (len && fwrite(b, 1, len, f) != len)) r = -1;
        if (f && fclose(f)) r = -1;
        if (j->nf == j->cap) { j->cap = j->cap ? 2 * j->cap : 64; j->f = realloc(j->f, (size_t)j->cap * sizeof *j->f); }
        j->f[j->nf++] = (whdl_file_t){ strdup(sub), whdl_hash(b, len), (long long)len };
        free(b);
    }
    free(l.e);
    return r;
}

static uint32_t whdl_gname(const char *a) { return guest_strdup(a); }

/* tmp/rel back to the image: new and changed files, new drawers */
static void whdl_copy_out(whdl_job_t *j, const char *rel, int *nw)
{
    char hd[8192];
    snprintf(hd, sizeof hd, "%s%s%s", j->tmp, *rel ? "/" : "", rel);
    DIR *d = opendir(hd);
    struct dirent *de;
    while (d && (de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char sub[1024], hn[8192], an[2048];
        snprintf(sub, sizeof sub, "%s%s%s", rel, *rel ? "/" : "", de->d_name);
        snprintf(hn, sizeof hn, "%s/%s", j->tmp, sub);
        whdl_ajoin(an, sizeof an, j->adir, sub);
        struct stat st;
        if (stat(hn, &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            uint32_t g = whdl_gname(an);
            uint32_t l = (uint32_t)dos_call3(dos_CreateDir, g, 0, 0);   /* 0 if it is there already */
            if (l) dos_call3(dos_UnLock, l, 0, 0);
            mem_free(g, (uint32_t)strlen(an) + 1);
            whdl_copy_out(j, sub, nw);
            continue;
        }
        FILE *f = fopen(hn, "rb");
        if (!f) continue;
        uint8_t *b = malloc(st.st_size > 0 ? (size_t)st.st_size : 1);
        size_t len = fread(b, 1, (size_t)st.st_size, f);
        fclose(f);
        uint64_t h = whdl_hash(b, len);
        int same = 0;
        for (int i = 0; i < j->nf; i++)
            if (j->f[i].rel && !strcmp(j->f[i].rel, sub)) {
                same = j->f[i].hash == h && j->f[i].size == (long long)len;
                free(j->f[i].rel);
                j->f[i].rel = NULL;                /* seen: not deleted */
                break;
            }
        if (!same) {
            if (dos_write_file(an, b, len)) (*nw)++;
            else fprintf(stderr, "ami68x: WHDLoad: %s: %s\n", an, host_italian() ? "non riesco a scriverlo sull'immagine" : "cannot write it on the image");
        }
        free(b);
    }
    if (d) closedir(d);
}

static whdl_job_t *whdl_job(void)
{
    uint32_t pr = cur_proc();
    for (int i = 0; i < 8; i++) if (whdl_jobs[i].pr == pr) return &whdl_jobs[i];
    return NULL;
}

static int whdl_job_start(cpu_t *c, const char *adir, const char *icon_name, const char **args, int n)
{
    whdl_job_t *j = NULL;
    for (int i = 0; i < 8; i++) if (!whdl_jobs[i].pr) { j = &whdl_jobs[i]; break; }
    if (!j) { whdl_say("troppi giochi avviati insieme", "too many games started at once"); return 20; }
    memset(j, 0, sizeof *j);
    snprintf(j->adir, sizeof j->adir, "%s", adir);
    const char *td = getenv("TMPDIR");
    static unsigned seq;
    for (int k = 0; k < 1000; k++) {
        snprintf(j->tmp, sizeof j->tmp, "%s/ami68x-whd-game-%ld-%u", td && *td ? td : "/tmp", (long)getpid(), seq++);
        if (mkdir(j->tmp, 0700) == 0) break;
        if (errno != EEXIST) { *j->tmp = 0; break; }
    }
    long long total = 0;
    if (!*j->tmp || whdl_copy_in(j, "", &total)) {
        whdl_say("non riesco a copiare il gioco dall'immagine disco", "cannot copy the game from the disk image");
        if (*j->tmp) host_rm_tree(j->tmp);
        for (int i = 0; i < j->nf; i++) free(j->f[i].rel);
        free(j->f);
        memset(j, 0, sizeof *j);
        return 20;
    }
    char icon[8192];
    const char *av[66];
    int ac = 0;
    av[ac++] = "--whdload";
    if (icon_name) { snprintf(icon, sizeof icon, "%s/%s.info", j->tmp, icon_name); av[ac++] = icon; }
    for (int i = 0; i < n && ac < 66; i++) av[ac++] = args[i];
    whdl_kick_env();
    if (host_spawn_self_h(av, ac, j->tmp, &j->h)) {
        whdl_say("non riesco ad avviare un altro ami68x per il gioco", "cannot start another ami68x for the game");
        host_rm_tree(j->tmp);
        for (int i = 0; i < j->nf; i++) free(j->f[i].rel);
        free(j->f);
        memset(j, 0, sizeof *j);
        return 20;
    }
    j->pr = cur_proc();
    A(1) = g_dosbase;
    return -2;                                     /* the glue waits, calling Poll */
}

NATIVE(dos_whdload_poll)
{
    whdl_job_t *j = whdl_job();
    if (!j) { D(0) = 0; return 0; }
    int code = 0;
    if (!host_spawn_ended(j->h, &code)) { D(0) = (uint32_t)-2; A(1) = g_dosbase; return 0; }
    int nw = 0;
    whdl_copy_out(j, "", &nw);
    for (int i = 0; i < j->nf; i++) {               /* deleted by the game */
        if (!j->f[i].rel) continue;
        char an[2048];
        whdl_ajoin(an, sizeof an, j->adir, j->f[i].rel);
        uint32_t g = whdl_gname(an);
        dos_call3(dos_DeleteFile, g, 0, 0);
        mem_free(g, (uint32_t)strlen(an) + 1);
        free(j->f[i].rel);
    }
    free(j->f);
    host_rm_tree(j->tmp);
    memset(j, 0, sizeof *j);
    D(0) = 0;
    return 0;
}

NATIVE(dos_whdload_run)
{
    uint32_t msg = D(1), len = D(0), ap = A(0);
    D(0) = 0;
    if (msg) {                                     /* the Workbench: WBArg 1 is the game's icon */
        if (rd32(msg + 28) < 2) {
            whdl_say("WHDLoad si avvia dall'icona di un gioco installato, che lo ha come programma (Default Tool)",
                     "WHDLoad starts from the icon of an installed game, which has it as its Default Tool");
            D(0) = 20;
            return 0;
        }
        uint32_t wa = rd32(msg + 36) + 8, lock = rd32(wa);
        char *nm = host_str(rd32(wa + 4));
        if (nmounts && hd_lock_port(lock)) {       /* on a disk image */
            char adir[1024];
            uint32_t g = mem_alloc(512, MEMF_PUBLIC | MEMF_CLEAR);
            int ok = dos_call3(dos_NameFromLock, lock, g, 512) != 0;
            char *an = ok ? host_str(g) : NULL;
            mem_free(g, 512);
            if (an) { snprintf(adir, sizeof adir, "%s", an); free(an); }
            D(0) = ok ? (uint32_t)whdl_job_start(c, adir, nm, NULL, 0) : 20;
            free(nm);
            return 0;
        }
        const char *dir = lk_path(lock);
        char an[600];
        snprintf(an, sizeof an, "%.590s.info", nm);
        free(nm);
        char *icon = amiga_to_host(an, dir), full[PATH_MAX], fdir[PATH_MAX];
        if (!is_file(icon) || !realpath(icon, full) || !realpath(dir, fdir)) {
            whdl_say("l'icona del gioco non c'e'", "the game's icon is missing");
            D(0) = 20;
        } else {
            const char *args[2] = { "--whdload", full };
            whdl_spawn(args, 2, fdir);
        }
        free(icon);
        return 0;
    }
    /* the Shell: WHDLoad Slave=game.slave PreLoad ..., the current directory
       the game's; Amiga names with a device (Work:Games/x.slave) made host ones */
    char *line = malloc(len + 1);
    for (uint32_t i = 0; i < len; i++) line[i] = (char)rd8(ap + i);
    line[len] = 0;
    const char *w[64];
    int n = whdl_words(line, w + 1, 63);
    w[0] = "--whdload";
    if (!n) {
        fprintf(stderr, host_italian() ? "uso: WHDLoad <gioco.slave>|<gioco.info> [Slave=<file>] [Data=<dir>] [PreLoad] ...\n"
                                       : "usage: WHDLoad <game.slave>|<game.info> [Slave=<file>] [Data=<dir>] [PreLoad] ...\n");
        D(0) = 10;
        free(line);
        return 0;
    }
    uint32_t cd = rd32(cur_proc() + PR_CURRENTDIR);
    if (nmounts && hd_lock_port(cd)) {             /* the current directory is on a disk image */
        char adir[1024];
        cur_dir_name(adir, sizeof adir);
        D(0) = (uint32_t)whdl_job_start(c, adir, NULL, w + 1, n);
        free(line);
        return 0;
    }
    char *conv[64] = { 0 };
    for (int i = 1; i <= n; i++) {
        const char *eq = strchr(w[i], '='), *v = eq ? eq + 1 : w[i];
        if (!strchr(v, ':')) continue;
        char *h = amiga_to_host(v, cur_dir_host());
        if (!h) continue;
        size_t kl = eq ? (size_t)(eq - w[i] + 1) : 0;
        conv[i] = malloc(kl + strlen(h) + 1);
        memcpy(conv[i], w[i], kl);
        strcpy(conv[i] + kl, h);
        free(h);
        w[i] = conv[i];
    }
    char cwd[PATH_MAX];
    if (!realpath(cur_dir_host(), cwd)) snprintf(cwd, sizeof cwd, "%s", cur_dir_host());
    whdl_spawn(w, n + 1, cwd);
    for (int i = 0; i < 64; i++) free(conv[i]);
    free(line);
    return 0;
}

static const native_def_t whdl_natives[] = { { "Run", dos_whdload_run }, { "Poll", dos_whdload_poll }, { 0, 0 } };

uint32_t dos_whdload_seglist(void)
{
    static const uint16_t glue[] = {           /* see the comment above: vasm's output */
        0x48E7, 0x3F3E, 0x2400, 0x2448, 0x2C78, 0x0004, 0x93C9, 0x4EAE, 0xFEDA, 0x2840, 0x7E00, 0x4AAC, 0x00AC,
        0x6612, 0x41EC, 0x005C, 0x4EAE, 0xFE80, 0x41EC, 0x005C, 0x4EAE, 0xFE8C, 0x2E00, 0x2002, 0x204A, 0x2207,
        0x4EB9, 0x0000, 0x0000, 0x2C00, 0xBCBC, 0xFFFF, 0xFFFE, 0x6610, 0x2C49, 0x7219, 0x4EAE, 0xFF3A, 0x4EB9,
        0x0000, 0x0000, 0x60E6, 0x2C78, 0x0004, 0x4A87, 0x670A, 0x4EAE, 0xFF7C, 0x2247, 0x4EAE, 0xFE86, 0x2006,
        0x4CDF, 0x7CFC, 0x4E75
    };
    static int reg;
    if (!reg) { hle_register("ami68x-whdload", whdl_natives); reg = 1; }
    uint32_t n = sizeof glue, a = mem_alloc(8 + n, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(a, 8 + n);                                /* the size, for UnLoadSeg */
    wr32(a + 4, 0);                                /* no next segment */
    for (uint32_t i = 0; i < n / 2; i++) wr16(a + 8 + 2 * i, glue[i]);
    wr32(a + 8 + 54, hle_stub_for("ami68x-whdload", "Run"));    /* jsr Run */
    wr32(a + 8 + 78, hle_stub_for("ami68x-whdload", "Poll"));   /* jsr Poll */
    return MKBADDR(a + 4);
}
