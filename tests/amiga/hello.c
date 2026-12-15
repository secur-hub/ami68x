#include "amiga.h"

APTR DOSBase;

int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    if (!DOSBase) return 20;
    PutStr("Hello from the 68k! Running on Intel without emulating an Amiga.\n");
    Printf("Arguments: %s", (long)__argstr);
    CloseLibrary(DOSBase);
    return 0;
}
