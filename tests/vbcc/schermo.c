/* Custom screen, palette, off-screen BitMap + blitting, WaitTOF animation,
 * ScrollRaster and a string gadget. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/gfx.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>
#include <string.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static UBYTE testo[40] = "scrivi qui";
static UBYTE undo[40];
static struct StringInfo sinfo = { testo, undo, 0, 40 };
static SHORT sxy[] = { -2,-2, 161,-2, 161,9, -2,9, -2,-2 };
static struct Border sbord = { 0, 0, 31, 0, JAM1, 5, sxy, NULL };
static struct Gadget campo = {
    NULL, 140, 222, 160, 8, GFLG_GADGHCOMP, GACT_RELVERIFY, GTYP_STRGADGET,
    &sbord, NULL, NULL, 0, &sinfo, 7, NULL
};

int main(void)
{
    struct Screen *scr;
    struct Window *win;
    struct RastPort *rp, brp;
    struct BitMap *sprite;
    struct IntuiMessage *msg;
    int i, x, frame, fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);

    scr = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 256, SA_Depth, 5,
                         SA_Title, (ULONG)"Schermo custom ami68x", SA_ShowTitle, TRUE, TAG_DONE);
    if (!scr) { printf("OpenScreen fallita\n"); return 20; }
    for (i = 0; i < 16; i++) SetRGB4(&scr->ViewPort, 16 + i, i, 4, 15 - i);   /* blue -> red ramp */
    SetRGB4(&scr->ViewPort, 0, 0, 0, 3);                                      /* dark background */
    SetRGB4(&scr->ViewPort, 31, 15, 15, 0);                                   /* yellow */

    win = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)scr, WA_Left, 0, WA_Top, 11,
                         WA_Width, 320, WA_Height, 245, WA_Flags, WFLG_BACKDROP | WFLG_BORDERLESS | WFLG_ACTIVATE,
                         WA_IDCMP, IDCMP_MOUSEBUTTONS | IDCMP_GADGETUP, WA_Gadgets, (ULONG)&campo, TAG_DONE);
    if (!win) { printf("OpenWindow fallita\n"); CloseScreen(scr); return 20; }
    rp = win->RPort;
    printf("schermo %dx%d profondita' %d\n", scr->Width, scr->Height, scr->RastPort.BitMap->Depth);

    for (i = 0; i < 16; i++) {                                  /* gradient bars */
        SetAPen(rp, 16 + i);
        RectFill(rp, i * 20, 10, i * 20 + 19, 60);
    }
    SetAPen(rp, 31); SetDrMd(rp, JAM1);
    Move(rp, 70, 80); Text(rp, "Schermo custom!", 15);

    /* a 16x16 "sprite" drawn into an off-screen BitMap */
    sprite = AllocBitMap(16, 16, 5, BMF_CLEAR, NULL);
    InitRastPort(&brp);
    brp.BitMap = sprite;
    SetAPen(&brp, 31); RectFill(&brp, 2, 2, 13, 13);
    SetAPen(&brp, 4);  RectFill(&brp, 5, 5, 10, 10);

    for (frame = 0, x = 0; frame < 60; frame++, x += 4) {       /* animate with WaitTOF */
        SetAPen(rp, 0); RectFill(rp, 0, 100, 319, 116);
        BltBitMapRastPort(sprite, 0, 0, rp, x % 300, 100, 16, 16, 0xC0);
        WaitTOF();
    }
    for (i = 0; i < 8; i++) {                                   /* scrolling text */
        ScrollRaster(rp, 0, 4, 0, 130, 319, 200);
        SetAPen(rp, 16 + i * 2);
        Move(rp, 10 + i * 10, 198); Text(rp, "riga scorrevole", 15);
    }
    RefreshGList(&campo, win, NULL, 1);
    printf("animazione finita\n");

    while (!fine) {
        WaitPort(win->UserPort);
        while ((msg = (struct IntuiMessage *)GetMsg(win->UserPort))) {
            if (msg->Class == IDCMP_GADGETUP) printf("testo inserito: \"%s\"\n", testo);
            if (msg->Class == IDCMP_MOUSEBUTTONS && msg->Code == SELECTDOWN) fine = 1;
            ReplyMsg((struct Message *)msg);
        }
    }
    FreeBitMap(sprite);
    CloseWindow(win);
    CloseScreen(scr);
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    printf("fine\n");
    return 0;
}
