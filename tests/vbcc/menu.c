/* Intuition menus built with GadTools, handled the classic way. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase;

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

int main(void)
{
    struct Window *w;
    struct Menu *strip;
    APTR vi;
    struct IntuiMessage *msg;
    int fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    GadToolsBase = OpenLibrary("gadtools.library", 37);
    if (!IntuitionBase || !GfxBase || !GadToolsBase) { printf("librerie mancanti\n"); return 20; }

    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 120,
                       WA_Title, (ULONG)"Menu con ami68x",
                       WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MENUPICK,
                       WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_NEWLOOKMENUS,
                       TAG_DONE);
    vi = GetVisualInfo(w->WScreen, TAG_DONE);
    strip = CreateMenus(nm, TAG_DONE);
    if (!w || !vi || !strip || !LayoutMenus(strip, vi, GTMN_NewLookMenus, TRUE, TAG_DONE)) { printf("menu non creati\n"); return 20; }
    {   /* items only (as Workbench builds its Tools menu): a chain of MenuItems */
        static struct NewMenu sole[] = { { NM_ITEM, "Uno", 0, 0, 0, 0 }, { NM_ITEM, "Due", 0, 0, 0, 0 }, { NM_END, 0, 0, 0, 0, 0 } };
        struct MenuItem *it = (struct MenuItem *)CreateMenus(sole, TAG_DONE), *x;
        int k = 0;
        if (it && LayoutMenuItems(it, vi, GTMN_Menu, (ULONG)strip, TAG_DONE)) for (x = it; x; x = x->NextItem) k++;
        printf("solo voci: %d\n", k);
        if (it) FreeMenus((struct Menu *)it);
    }
    SetMenuStrip(w, strip);
    SetAPen(w->RPort, 1);
    Move(w->RPort, 20, 60);
    Text(w->RPort, "Tasto destro: menu", 18);

    while (!fine) {
        WaitPort(w->UserPort);
        while ((msg = GT_GetIMsg(w->UserPort))) {
            ULONG cl = msg->Class;
            UWORD code = msg->Code;
            GT_ReplyIMsg(msg);
            if (cl == IDCMP_CLOSEWINDOW) fine = 1;
            if (cl == IDCMP_MENUPICK) {
                if (code == MENUNULL) printf("nessuna voce\n");
                while (code != MENUNULL) {
                    struct MenuItem *it = ItemAddress(strip, code);
                    char *nome = (char *)GTMENUITEM_USERDATA(it);
                    printf("menu %d voce %d sub %d: %s%s\n", MENUNUM(code), ITEMNUM(code), SUBNUM(code),
                           nome, (it->Flags & CHECKIT) ? ((it->Flags & CHECKED) ? " [spuntato]" : " [non spuntato]") : "");
                    if (nome && nome[0] == 'E') fine = 1;
                    code = it->NextSelect;
                }
            }
        }
    }
    ClearMenuStrip(w);
    FreeMenus(strip);
    FreeVisualInfo(vi);
    CloseWindow(w);
    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    printf("fine\n");
    return 0;
}
