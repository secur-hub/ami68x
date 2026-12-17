/* Il bit di protezione d di AmigaDOS su un file dell'host: SetProtection lo
 * salva fuori dal file (attributo esteso o flusso NTFS), DeleteFile allora
 * rifiuta con ERROR_DELETE_PROTECTED, Examine lo mostra, e togliendolo il
 * file si cancella. */
#include <exec/types.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>

static LONG prot(const char *n)
{
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, NULL);
    BPTR l = Lock(n, ACCESS_READ);
    LONG p = -1;
    if (l && fib && Examine(l, fib)) p = fib->fib_Protection;
    if (l) UnLock(l);
    if (fib) FreeDosObject(DOS_FIB, fib);
    return p;
}

int main(void)
{
    BPTR f = Open("protetto.txt", MODE_NEWFILE);
    LONG r;
    if (!f) { printf("Open: %ld\n", IoErr()); return 20; }
    Write(f, "ciao\n", 5); Close(f);
    printf("prima: %08lx\n", prot("protetto.txt") & 0xFF);
    if (!SetProtection("protetto.txt", FIBF_DELETE)) { printf("SetProtection: %ld\n", IoErr()); return 20; }
    printf("dopo: %08lx\n", prot("protetto.txt") & 0xFF);
    r = DeleteFile("protetto.txt");
    printf("DeleteFile protetto: %ld %ld\n", r, r ? 0L : IoErr());
    SetProtection("protetto.txt", 0);
    printf("tolto: %08lx\n", prot("protetto.txt") & 0xFF);
    r = DeleteFile("protetto.txt");
    printf("DeleteFile: %ld\n", r);
    return 0;
}
