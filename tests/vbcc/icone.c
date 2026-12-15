/* icon.library and the Workbench start: run as "ami68x -w icone [file]" */
#include <exec/types.h>
#include <workbench/workbench.h>
#include <workbench/startup.h>
#include <dos/dos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <stdio.h>
#include <string.h>

struct Library *IconBase;
static FILE *out;
#define printf(...) fprintf(out, __VA_ARGS__)

static void tooltype(struct DiskObject *d, const char *nome)
{
    char *v = (char *)FindToolType((STRPTR *)d->do_ToolTypes, (STRPTR)nome);
    if (v) printf("tooltype %s = \"%s\"\n", nome, v);
    else printf("tooltype %s assente\n", nome);
}

int main(int argc, char **argv)
{
    struct DiskObject *d, *n;
    char buf[256];
    LONG i;

    /* from Workbench stdout is NIL:, so the output goes to a console window */
    out = argc ? stdout : fopen("CON:0/0/640/200/Icone/AUTO", "w");
    IconBase = OpenLibrary("icon.library", 37);
    if (!IconBase) { printf("icon.library mancante\n"); return 20; }
    if (argc == 0) {                                 /* from Workbench */
        struct WBStartup *wbs = (struct WBStartup *)argv;
        printf("avviato da Workbench con %ld argomenti\n", wbs->sm_NumArgs);
        for (i = 0; i < wbs->sm_NumArgs; i++) {
            NameFromLock(wbs->sm_ArgList[i].wa_Lock, buf, sizeof buf);
            AddPart(buf, wbs->sm_ArgList[i].wa_Name, sizeof buf);
            printf("argomento %ld: %s\n", i, buf);
        }
        CurrentDir(wbs->sm_ArgList[0].wa_Lock);
        d = GetDiskObject(wbs->sm_ArgList[0].wa_Name);
        if (!d) { printf("icona non trovata\n"); return 10; }
        printf("icona: tipo %d, stack %ld, %dx%d\n", d->do_Type, d->do_StackSize, d->do_Gadget.Width, d->do_Gadget.Height);
        tooltype(d, "COLORE");
        tooltype(d, "VELOCE");
        tooltype(d, "ASSENTE");
        printf("MatchToolValue rosso: %s\n", MatchToolValue((STRPTR)FindToolType((STRPTR *)d->do_ToolTypes, "COLORE"), "rosso") ? "si" : "no");
        printf("MatchToolValue giallo: %s\n", MatchToolValue((STRPTR)FindToolType((STRPTR *)d->do_ToolTypes, "COLORE"), "giallo") ? "si" : "no");
        if (wbs->sm_NumArgs > 1) {
            CurrentDir(wbs->sm_ArgList[1].wa_Lock);
            n = GetDiskObject(wbs->sm_ArgList[1].wa_Name);
            if (n) { printf("progetto: tipo %d, default tool \"%s\"\n", n->do_Type, n->do_DefaultTool); FreeDiskObject(n); }
        }
        /* write a copy, read it back, delete it */
        PutDiskObject("T:copia_icona", d);
        n = GetDiskObject("T:copia_icona");
        printf("copia: %s, %s\n", n ? "letta" : "no", n && FindToolType((STRPTR *)n->do_ToolTypes, "VELOCE") ? "tooltype conservati" : "tooltype persi");
        if (n) FreeDiskObject(n);
        printf("DeleteDiskObject: %s\n", DeleteDiskObject("T:copia_icona") ? "ok" : "no");
        FreeDiskObject(d);
    } else {
        printf("avviato da CLI\n");
    }
    n = GetDefDiskObject(WBDRAWER);
    printf("icona predefinita: tipo %d\n", n ? n->do_Type : -1);
    if (n) FreeDiskObject(n);
    UnLock(CreateDir("T:cartella_icone"));
    n = GetDiskObjectNew("T:cartella_icone");
    printf("GetDiskObjectNew di un cassetto: tipo %d\n", n ? n->do_Type : -1);
    if (n) FreeDiskObject(n);
    DeleteFile("T:cartella_icone");
    n = GetDiskObjectNew("SYS:");
    printf("GetDiskObjectNew di un volume: tipo %d\n", n ? n->do_Type : -1);
    if (n) FreeDiskObject(n);
    CloseLibrary(IconBase);
    return 0;
}
