/* The Workbench's resolution as IPrefs gives it to Intuition (Prefs/ScreenMode):
 * the screen's size, and what happens to the windows already open. */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <stdio.h>

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

/* private, IPrefs' own */
void __SetIPrefs(__reg("a6") void *, __reg("a0") void *, __reg("d0") LONG, __reg("d1") LONG) = "\tjsr\t-576(a6)";

static const struct { const char *name; ULONG id; UWORD w, h; } modes[] = {
    { "RTG:800x600", 0x50010200, 0xFFFF, 0xFFFF },
    { "HighRes", 0x00029000, 0xFFFF, 0xFFFF },
    { "RTG:1024x768", 0x50010300, 0xFFFF, 0xFFFF },
    { "HighRes Laced", 0x00029004, 0xFFFF, 0xFFFF },
    { "SuperHighRes Laced", 0x00029024, 0xFFFF, 0xFFFF },
    { "320x240", 0x50010000, 320, 240 },
    { "1920x1200", 0x50010300, 1920, 1200 },
    { "nessuna", 0xFFFFFFFF, 0xFFFF, 0xFFFF },
    { "RTG:640x480", 0x50010100, 0xFFFF, 0xFFFF },
};

int main(void)
{
    struct Screen *s;
    struct Window *a, *b;
    struct IntuiMessage *m;
    int i, n = 0;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    if (!IntuitionBase || !GfxBase || !(s = LockPubScreen(NULL))) return 20;
    printf("all'inizio: %dx%d\n", s->Width, s->Height);
    a = OpenWindowTags(NULL, WA_Left, 0, WA_Top, 11, WA_Width, s->Width, WA_Height, s->Height - 11,
                       WA_MinWidth, 80, WA_MinHeight, 40, WA_MaxWidth, ~0, WA_MaxHeight, ~0, WA_Title, (ULONG)"Piena",
                       WA_SizeGadget, TRUE, WA_DragBar, TRUE, WA_IDCMP, IDCMP_NEWSIZE, TAG_DONE);
    b = OpenWindowTags(NULL, WA_Left, s->Width - 200, WA_Top, s->Height - 60, WA_Width, 200, WA_Height, 60,
                       WA_Title, (ULONG)"Angolo", WA_DragBar, TRUE, TAG_DONE);
    if (!a || !b) return 20;
    SetAPen(b->RPort, 1);
    RectFill(b->RPort, 10, 20, 10, 40);                 /* a line one pixel wide */
    for (i = 0; i < sizeof modes / sizeof modes[0]; i++) {
        struct { ULONG id; UWORD w, h, d, c; } p;
        p.id = modes[i].id; p.w = modes[i].w; p.h = modes[i].h; p.d = 3; p.c = 1;
        __SetIPrefs(IntuitionBase, &p, sizeof p, 1);
        while ((m = (struct IntuiMessage *)GetMsg(a->UserPort))) { if (m->Class == IDCMP_NEWSIZE) n++; ReplyMsg((struct Message *)m); }
        printf("%s: %dx%d, piena %d,%d %dx%d, angolo %d,%d %dx%d\n", modes[i].name, s->Width, s->Height,
               a->LeftEdge, a->TopEdge, a->Width, a->Height, b->LeftEdge, b->TopEdge, b->Width, b->Height);
    }
    printf("IDCMP_NEWSIZE: %d\n", n);
    fflush(stdout);
    Delay(75);
    CloseWindow(b);
    CloseWindow(a);
    UnlockPubScreen(NULL, s);
    printf("fine\n");
    return 0;
}
