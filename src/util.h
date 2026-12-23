#ifndef AMI_UTIL_H
#define AMI_UTIL_H

#include <stdio.h>
#include <stdint.h>

__attribute__((noreturn, format(printf, 1, 2))) void fatal(const char *fmt, ...);
__attribute__((format(printf, 1, 2))) void warn(const char *fmt, ...);
__attribute__((format(printf, 1, 2))) void tracef(const char *fmt, ...);

extern int g_trace_calls;   /* -t: print every library call */
extern int g_verbose;       /* -v: diagnostics */
extern int g_strict;
extern void (*g_on_exit_code)(int code);   /* told the code before exit() (launcher.c) */        /* -s: stop at unimplemented library functions */

long host_gmtoff(long long t);   /* local time minus UTC at time t, in seconds */
/* 1 = ami68x's own messages in Italian, 0 = in English (AMI68X_LANG=it/en,
 * else the host's language) */
int host_italian(void);

/* a PNG of 0xRRGGBB pixels, with no library: zlib "stored" blocks */
int png_write_rgb(const char *path, int w, int h, const uint32_t *rgb);

/* start ami68x again, as another program on the host, with these
 * arguments (args[0..n-1], after the program's own name) in the directory
 * cwd; ami68x does not wait for it. 0 = started */
int host_spawn_self(const char *const *args, int n, const char *cwd);
/* the same, with *h to ask about it: host_spawn_ended gives 1 once it has
 * ended (*code = its exit code), 0 while it runs */
int host_spawn_self_h(const char *const *args, int n, const char *cwd, intptr_t *h);
int host_spawn_ended(intptr_t h, int *code);
/* the file path (made if need be) held for this ami68x alone until it ends,
 * however it ends: 0 = another one holds it. 1 also where it cannot be held */
int host_hold_file(const char *path);
/* a host directory and everything in it removed */
void host_rm_tree(const char *path);
/* the Amiga protection bits (fib_Protection) kept with a host file, which
 * has nothing like the 'd' bit: 1 = kept / done, 0 = none or not possible
 * (an extended attribute; on Windows an NTFS stream); setting 0 removes them */
int host_prot_get(const char *path, uint32_t *bits);
int host_prot_set(const char *path, uint32_t bits);
/* change a page's access, keeping what it holds: 0 none, 1 read, 2 read and write */
int host_mem_protect(void *p, size_t n, int mode);

#endif
