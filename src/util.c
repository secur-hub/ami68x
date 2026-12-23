#include "util.h"
#ifndef _WIN32
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <time.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

int g_trace_calls;
int g_verbose;
int g_strict;
void (*g_on_exit_code)(int code);

void fatal(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "ami68x: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
    if (g_on_exit_code) g_on_exit_code(20);
    exit(20);
}

void warn(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "ami68x: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
}

void tracef(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

long host_gmtoff(long long t)
{
    time_t tt = (time_t)t;
    struct tm tm;
    localtime_r(&tt, &tm);
#ifdef _WIN32
    return (long)(_mkgmtime(&tm) - tt);
#else
    return tm.tm_gmtoff;
#endif
}

/* the host's language for ami68x's own messages: Italian or English
 * (AMI68X_LANG=it/en chooses; else Windows' UI language, or LC_ALL,
 * LC_MESSAGES, LANG elsewhere) */
#ifdef _WIN32
int win_lang_italian(void);
#endif
int host_italian(void)
{
    const char *v = getenv("AMI68X_LANG");
    if (v && *v) return !strncmp(v, "it", 2);
#ifdef _WIN32
    return win_lang_italian();
#else
    static const char *const names[] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    for (int i = 0; i < 3; i++)
        if ((v = getenv(names[i])) && *v) return !strncmp(v, "it", 2);
    return 0;
#endif
}

/* ------------------------------------------------------------------ */
/* PNG out (printer.device): uncompressed deflate, so no zlib needed   */

static uint32_t png_crc_tab[256];

static uint32_t png_crc(uint32_t c, const unsigned char *p, size_t n)
{
    if (!png_crc_tab[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int k = 0; k < 8; k++) v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
            png_crc_tab[i] = v;
        }
    for (size_t i = 0; i < n; i++) c = png_crc_tab[(c ^ p[i]) & 255] ^ (c >> 8);
    return c;
}

static void png_be32(unsigned char *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static void png_chunk(FILE *f, const char *type, const unsigned char *data, size_t n)
{
    unsigned char b[4];
    png_be32(b, (uint32_t)n);
    fwrite(b, 1, 4, f);
    uint32_t c = png_crc(0xFFFFFFFFu, (const unsigned char *)type, 4);
    c = png_crc(c, data, n);
    fwrite(type, 1, 4, f);
    if (n) fwrite(data, 1, n, f);
    png_be32(b, c ^ 0xFFFFFFFFu);
    fwrite(b, 1, 4, f);
}

int png_write_rgb(const char *path, int w, int h, const uint32_t *rgb)
{
    if (w <= 0 || h <= 0) return 0;
    size_t row = (size_t)w * 3 + 1, raw = row * (size_t)h;
    size_t nblk = (raw + 65534) / 65535;
    unsigned char *z = malloc(2 + raw + nblk * 5 + 4);
    unsigned char *img = malloc(raw);
    if (!z || !img) { free(z); free(img); return 0; }
    for (int y = 0; y < h; y++) {
        unsigned char *r = img + (size_t)y * row;
        r[0] = 0;                                       /* filter: none */
        for (int x = 0; x < w; x++) {
            uint32_t c = rgb[(size_t)y * w + x];
            r[1 + 3 * x] = (unsigned char)(c >> 16);
            r[2 + 3 * x] = (unsigned char)(c >> 8);
            r[3 + 3 * x] = (unsigned char)c;
        }
    }
    size_t o = 0;
    z[o++] = 0x78; z[o++] = 0x01;
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < raw; i++) { a = (a + img[i]) % 65521; b = (b + a) % 65521; }
    for (size_t p = 0; p < raw; p += 65535) {
        size_t n = raw - p < 65535 ? raw - p : 65535;
        z[o++] = p + n >= raw;                          /* BFINAL, BTYPE 00 */
        z[o++] = (unsigned char)n; z[o++] = (unsigned char)(n >> 8);
        z[o++] = (unsigned char)~n; z[o++] = (unsigned char)(~n >> 8);
        memcpy(z + o, img + p, n);
        o += n;
    }
    png_be32(z + o, b << 16 | a);
    o += 4;
    free(img);
    FILE *f = fopen(path, "wb");
    if (!f) { free(z); return 0; }
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    unsigned char ihdr[13];
    png_be32(ihdr, (uint32_t)w);
    png_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = ihdr[11] = ihdr[12] = 0;   /* 8 bit RGB */
    fwrite(sig, 1, 8, f);
    png_chunk(f, "IHDR", ihdr, 13);
    png_chunk(f, "IDAT", z, o);
    png_chunk(f, "IEND", NULL, 0);
    free(z);
    return fclose(f) == 0;
}

#ifndef _WIN32
#include <unistd.h>
#include <limits.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

static int self_path(char *self, size_t n)
{
#ifdef __APPLE__
    uint32_t sz = (uint32_t)n;
    return _NSGetExecutablePath(self, &sz) ? -1 : 0;
#else
    ssize_t l = readlink("/proc/self/exe", self, n - 1);
    if (l <= 0) return -1;
    self[l] = 0;
    return 0;
#endif
}

static pid_t spawn(const char *const *args, int n, const char *cwd, int detach)
{
    char self[PATH_MAX];
    if (self_path(self, sizeof self)) return -1;
    char **av = calloc((size_t)n + 2, sizeof *av);
    if (!av) return -1;
    av[0] = self;
    for (int i = 0; i < n; i++) av[i + 1] = (char *)args[i];
    /* detached: two forks, the program is the grandchild, adopted by init,
       so no zombie is left for ami68x to wait for */
    pid_t p = fork();
    if (p == 0) {
        if (!detach || fork() == 0) {
            if (cwd && chdir(cwd)) _exit(127);
            execv(self, av);
            _exit(127);
        }
        _exit(0);
    }
    free(av);
    if (p > 0 && detach) { int st; waitpid(p, &st, 0); }
    return p;
}

int host_spawn_self(const char *const *args, int n, const char *cwd)
{
    return spawn(args, n, cwd, 1) > 0 ? 0 : -1;
}

int host_hold_file(const char *path)
{
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) == 0) return 1;      /* fd stays open: the lock is its */
    int busy = errno == EWOULDBLOCK;
    close(fd);
    return !busy;
}

