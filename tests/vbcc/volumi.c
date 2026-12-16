/* The disks in the drives: the volumes of the DosList (with their handler
 * running, as the Workbench wants them), which drive holds which disk, and a
 * file read from another disk. Started from a disk image whose directory
 * holds more images, that ami68x mounts by itself. */
#include <proto/exec.h>
#include <proto/dos.h>
#include <dos/dosextens.h>
#include <stdio.h>
#include <string.h>

static void drive(const char *dev)
{
    char buf[80];
    BPTR l = Lock((STRPTR)dev, ACCESS_READ);
    if (!l) { printf("%s vuoto\n", dev); return; }
    if (NameFromLock(l, (STRPTR)buf, sizeof buf)) printf("%s contiene %s\n", dev, buf);
    UnLock(l);
}

int main(void)
{
    char names[16][48];
    int n = 0;
    struct DosList *dl = LockDosList(LDF_VOLUMES | LDF_READ);
    while ((dl = NextDosEntry(dl, LDF_VOLUMES)) && n < 16) {
        UBYTE *b = BADDR(dl->dol_Name);
        sprintf(names[n++], "%.*s%s", b[0], (char *)b + 1, dl->dol_Task ? "" : " (senza gestore)");
    }
    UnLockDosList(LDF_VOLUMES | LDF_READ);
    for (int i = 0; i < n; i++) printf("volume: %s\n", names[i]);
    drive("DF0:");
    drive("DF1:");
    drive("DF2:");
    drive("DH0:");
    BPTR f = Open((STRPTR)"Giochi:leggimi", MODE_OLDFILE);
    if (f) {
        char line[80] = "";
        FGets(f, (STRPTR)line, sizeof line);
        Close(f);
        line[strcspn(line, "\n")] = 0;
        printf("Giochi:leggimi: %s\n", line);
    } else printf("Giochi:leggimi non trovato\n");
    printf("fine\n");
    return 0;
}
