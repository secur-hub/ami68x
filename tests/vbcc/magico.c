/* A commodity that calls itself MagicMenu and does nothing: ami68x's menus
 * follow its preferences (ENV:MagicMenu.prefs) while it is active. Keys: d and
 * e ask it, as Exchange does, to stop and to go on; t sends it other
 * preferences as its editor does; x takes the commodity away. With an argument
 * the window is on a true-colour screen. */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <libraries/commodities.h>
#include <libraries/gadtools.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/commodities.h>
#include <proto/gadtools.h>
#define CLIB_CYBERGRAPHICS_PROTOS_H     /* the vbcc target has no clib header for it */
#include <proto/cybergraphics.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

/* from cybergraphx/cybergraphics.h */
#define CYBRBIDTG_Depth (TAG_USER + 0x50000)
#define CYBRBIDTG_NominalWidth (TAG_USER + 0x50001)
#define CYBRBIDTG_NominalHeight (TAG_USER + 0x50002)

struct IntuitionBase *IntuitionBase;
struct Library *GadToolsBase, *CxBase, *CyberGfxBase;

/* the private calls of commodities.library that Exchange makes */
LONG CopiaElenco(__reg("a6") struct Library *, __reg("a0") struct List *) = "\tjsr\t-186(a6)";
void LiberaElenco(__reg("a6") struct Library *, __reg("a0") struct List *) = "\tjsr\t-192(a6)";
LONG Comando(__reg("a6") struct Library *, __reg("a0") char *, __reg("d0") LONG) = "\tjsr\t-198(a6)";

struct copia { struct Node n; char nome[24], titolo[40], descr[40]; APTR task, porta; UWORD x; ULONG stato; };
struct avviso { struct Message m; LONG cosa, z1, quanto, z2; APTR prefs; LONG z3[2]; };

static struct NewMenu nm[] = {
    { NM_TITLE, "Progetto",  0, 0, 0, 0 },
    {  NM_ITEM, "Nuovo",     "N", 0, 0, "Nuovo" },
    {  NM_ITEM, "Apri...",   "O", 0, 0, "Apri" },
    {  NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 },
    {  NM_ITEM, "Esci",      "Q", 0, 0, "Esci" },
    { NM_TITLE, "Modifica",  0, 0, 0, 0 },
    {  NM_ITEM, "Taglia",    "X", 0, 0, "Taglia" },
    {  NM_ITEM, "Copia",     "C", NM_ITEMDISABLED, 0, "Copia" },
    {  NM_ITEM, NM_BARLABEL, 0, 0, 0, 0 },
    {  NM_ITEM, "Opzioni",   0, 0, 0, 0 },
    {   NM_SUB, "Veloce",    0, CHECKIT | CHECKED, 2, "Veloce" },
    {   NM_SUB, "Lento",     0, CHECKIT, 1, "Lento" },
    {  NM_ITEM, "Griglia",   0, CHECKIT | MENUTOGGLE, 0, "Griglia" },
    {   NM_END, 0, 0, 0, 0, 0 }
};

static void elenco(void)
{
    struct List l;
    struct copia *c;
    LONG n;
    NewList(&l);
    n = CopiaElenco(CxBase, &l);
    for (c = (struct copia *)l.lh_Head; c->n.ln_Succ; c = (struct copia *)c->n.ln_Succ)
        printf("elenco: %ld, %s \"%s\" \"%s\" stato %ld\n", n, c->n.ln_Name, c->titolo, c->descr, c->stato);
    LiberaElenco(CxBase, &l);
}

