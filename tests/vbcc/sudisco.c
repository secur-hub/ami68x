/* Un programma avviato da un'immagine di dischetto (ami68x -M DF0=x.adf
 * DF0:c/sudisco): PROGDIR:, comandi, librerie e icone presi dal disco. */
#include <exec/types.h>
#include <exec/libraries.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <dos/dosextens.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <stdio.h>

struct Library *IconBase;

int main(void)
{
    char nome[128], riga[128];
    BPTR f, l, vecchia;
    struct Library *prova;
    struct DiskObject *dob;
    LONG r;

    if (NameFromLock(GetProgramDir(), nome, sizeof nome)) printf("PROGDIR: %s\n", nome);
    f = Open("PROGDIR:/leggimi", MODE_OLDFILE);
    riga[0] = 0;
    if (f) { FGets(f, riga, sizeof riga); Close(f); }
    printf("PROGDIR:/leggimi: %s", riga);

    r = SystemTags("DF0:c/eco dal disco", TAG_DONE);
    printf("SystemTags DF0:c/eco: %ld\n", r);

    l = Lock("DF0:c", SHARED_LOCK);
    vecchia = CurrentDir(l);
    r = SystemTags("eco nella cartella corrente", TAG_DONE);
    printf("dalla cartella corrente: %ld\n", r);
    CurrentDir(vecchia);
    UnLock(l);

    AssignLock("C", Lock("DF0:c", SHARED_LOCK));
    r = SystemTags("eco da C:", TAG_DONE);
    printf("da C:: %ld\n", r);

    AssignLock("LIBS", Lock("Programmi:libs", SHARED_LOCK));
    prova = OpenLibrary("prova.library", 2);
    printf("prova.library dal disco: %s\n", prova ? "si" : "no");
    if (prova) { printf("versione %d.%d\n", (int)prova->lib_Version, (int)prova->lib_Revision); CloseLibrary(prova); }

    /* an assign from a disk to another, to a host directory, and away */
    ((struct Process *)FindTask(NULL))->pr_WindowPtr = (APTR)-1;
    AssignLock("SPOSTA", Lock("Programmi:c", SHARED_LOCK));
    AssignLock("SPOSTA", Lock("Secondo:", SHARED_LOCK));
    f = Open("SPOSTA:altro", MODE_OLDFILE);
    riga[0] = 0;
    if (f) { FGets(f, riga, sizeof riga); Close(f); }
    printf("SPOSTA: sul secondo disco: %s", riga[0] ? riga : (char *)"niente\n");
    AssignLock("SPOSTA", Lock("T:", SHARED_LOCK));
    l = Lock("SPOSTA:altro", SHARED_LOCK);
    printf("SPOSTA: su T:: altro %s", l ? "c'e'" : "non c'e'");
    if (l) UnLock(l);
    l = Lock("SPOSTA:", SHARED_LOCK);
    printf(", assegnato %s\n", l ? "si" : "no");
    if (l) UnLock(l);
    AssignLock("SPOSTA", 0);
    l = Lock("SPOSTA:", SHARED_LOCK);
    printf("SPOSTA: tolto: %s\n", l ? "no" : "si");
    if (l) UnLock(l);

    IconBase = OpenLibrary("icon.library", 37);
    dob = IconBase ? GetDefDiskObject(WBTOOL) : NULL;
    if (dob) {
        r = PutDiskObject("DF0:c/eco", dob);
        FreeDiskObject(dob);
        dob = GetDiskObject("DF0:c/eco");
        printf("PutDiskObject sul disco: %ld, riletta: %s, tipo %d\n", r, dob ? "si" : "no", dob ? (int)dob->do_Type : -1);
        if (dob) FreeDiskObject(dob);
    }
    if (IconBase) CloseLibrary(IconBase);
    return 0;
}
