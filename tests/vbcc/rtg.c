/* RTG graphics through cybergraphics.library: a 24-bit screen, pixel
 * arrays, ARGB fills, a chunky bitmap locked and written directly, and the
 * screen's own BitMap locked and written under a window. */
#include <exec/types.h>
#include <exec/memory.h>
#include <intuition/intuition.h>
#include <graphics/gfx.h>
#include <graphics/displayinfo.h>
#include <graphics/monitor.h>
#include <proto/exec.h>
#include <proto/intuition.h>
#include <proto/graphics.h>
#include <proto/dos.h>
#define CLIB_CYBERGRAPHICS_PROTOS_H     /* the vbcc target has no clib header for it */
#include <proto/cybergraphics.h>
#include <stdio.h>

/* from cybergraphx/cybergraphics.h */
#define CYBRBIDTG_Depth (TAG_USER + 0x50000)
#define CYBRBIDTG_NominalWidth (TAG_USER + 0x50001)
#define CYBRBIDTG_NominalHeight (TAG_USER + 0x50002)
#define CYBRMREQ_MinDepth (TAG_USER + 0x40000)
#define CYBRIDATTR_WIDTH 0x80000002
#define CYBRIDATTR_HEIGHT 0x80000003
#define CYBRIDATTR_DEPTH 0x80000004
#define CYBRMATTR_PIXFMT 0x80000004
#define CYBRMATTR_DEPTH 0x80000007
#define CYBRMATTR_ISCYBERGFX 0x80000008
#define CYBRMATTR_ISLINEARMEM 0x80000009
#define LBMI_WIDTH 0x84001001
#define LBMI_HEIGHT 0x84001002
#define LBMI_PIXFMT 0x84001004
#define LBMI_BYTESPERROW 0x84001006
#define LBMI_BASEADDRESS 0x84001007
#define PIXFMT_ARGB32 11
#define RECTFMT_RGB 0
#define RECTFMT_ARGB 2

struct CyberModeNode {
    struct Node Node;
    char ModeText[32];
    ULONG DisplayID;
    UWORD Width, Height, Depth;
    struct TagItem *DisplayTagList;
};

struct IntuitionBase *IntuitionBase;
struct GfxBase *GfxBase;
struct Library *CyberGfxBase;

static UBYTE sfumatura[64][256 * 3];

