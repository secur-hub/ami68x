/* Un'immagine di dischetto (ADF) montata con  ami68x -M DF0=disco.adf  e
 * usata con le normali chiamate di dos.library: lettura, scrittura di file
 * lunghi, cartelle, rinomina, protezioni, commenti, disco pieno. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/exall.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static unsigned char buf[420000];

static void info(const char *n)
{
    struct InfoData *id = AllocMem(sizeof *id, MEMF_PUBLIC | MEMF_CLEAR);
    BPTR l = Lock(n, SHARED_LOCK);
    if (l && Info(l, id)) {
        char nome[64] = "?";
        NameFromLock(l, nome, sizeof nome);
        printf("Info %s: %s blocchi %ld usati %ld da %ld byte tipo %08lx stato %ld\n", n, nome,
               id->id_NumBlocks, id->id_NumBlocksUsed, id->id_BytesPerBlock, id->id_DiskType, id->id_DiskState);
    } else printf("Info %s: errore %ld\n", n, IoErr());
    if (l) UnLock(l);
    FreeMem(id, sizeof *id);
}

static long usati(void)
{
    struct InfoData *id = AllocMem(sizeof *id, MEMF_PUBLIC | MEMF_CLEAR);
    BPTR l = Lock("DF0:", SHARED_LOCK);
    long u = -1;
    if (l && Info(l, id)) u = id->id_NumBlocksUsed;
    if (l) UnLock(l);
    FreeMem(id, sizeof *id);
    return u;
}

static void elenco(const char *dir)
{
    BPTR l = Lock(dir, SHARED_LOCK);
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, 0);
    int n = 0;
    if (l && Examine(l, fib)) {
        printf("%s e' \"%s\" (tipo %ld):", dir, fib->fib_FileName, fib->fib_DirEntryType);
        while (ExNext(l, fib)) { printf(" %s%s(%ld)", fib->fib_FileName, fib->fib_DirEntryType > 0 ? "/" : "", fib->fib_Size); n++; }
        printf(" -> %d voci, fine: %s\n", n, IoErr() == ERROR_NO_MORE_ENTRIES ? "si" : "no");
    } else printf("%s: errore %ld\n", dir, IoErr());
    FreeDosObject(DOS_FIB, fib);
    if (l) UnLock(l);
}

static unsigned long somma(const unsigned char *p, long n)
{
    unsigned long s = 0;
    long i;
    for (i = 0; i < n; i++) s = s * 31 + p[i];
    return s;
}

static void riempi(long len, int seme)
{
    long i;
    for (i = 0; i < len; i++) buf[i] = (unsigned char)(i * seme + (i >> 9));
}

static long scrivi(const char *n, long len, int seme)
{
    long i, r;
    BPTR f;
    riempi(len, seme);
    f = Open(n, MODE_NEWFILE);
    if (!f) return -IoErr();
    r = 0;
    for (i = 0; i < len; ) {                       /* a pezzi di lunghezza diversa */
        long k = len - i < 1000 + (i % 7000) ? len - i : 1000 + (i % 7000);
        long w = Write(f, buf + i, k);
        if (w != k) { r = -IoErr(); break; }
        i += k;
    }
    Close(f);
    return r ? r : len;
}

static long rileggi(const char *n, unsigned long *s)
{
    long tot = 0, r;
    BPTR f = Open(n, MODE_OLDFILE);
    if (!f) return -IoErr();
    while ((r = Read(f, buf + tot, 777 + tot % 3000)) > 0) tot += r;
    Close(f);
    *s = somma(buf, tot);
    return tot;
}

