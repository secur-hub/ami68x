#ifndef AMI_UTIL_H
#define AMI_UTIL_H

#include <stdio.h>
#include <stdint.h>

__attribute__((noreturn, format(printf, 1, 2))) void fatal(const char *fmt, ...);
__attribute__((format(printf, 1, 2))) void warn(const char *fmt, ...);
__attribute__((format(printf, 1, 2))) void tracef(const char *fmt, ...);

extern int g_trace_calls;   /* -t: print every library call */
extern int g_verbose;       /* -v: diagnostics */
extern int g_strict;        /* -s: stop at unimplemented library functions */

long host_gmtoff(long long t);   /* local time minus UTC at time t, in seconds */
/* 1 = ami68x's own messages in Italian, 0 = in English (AMI68X_LANG=it/en,
 * else the host's language) */
int host_italian(void);

/* a PNG of 0xRRGGBB pixels, with no library: zlib "stored" blocks */
int png_write_rgb(const char *path, int w, int h, const uint32_t *rgb);

#endif