int main(int argc, char **argv)
{
    struct NewBroker nb;
    struct MsgPort *cx = CreateMsgPort(), *porta = CreateMsgPort();
    struct Screen *s = NULL;
    struct Window *w;
    struct Menu *strip;
    struct IntuiMessage *msg;
    struct avviso av;
    static UBYTE prefs[0x258];
    CxObj *broker;
    LONG err = -1;
    APTR vi;
    int fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GadToolsBase = OpenLibrary("gadtools.library", 37);
    CxBase = OpenLibrary("commodities.library", 37);
    if (!IntuitionBase || !GadToolsBase || !CxBase || !cx || !porta) return 20;
    porta->mp_Node.ln_Name = "MagicMenu";
    AddPort(porta);
    memset(&nb, 0, sizeof nb);
    nb.nb_Version = NB_VERSION;
    nb.nb_Name = "Magic Menu"; nb.nb_Title = "Una prova"; nb.nb_Descr = "Non fa nulla";
    nb.nb_Unique = NBU_UNIQUE | NBU_NOTIFY;
    nb.nb_Port = cx;
    broker = CxBroker(&nb, &err);
    printf("broker: %s, errore %ld, tipo %ld\n", broker ? "si" : "no", err, (LONG)CxObjType(broker));
    err = ActivateCxObj(broker, 1);
    printf("attivo prima: %ld, poi: %ld\n", err, ActivateCxObj(broker, 1));
    printf("doppione: %s, errore ", CxBroker(&nb, &err) ? "si" : "no");
    printf("%ld\n", err);
    elenco();

    if (argc > 1 && (CyberGfxBase = OpenLibrary("cybergraphics.library", 40)))
        s = OpenScreenTags(NULL, SA_DisplayID, BestCModeIDTags(CYBRBIDTG_Depth, 24, CYBRBIDTG_NominalWidth, 640, CYBRBIDTG_NominalHeight, 480, TAG_DONE),
                           SA_Depth, 24, SA_Title, (ULONG)"Schermo a 24 bit", TAG_DONE);
    w = OpenWindowTags(NULL, s ? WA_CustomScreen : TAG_IGNORE, (ULONG)s, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 120, WA_Title, (ULONG)"MagicMenu di prova",
                       WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK | IDCMP_VANILLAKEY,
                       WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_NEWLOOKMENUS, TAG_DONE);
    if (!w || !(vi = GetVisualInfo(w->WScreen, TAG_DONE)) || !(strip = CreateMenus(nm, TAG_DONE)) ||
        !LayoutMenus(strip, vi, GTMN_NewLookMenus, TRUE, TAG_DONE)) return 20;
    SetMenuStrip(w, strip);

    while (!fine) {
        CxMsg *cm;
        struct Message *m;
        Wait(1L << w->UserPort->mp_SigBit | 1L << cx->mp_SigBit | 1L << porta->mp_SigBit);
        while ((cm = (CxMsg *)GetMsg(cx))) {
            LONG tipo = CxMsgType(cm), id = CxMsgID(cm);
            ReplyMsg((struct Message *)cm);
            printf("comando: tipo %ld, %ld\n", tipo, id);
            if (id == CXCMD_DISABLE) ActivateCxObj(broker, 0);
            if (id == CXCMD_ENABLE) ActivateCxObj(broker, 1);
        }
        while ((m = GetMsg(porta))) printf("preferenze nuove\n");
        while ((msg = GT_GetIMsg(w->UserPort))) {
            ULONG cl = msg->Class;
            UWORD code = msg->Code;
            GT_ReplyIMsg(msg);
            if (cl == IDCMP_CLOSEWINDOW) fine = 1;
            if (cl == IDCMP_VANILLAKEY && (code == 'd' || code == 'e'))
                printf("esito %ld\n", Comando(CxBase, "Magic Menu", code == 'd' ? CXCMD_DISABLE : CXCMD_ENABLE));
            if (cl == IDCMP_VANILLAKEY && code == 't') {
                /* only pull-down menus, sticky, with the old 3D look */
                *(ULONG *)prefs = 0x0131D0F2; *(ULONG *)(prefs + 4) = 2;
                prefs[9] = 1; prefs[0x15] = 1; prefs[0x16] = 1;
                memset(&av, 0, sizeof av);
                av.m.mn_Length = sizeof av; av.cosa = 1; av.quanto = sizeof prefs; av.prefs = prefs;
                PutMsg(porta, (struct Message *)&av);
            }
            if (cl == IDCMP_VANILLAKEY && code == 'x') { DeleteCxObjAll(broker); broker = NULL; printf("comando a nessuno: %ld\n", Comando(CxBase, "Magic Menu", CXCMD_DISABLE)); }
            if (cl == IDCMP_MENUPICK) {
                if (code == MENUNULL) printf("nessuna voce\n");
                while (code != MENUNULL) {
                    struct MenuItem *it = ItemAddress(strip, code);
                    printf("menu %d voce %d sub %d: %s\n", MENUNUM(code), ITEMNUM(code), SUBNUM(code), (char *)GTMENUITEM_USERDATA(it));
                    code = it->NextSelect;
                }
            }
        }
    }
    ClearMenuStrip(w);
    FreeMenus(strip);
    FreeVisualInfo(vi);
    CloseWindow(w);
    if (s) CloseScreen(s);
    if (broker) DeleteCxObjAll(broker);
    RemPort(porta);
    DeleteMsgPort(porta);
    DeleteMsgPort(cx);
    printf("fine\n");
    return 0;
}