int main(void)
{
    BPTR f, l;
    char riga[128];
    long r, u0, u1, n;
    unsigned long s1, s2;
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, 0);
    int i;

    info("DF0:");
    elenco("DF0:");
    elenco("Prova:Dir1");

    f = Open("DF0:leggimi", MODE_OLDFILE);
    if (f) {
        FGets(f, riga, sizeof riga);
        printf("prima riga di leggimi: %s", riga);
        Seek(f, 0, OFFSET_END);
        printf("lunghezza di leggimi: %ld\n", Seek(f, 0, OFFSET_CURRENT));
        Close(f);
    } else printf("leggimi: errore %ld\n", IoErr());

    /* un file di qualche blocco, poi uno con blocchi di estensione */
    u0 = usati();
    r = scrivi("DF0:nuovo.txt", 3000, 7);
    s1 = somma(buf, 3000);
    n = rileggi("DF0:nuovo.txt", &s2);
    printf("nuovo.txt: scritti %ld, riletti %ld, uguali: %s\n", r, n, s1 == s2 && n == 3000 ? "si" : "no");
    r = scrivi("Prova:grande", 200000, 13);
    s1 = somma(buf, 200000);
    n = rileggi("DF0:grande", &s2);
    printf("grande: scritti %ld, riletti %ld, uguali: %s\n", r, n, s1 == s2 && n == 200000 ? "si" : "no");
    u1 = usati();
    printf("blocchi in piu': %s\n", u1 - u0 >= 200000 / 512 + 6 ? "si" : "no");

    /* aggiungere in coda, accorciare */
    f = Open("DF0:nuovo.txt", MODE_READWRITE);
    Seek(f, 0, OFFSET_END);
    r = Write(f, "coda", 4);
    Seek(f, 0, OFFSET_END);
    printf("in coda: Write %ld, lunghezza %ld\n", r == 4 ? 4L : r, Seek(f, 0, OFFSET_CURRENT));
    n = SetFileSize(f, 100, OFFSET_BEGINNING);
    printf("SetFileSize: %ld\n", n);
    Close(f);
    l = Lock("DF0:nuovo.txt", SHARED_LOCK);
    Examine(l, fib);
    printf("dopo SetFileSize: %ld byte\n", fib->fib_Size);
    UnLock(l);

    /* cartelle, rinomina, protezioni, commenti */
    l = CreateDir("DF0:Cartella");
    printf("CreateDir: %s\n", l ? "si" : "no");
    UnLock(l);
    r = Rename("DF0:nuovo.txt", "DF0:Cartella/spostato.txt");
    printf("Rename: %s\n", r ? "si" : "no");
    r = DeleteFile("DF0:Cartella");
    printf("Delete di una cartella piena: %ld, errore %ld\n", r, IoErr());
    r = Rename("DF0:Cartella", "DF0:Cartella/dentro");
    printf("Rename in se stessa: %ld\n", r);
    SetComment("DF0:Cartella/spostato.txt", "un commento");
    SetProtection("DF0:Cartella/spostato.txt", FIBF_DELETE);
    l = Lock("DF0:Cartella/spostato.txt", SHARED_LOCK);
    Examine(l, fib);
    printf("spostato.txt: %ld byte, commento \"%s\", protezione %lx\n", fib->fib_Size, fib->fib_Comment, fib->fib_Protection);
    {
        char nome[80];
        NameFromLock(l, nome, sizeof nome);
        printf("NameFromLock: %s\n", nome);
    }
    r = DeleteFile("DF0:Cartella/spostato.txt");
    printf("Delete di un file in uso: %ld, errore %ld\n", r, IoErr());
    UnLock(l);
    r = DeleteFile("DF0:Cartella/spostato.txt");
    printf("Delete di un file protetto: %ld, errore %ld\n", r, IoErr());
    SetProtection("DF0:Cartella/spostato.txt", 0);
    r = DeleteFile("DF0:Cartella/spostato.txt");
    printf("Delete: %ld\n", r);
    l = Lock("DF0:cartella", SHARED_LOCK);
    printf("Lock senza maiuscole: %s\n", l ? "si" : "no");
    UnLock(l);
    r = DeleteFile("DF0:Cartella");
    printf("Delete della cartella vuota: %ld\n", r);
    elenco("DF0:");

    /* tanti file: catene di hash */
    for (i = 0; i < 100; i++) {
        sprintf(riga, "DF0:Dir1/f%d", i);
        f = Open(riga, MODE_NEWFILE);
        FPrintf(f, "file %ld\n", (long)i);
        Close(f);
    }
    l = Lock("DF0:Dir1", SHARED_LOCK);
    Examine(l, fib);
    n = 0;
    while (ExNext(l, fib)) n++;
    UnLock(l);
    f = Open("DF0:Dir1/F57", MODE_OLDFILE);
    riga[0] = 0;
    if (f) { FGets(f, riga, sizeof riga); Close(f); }
    printf("Dir1: %ld voci, F57: %s", n, riga);
    for (i = 0; i < 100; i += 2) { sprintf(riga, "DF0:Dir1/f%d", i); DeleteFile(riga); }

    /* fino a riempire il disco */
    r = scrivi("DF0:enorme", 400000, 3);
    n = scrivi("DF0:enorme2", 400000, 5);
    printf("disco pieno: %ld %ld\n", r, n);
    DeleteFile("DF0:enorme2");
    DeleteFile("DF0:grande");
    n = rileggi("DF0:enorme", &s2);
    riempi(400000, 3);
    printf("enorme: %ld byte, uguale: %s\n", n, s2 == somma(buf, 400000) ? "si" : "no");
    info("Prova:");
    FreeDosObject(DOS_FIB, fib);
    return 0;
}
