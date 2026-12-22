/* console.device as a library (RawKeyConvert), layers.library, locale.library */
#include <exec/types.h>
#include <exec/io.h>
#include <devices/inputevent.h>
#include <devices/console.h>
#include <devices/conunit.h>
#include <proto/exec.h>
#include <proto/console.h>
#include <proto/layers.h>
#include <proto/locale.h>
#include <proto/commodities.h>
#include <libraries/commodities.h>
#include <stdio.h>

struct Device *ConsoleDevice;
struct Library *LayersBase;
struct LocaleBase *LocaleBase;
struct Library *CxBase;

static void prova(UWORD code, UWORD qual)
{
    struct InputEvent ie = { 0 };
    UBYTE buf[16];
    LONG n, i;
    ie.ie_Class = IECLASS_RAWKEY; ie.ie_Code = code; ie.ie_Qualifier = qual;
    n = RawKeyConvert(&ie, (STRPTR)buf, sizeof buf, NULL);
    printf("tasto $%02x qual $%x ->", code, qual);
    for (i = 0; i < n; i++) printf(buf[i] >= 32 && buf[i] < 127 ? " '%c'" : " $%02x", buf[i]);
    printf(" (%ld)\n", n);
}

/* ParseIX: the 12 bytes of the IX and nothing after them (MUI's is on its stack) */
static void espr(char *d, UWORD code, UWORD qual)
{
    struct { UWORD prima; IX ix; ULONG dopo; } z;
    struct InputEvent ie = { 0 };
    LONG r;
    z.prima = 0x1234; z.dopo = 0x56789ABC; z.ix.ix_Version = IX_VERSION;
    r = ParseIX(d, &z.ix);
    ie.ie_Class = IECLASS_RAWKEY; ie.ie_Code = code; ie.ie_Qualifier = qual;
    printf("ix '%s': %ld, %d %02x/%04x %04x/%04x %d, %s, bordi %s\n", d, r, z.ix.ix_Class, z.ix.ix_Code, z.ix.ix_CodeMask,
           z.ix.ix_Qualifier, z.ix.ix_QualMask, z.ix.ix_QualSame, MatchIX(&ie, &z.ix) ? "si" : "no",
           z.prima == 0x1234 && z.dopo == 0x56789ABC && z.ix.ix_Version == IX_VERSION ? "ok" : "ROTTI");
}

int main(void)
{
    struct IOStdReq io = { 0 };
    if (OpenDevice("console.device", CONU_LIBRARY, (struct IORequest *)&io, 0)) { printf("console.device non aperto\n"); return 10; }
    ConsoleDevice = io.io_Device;
    prova(0x20, 0);
    prova(0x20, IEQUALIFIER_LSHIFT);
    prova(0x01, IEQUALIFIER_RSHIFT);
    prova(0x20, IEQUALIFIER_CONTROL);
    prova(0x4C, 0);
    prova(0x50, 0);
    prova(0xA0, 0);
    LayersBase = OpenLibrary("layers.library", 37);
    LocaleBase = (struct LocaleBase *)OpenLibrary("locale.library", 38);
    printf("layers %s, locale %s\n", LayersBase ? "ok" : "no", LocaleBase ? "ok" : "no");
    if (LocaleBase) printf("IsDigit('7') %s, GetCatalogStr: %s\n", IsDigit(NULL, '7') ? "si" : "no", GetCatalogStr(NULL, 1, "predefinita"));
    CxBase = OpenLibrary("commodities.library", 37);
    espr("control", 0x20, 0);
    espr("control", 0x20, IEQUALIFIER_CONTROL);
    espr("-repeat shift up", 0x4C, IEQUALIFIER_RSHIFT | IEQUALIFIER_REPEAT);
    espr("rawkey lalt f10", 0xD9, IEQUALIFIER_LALT);
    espr("-upstroke ralt A", 0xA0, IEQUALIFIER_RALT | IEQUALIFIER_LSHIFT);
    espr("alt boh", 0x20, 0);
    return 0;
}