int main(void)
{
    struct Screen *s;
    struct Window *w;
    struct IntuiMessage *im;
    struct BitMap *bm;
    struct List *modi;
    struct Node *n;
    ULONG id, c, base = 0, bpr = 0, fmt = 0, larg = 0;
    APTR lock;
    int x, y, ox, oy, nmodi = 0, fine = 0;

    IntuitionBase = (struct IntuitionBase *)OpenLibrary("intuition.library", 39);
    GfxBase = (struct GfxBase *)OpenLibrary("graphics.library", 39);
    CyberGfxBase = OpenLibrary("cybergraphics.library", 41);
    if (!CyberGfxBase) { printf("cybergraphics.library assente\n"); return 20; }

    id = BestCModeIDTags(CYBRBIDTG_Depth, 24, CYBRBIDTG_NominalWidth, 640, CYBRBIDTG_NominalHeight, 480, TAG_DONE);
    printf("modo migliore: %s %ldx%ld %ld bit\n", IsCyberModeID(id) ? "RTG" : "non RTG",
           GetCyberIDAttr(CYBRIDATTR_WIDTH, id), GetCyberIDAttr(CYBRIDATTR_HEIGHT, id), GetCyberIDAttr(CYBRIDATTR_DEPTH, id));
    modi = AllocCModeListTags(CYBRMREQ_MinDepth, 15, TAG_DONE);
    if (modi) {
        for (n = modi->lh_Head; n->ln_Succ; n = n->ln_Succ) nmodi++;
        printf("modi da 15 bit in su: %d, il primo %s\n", nmodi, ((struct CyberModeNode *)modi->lh_Head)->ModeText);
        FreeCModeList(modi);
    }

    s = OpenScreenTags(NULL, SA_DisplayID, id, SA_Depth, 24, SA_Title, (ULONG)"Schermo RTG a 24 bit", TAG_DONE);
    if (!s) { printf("schermo non aperto\n"); return 20; }
    printf("schermo %dx%d, bitmap %ld bit, cybergfx %ld, formato %ld\n", s->Width, s->Height,
           GetCyberMapAttr(s->RastPort.BitMap, CYBRMATTR_DEPTH), GetCyberMapAttr(s->RastPort.BitMap, CYBRMATTR_ISCYBERGFX),
           GetCyberMapAttr(s->RastPort.BitMap, CYBRMATTR_PIXFMT));
    w = OpenWindowTags(NULL, WA_CustomScreen, (ULONG)s, WA_Left, 20, WA_Top, 30, WA_Width, 300, WA_Height, 200,
                       WA_Title, (ULONG)"Truecolor", WA_DragBar, TRUE, WA_CloseGadget, TRUE, WA_DepthGadget, TRUE,
                       WA_IDCMP, IDCMP_CLOSEWINDOW, TAG_DONE);
    if (!w) { printf("finestra non aperta\n"); return 20; }
    ox = w->BorderLeft; oy = w->BorderTop;

    /* a 256x64 gradient: red along x, blue along y */
    for (y = 0; y < 64; y++)
        for (x = 0; x < 256; x++) {
            sfumatura[y][3 * x] = x; sfumatura[y][3 * x + 1] = 0; sfumatura[y][3 * x + 2] = y * 4;
        }
    WritePixelArray(sfumatura, 0, 0, 256 * 3, w->RPort, ox + 10, oy + 5, 256, 64, RECTFMT_RGB);
    c = ReadRGBPixel(w->RPort, ox + 10 + 200, oy + 5 + 50);
    printf("sfumatura in (200,50): %06lx\n", c & 0xFFFFFF);

    FillPixelArray(w->RPort, ox + 10, oy + 75, 60, 30, 0x00FF8000);
    printf("riempimento arancio: %06lx\n", ReadRGBPixel(w->RPort, ox + 40, oy + 90) & 0xFFFFFF);
    WriteRGBPixel(w->RPort, ox + 5, oy + 5, 0x00123456);
    printf("pixel scritto: %06lx\n", ReadRGBPixel(w->RPort, ox + 5, oy + 5) & 0xFFFFFF);
    InvertPixelArray(w->RPort, ox + 40, oy + 75, 30, 30);
    printf("invertito: %06lx\n", ReadRGBPixel(w->RPort, ox + 50, oy + 90) & 0xFFFFFF);

    /* pens still work: they go through the palette */
    SetRGB32(&s->ViewPort, 5, 0x20202020, 0xC0C0C0C0, 0x40404040);
    SetAPen(w->RPort, 5);
    RectFill(w->RPort, ox + 80, oy + 75, ox + 139, oy + 104);
    printf("penna 5: %06lx\n", ReadRGBPixel(w->RPort, ox + 100, oy + 90) & 0xFFFFFF);
    SetAPen(w->RPort, 1);
    Move(w->RPort, ox + 150, oy + 90);
    Text(w->RPort, "Testo", 5);

    /* a chunky bitmap: locked and written directly */
    bm = AllocBitMap(64, 64, 24, BMF_CLEAR, s->RastPort.BitMap);
    printf("bitmap: %ld bit, lineare %ld\n", GetBitMapAttr(bm, BMA_DEPTH), GetCyberMapAttr(bm, CYBRMATTR_ISLINEARMEM));
    lock = LockBitMapTags(bm, LBMI_BASEADDRESS, (ULONG)&base, LBMI_BYTESPERROW, (ULONG)&bpr, LBMI_PIXFMT, (ULONG)&fmt,
                          LBMI_WIDTH, (ULONG)&larg, TAG_DONE);
    printf("lock: %s, formato %ld, %ld byte per riga, larga %ld\n", lock && base ? "si" : "no", fmt, bpr, larg);
    if (lock && fmt == PIXFMT_ARGB32) {
        for (y = 0; y < 64; y++) {
            ULONG *riga = (ULONG *)(base + y * bpr);
            for (x = 0; x < 64; x++) riga[x] = (x * 4) << 8 | (255 - y * 4);
        }
        UnLockBitMap(lock);
    }
    BltBitMapRastPort(bm, 0, 0, w->RPort, ox + 10, oy + 115, 64, 64, 0xC0);
    printf("dalla bitmap: %06lx\n", ReadRGBPixel(w->RPort, ox + 10 + 32, oy + 115 + 16) & 0xFFFFFF);
    FreeBitMap(bm);

    /* the screen's BitMap: what is written lands in the window shown there */
    lock = LockBitMapTags(s->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&base, LBMI_BYTESPERROW, (ULONG)&bpr, TAG_DONE);
    if (lock) {
        for (y = 0; y < 40; y++) {
            ULONG *riga = (ULONG *)(base + (w->TopEdge + oy + 120 + y) * bpr);
            for (x = 0; x < 60; x++) riga[w->LeftEdge + ox + 100 + x] = 0x00FFFF00;
        }
        UnLockBitMap(lock);
    }
    printf("schermo bloccato: %06lx\n", ReadRGBPixel(w->RPort, ox + 120, oy + 130) & 0xFFFFFF);

    {
        /* the display database: the monitor of a chipset mode, as
         * Prefs/ScreenMode reads it to show the scan rates */
        struct MonitorInfo mi;
        struct DisplayInfo di;
        struct MonitorSpec *ms;
        ULONG pal = 0x00029000;                              /* PAL:HighRes */
        if (GetDisplayInfoData(NULL, (UBYTE *)&mi, sizeof mi, DTAG_MNTR, pal) && mi.Mspc) {
            ULONG cc = mi.Mspc->total_colorclocks * 280;     /* ns per line */
            printf("monitor PAL: %s, %lu Hz, %lu kHz\n", mi.Mspc->ms_Node.xln_Name,
                   1000000000UL / (cc * mi.Mspc->total_rows), 1000000UL / cc);
        } else printf("monitor PAL: nessuno\n");
        printf("PAL:HighRes per il Workbench: %s\n",
               GetDisplayInfoData(NULL, (UBYTE *)&di, sizeof di, DTAG_DISP, pal) && (di.PropertyFlags & DIPF_IS_WB) ? "si" : "no");
        ms = OpenMonitor(NULL, id);
        printf("OpenMonitor del modo RTG: %s\n", ms ? ms->ms_Node.xln_Name : "nessuno");
        if (ms) CloseMonitor(ms);
    }

    while (!fine) {
        Wait(1L << w->UserPort->mp_SigBit);
        while ((im = (struct IntuiMessage *)GetMsg(w->UserPort))) {
            if (im->Class == IDCMP_CLOSEWINDOW) fine = 1;
            ReplyMsg((struct Message *)im);
        }
    }
    CloseWindow(w);
    CloseScreen(s);
    CloseLibrary(CyberGfxBase);
    printf("fine\n");
    return 0;
}
