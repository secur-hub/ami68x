/* Un normale programma C, compilato con vbcc per AmigaOS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int confronta(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

int main(int argc, char **argv)
{
    int i, v[10] = { 42, 7, 19, 3, 88, 21, 64, 5, 33, 12 };
    char riga[80], buf[64];
    double somma = 0.0;
    FILE *f;

    printf("Ciao da un programma C compilato da vbcc, eseguito da ami68x!\n");
    printf("argc = %d, argv[0] = \"%s\"", argc, argv[0]);
    for (i = 1; i < argc; i++) printf(", argv[%d] = \"%s\"", i, argv[i]);
    printf("\n");

    qsort(v, 10, sizeof v[0], confronta);
    printf("ordinati:");
    for (i = 0; i < 10; i++) printf(" %d", v[i]);
    printf("\n");

    for (i = 1; i <= 10; i++) somma += sqrt((double)i);
    printf("somma delle radici 1..10 = %.6f, pi greco = %.10f\n", somma, 4.0 * atan(1.0));
    printf("esadecimale: 0x%08X, stringa allineata: [%-8s] [%8s]\n", 48879, "sx", "dx");

    char *p = malloc(1000);
    sprintf(p, "%d elementi, il massimo e' %d", 10, v[9]);
    printf("sprintf/malloc: %s (lunghezza %d)\n", p, (int)strlen(p));
    free(p);

    f = fopen("T:vbcc-prova.txt", "w");
    if (!f) { printf("fopen fallita\n"); return 10; }
    for (i = 1; i <= 3; i++) fprintf(f, "riga %d: %d al quadrato = %d\n", i, i, i * i);
    fclose(f);
    f = fopen("T:vbcc-prova.txt", "r");
    while (fgets(riga, sizeof riga, f)) printf("letto dal file -> %s", riga);
    fclose(f);
    remove("T:vbcc-prova.txt");
    sprintf(buf, "%5.2f%%", 99.5);
    printf("fine: %s\n", buf);
    return 0;
}
