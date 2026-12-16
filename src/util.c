#include "util.h"
#include <time.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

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