int host_spawn_self_h(const char *const *args, int n, const char *cwd, intptr_t *h)
{
    pid_t p = spawn(args, n, cwd, 0);
    *h = p;
    return p > 0 ? 0 : -1;
}

int host_spawn_ended(intptr_t h, int *code)
{
    int st = 0;
    pid_t r = waitpid((pid_t)h, &st, WNOHANG);
    if (r == 0) return 0;
    *code = r > 0 && WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    return 1;
}

int host_mem_protect(void *p, size_t n, int mode)
{
    return mprotect(p, n, mode == 0 ? PROT_NONE : mode == 1 ? PROT_READ : PROT_READ | PROT_WRITE);
}
#endif

#include <dirent.h>
#include <sys/stat.h>

void host_rm_tree(const char *p)
{
    struct stat st;
    if (stat(p, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *d = opendir(p);
        struct dirent *de;
        while (d && (de = readdir(d))) {
            if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
            char q[8192];
            snprintf(q, sizeof q, "%s/%s", p, de->d_name);
            host_rm_tree(q);
        }
        if (d) closedir(d);
        rmdir(p);
    } else {
        chmod(p, 0644);
        remove(p);
    }
}

/* ---- the Amiga protection bits kept with a host file ----
 * The host has nothing like the Amiga's 'd' bit (and the H, S, P, A ones):
 * they are kept in an extended attribute, user.amiga.protection, eight hex
 * digits of the FileInfoBlock's fib_Protection; on Windows in an NTFS
 * stream of the same name. Filesystems without either keep nothing. */
#define PROT_ATTR "user.amiga.protection"
#if defined(_WIN32)
int host_prot_get(const char *path, uint32_t *bits)
{
    char p[8300], buf[16] = { 0 };
    snprintf(p, sizeof p, "%s:" PROT_ATTR, path);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    char *e;
    unsigned long v = strtoul(buf, &e, 16);
    if (e == buf) return 0;
    *bits = (uint32_t)v;
    return 1;
}
int host_prot_set(const char *path, uint32_t bits)
{
    char p[8300];
    snprintf(p, sizeof p, "%s:" PROT_ATTR, path);
    if (!bits) { remove(p); return 1; }
    FILE *f = fopen(p, "wb");
    if (!f) return 0;
    fprintf(f, "%08x", (unsigned)bits);
    return fclose(f) == 0;
}
#else
#include <sys/xattr.h>
#include <errno.h>
#ifndef ENODATA
#define ENODATA ENOATTR
#endif
int host_prot_get(const char *path, uint32_t *bits)
{
    char buf[16] = { 0 };
#ifdef __APPLE__
    ssize_t n = getxattr(path, PROT_ATTR, buf, sizeof buf - 1, 0, 0);
#else
    ssize_t n = getxattr(path, PROT_ATTR, buf, sizeof buf - 1);
#endif
    if (n <= 0) return 0;
    buf[n] = 0;
    char *e;
    unsigned long v = strtoul(buf, &e, 16);
    if (e == buf) return 0;
    *bits = (uint32_t)v;
    return 1;
}
int host_prot_set(const char *path, uint32_t bits)
{
    char buf[16];
    if (!bits) {
#ifdef __APPLE__
        int r = removexattr(path, PROT_ATTR, 0);
#else
        int r = removexattr(path, PROT_ATTR);
#endif
        return r == 0 || errno == ENODATA || errno == ENOTSUP;
    }
    snprintf(buf, sizeof buf, "%08x", (unsigned)bits);
#ifdef __APPLE__
    return setxattr(path, PROT_ATTR, buf, 8, 0, 0) == 0;
#else
    return setxattr(path, PROT_ATTR, buf, 8, 0) == 0;
#endif
}
#endif
