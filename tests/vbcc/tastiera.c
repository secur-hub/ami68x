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
#include <stdio.h>

struct Device *ConsoleDevice;
struct Library *LayersBase;
struct LocaleBase *LocaleBase;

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
    return 0;
}
