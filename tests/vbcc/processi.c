/* Multitasking: a dos process (CreateNewProc), an exec task (CreateTask),
 * signals, messages, FindTask, NP_ExitCode/Exit() and asynchronous timer.device. */
#include <exec/types.h>
#include <exec/ports.h>
#include <exec/tasks.h>
#include <exec/resident.h>
#include <devices/timer.h>
#include <dos/dos.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <clib/alib_protos.h>
#include <stdio.h>
#include <string.h>

struct risultato { struct Message msg; LONG somma; };

static volatile LONG lavoro;          /* written by the child while the parent sleeps */
static volatile LONG codice = -1;      /* NP_ExitCode */
static volatile LONG scambi;           /* ping-pong */
static struct Task *genitore;

static void fine(__reg("d0") LONG rc, __reg("d1") LONG dati)
{
    codice = rc + dati;
}

static void figlio(void)
{
    struct MsgPort *porta, *mia = CreateMsgPort();
    struct risultato r;
    LONG i, s = 0;
    PutStr("figlio: parto\n");
    for (i = 1; i <= 100000; i++) {
        s += i;
        if (i % 10000 == 0) { lavoro++; Delay(1); }     /* let the others run */
    }
    memset(&r, 0, sizeof r);
    r.msg.mn_ReplyPort = mia;
    r.msg.mn_Length = sizeof r;
    r.somma = s;
    Forbid();
    porta = FindPort("ami68x.genitore");
    if (porta) PutMsg(porta, &r.msg);
    Permit();
    if (porta) WaitPort(mia);                             /* wait for the reply */
    GetMsg(mia);
    DeleteMsgPort(mia);
    PutStr("figlio: fine\n");
    Exit(7);
}

/* the LoadWB of 1.2 and 1.3: the ROM's workbench.task, its segment right
 * after the RomTag, and a message with the path and the -debug flag */
static volatile LONG wbflag = -1, wbpath = -1;
static LONG avvia_wb(__reg("d0") LONG flag, __reg("d1") LONG path) { wbflag = flag; wbpath = path; return -1; }
struct wbmsg { struct Message msg; LONG path; LONG flag; };

static void loadwb13(void)
{
    struct Resident *r = FindResident("workbench.task");
    struct Library *wb = OpenLibrary("workbench.library", 0);
    struct MsgPort *porta, *mia = CreateMsgPort();
    struct wbmsg m;
    APTR prima;

    printf("FindResident: niente %d, workbench.task %d\n", FindResident("non.esiste") == 0,
           r && r->rt_MatchWord == RTC_MATCHWORD && r->rt_MatchTag == r && !strcmp(r->rt_Name, "workbench.task"));
    if (!r || !wb || !mia) return;
    prima = SetFunction(wb, -42, (APTR)avvia_wb);
    porta = CreateProc("workbench.task", 1, (BPTR)(((ULONG)r + 42) >> 2), 5000);
    memset(&m, 0, sizeof m);
    m.msg.mn_ReplyPort = mia;
    m.msg.mn_Length = sizeof m;
    m.path = 1234;
    m.flag = 1;
    if (porta) {
        PutMsg(porta, &m.msg);
        WaitPort(mia);
        printf("LoadWB 1.3: risposta %d, StartWorkbench(%ld,%ld)\n", GetMsg(mia) == &m.msg, wbflag, wbpath);
    }
    SetFunction(wb, -42, prima);
    CloseLibrary(wb);
    DeleteMsgPort(mia);
}

static void pong(void)
{
    ULONG s;
    for (;;) {
        s = Wait(SIGBREAKF_CTRL_E | SIGBREAKF_CTRL_F);
        if (s & SIGBREAKF_CTRL_F) break;
        scambi++;
        Signal(genitore, SIGBREAKF_CTRL_D);
    }
    Signal(genitore, SIGBREAKF_CTRL_D);
}

