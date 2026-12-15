/* Opens prova.library (68k code from LIBS:) and calls its functions. */
#include <exec/types.h>
#include <exec/libraries.h>
#include <proto/exec.h>
#include <stdio.h>

struct Library *ProvaBase;

LONG Somma(__reg("a6") struct Library *, __reg("d0") LONG, __reg("d1") LONG) = "\tjsr\t-30(a6)";
void Saluta(__reg("a6") struct Library *, __reg("a0") char *) = "\tjsr\t-36(a6)";
LONG Conta(__reg("a6") struct Library *) = "\tjsr\t-42(a6)";

int main(void)
{
    char buf[32];
    struct Library *nuova;

    ProvaBase = OpenLibrary("prova.library", 2);
    if (!ProvaBase) { printf("prova.library non trovata\n"); return 10; }
    printf("aperta: %s versione %d.%d, aperture %d\n", ProvaBase->lib_Node.ln_Name,
           ProvaBase->lib_Version, ProvaBase->lib_Revision, ProvaBase->lib_OpenCnt);
    printf("id: %s", (char *)ProvaBase->lib_IdString);
    printf("somma 40+2 = %ld\n", Somma(ProvaBase, 40, 2));
    Saluta(ProvaBase, buf);
    printf("saluto: %s\n", buf);
    printf("chiamate: %ld\n", Conta(ProvaBase));
    nuova = OpenLibrary("prova.library", 3);
    printf("versione 3: %s\n", nuova ? "aperta?!" : "rifiutata");
    if (OpenLibrary("prova.library", 1) == ProvaBase) printf("seconda apertura: stessa base, aperture %d\n", ProvaBase->lib_OpenCnt);
    CloseLibrary(ProvaBase);
    CloseLibrary(ProvaBase);
    printf("aperture dopo chiusura: %d\n", ProvaBase->lib_OpenCnt);
    return 0;
}
