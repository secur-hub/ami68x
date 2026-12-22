/* A classic Intuition program, written against the official NDK headers.
 * Built with vbcc (running under ami68x), run with ami68x on SDL. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <graphics/gfxmacros.h>
#include <graphics/rastport.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static SHORT bxy[] = { 0,0, 79,0, 79,13, 0,13, 0,0 };
static struct Border bord = { -1, -1, 1, 0, JAM1, 5, bxy, NULL };
static struct IntuiText btext = { 1, 0, JAM1, 16, 2, NULL, (UBYTE *)"Premi!", NULL };
static struct Gadget bottone = {
    NULL, 20, 140, 78, 12, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_BOOLGADGET,
    &bord, NULL, &btext, 0, NULL, 1, NULL
};

static WORD areabuf[5 * 20];
static struct AreaInfo areainfo;
static struct TmpRas tmpras;
static int trw, trh;

static void disegna(struct Window *w, int clic)
{
    struct RastPort *rp = w->RPort;
    int x0 = w->BorderLeft, y0 = w->BorderTop;
    int i;
    char buf[64];

    for (i = 0; i < 8; i++) {                       /* every pen of the palette */
        SetAPen(rp, i);
        RectFill(rp, x0 + 10 + i * 22, y0 + 8, x0 + 28 + i * 22, y0 + 24);
    }
    SetAPen(rp, 1);
    for (i = 0; i <= 10; i++) {                     /* a fan of lines */
        Move(rp, x0 + 260, y0 + 90);
        Draw(rp, x0 + 200 + i * 12, y0 + 40);
    }
    SetAPen(rp, 3);
    DrawEllipse(rp, x0 + 80, y0 + 80, 50, 25);
    SetAPen(rp, 6);
    AreaMove(rp, x0 + 150, y0 + 110);               /* filled triangle */
    AreaDraw(rp, x0 + 230, y0 + 110);
    AreaDraw(rp, x0 + 190, y0 + 60);
    AreaEnd(rp);

    SetAPen(rp, 1); SetBPen(rp, 0); SetDrMd(rp, JAM2);
    Move(rp, x0 + 10, y0 + 40);
    Text(rp, "Ciao da ami68x!", 15);
    SetAPen(rp, 2); SetBPen(rp, 3);
    Move(rp, x0 + 10, y0 + 52);
    Text(rp, "Intuition su SDL", 16);
    SetAPen(rp, 1); SetBPen(rp, 0);
    sprintf(buf, "Clic sul bottone: %d ", clic);
    Move(rp, x0 + 110, y0 + 136);
    Text(rp, buf, strlen(buf));
}

int main(void)
{
    struct Window *w;
    struct IntuiMessage *msg;
    int fine = 0, clic = 0;
    struct EasyStruct es = { sizeof(struct EasyStruct), 0, (UBYTE *)"ami68x",
                             (UBYTE *)"Vuoi davvero uscire?\nClic contati: %ld", (UBYTE *)"Esci|Resta" };

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    if (!IntuitionBase || !GfxBase) { printf("librerie mancanti\n"); return 20; }

    w = OpenWindowTags(NULL,
        WA_Left, 40, WA_Top, 30, WA_InnerWidth, 330, WA_InnerHeight, 160,
        WA_Title, (ULONG)"Ciao da ami68x",
        WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_MOUSEBUTTONS | IDCMP_VANILLAKEY | IDCMP_GADGETUP | IDCMP_NEWSIZE,
        WA_Flags, WFLG_CLOSEGADGET | WFLG_DRAGBAR | WFLG_DEPTHGADGET | WFLG_ACTIVATE | WFLG_SIZEGADGET,
        WA_Gadgets, (ULONG)&bottone,
        TAG_DONE);
    if (!w) { printf("OpenWindow fallita\n"); return 20; }
    printf("finestra aperta: %dx%d, bordi %d/%d/%d/%d\n", w->Width, w->Height,
           w->BorderLeft, w->BorderTop, w->BorderRight, w->BorderBottom);
    {   /* WindowLimits: a minimum over the size now, or a maximum under it, is ignored */
        int a = WindowLimits(w, w->Width - 10, w->Height - 10, w->Width, ~0) != 0;
        int b = WindowLimits(w, w->Width + 10, 50, 0, 0) != 0;
        int c = WindowLimits(w, 0, 0, w->Width - 1, 0) != 0;
        printf("limiti: %d %d %d, minimo %d,%d massimo %d\n", a, b, c, w->Width - w->MinWidth, w->MinHeight, w->Width - w->MaxWidth);
    }

    InitArea(&areainfo, areabuf, 20);
    w->RPort->AreaInfo = &areainfo;
    trw = w->Width; trh = w->Height;
    tmpras.RasPtr = (BYTE *)AllocRaster(trw, trh);
    tmpras.Size = RASSIZE(w->Width, w->Height);
    w->RPort->TmpRas = &tmpras;

    disegna(w, clic);
    while (!fine) {
        WaitPort(w->UserPort);
        while ((msg = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG cl = msg->Class;
            UWORD code = msg->Code;
            WORD mx = msg->MouseX, my = msg->MouseY;
            ReplyMsg((struct Message *)msg);
            switch (cl) {
            case IDCMP_CLOSEWINDOW:
                printf("richiesta di chiusura\n");
                if (EasyRequest(w, &es, NULL, (LONG)clic) == 1) fine = 1;
                break;
            case IDCMP_MOUSEBUTTONS:
                if (code == SELECTDOWN) {
                    printf("clic in %d,%d\n", mx, my);
                    SetAPen(w->RPort, 4);
                    DrawEllipse(w->RPort, mx, my, 6, 4);
                } else if (code == SELECTUP) printf("rilascio in %d,%d\n", mx, my);
                break;
            case IDCMP_VANILLAKEY:
                printf("tasto '%c'\n", code);
                if (code == 27) fine = 1;
                break;
            case IDCMP_GADGETUP:
                clic++;
                printf("bottone premuto (%d)\n", clic);
                disegna(w, clic);
                break;
            case IDCMP_NEWSIZE:
                printf("nuova dimensione %dx%d\n", w->Width, w->Height);
                break;
            }
        }
    }
    if (tmpras.RasPtr) FreeRaster((PLANEPTR)tmpras.RasPtr, trw, trh);
    CloseWindow(w);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    printf("fine\n");
    return 0;
}
