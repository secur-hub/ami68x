#include "util.h"
#include <time.h>
#include <stdarg.h>
#include <stdlib.h>

int g_trace_calls;
int g_verbose;
int g_strict;

void fatal(const char *fmt, ...)
{
    va_list ap;
    fflush(stdout);
    fprintf(stderr, "ami68x: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\n");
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
