/* the chipset's two ways to more colours than the palette has: an Extra
 * Halfbrite screen (colours 32-63 are the first 32 at half brightness) and a
 * Hold-And-Modify one (a pixel changes the red, green or blue of the one at
 * its left); run_gui.sh looks at the pictures */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <intuition/screens.h>
#include <graphics/view.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Window *w;            /* the scripted snapshots want a window */

static UWORD colori[4] = { 0x123, 0xE80, 0x246, 0xE00 };

static struct Screen *apri(UWORD modo)
{
    static struct NewScreen ns = { 0, 0, 320, 200, 6, 0, 1, 0, CUSTOMSCREEN | SCREENQUIET, NULL, NULL, NULL, NULL };
    struct Screen *s;
    ns.ViewModes = modo;
    if ((s = OpenScreen(&ns))) {
        LoadRGB4(&s->ViewPort, colori, 4);
        SetRast(&s->RastPort, 0);
        w = OpenWindowTags(NULL, WA_CustomScreen, s, WA_Left, 0, WA_Top, 180, WA_Width, 320, WA_Height, 20,
                           WA_Borderless, TRUE, WA_IDCMP, 0, TAG_DONE);
    }
    return s;
}

static void chiudi(struct Screen *s)
{
    Delay(100);
    if (w) CloseWindow(w);
    CloseScreen(s);
}

static void riga(struct RastPort *rp, int x0, int x1, int pen)
{
    SetAPen(rp, pen);
    RectFill(rp, x0, 40, x1, 60);
}

int main(void)
{
    struct Screen *s;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary((STRPTR)"intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary((STRPTR)"graphics.library", 37);
    if (!IntuitionBase || !GfxBase) return 20;
    if ((s = apri(EXTRA_HALFBRITE))) {
        riga(&s->RastPort, 0, 19, 1);
        riga(&s->RastPort, 20, 39, 33);
        riga(&s->RastPort, 40, 59, 2);
        riga(&s->RastPort, 60, 79, 34);
        chiudi(s);
    }
    if ((s = apri(HAM))) {
        riga(&s->RastPort, 8, 15, 0x3F);        /* green to F */
        riga(&s->RastPort, 16, 23, 0x10);       /* blue to 0 */
        riga(&s->RastPort, 24, 35, 0x28);       /* red to 8 */
        riga(&s->RastPort, 36, 49, 3);          /* a palette's colour */
        chiudi(s);
    }
    CloseLibrary((struct Library *)GfxBase);
    CloseLibrary((struct Library *)IntuitionBase);
    return 0;
}
