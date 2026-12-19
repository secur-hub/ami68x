/* ami68x on Windows (mingw-w64): what POSIX calls the sources use, mapped
 * onto the C runtime and Win32. Included before every source file by the
 * Windows build (-include src/win/compat.h); src/win also holds stand-ins for
 * the POSIX headers Windows lacks (sys/mman.h, sys/statvfs.h, sys/select.h). */
#ifndef AMI68X_WIN_COMPAT_H
#define AMI68X_WIN_COMPAT_H
#ifdef _WIN32

#ifndef _POSIX_THREAD_SAFE_FUNCTIONS
#define _POSIX_THREAD_SAFE_FUNCTIONS 200112L     /* localtime_r, gmtime_r */
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <io.h>
#include <direct.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <setjmp.h>
#include <pthread.h>                              /* clock_gettime, nanosleep (winpthreads) */

#define mkdir(p, m) _mkdir(p)                     /* no mode bits */
#define lstat stat                                /* no symbolic links */
#ifndef S_ISLNK
#define S_ISLNK(m) 0
#endif
#define getuid() 0u
#ifndef NAME_MAX
#define NAME_MAX 255
#endif
ssize_t pread(int fd, void *buf, size_t n, off_t off);
ssize_t pwrite(int fd, const void *buf, size_t n, off_t off);
#define SIGBUS SIGSEGV
typedef long suseconds_t_ami;
#define suseconds_t suseconds_t_ami

char *realpath(const char *path, char *resolved);   /* _fullpath, '/' separators, must exist */
char *strndup(const char *s, size_t n);
char *win_getcwd(char *buf, size_t size);
#define getcwd(b, n) win_getcwd((b), (n))
char *win_getenv(const char *name);                 /* HOME and TMPDIR from USERPROFILE/TEMP */
#define getenv(n) win_getenv(n)
int win_rename(const char *from, const char *to);   /* replaces an existing file, as POSIX does */
#define rename(a, b) win_rename((a), (b))

/* longjmp without SEH unwinding: it may cross translated code, which has no
 * unwind tables */
#undef setjmp
#define setjmp(b) _setjmp((b), NULL)

/* coroutines (exec tasks) on fibers */
void *win_fiber_main(void);
void *win_fiber_new(size_t stack, void (*fn)(void));
void win_fiber_switch(void *fiber);
void win_fiber_free(void *fiber);

/* access faults (a program touching unmapped Amiga memory) */
void win_fault_handler(void (*fn)(uintptr_t addr, uintptr_t pc));
/* tried first: 1 = the access was done (*rip moved on), go on */
void win_mmio_handler(int (*fn)(uintptr_t addr, uint64_t *rip, uint64_t *const regs[16]));
void win_init(void);
void win_console_streams(void);   /* stdio on the console ami68x has now */
int  win_console_new(void);       /* a console window of its own, if it has none: 1 = made */

#endif
#endif
