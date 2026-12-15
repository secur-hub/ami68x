#include "amiga.h"
#include "mini.h"
APTR DOSBase;
static unsigned long crctab[256];
int __main(void)
{
    DOSBase = OpenLibrary("dos.library", 37);
    for (unsigned long n = 0; n < 256; n++) {
        unsigned long c = n;
        for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
        crctab[n] = c;
    }
    Printf("tab[1]=%08lx tab[255]=%08lx\n", crctab[1], crctab[255]);
    unsigned long crc = 0xFFFFFFFFUL;
    for (long i = 0; i < 2000000; i++) {
        crc = crctab[(crc ^ (unsigned char)(i * 31)) & 0xFF] ^ (crc >> 8);
        if (i < 3 || i == 255 || i == 256 || i == 65535 || i == 65536 || i == 1999999) Printf("i=%ld crc=%08lx\n", i, crc);
    }
    return 0;
}
