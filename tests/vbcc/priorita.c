/* Task priorities: a high-priority process runs before a low-priority one
 * started earlier, and a Signal() to a higher-priority task makes it run
 * at once (at the next system call of the signalling task). */
#include <exec/types.h>
#include <exec/tasks.h>
#include <dos/dostags.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <stdio.h>

static struct Task *main_task;
static volatile LONG giri_bassa, giri_alta, bassa_quando_alta_finisce = -1;
static volatile LONG ordine[2], nordine;
static volatile int sveglio;
static BYTE sig_fine;

static void lavoro(volatile LONG *contatore, LONG chi)
{
    LONG i;
    for (i = 0; i < 20000; i++) {
        (*contatore)++;
        SetSignal(0, 0);                     /* a system call: a point where tasks may switch */
    }
    Forbid();
    ordine[nordine++] = chi;
    if (chi == 1) bassa_quando_alta_finisce = giri_bassa;
    Permit();
    Signal(main_task, 1L << sig_fine);
}

static void __saveds proc_bassa(void) { lavoro(&giri_bassa, 0); }
static void __saveds proc_alta(void) { lavoro(&giri_alta, 1); }

static BYTE sig_sveglia;
static struct Task *dormiente;
static void __saveds proc_dormiente(void)
{
    dormiente = FindTask(NULL);
    sig_sveglia = AllocSignal(-1);
    Signal(main_task, 1L << sig_fine);
    Wait(1L << sig_sveglia);
    sveglio = 1;
    Signal(main_task, 1L << sig_fine);
}

int main(void)
{
    int arrivati = 0;
    main_task = FindTask(NULL);
    sig_fine = AllocSignal(-1);
    SetTaskPri(main_task, 0);
    /* the low one first, then the high one: the high one must finish first */
    CreateNewProcTags(NP_Entry, (ULONG)proc_bassa, NP_Name, (ULONG)"bassa", NP_Priority, -5, TAG_DONE);
    CreateNewProcTags(NP_Entry, (ULONG)proc_alta, NP_Name, (ULONG)"alta", NP_Priority, 5, TAG_DONE);
    while (arrivati < 2) {
        Wait(1L << sig_fine);
        arrivati = nordine;
    }
    printf("ordine di fine: %s poi %s\n", ordine[0] ? "alta" : "bassa", ordine[1] ? "alta" : "bassa");
    printf("giri di bassa quando alta ha finito: %ld\n", bassa_quando_alta_finisce);

    /* preemption: a sleeping task at priority 10, woken by Signal() */
    CreateNewProcTags(NP_Entry, (ULONG)proc_dormiente, NP_Name, (ULONG)"dormiente", NP_Priority, 10, TAG_DONE);
    Wait(1L << sig_fine);                    /* it is ready and waiting */
    Signal(dormiente, 1L << sig_sveglia);
    SetSignal(0, 0);                         /* the next system call: it runs here */
    printf("task a priorita' 10 svegliato subito: %s\n", sveglio ? "si" : "no");
    Wait(1L << sig_fine);
    printf("SetTaskPri restituisce la vecchia: %ld\n", (LONG)SetTaskPri(main_task, 3));
    printf("fine\n");
    return 0;
}
