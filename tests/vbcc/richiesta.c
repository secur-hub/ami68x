/* an Intuition requester (struct Requester), as Deluxe Paint IV builds its
 * own: Request puts it in the window with its layer and gadgets, the window
 * gets IDCMP_REQSET, its own gadgets stop answering, an ENDGADGET ends the
 * requester (IDCMP_REQCLEAR) and the window answers again. A LONGINT
 * gadget left with a click on the ENDGADGET, without Return, has its
 * si_LongInt (Deluxe Paint's "Set Frame Count") */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct IntuiText testo = { 1, 0, JAM1, 8, 4, NULL, (UBYTE *)"Prova", NULL };
static struct IntuiText fine_t = { 1, 0, JAM1, 4, 3, NULL, (UBYTE *)"Fine", NULL };
static UBYTE numbuf[12] = "0", undo[12];
static struct StringInfo numinfo = { numbuf, undo, 0, 12 };
static struct Gadget numero = {
    NULL, 120, 10, 60, 10, 0, GACT_LONGINT, GTYP_STRGADGET | GTYP_REQGADGET, NULL, NULL, NULL, 0, &numinfo, 3, NULL
};
static struct Gadget fine = {
    &numero, 20, 30, 80, 14, GFLG_GADGHCOMP, GACT_RELVERIFY | GACT_ENDGADGET,
    GTYP_BOOLGADGET | GTYP_REQGADGET, NULL, NULL, &fine_t, 0, NULL, 1, NULL
};
static struct Gadget sotto = {
    NULL, 220, 100, 60, 14, GFLG_GADGHCOMP, GACT_RELVERIFY,
    GTYP_BOOLGADGET, NULL, NULL, NULL, 0, NULL, 2, NULL
};

int main(void)
{
    struct Requester req;
    struct Window *w;
    int reqset = 0, reqclear = 0, durante = 0, dopo = 0, fine_n = 0, chiusa = 0, attivo = 0;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase) return 20;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_Width, 300, WA_Height, 150,
                       WA_Title, (ULONG)"Requester", WA_CloseGadget, TRUE, WA_Gadgets, (ULONG)&sotto,
                       WA_IDCMP, IDCMP_REQSET | IDCMP_REQCLEAR | IDCMP_GADGETUP | IDCMP_CLOSEWINDOW, TAG_END);
    if (!w) { printf("finestra non aperta\n"); return 20; }
    InitRequester(&req);
    req.LeftEdge = 10;
    req.TopEdge = 20;
    req.Width = 200;
    req.Height = 60;
    req.ReqGadget = &fine;
    req.ReqText = &testo;
    req.BackFill = 2;
    attivo = Request(&req, w);
    printf("Request: %s, FirstRequest %s, ReqCount %d\n", attivo ? "si" : "no",
           w->FirstRequest == &req ? "si" : "no", w->ReqCount);
    printf("ReqLayer: %s\n", req.ReqLayer && req.ReqLayer->rp ? "si" : "no");
    if (req.ReqLayer && req.ReqLayer->rp) {
        SetAPen(req.ReqLayer->rp, 3);
        RectFill(req.ReqLayer->rp, 150, 40, 160, 50);
        printf("disegno nel requester: %ld\n", (long)ReadPixel(req.ReqLayer->rp, 155, 45));
    }
    while (!chiusa) {
        struct IntuiMessage *m;
        WaitPort(w->UserPort);
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG c = m->Class;
            struct Gadget *g = (struct Gadget *)m->IAddress;
            ReplyMsg((struct Message *)m);
            if (c == IDCMP_REQSET) reqset++;
            else if (c == IDCMP_REQCLEAR) { reqclear++; attivo = 0; }
            else if (c == IDCMP_GADGETUP && g == &fine) fine_n++;
            else if (c == IDCMP_GADGETUP && g == &sotto) { if (attivo) durante++; else dopo++; }
            else if (c == IDCMP_CLOSEWINDOW) chiusa = 1;
        }
    }
    printf("REQSET: %d\n", reqset);
    printf("gadget della finestra durante il requester: %d\n", durante);
    printf("gadget del requester: %d, REQCLEAR: %d\n", fine_n, reqclear);
    printf("LongInt senza Invio: %ld\n", (long)numinfo.LongInt);
    printf("dopo: FirstRequest %s, ReqCount %d\n", w->FirstRequest ? "si" : "no", w->ReqCount);
    printf("gadget della finestra dopo: %d\n", dopo);
    CloseWindow(w);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    printf("fine\n");
    return 0;
}
