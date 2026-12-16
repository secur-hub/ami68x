/* Every common GadTools gadget kind in one window. */
#include <exec/types.h>
#include <exec/lists.h>
#include <exec/nodes.h>
#include <intuition/intuition.h>
#include <libraries/gadtools.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/gadtools.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *GadToolsBase;

/* GTSL_DispFunc of the volume slider: shows the level as it is, counting
 * the calls (GadTools calls it with the arguments on the stack) */
static int disp_calls, disp_bad;
static LONG volume_disp(struct Gadget *g, LONG level)
{
    disp_calls++;
    if (!g || level < 0 || level > 64) disp_bad++;
    return level;
}

enum { G_SALVA = 1, G_ATTIVO, G_MODO, G_COLORE, G_NOME, G_ETA, G_VOLUME, G_POS, G_LISTA, G_PAL, G_STATO, G_CLIC };

static STRPTR modi[] = { "Lento", "Medio", "Veloce", NULL };
static STRPTR colori[] = { "Rosso", "Verde", "Blu", NULL };
static char *pianeti[] = { "Mercurio", "Venere", "Terra", "Marte", "Giove", "Saturno", "Urano", "Nettuno" };
static struct Node nodi[8];
static struct List lista;

int main(void)
{
    struct Window *w;
    struct Gadget *glist = NULL, *g, *gad[16];
    struct NewGadget ng;
    struct IntuiMessage *msg;
    APTR vi;
    int i, fine = 0, clic = 0, top;
    char stato[64];

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    GadToolsBase = OpenLibrary("gadtools.library", 37);
    if (!GadToolsBase) { printf("gadtools mancante\n"); return 20; }

    lista.lh_Head = (struct Node *)&lista.lh_Tail;      /* NewList() sta in amiga.lib */
    lista.lh_Tail = NULL;
    lista.lh_TailPred = (struct Node *)&lista.lh_Head;
    for (i = 0; i < 8; i++) { nodi[i].ln_Name = pianeti[i]; AddTail(&lista, &nodi[i]); }

    struct Screen *scr = LockPubScreen(NULL);
    vi = GetVisualInfo(scr, TAG_DONE);
    top = scr->WBorTop + scr->Font->ta_YSize + 1;

    g = CreateContext(&glist);
    memset(&ng, 0, sizeof ng);
    ng.ng_VisualInfo = vi;
    ng.ng_TextAttr = scr->Font;

#define NG(x, y, w, h, t, id, fl) ng.ng_LeftEdge = x; ng.ng_TopEdge = top + y; ng.ng_Width = w; ng.ng_Height = h; \
    ng.ng_GadgetText = t; ng.ng_GadgetID = id; ng.ng_Flags = fl
    NG(20, 8, 90, 14, "_Salva", G_SALVA, 0);
    gad[G_SALVA] = g = CreateGadget(BUTTON_KIND, g, &ng, GT_Underscore, '_', TAG_DONE);
    NG(200, 10, 0, 0, "Attivo", G_ATTIVO, 0);
    gad[G_ATTIVO] = g = CreateGadget(CHECKBOX_KIND, g, &ng, GTCB_Checked, TRUE, TAG_DONE);
    NG(300, 8, 110, 14, "Modo", G_MODO, 0);
    gad[G_MODO] = g = CreateGadget(CYCLE_KIND, g, &ng, GTCY_Labels, (ULONG)modi, TAG_DONE);
    NG(70, 32, 0, 0, "Colore", G_COLORE, 0);
    gad[G_COLORE] = g = CreateGadget(MX_KIND, g, &ng, GTMX_Labels, (ULONG)colori, GTMX_Active, 1, TAG_DONE);
    NG(200, 32, 90, 14, "Nome", G_NOME, 0);
    gad[G_NOME] = g = CreateGadget(STRING_KIND, g, &ng, GTST_String, (ULONG)"Amiga", GTST_MaxChars, 30, TAG_DONE);
    NG(200, 50, 80, 14, "Eta'", G_ETA, 0);
    gad[G_ETA] = g = CreateGadget(INTEGER_KIND, g, &ng, GTIN_Number, 42, TAG_DONE);
    NG(90, 76, 160, 11, "Volume", G_VOLUME, 0);
    gad[G_VOLUME] = g = CreateGadget(SLIDER_KIND, g, &ng, GTSL_Min, 0, GTSL_Max, 64, GTSL_Level, 32,
                                     GTSL_LevelFormat, (ULONG)"%2ld", GTSL_MaxLevelLen, 2,
                                     GTSL_DispFunc, (ULONG)volume_disp, TAG_DONE);
    NG(90, 94, 160, 11, "Posiz.", G_POS, 0);
    gad[G_POS] = g = CreateGadget(SCROLLER_KIND, g, &ng, GTSC_Total, 100, GTSC_Visible, 10, GTSC_Top, 0, GTSC_Arrows, 16, TAG_DONE);
    NG(300, 44, 130, 76, "Pianeti", G_LISTA, PLACETEXT_ABOVE);
    gad[G_LISTA] = g = CreateGadget(LISTVIEW_KIND, g, &ng, GTLV_Labels, (ULONG)&lista, GTLV_ShowSelected, NULL, TAG_DONE);
    NG(90, 112, 100, 20, "Penna", G_PAL, 0);
    gad[G_PAL] = g = CreateGadget(PALETTE_KIND, g, &ng, GTPA_Depth, 3, GTPA_Color, 1, TAG_DONE);
    NG(90, 140, 200, 12, "Stato", G_STATO, 0);
    gad[G_STATO] = g = CreateGadget(TEXT_KIND, g, &ng, GTTX_Text, (ULONG)"pronto", GTTX_Border, TRUE, TAG_DONE);
    NG(370, 140, 60, 12, "Clic", G_CLIC, 0);
    gad[G_CLIC] = g = CreateGadget(NUMBER_KIND, g, &ng, GTNM_Number, 0, GTNM_Border, TRUE, TAG_DONE);
    if (!g) { printf("CreateGadget fallita\n"); return 20; }

    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_InnerWidth, 450, WA_InnerHeight, 162,
                       WA_Title, (ULONG)"GadTools su ami68x", WA_Gadgets, (ULONG)glist,
                       WA_IDCMP, IDCMP_CLOSEWINDOW | BUTTONIDCMP | CHECKBOXIDCMP | CYCLEIDCMP | MXIDCMP |
                                 STRINGIDCMP | SLIDERIDCMP | SCROLLERIDCMP | LISTVIEWIDCMP | PALETTEIDCMP | IDCMP_REFRESHWINDOW,
                       WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE,
                       WA_PubScreen, (ULONG)scr, TAG_DONE);
    UnlockPubScreen(NULL, scr);
    if (!w) { printf("OpenWindow fallita\n"); return 20; }
    GT_RefreshWindow(w, NULL);

    while (!fine) {
        WaitPort(w->UserPort);
        while ((msg = GT_GetIMsg(w->UserPort))) {
            ULONG cl = msg->Class;
            UWORD code = msg->Code;
            struct Gadget *gd = (struct Gadget *)msg->IAddress;
            GT_ReplyIMsg(msg);
            stato[0] = 0;
            if (cl == IDCMP_CLOSEWINDOW) fine = 1;
            else if (cl == IDCMP_REFRESHWINDOW) { GT_BeginRefresh(w); GT_EndRefresh(w, TRUE); }
            else if (cl == IDCMP_GADGETUP || cl == IDCMP_GADGETDOWN) {
                switch (gd->GadgetID) {
                case G_SALVA: sprintf(stato, "bottone Salva"); break;
                case G_ATTIVO:
                    sprintf(stato, "checkbox -> %d", code);
                    GT_SetGadgetAttrs(gad[G_SALVA], w, NULL, GA_Disabled, !code, TAG_DONE);
                    break;
                case G_MODO: sprintf(stato, "cycle -> %s", modi[code]); break;
                case G_COLORE: sprintf(stato, "mx -> %s", colori[code]); break;
                case G_NOME: sprintf(stato, "stringa -> %s", ((struct StringInfo *)gd->SpecialInfo)->Buffer); break;
                case G_ETA: sprintf(stato, "intero -> %ld", ((struct StringInfo *)gd->SpecialInfo)->LongInt); break;
                case G_VOLUME: if (cl == IDCMP_GADGETUP) sprintf(stato, "slider -> %d", code); break;
                case G_POS: if (cl == IDCMP_GADGETUP) sprintf(stato, "scroller -> %d", code); break;
                case G_LISTA: sprintf(stato, "lista -> %d %s", code, pianeti[code]); break;
                case G_PAL: sprintf(stato, "palette -> %d", code); break;
                }
            }
            if (stato[0]) {
                printf("%s\n", stato);
                GT_SetGadgetAttrs(gad[G_STATO], w, NULL, GTTX_Text, (ULONG)stato, TAG_DONE);
                GT_SetGadgetAttrs(gad[G_CLIC], w, NULL, GTNM_Number, ++clic, TAG_DONE);
            }
        }
    }
    {
        LONG livello = -1;
        GT_GetGadgetAttrs(gad[G_VOLUME], w, NULL, GTSL_Level, (ULONG)&livello, TAG_DONE);
        printf("volume finale %ld, eventi %d\n", livello, clic);
        printf("DispFunc: %s\n", disp_calls && !disp_bad ? "chiamata" : "mai o con argomenti sbagliati");
    }
    CloseWindow(w);
    FreeGadgets(glist);
    FreeVisualInfo(vi);
    CloseLibrary(GadToolsBase);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
