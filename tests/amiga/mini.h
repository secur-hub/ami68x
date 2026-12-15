/* The few C library routines GCC may call even in freestanding code. */
#ifndef MINI_H
#define MINI_H
typedef unsigned long size_t;

void *memcpy(void *d, const void *s, size_t n)
{
    char *dd = d; const char *ss = s;
    while (n--) *dd++ = *ss++;
    return d;
}
void *memset(void *d, int c, size_t n)
{
    char *dd = d;
    while (n--) *dd++ = (char)c;
    return d;
}
void *memmove(void *d, const void *s, size_t n)
{
    char *dd = d; const char *ss = s;
    if (dd < ss) while (n--) *dd++ = *ss++;
    else { dd += n; ss += n; while (n--) *--dd = *--ss; }
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++) if (*x != *y) return *x - *y;
    return 0;
}
static int streq(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return *a == *b;
}
static int streq_prefix(const char *s, const char *pre)
{
    while (*pre && *s == *pre) s++, pre++;
    return !*pre;
}
#endif