int main(int argc, char **argv)
{
    struct MsgPort *porta = CreateMsgPort(), *tport;
    struct risultato *r;
    struct Process *pr;
    struct Task *t;
    struct timerequest *tr;
    LONG prima, i;

    BPTR f;
    char buf[64];
    if (argc > 2 && !strcmp(argv[1], "eco")) { printf("%s\n", argv[2]); return 0; }

    genitore = FindTask(NULL);
    porta->mp_Node.ln_Name = "ami68x.genitore";
    porta->mp_Node.ln_Pri = 0;
    AddPort(porta);

    pr = CreateNewProcTags(NP_Entry, (ULONG)figlio, NP_Name, (ULONG)"figlio", NP_StackSize, 16000,
                           NP_Output, (ULONG)Output(), NP_CloseOutput, FALSE,
                           NP_ExitCode, (ULONG)fine, NP_ExitData, 100, TAG_DONE);
    printf("processo creato: %s\n", pr ? "si" : "no");
    printf("FindTask trova il figlio: %s\n", FindTask("figlio") == (struct Task *)pr ? "si" : "no");
    fflush(stdout);
    prima = lavoro;
    Delay(25);
    printf("il figlio ha lavorato durante Delay: %s\n", lavoro > prima ? "si" : "no");
    fflush(stdout);
    WaitPort(porta);
    r = (struct risultato *)GetMsg(porta);
    printf("somma dal figlio: %ld\n", r->somma);
    fflush(stdout);
    ReplyMsg(&r->msg);
    for (i = 0; i < 100 && codice < 0; i++) Delay(1);       /* let it finish */
    printf("codice di uscita del figlio: %ld\n", codice);
    printf("figlio terminato: %s\n", FindTask("figlio") ? "no" : "si");
    RemPort(porta);
    DeleteMsgPort(porta);

    t = CreateTask("pong", 0, (APTR)pong, 4096);
    SetSignal(0, SIGBREAKF_CTRL_D);
    for (i = 0; i < 5; i++) {
        Signal(t, SIGBREAKF_CTRL_E);
        Wait(SIGBREAKF_CTRL_D);
    }
    Signal(t, SIGBREAKF_CTRL_F);
    Wait(SIGBREAKF_CTRL_D);
    printf("ping-pong: %ld scambi\n", scambi);

    tport = CreateMsgPort();
    tr = (struct timerequest *)CreateIORequest(tport, sizeof *tr);
    if (OpenDevice(TIMERNAME, UNIT_VBLANK, (struct IORequest *)tr, 0) == 0) {
        tr->tr_node.io_Command = TR_ADDREQUEST;
        tr->tr_time.tv_secs = 0;
        tr->tr_time.tv_micro = 300000;
        SendIO((struct IORequest *)tr);
        printf("timer in corso subito dopo SendIO: %s\n", CheckIO((struct IORequest *)tr) ? "no" : "si");
        Wait(1L << tport->mp_SigBit);
        printf("timer scaduto: %s, errore %d\n", CheckIO((struct IORequest *)tr) ? "si" : "no", WaitIO((struct IORequest *)tr));
        tr->tr_time.tv_secs = 10;
        tr->tr_time.tv_micro = 0;
        SendIO((struct IORequest *)tr);
        AbortIO((struct IORequest *)tr);
        printf("AbortIO: errore %d\n", WaitIO((struct IORequest *)tr));
        CloseDevice((struct IORequest *)tr);
    }
    DeleteIORequest((struct IORequest *)tr);
    DeleteMsgPort(tport);
    loadwb13();
    /* a command in a process of its own */
    DeleteFile("T:ami68x_eco.txt");
    i = SystemTags("processi eco asincrono", SYS_Asynch, TRUE, SYS_Input, Open("NIL:", MODE_OLDFILE),
                   SYS_Output, Open("T:ami68x_eco.txt", MODE_NEWFILE), TAG_DONE);
    printf("SystemTags asincrono: %ld\n", i);
    buf[0] = 0;
    for (i = 0; i < 100 && !buf[0]; i++) {
        Delay(2);
        if ((f = Open("T:ami68x_eco.txt", MODE_OLDFILE)) != 0) {
            LONG n = Read(f, buf, sizeof buf - 1);
            buf[n > 0 ? n : 0] = 0;
            Close(f);
        }
    }
    printf("uscita del comando: %s", buf);
    DeleteFile("T:ami68x_eco.txt");
    fflush(stdout);
    SystemTags("run processi >T:ami68x_eco.txt eco run", TAG_DONE);
    buf[0] = 0;
    for (i = 0; i < 100 && !buf[0]; i++) {
        Delay(2);
        if ((f = Open("T:ami68x_eco.txt", MODE_OLDFILE)) != 0) {
            LONG n = Read(f, buf, sizeof buf - 1);
            buf[n > 0 ? n : 0] = 0;
            Close(f);
        }
    }
    printf("uscita di Run: %s", buf);
    DeleteFile("T:ami68x_eco.txt");
    printf("fine\n");
    return 0;
}
