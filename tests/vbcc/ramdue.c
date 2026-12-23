/* run by the Startup-Sequence of two disks started together: each has a
   RAM: of its own. SYS:nome says which one it is; the first waits, with a
   file in RAM:, until the second has come and gone (files in Work:, the
   host's directory) */
#include <stdio.h>
#include <string.h>
#include <proto/dos.h>

static int leggi(const char *nome, char *b, int n)
{
    FILE *f = fopen(nome, "r");
    b[0] = 0;
    if (!f) return 0;
    if (!fgets(b, n, f)) b[0] = 0;
    fclose(f);
    b[strcspn(b, "\n")] = 0;
    return 1;
}

static void scrivi(const char *nome, const char *t)
{
    FILE *f = fopen(nome, "w");
    if (f) { fprintf(f, "%s\n", t); fclose(f); }
}

int main(void)
{
    char io[40], b[40];
    int i;
    leggi("SYS:nome", io, sizeof io);
    printf("%s: RAM: %s\n", io, leggi("RAM:segno", b, sizeof b) ? b : "vuota");
    scrivi("RAM:segno", io);
    if (!strcmp(io, "primo")) {
        scrivi("Work:pronto", io);
        for (i = 0; i < 200 && !leggi("Work:via", b, sizeof b); i++) Delay(5);
        printf("%s: aspettato: %s\n", io, i < 200 ? "si" : "no");
    }
    printf("%s: ritrovo: %s\n", io, leggi("RAM:segno", b, sizeof b) ? b : "niente");
    return 0;
}
