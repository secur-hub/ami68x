/* Un handler AmigaDOS caricato da disco (memoria.c) usato con le normali
 * chiamate di dos.library: MEMO: e' montato con  ami68x -M MEMO=memoria,
 * MEM2: dal comando Mount con un file DOSDrivers. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosextens.h>
#include <dos/exall.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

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

int main(void)
{
    BPTR f, l, cartella, vecchia;
    char buf[128];
    LONG r;
    struct InfoData *id = AllocMem(sizeof *id, MEMF_PUBLIC | MEMF_CLEAR);
    struct FileInfoBlock *fib = AllocDosObject(DOS_FIB, 0);
    struct DosList *dl;
    struct MsgPort *mp;

    f = Open("MEMO:saluti.txt", MODE_NEWFILE);
    printf("aperto MEMO:saluti.txt: %s, interattivo: %s\n", f ? "si" : "no", f && IsInteractive(f) ? "si" : "no");
    FPrintf(f, "ciao dal disco in memoria\n");
    FPuts(f, "seconda riga\n");
    r = Write(f, "terza riga\n", 11);
    printf("Write: %ld\n", r);
    Close(f);

    f = Open("MEMO:saluti.txt", MODE_OLDFILE);
    FGets(f, buf, sizeof buf);
    printf("FGets: %s", buf);
    r = Seek(f, 0, OFFSET_CURRENT);
    printf("posizione dopo FGets: %ld\n", r);
    Seek(f, -11, OFFSET_END);
    r = Read(f, buf, 100);
    buf[r > 0 ? r : 0] = 0;
    printf("Read dalla fine: %ld \"%.10s\"\n", r, buf);
    if (ExamineFH(f, fib)) printf("ExamineFH: %s %ld byte\n", fib->fib_FileName, fib->fib_Size);
    NameFromFH(f, buf, sizeof buf);
    printf("NameFromFH: %s\n", buf);
    mp = DeviceProc("MEMO:");
    printf("DeviceProc e' il porto del file: %s\n", mp && mp == ((struct FileHandle *)BADDR(f))->fh_Type ? "si" : "no");
    printf("DoPkt ACTION_IS_FILESYSTEM: %ld\n", DoPkt(mp, ACTION_IS_FILESYSTEM, 0, 0, 0, 0, 0));
    Close(f);

    cartella = CreateDir("MEMO:cartella");
    printf("CreateDir: %s\n", cartella ? "si" : "no");
    UnLock(cartella);
    cartella = Lock("MEMO:cartella", SHARED_LOCK);
    vecchia = CurrentDir(cartella);
    f = Open("nota", MODE_NEWFILE);
    Write(f, "relativa", 8);
    Close(f);
    NameFromLock(cartella, buf, sizeof buf);
    printf("NameFromLock: %s\n", buf);
    l = Lock("/saluti.txt", SHARED_LOCK);
    printf("Lock(\"/saluti.txt\") dalla cartella: %s\n", l ? "si" : "no");
    if (l) { NameFromLock(l, buf, sizeof buf); printf("  e' %s\n", buf); }
    if (l) {
        BPTR p = ParentDir(l);
        NameFromLock(p, buf, sizeof buf);
        printf("ParentDir: %s, SameLock con la radice: %ld\n", buf, SameLock(p, l));
        UnLock(p);
        UnLock(l);
    }
    CurrentDir(vecchia);
    UnLock(cartella);

    printf("Rename: %s\n", Rename("MEMO:cartella/nota", "MEMO:nota.txt") ? "si" : "no");
    printf("SetComment: %s, SetProtection: %s\n", SetComment("MEMO:nota.txt", "un commento") ? "si" : "no",
           SetProtection("MEMO:nota.txt", FIBF_DELETE) ? "si" : "no");
    r = DeleteFile("MEMO:nota.txt");
    printf("DeleteFile protetto: %s, IoErr %ld\n", r ? "si" : "no", IoErr());
    SetProtection("MEMO:nota.txt", 0);
    l = Lock("MEMO:nota.txt", SHARED_LOCK);
    Examine(l, fib);
    printf("Examine: %s commento \"%s\" %ld byte\n", fib->fib_FileName, fib->fib_Comment, fib->fib_Size);
    f = OpenFromLock(l);
    r = Read(f, buf, 100);
    buf[r > 0 ? r : 0] = 0;
    printf("OpenFromLock: \"%s\"\n", buf);
    Close(f);
    elenco("MEMO:");
    printf("DeleteFile cartella: %s\n", DeleteFile("MEMO:cartella") ? "si" : "no");
    f = Open("MEMO:manca", MODE_OLDFILE);
    printf("non trovato: %s, IoErr %ld\n", f ? "si" : "no", IoErr());

    /* il volume che l'handler ha aggiunto alla DosList */
    elenco("MemDisk:");
    dl = LockDosList(LDF_VOLUMES | LDF_READ);
    dl = FindDosEntry(dl, "MemDisk", LDF_VOLUMES);
    printf("volume MemDisk nella DosList: %s\n", dl ? "si" : "no");
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    dl = LockDosList(LDF_DEVICES | LDF_READ);
    dl = FindDosEntry(dl, "MEMO", LDF_DEVICES);
    printf("device MEMO nella DosList: %s, dn_Task: %s\n", dl ? "si" : "no", dl && dl->dol_Task ? "si" : "no");
    UnLockDosList(LDF_DEVICES | LDF_READ);
    l = Lock("MemDisk:", SHARED_LOCK);
    if (Info(l, id)) printf("Info: %ld blocchi da %ld, usati %ld\n", id->id_NumBlocks, id->id_BytesPerBlock, id->id_NumBlocksUsed);
    {
        struct ExAllControl *eac = AllocDosObject(DOS_EXALLCONTROL, 0);
        LONG *eb = AllocMem(64, MEMF_PUBLIC | MEMF_CLEAR);   /* una voce per volta */
        int more, n = 0;
        eac->eac_LastKey = 0;
        do {
            struct ExAllData *ed;
            more = ExAll(l, (struct ExAllData *)eb, 64, ED_COMMENT, eac);
            for (ed = (struct ExAllData *)eb; eac->eac_Entries && ed; ed = ed->ed_Next) {
                printf("ExAll: %s %ld \"%s\"\n", (char *)ed->ed_Name, ed->ed_Size, (char *)ed->ed_Comment);
                n++;
            }
        } while (more);
        printf("ExAll: %d voci\n", n);
        FreeMem(eb, 64);
        FreeDosObject(DOS_EXALLCONTROL, eac);
    }
    UnLock(l);

    /* un secondo device, montato dalla shell con un file DOSDrivers */
    r = SystemTags("Mount MEM2: FROM DEVS:DOSDrivers/MEM2", TAG_DONE);
    printf("Mount MEM2: %ld\n", r);
    f = Open("MEM2:x", MODE_NEWFILE);
    FPuts(f, "secondo");
    Close(f);
    elenco("MEM2:");
    elenco("Secondo:");
    r = SystemTags("Mount MEM2: FROM DEVS:DOSDrivers/MEM2", TAG_DONE);
    printf("Mount ripetuto: %ld\n", r);
    printf("fine\n");
    FreeDosObject(DOS_FIB, fib);
    FreeMem(id, sizeof *id);
    return 0;
}
