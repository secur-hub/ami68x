/* Legge un file (o lo stream di un handler) e ne riporta la lunghezza e i
 * primi byte; poi ci scrive tre byte. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <stdlib.h>
int main(int argc, char **argv)
{
    static unsigned char buf[65536];
    long tot = 0, r, i, want = argc > 2 ? atol(argv[2]) : 1000000;
    BPTR f = Open(argv[1], MODE_OLDFILE);
    if (!f) { printf("Open %s: errore %ld\n", argv[1], IoErr()); return 10; }
    printf("aperto %s, interattivo %ld\n", argv[1], IsInteractive(f));
    while (tot < want && (r = Read(f, buf, want - tot > 65536 ? 65536 : want - tot)) > 0) {
        if (!tot) { printf("primi byte:"); for (i = 0; i < 8 && i < r; i++) printf(" %02x", buf[i]); printf("\n"); }
        tot += r;
    }
    printf("letti %ld byte, ultimo Read %ld IoErr %ld\n", tot, r, IoErr());
    Close(f);
    f = Open(argv[1], MODE_NEWFILE);
    if (f) { r = Write(f, "abc", 3); printf("Write: %ld\n", r); Close(f); } else printf("scrittura: errore %ld\n", IoErr());
    return 0;
}
