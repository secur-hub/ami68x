/* what Deluxe Paint IV asks of the system beyond Intuition's windows: a View
 * of its own (InitView, MakeVPort, MrgCop, LoadView) that shows another
 * BitMap until LoadView of GfxBase->ActiView gives the screen back;
 * AvailMem kept under 30 MB with -a 30, MEMF_TOTAL not; SetPrefs read back
 * by GetPrefs; printer.device printing text and a RastPort to files */
#include <exec/types.h>
#include <exec/memory.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <intuition/intuition.h>
#include <intuition/preferences.h>
#include <devices/printer.h>
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

struct GfxBase *GfxBase;
struct IntuitionBase *IntuitionBase;

static void vista(struct Screen *s)
{
    struct View view, *old = GfxBase->ActiView;
    struct ViewPort vp;
    struct RasInfo ri;
    struct BitMap *bm = AllocBitMap(320, 200, 2, BMF_CLEAR, NULL);
    struct RastPort rp;
    struct cprlist *uno;
    if (!bm) { printf("vista: niente memoria\n"); return; }
    InitRastPort(&rp);
    rp.BitMap = bm;
    SetAPen(&rp, 2);
    RectFill(&rp, 0, 0, 319, 199);
    InitView(&view);
    InitVPort(&vp);
    view.ViewPort = &vp;
    ri.BitMap = bm;
    ri.RxOffset = ri.RyOffset = 0;
    ri.Next = NULL;
    vp.RasInfo = &ri;
    vp.DWidth = 320;
    vp.DHeight = 200;
    vp.ColorMap = s->ViewPort.ColorMap;
    MakeVPort(&view, &vp);
    MrgCop(&view);
    uno = view.LOFCprList;
    printf("ActiView: %s, copper list: %s\n", old ? "si" : "no", uno ? "si" : "no");
    LoadView(&view);
    Delay(40);                                       /* snapshot v1: the View */
    LoadView(old);
    Delay(40);                                       /* snapshot v2: the screen again */
    FreeCprList(view.LOFCprList);
    FreeBitMap(bm);
}

static void memoria(void)
{
    ULONG libera = AvailMem(MEMF_ANY), tutta = AvailMem(MEMF_ANY | MEMF_TOTAL);
    printf("AvailMem con -a 30: %s, MEMF_TOTAL oltre: %s\n",
           libera <= 30ul << 20 ? "entro 30 MB" : "oltre", tutta > 30ul << 20 ? "si" : "no");
}

static void preferenze(void)
{
    struct Preferences p;
    GetPrefs(&p, sizeof p);
    p.PrintShade = SHADE_COLOR;
    p.PrintDensity = 3;
    SetPrefs(&p, sizeof p, FALSE);
    memset(&p, 0, sizeof p);
    GetPrefs(&p, sizeof p);
    printf("SetPrefs poi GetPrefs: shade %d, densita' %d\n", (int)p.PrintShade, (int)p.PrintDensity);
    GetDefPrefs(&p, sizeof p);
    printf("GetDefPrefs: shade %d\n", (int)p.PrintShade);
}

static void stampa(struct Window *w)
{
    struct MsgPort *mp = CreateMsgPort();
    union { struct IOStdReq std; struct IODRPReq drp; } *io;
    static char testo[] = "Ciao stampante\n\033[1mgrassetto\033[0m\n";
    if (!mp) return;
    io = (void *)CreateIORequest(mp, sizeof *io);
    if (!io || OpenDevice((STRPTR)"printer.device", 0, (struct IORequest *)io, 0)) { printf("printer.device non aperto\n"); return; }
    io->std.io_Command = CMD_WRITE;
    io->std.io_Data = testo;
    io->std.io_Length = -1;
    printf("CMD_WRITE: %d\n", DoIO((struct IORequest *)io));
    SetAPen(w->RPort, 3);
    RectFill(w->RPort, 0, 0, 39, 19);
    io->drp.io_Command = PRD_DUMPRPORT;
    io->drp.io_RastPort = w->RPort;
    io->drp.io_ColorMap = w->WScreen->ViewPort.ColorMap;
    io->drp.io_Modes = 0;
    io->drp.io_SrcX = 0;
    io->drp.io_SrcY = 0;
    io->drp.io_SrcWidth = 40;
    io->drp.io_SrcHeight = 20;
    io->drp.io_DestCols = 4000;                     /* 4 inches, in thousandths */
    io->drp.io_DestRows = 0;
    io->drp.io_Special = SPECIAL_MILCOLS | SPECIAL_ASPECT | SPECIAL_NOPRINT;
    DoIO((struct IORequest *)io);
    printf("solo misure: %ld x %ld punti\n", (long)io->drp.io_DestCols, (long)io->drp.io_DestRows);
    io->drp.io_Special = 0;
    io->drp.io_DestCols = io->drp.io_DestRows = 0;
    printf("PRD_DUMPRPORT: %d\n", DoIO((struct IORequest *)io));
    CloseDevice((struct IORequest *)io);
    DeleteIORequest((struct IORequest *)io);
    DeleteMsgPort(mp);
}

int main(void)
{
    struct Screen *s;
    struct Window *w;
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 39);
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 39);
    if (!GfxBase || !IntuitionBase) return 20;
    s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 2, SA_Title, (ULONG)"Vista", TAG_END);
    w = s ? OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 0, WA_Top, 0, WA_Width, 320, WA_Height, 200,
                           WA_Borderless, TRUE, WA_Backdrop, TRUE, TAG_END) : NULL;
    if (!w) { printf("schermo non aperto\n"); return 20; }
    SetRGB4(&s->ViewPort, 1, 15, 0, 0);
    SetRGB4(&s->ViewPort, 2, 0, 0, 15);
    SetRGB4(&s->ViewPort, 3, 0, 15, 0);
    SetAPen(w->RPort, 1);
    RectFill(w->RPort, 0, 0, 319, 199);
    vista(s);
    memoria();
    preferenze();
    stampa(w);
    CloseWindow(w);
    CloseScreen(s);
    CloseLibrary((struct Library *)IntuitionBase);
    CloseLibrary((struct Library *)GfxBase);
    printf("fine\n");
    return 0;
}
