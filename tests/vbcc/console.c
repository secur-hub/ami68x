/* A CON: console window: formatted output, line input, status reports, RAW mode */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static void scrivi(BPTR f, const char *s) { Write(f, (APTR)s, strlen(s)); }

int main(void)
{
    char buf[128];
    LONG n, i, righe = 0, colonne = 0, r = 0, k = 0;
    BPTR con = Open("CON:0/0/300/100/Mai vista/AUTO/CLOSE/WAIT", MODE_NEWFILE);
    if (con) { Close(con); printf("AUTO senza I/O: nessuna finestra da chiudere\n"); }  /* WAIT would hang on a window */
    con = Open("CON:20/20/400/120/Console di prova/CLOSE", MODE_NEWFILE);
    if (!con) { printf("console non aperta\n"); return 20; }
    printf("interattiva: %s\n", IsInteractive(con) ? "si" : "no");
    scrivi(con, "\x9b" "1mGrassetto\x9b" "0m, \x9b" "4msottolineato\x9b" "0m, \x9b" "7minverso\x9b" "0m\n");
    scrivi(con, "\x9b" "32mpenna 2\x9b" "0m \x9b" "43m sfondo 3 \x9b" "0m\n");
    scrivi(con, "Come ti chiami? ");
    n = Read(con, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    printf("letto (%ld): %s", n, buf);
    scrivi(con, "Ciao, ");
    Write(con, buf, n);

    scrivi(con, "\x9b" "0 q");                          /* window status request */
    n = Read(con, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    if (n > 0 && (UBYTE)buf[0] == 0x9b && sscanf(buf + 1, "1;1;%ld;%ld r", &righe, &colonne) == 2)
        printf("finestra: %ld righe, %ld colonne\n", righe, colonne);
    scrivi(con, "\x9b" "5;10H" "\x9b" "6n");            /* move, then ask where the cursor is */
    n = Read(con, buf, sizeof buf - 1);
    buf[n > 0 ? n : 0] = 0;
    if (n > 0 && (UBYTE)buf[0] == 0x9b && sscanf(buf + 1, "%ld;%ldR", &r, &k) == 2) printf("cursore: riga %ld colonna %ld\n", r, k);

    SetMode(con, 1);                                     /* raw: keys as they come */
    printf("tasti raw:");
    for (i = 0; i < 8; i++) {
        UBYTE c;
        if (Read(con, &c, 1) != 1) break;
        printf(" %02x", c);
        if (c == 'x') break;
    }
    printf("\n");
    SetMode(con, 0);
    printf("WaitForChar senza input: %s\n", WaitForChar(con, 50000) ? "si" : "no");
    scrivi(con, "\nfine\n");
    Close(con);
    printf("fine\n");
    return 0;
}
