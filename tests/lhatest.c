/* src/lha.c against the files an archive was made from:
 *   lhatest archive.lha dir    every member extracted (its CRC checked) and
 *                              compared with dir/<its path>
 *   lhatest -bad archive.lha   one byte of each compressed member changed:
 *                              none may come out */
#include "lha.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *p, size_t *n)
{
    FILE *f = fopen(p, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc(l > 0 ? (size_t)l : 1);
    *n = fread(b, 1, l > 0 ? (size_t)l : 0, f);
    fclose(f);
    return b;
}

int main(int argc, char **argv)
{
    int bad = argc == 3 && !strcmp(argv[1], "-bad");
    if (argc != 3) { fprintf(stderr, "usage: lhatest archive dir | -bad archive\n"); return 2; }
    size_t n = 0;
    uint8_t *arc = slurp(argv[bad ? 2 : 1], &n);
    if (!arc) { fprintf(stderr, "lhatest: cannot read %s\n", argv[bad ? 2 : 1]); return 2; }
    lha_entry_t *e;
    int k = lha_index(arc, n, &e), fails = 0, tried = 0;
    for (int i = 0; i < k; i++) {
        if (bad) {
            if (!e[i].packed) continue;
            arc[e[i].off + e[i].packed / 2] ^= 0x5A;
            uint8_t *d = lha_extract(arc, &e[i]);
            arc[e[i].off + e[i].packed / 2] ^= 0x5A;
            tried++;
            if (d) { printf("FAIL %s: a damaged member came out\n", e[i].name); fails++; free(d); }
            continue;
        }
        uint8_t *d = lha_extract(arc, &e[i]);
        char p[4096];
        snprintf(p, sizeof p, "%s/%s", argv[2], e[i].name);
        size_t hn = 0;
        uint8_t *h = slurp(p, &hn);
        if (!d) { printf("FAIL %s %s: not extracted\n", e[i].method, e[i].name); fails++; }
        else if (!h || hn != e[i].orig || memcmp(h, d, hn)) { printf("FAIL %s %s: differs\n", e[i].method, e[i].name); fails++; }
        free(d);
        free(h);
    }
    if (bad) printf("%d damaged members, %d came out\n", tried, fails);
    else printf("%d members, %d failed\n", k, fails);
    lha_free_index(e, k);
    free(arc);
    return fails || k <= 0 ? 1 : 0;
}
