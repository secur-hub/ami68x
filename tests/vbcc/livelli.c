/* Overlapping windows on a custom screen: each keeps its contents when
 * covered, moved or restacked (smart refresh). */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static struct Window *apri(struct Screen *s, int x, int y, const char *titolo, int penna)
{
    struct Window *w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, x, WA_Top, y, WA_Width, 150, WA_Height, 90,
                                      WA_Title, (ULONG)titolo, WA_DragBar, TRUE, WA_DepthGadget, TRUE, WA_CloseGadget, TRUE,
                                      WA_SizeGadget, TRUE, WA_MinWidth, 60, WA_MinHeight, 40, WA_MaxWidth, 300, WA_MaxHeight, 180,
                                      WA_IDCMP, IDCMP_CLOSEWINDOW | IDCMP_CHANGEWINDOW | IDCMP_NEWSIZE, TAG_DONE);
    if (w) {
        SetAPen(w->RPort, penna);
        RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->Width - w->BorderRight - 1, w->Height - w->BorderBottom - 1);
    }
    return w;
}

int main(void)
{
    struct Screen *s;
    struct Window *a, *b;
    struct IntuiMessage *im;
    int fine = 0;
    ULONG sig;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    s = OpenScreenTags(NULL, SA_Width, 320, SA_Height, 200, SA_Depth, 3, SA_Title, (ULONG)"Livelli", TAG_DONE);
    if (!s) { printf("schermo non aperto\n"); return 20; }
    SetAPen(&s->RastPort, 4);
    RectFill(&s->RastPort, 0, 12, 319, 199);                 /* the screen's own background */
    a = apri(s, 10, 20, "A", 6);
    b = apri(s, 80, 60, "B", 5);
    if (!a || !b) { printf("finestre non aperte\n"); return 20; }
    printf("A in %d,%d  B in %d,%d\n", a->LeftEdge, a->TopEdge, b->LeftEdge, b->TopEdge);
    while (!fine) {
        sig = Wait((1L << a->UserPort->mp_SigBit) | (1L << b->UserPort->mp_SigBit));
        while ((im = (struct IntuiMessage *)GetMsg(a->UserPort)) || (im = (struct IntuiMessage *)GetMsg(b->UserPort))) {
            struct Window *w = im->IDCMPWindow;
            ULONG cls = im->Class;
            ReplyMsg((struct Message *)im);
            if (cls == IDCMP_CLOSEWINDOW) fine = 1;
            if (cls == IDCMP_CHANGEWINDOW) printf("%s ora in %d,%d dimensioni %dx%d\n", w->Title, w->LeftEdge, w->TopEdge, w->Width, w->Height);
            if (cls == IDCMP_NEWSIZE) {
                SetAPen(w->RPort, w == a ? 6 : 5);
                RectFill(w->RPort, w->BorderLeft, w->BorderTop, w->Width - w->BorderRight - 1, w->Height - w->BorderBottom - 1);
            }
        }
    }
    MoveWindow(a, 100, 0);
    WindowToBack(b);
    printf("dopo MoveWindow: A in %d,%d\n", a->LeftEdge, a->TopEdge);
    Delay(5);
    CloseWindow(b);
    CloseWindow(a);
    CloseScreen(s);
    printf("fine\n");
    return 0;
}
