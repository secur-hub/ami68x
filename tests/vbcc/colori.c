/* colour icons: a GlowIcon and a NewIcon (made by tools/gen_icon.py) drawn
 * in a window on the Workbench screen, their colours read back; then the
 * GlowIcon written with PutDiskObject and read again */
#include <exec/types.h>
#include <intuition/intuition.h>
#include <workbench/workbench.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/icon.h>
#define CLIB_CYBERGRAPHICS_PROTOS_H     /* the vbcc target has no clib header for it */
#include <proto/cybergraphics.h>
#include <stdio.h>

struct Library *IconBase, *CyberGfxBase;
struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;

static ULONG leggi(struct Window *w, int x, int y) { return ReadRGBPixel(w->RPort, x, y) & 0xFFFFFF; }

/* the disc of gen_icon.py at x, y: top half, bottom half, rim, a corner outside it */
static void disco(struct Window *w, const char *nome, int x, int y)
{
    printf("%s: sopra %06lx, sotto %06lx, bordo %06lx, angolo %06lx\n", nome,
           leggi(w, x + 20, y + 5), leggi(w, x + 20, y + 25), leggi(w, x + 20, y + 3), leggi(w, x, y));
}

static struct DiskObject *icona(const char *nome)
{
    struct DiskObject *d = GetDiskObject((STRPTR)nome);
    if (d) printf("icona %s: %dx%d\n", nome, d->do_Gadget.Width, d->do_Gadget.Height);
    else printf("icona %s: non letta\n", nome);
    return d;
}

int main(void)
{
    struct DiskObject *g, *n, *c;
    struct Window *w;
    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 37);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 37);
    IconBase = OpenLibrary("icon.library", 37);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 40);
    if (!IconBase || !CyberGfxBase) { printf("librerie mancanti\n"); return 20; }
    g = icona("dati/glow");
    n = icona("dati/newicon");
    if (!g || !n) return 10;
    w = OpenWindowTags(NULL, WA_Left, 20, WA_Top, 20, WA_InnerWidth, 200, WA_InnerHeight, 100,
                       WA_Title, (ULONG)"Icone a colori", WA_DragBar, TRUE, WA_GimmeZeroZero, TRUE, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 10; }
    DrawImage(w->RPort, (struct Image *)g->do_Gadget.GadgetRender, 10, 10);
    DrawImage(w->RPort, (struct Image *)g->do_Gadget.SelectRender, 60, 10);
    DrawImage(w->RPort, (struct Image *)n->do_Gadget.GadgetRender, 110, 10);
    disco(w, "glow", 10, 10);
    disco(w, "glow scelta", 60, 10);
    disco(w, "newicon", 110, 10);
    printf("penna sotto il colore: %ld\n", (long)ReadPixel(w->RPort, 30, 15));
    PutDiskObject("T:copia_glow", g);
    c = icona("T:copia_glow");
    if (c) {
        DrawImage(w->RPort, (struct Image *)c->do_Gadget.GadgetRender, 10, 50);
        disco(w, "copia", 10, 50);
        FreeDiskObject(c);
        DeleteDiskObject("T:copia_glow");
    }
    CloseWindow(w);
    FreeDiskObject(g);
    FreeDiskObject(n);
    printf("fine\n");
    return 0;
}
