/* window backgrounds: a WA_BackFill hook that tiles a bitmap the way
 * workbench.library does (BltBitMap into the RastPort's BitMap, at screen
 * coordinates), EraseRect going through it; the public screen list; file
 * notification (StartNotify) by signal and by message, as IPrefs uses it;
 * a GADGHCOMP gadget over imagery the program drew (WBPattern's presets)
 * complemented while pressed and restored after; cli_Module, where a
 * program that detaches from its shell (IPrefs) finds its own segments */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <dos/dos.h>
#include <dos/notify.h>
#include <dos/dosextens.h>
#include <utility/hooks.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

struct BFMsg { struct Layer *layer; struct Rectangle bounds; LONG offx, offy; };

static struct BitMap *tile;
static int chiamate, senza_layer, copia;

static ULONG riempi(__reg("a0") struct Hook *h, __reg("a2") struct RastPort *rp, __reg("a1") struct BFMsg *m)
{
    LONG x, y;
    chiamate++;
    if (!rp->Layer) senza_layer++;
    if (copia) {                       /* as MUI's: it draws through a copy of the RastPort */
        struct RastPort mio = *rp;
        SetAPen(&mio, 3);
        RectFill(&mio, m->bounds.MinX, m->bounds.MinY, m->bounds.MaxX, m->bounds.MaxY);
        return 0;
    }
    for (y = m->bounds.MinY & ~15; y <= m->bounds.MaxY; y += 16)
        for (x = m->bounds.MinX & ~15; x <= m->bounds.MaxX; x += 16) {
            LONG x0 = x < m->bounds.MinX ? m->bounds.MinX : x, y0 = y < m->bounds.MinY ? m->bounds.MinY : y;
            LONG x1 = x + 15 > m->bounds.MaxX ? m->bounds.MaxX : x + 15, y1 = y + 15 > m->bounds.MaxY ? m->bounds.MaxY : y + 15;
            BltBitMap(tile, x0 & 15, y0 & 15, rp->BitMap, x0, y0, x1 - x0 + 1, y1 - y0 + 1, 0xC0, 0xFF, NULL);
        }
    return 0;
}

static void notifiche(void)
{
    struct NotifyRequest nr;
    struct MsgPort *port;
    struct NotifyMessage *nm;
    BPTR f;
    LONG sig = AllocSignal(-1);
    DeleteFile("T:nota");
    memset(&nr, 0, sizeof nr);
    nr.nr_Name = (STRPTR)"T:nota";
    nr.nr_Flags = NRF_SEND_SIGNAL;
    nr.nr_stuff.nr_Signal.nr_Task = FindTask(NULL);
    nr.nr_stuff.nr_Signal.nr_SignalNum = sig;
    SetSignal(0, 1L << sig);
    printf("StartNotify (segnale): %s\n", StartNotify(&nr) ? "si" : "no");
    Delay(2);
    printf("segnale senza modifiche: %s\n", SetSignal(0, 1L << sig) & (1L << sig) ? "si" : "no");
    if ((f = Open("T:nota", MODE_NEWFILE))) { Write(f, "ciao", 4); Close(f); }
    Delay(2);
    printf("segnale dopo la scrittura: %s\n", SetSignal(0, 1L << sig) & (1L << sig) ? "si" : "no");
    EndNotify(&nr);
    FreeSignal(sig);

    port = CreateMsgPort();
    memset(&nr, 0, sizeof nr);
    nr.nr_Name = (STRPTR)"T:nota";
    nr.nr_Flags = NRF_SEND_MESSAGE | NRF_WAIT_REPLY | NRF_NOTIFY_INITIAL;
    nr.nr_stuff.nr_Msg.nr_Port = port;
    printf("StartNotify (messaggio): %s\n", StartNotify(&nr) ? "si" : "no");
    Delay(2);
    nm = (struct NotifyMessage *)GetMsg(port);
    if (nm) {
        printf("messaggio iniziale: classe %08lx, codice %04x, richiesta %s\n", nm->nm_Class, nm->nm_Code,
               nm->nm_NReq == &nr ? "giusta" : "sbagliata");
        ReplyMsg(&nm->nm_ExecMessage);
    } else printf("messaggio iniziale: nessuno\n");
    DeleteFile("T:nota");
    Delay(2);
    nm = (struct NotifyMessage *)GetMsg(port);
    printf("messaggio dopo DeleteFile: %s\n", nm ? "si" : "no");
    if (nm) ReplyMsg(&nm->nm_ExecMessage);
    EndNotify(&nr);
    DeleteMsgPort(port);
}

