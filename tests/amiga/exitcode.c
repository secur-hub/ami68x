/* Child program for the self-test: leaves through dos.library Exit(). */
#include "amiga.h"
APTR DOSBase;
#define Exit(c) LP1(144, DOSBase, c, d1)
static void deep(int n) { if (n) deep(n - 1); else Exit(7); }
int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    deep(5);
    return 0;   /* not reached */
}
