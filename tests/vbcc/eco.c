/* Ripete i suoi argomenti: un comando da lanciare da un dischetto. */
#include <stdio.h>
int main(int argc, char **argv)
{
    int i;
    printf("eco:");
    for (i = 1; i < argc; i++) printf(" %s", argv[i]);
    printf("\n");
    return 0;
}