/* wait up to 3 seconds for an IDCMP message of this class */
static int aspetta(struct Window *w, ULONG classe)
{
    int i;
    for (i = 0; i < 150; i++) {
        struct IntuiMessage *m;
        while ((m = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            ULONG c = m->Class;
            ReplyMsg(&m->ExecMessage);
            if (c == classe) return 1;
        }
        Delay(1);
    }
    return 0;
}

static void gadget(void)
{
    static struct Gadget g;
    struct Window *w;
    g.LeftEdge = 20; g.TopEdge = 20; g.Width = 40; g.Height = 20;
    g.Flags = GFLG_GADGHCOMP; g.Activation = GACT_IMMEDIATE | GACT_RELVERIFY; g.GadgetType = GTYP_BOOLGADGET;
    w = OpenWindowTags(NULL, WA_Left, 40, WA_Top, 40, WA_Width, 120, WA_Height, 60, WA_Title, (ULONG)"Gadget",
                       WA_DragBar, TRUE, WA_Activate, TRUE, WA_Gadgets, (ULONG)&g,
                       WA_IDCMP, IDCMP_GADGETDOWN | IDCMP_GADGETUP, TAG_DONE);
    if (!w) { printf("finestra del gadget non aperta\n"); return; }
    SetAPen(w->RPort, 3);
    RectFill(w->RPort, 20, 20, 59, 39);            /* the program draws the gadget's imagery */
    if (aspetta(w, IDCMP_GADGETDOWN)) printf("gadget premuto: %ld\n", (long)ReadPixel(w->RPort, 40, 30));
    else printf("gadget premuto: nessun messaggio\n");
    if (aspetta(w, IDCMP_GADGETUP)) printf("gadget rilasciato: %ld\n", (long)ReadPixel(w->RPort, 40, 30));
    else printf("gadget rilasciato: nessun messaggio\n");
    CloseWindow(w);
}

/* run as a command (sfondi modulo): is cli_Module this program's seglist? */
static int modulo(void)
{
    struct CommandLineInterface *cli = Cli();
    BPTR s = cli ? cli->cli_Module : 0;
    int mio = 0;
    while (s) {
        ULONG *seg = (ULONG *)BADDR(s);
        if ((ULONG)modulo >= (ULONG)seg && (ULONG)modulo < (ULONG)seg + seg[-1]) mio = 1;
        s = (BPTR)seg[0];
    }
    printf("cli_Module: %s\n", mio ? "il comando stesso" : "altro");
    return 0;
}

int main(int argc, char **argv)
{
    struct Hook hook;
    struct RastPort trp;
    struct Window *w;
    struct List *l;
    struct PubScreenNode *psn;
    struct Screen *wb;
    int x, y, bl, bt;
    if (argc > 1 && !strcmp(argv[1], "modulo")) return modulo();
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase) { printf("librerie mancanti\n"); return 20; }
    if (SystemTagList((STRPTR)"PROGDIR:sfondi modulo", NULL) != 0) printf("cli_Module: comando non avviato\n");
    gadget();

    wb = LockPubScreen((STRPTR)"Workbench");
    l = LockPubScreenList();
    psn = (struct PubScreenNode *)FindName(l, (STRPTR)"Workbench");
    printf("schermi pubblici: Workbench %s\n", psn ? (psn->psn_Screen == wb ? "trovato" : "schermo diverso") : "assente");
    UnlockPubScreenList();

    /* a 16x16 tile: pen 2, with a pen 3 dot at its top left corner */
    tile = AllocBitMap(16, 16, wb->RastPort.BitMap->Depth, BMF_CLEAR, NULL);
    InitRastPort(&trp);
    trp.BitMap = tile;
    SetRast(&trp, 2);
    SetAPen(&trp, 3);
    WritePixel(&trp, 0, 0);
    UnlockPubScreen(NULL, wb);

    memset(&hook, 0, sizeof hook);
    hook.h_Entry = (HOOKFUNC)riempi;
    w = OpenWindowTags(NULL, WA_Left, 32, WA_Top, 32, WA_InnerWidth, 160, WA_InnerHeight, 80,
                       WA_Title, (ULONG)"Sfondo", WA_DragBar, TRUE, WA_BackFill, (ULONG)&hook, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 10; }
    bl = w->BorderLeft; bt = w->BorderTop;
    printf("hook chiamato: %s, RastPort senza layer: %s\n", chiamate ? "si" : "no", senza_layer == chiamate ? "si" : "no");
    /* the tile follows the screen: its dot where screen x and y are multiples of 16 */
    x = ((w->LeftEdge + bl + 15) & ~15) - w->LeftEdge;
    y = ((w->TopEdge + bt + 15) & ~15) - w->TopEdge;
    printf("sfondo: %ld, punto della piastrella: %ld\n", (long)ReadPixel(w->RPort, x + 1, y + 1), (long)ReadPixel(w->RPort, x, y));
    {   /* the frame as a window without the hook draws it, no tile in the title bar */
        struct Window *v = OpenWindowTags(NULL, WA_Left, 260, WA_Top, 32, WA_InnerWidth, 160, WA_InnerHeight, 80,
                                          WA_Title, (ULONG)"Sfondo", WA_DragBar, TRUE, WA_Activate, FALSE, TAG_DONE);
        int i, uguali = 1;     /* the title bar: its pen depends on which window is active */
        for (i = 0; i < w->Width; i++)
            if (ReadPixel(w->RPort, i, w->Height - 1) != ReadPixel(v->RPort, i, v->Height - 1) || (i > 0 && ReadPixel(w->RPort, i, bt / 2) == 2)) uguali = 0;
        for (i = bt; i < w->Height; i++)
            if (ReadPixel(w->RPort, w->Width - 1, i) != ReadPixel(v->RPort, v->Width - 1, i) || ReadPixel(w->RPort, 1, i) != ReadPixel(v->RPort, 1, i)) uguali = 0;
        printf("cornice intatta: %s\n", uguali ? "si" : "no");
        CloseWindow(v);
    }
    SetAPen(w->RPort, 1);
    RectFill(w->RPort, bl + 10, bt + 10, bl + 60, bt + 40);
    printf("dopo RectFill: %ld\n", (long)ReadPixel(w->RPort, bl + 20, bt + 20));
    chiamate = 0;
    EraseRect(w->RPort, bl + 10, bt + 10, bl + 60, bt + 40);
    printf("dopo EraseRect: %ld (hook %s)\n", (long)ReadPixel(w->RPort, x + 17, y + 17), chiamate ? "chiamato" : "non chiamato");
    copia = 1;
    EraseRect(w->RPort, bl + 10, bt + 10, bl + 60, bt + 40);
    printf("con una copia del RastPort: %ld %ld, fuori %ld\n", (long)ReadPixel(w->RPort, bl + 10, bt + 10),
           (long)ReadPixel(w->RPort, bl + 60, bt + 40), (long)ReadPixel(w->RPort, bl + 61, bt + 41));
    copia = 0;
    CloseWindow(w);
    FreeBitMap(tile);

    notifiche();
    printf("fine\n");
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
