/* Quello che usano i comandi di AmigaOS (Dir, List, Copy ALL, Search,
 * Resident, Which) su un dischetto montato: MatchFirst/MatchNext che entrano
 * nelle cartelle, pattern compilati a mano, la lista dei residenti. */
#include <exec/types.h>
#include <exec/memory.h>
#include <dos/dos.h>
#include <dos/dosasl.h>
#include <dos/dosextens.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>
#include <string.h>

static void giro(const char *pat)
{
    /* un AnchorPath a un indirizzo pari ma non multiplo di 4, come sullo stack dei comandi */
    UBYTE *mem = AllocMem(sizeof(struct AnchorPath) + 256 + 8, MEMF_CLEAR);
    struct AnchorPath *ap = (struct AnchorPath *)(mem + 2);
    LONG r;
    ap->ap_Strlen = 256;
    printf("%s:", pat);
    for (r = MatchFirst(pat, ap); r == 0; r = MatchNext(ap)) {
        if (ap->ap_Info.fib_DirEntryType > 0) {
            if (ap->ap_Flags & APF_DIDDIR) { printf(" <%s", ap->ap_Info.fib_FileName); ap->ap_Flags &= ~APF_DIDDIR; continue; }
            printf(" %s>", ap->ap_Buf);
            ap->ap_Flags |= APF_DODIR;
        } else printf(" %s", ap->ap_Buf);
    }
    printf(" (%ld)\n", r);
    MatchEnd(ap);
    FreeMem(mem, sizeof(struct AnchorPath) + 256 + 8);
}

int main(void)
{
    UBYTE tok[32];
    BPTR l;
    char nome[128];
    struct Segment *s;

    giro("DF0:");
    giro("DF0:a/#?.txt");
    giro("Prova:a/b");

    /* P_ANY (0x80) messo a mano al posto di #?, come fa Search */
    strcpy((char *)tok, "\x80" "ASSIGN" "\x80");
    printf("token a mano: %d %d\n", MatchPattern(tok, "C:ASSIGN >NIL: T:") != 0, MatchPattern(tok, "C:COPY") != 0);
    ParsePatternNoCase("#?.TXT", tok, sizeof tok);
    printf("ParsePatternNoCase: %d %d\n", MatchPatternNoCase(tok, "uno.txt") != 0, MatchPatternNoCase(tok, "uno.doc") != 0);

    /* la lista dei residenti */
    SystemTags("Resident Eco DF0:c/eco", TAG_DONE);
    s = FindSegment("eco", NULL, FALSE);
    printf("FindSegment: %s, uso %ld\n", s ? "si" : "no", s ? s->seg_UC : -1L);
    printf("Eco residente: %ld\n", SystemTags("Eco dalla lista dei residenti", TAG_DONE));
    printf("FindSegment di sistema: %s\n", FindSegment("eco", NULL, TRUE) ? "si" : "no");
    SystemTags("Resident Eco REMOVE", TAG_DONE);
    printf("dopo REMOVE: %s\n", FindSegment("eco", NULL, FALSE) ? "si" : "no");

    /* -A X=DF0:a, fatto quando il disco risponde */
    l = Lock("X:", SHARED_LOCK);
    nome[0] = 0;
    if (l) { NameFromLock(l, nome, sizeof nome); UnLock(l); }
    printf("X: e' %s\n", nome);
    return 0;
}
