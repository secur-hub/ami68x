/* exec multitasking.
 *
 * Every exec Task runs on its own host coroutine (ucontext with a C stack
 * of its own); its 68k registers live in g_cpu while it runs and are saved
 * in its htask_t while it does not.  Tasks switch only inside OS calls
 * (Wait, Delay, timer I/O, and a 20 ms time slice checked on entry to any
 * library call), so both the JIT and the interpreter always see a
 * consistent CPU state.  Forbid() is honoured: no time-slice switch while
 * the task switching nest count is non-negative. */
#define _GNU_SOURCE
#include "os.h"
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define EB_THISTASK 276
#define EB_TDNEST 295
#define EB_TASKREADY 406
#define EB_TASKWAIT 420
#define TC_STATE 15
#define TS_RUN 2
#define TS_READY 3
#define TS_WAIT 4
#define TS_REMOVED 6

enum { T_READY, T_WAIT, T_DEAD };

typedef struct htask {
    uint32_t task;           /* guest struct Task / Process */
#ifdef _WIN32
    void *fiber;             /* Windows: a fiber per task */
#else
    ucontext_t uc;
#endif
    void *cstack;
    size_t csize;
    cpu_t cpu;               /* registers while not running */
    int state;
    uint32_t waitmask;
    uint64_t wake;           /* deadline in us (Delay, timer DoIO), 0 = none */
    void *dosctx;            /* dos.library per-process host state */
} htask_t;

#define MAXT 64
#define CSTACK (1u << 20)
static htask_t *tasks[MAXT];
static int ntasks, rr;
static htask_t *cur;
static uint64_t slice_start;

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

static htask_t *find_ht(uint32_t task)
{
    for (int i = 0; i < ntasks; i++) if (tasks[i]->task == task) return tasks[i];
    return NULL;
}

static void ensure_main(void)
{
    if (cur) return;
    cur = calloc(1, sizeof *cur);
    cur->task = g_this_task;
    cur->state = T_READY;
#ifdef _WIN32
    cur->fiber = win_fiber_main();
#endif
    tasks[ntasks++] = cur;
    slice_start = now_us();
}

int exec_mt_active(void) { return ntasks > 1; }
int exec_is_main_task(void) { return !cur || cur == tasks[0]; }
uint32_t exec_main_task(void) { return ntasks ? tasks[0]->task : g_this_task; }

/* --- timer.device requests in flight --- */

typedef struct { uint32_t io; uint64_t due; } treq_t;
static treq_t tq[256];
static int ntq;

void exec_timer_add(uint32_t io, uint64_t delay_us)
{
    if (ntq == 256) { exec_reply_msg(io); return; }
    tq[ntq].io = io;
    tq[ntq].due = now_us() + delay_us;
    ntq++;
}

int exec_timer_remove(uint32_t io)
{
    for (int i = 0; i < ntq; i++)
        if (tq[i].io == io) { tq[i] = tq[--ntq]; return 1; }
    return 0;
}

int exec_timer_pending(uint32_t io)
{
    for (int i = 0; i < ntq; i++) if (tq[i].io == io) return 1;
    return 0;
}

void exec_timer_poll(void)
{
    if (g_audio_poll) g_audio_poll();
    if (!ntq) return;
    uint64_t now = now_us();
    for (int i = 0; i < ntq;) {
        if (tq[i].due <= now) {
            uint32_t io = tq[i].io;
            tq[i] = tq[--ntq];
            wr8(io + IO_ERROR, 0);
            exec_reply_msg(io);
        } else i++;
    }
}

/* microseconds until the next timer request or task deadline, or 0 if none */
static uint64_t next_deadline(void)
{
    uint64_t best = 0;
    for (int i = 0; i < ntq; i++) if (!best || tq[i].due < best) best = tq[i].due;
    for (int i = 0; i < ntasks; i++)
        if (tasks[i]->state == T_WAIT && tasks[i]->wake && (!best || tasks[i]->wake < best)) best = tasks[i]->wake;
    return best;
}

uint64_t exec_timer_wait_us(void)
{
    uint64_t d = next_deadline(), now = now_us();
    uint64_t r = !d ? 0 : d > now ? d - now : 1;
    if (g_audio_active > 0 && (!r || r > 4000)) r = 4000;     /* sound requests complete in the mixer */
    return r;
}

/* --- switching --- */

static void reap(void)
{
    for (int i = 0; i < ntasks; i++) {
        htask_t *t = tasks[i];
        if (t->state != T_DEAD || t == cur) continue;
#ifdef _WIN32
        if (t->fiber) win_fiber_free(t->fiber);
#endif
        if (t->cstack) munmap(t->cstack, t->csize);
        dos_ctx_free(t->dosctx);
        free(t);
        tasks[i] = tasks[--ntasks];
        if (rr >= ntasks) rr = 0;
        i--;
    }
}

static void list_out(uint32_t task)
{
    if (rd8(task + TC_STATE) == TS_READY || rd8(task + TC_STATE) == TS_WAIT) list_remove(task);
}

static void switch_to(htask_t *next)
{
    htask_t *prev = cur;
    if (next == prev) return;
    prev->cpu = g_cpu;
    if (prev->state != T_DEAD) {
        int st = prev->state == T_WAIT ? TS_WAIT : TS_READY;
        wr8(prev->task + TC_STATE, (uint32_t)st);
        list_addtail(g_execbase + (st == TS_WAIT ? EB_TASKWAIT : EB_TASKREADY), prev->task);
    }
    list_out(next->task);
    wr8(next->task + TC_STATE, TS_RUN);
    cur = next;
    g_cpu = next->cpu;
    g_this_task = next->task;
    wr32(g_execbase + EB_THISTASK, next->task);
    dos_ctx_switch(next->dosctx);
#ifdef _WIN32
    win_fiber_switch(next->fiber);
#else
    swapcontext(&prev->uc, &next->uc);
#endif
    /* back in prev: whoever switched here restored our state */
    reap();
}

static void deadlock(void)
{
    dos_flush_all();
    fprintf(stderr, "\n*** Guru Meditation: every task waits for signals that can never arrive\n");
    for (int i = 0; i < ntasks; i++) {
        char *n = rd32(tasks[i]->task + LN_NAME) ? host_str(rd32(tasks[i]->task + LN_NAME)) : NULL;
        fprintf(stderr, "  task \"%s\" waits for $%08x\n", n ? n : "?", tasks[i]->waitmask);
        free(n);
    }
    os_exit(20);
}

static int task_pri(htask_t *t) { return (int8_t)rd8(t->task + LN_PRI); }

/* a task of higher priority than the running one became ready: switch at the
 * next system call (Signal, PutMsg, ReplyMsg, SetTaskPri set this) */
static int g_resched;

/* run something else until the current task can go on (or never, if dead) */
static void schedule(void)
{
    for (;;) {
        exec_timer_poll();
        os_check_break();
        uint64_t now = now_us();
        for (int i = 0; i < ntasks; i++) {
            htask_t *t = tasks[i];
            if (t->state == T_WAIT && t->wake && now >= t->wake) {
                t->state = T_READY;
                t->wake = 0;
                if (t != cur && rd8(t->task + TC_STATE) == TS_WAIT) {
                    list_remove(t->task);
                    wr8(t->task + TC_STATE, TS_READY);
                    list_addtail(g_execbase + EB_TASKREADY, t->task);
                }
            }
        }
        /* the ready task of highest priority; among equals, the next one after
         * the current task (which comes last: round robin) */
        int me = 0, best = -1, bestpri = -1000;
        for (int i = 0; i < ntasks; i++) if (tasks[i] == cur) me = i;
        for (int k = 1; k <= ntasks; k++) {
            int idx = (me + k) % ntasks;
            htask_t *t = tasks[idx];
            if (t->state != T_READY) continue;
            int p = task_pri(t);
            if (p > bestpri) { bestpri = p; best = idx; }
        }
        if (best >= 0) {
            htask_t *t = tasks[best];
            rr = best;
            slice_start = now_us();
            g_resched = 0;
            if (t != cur) switch_to(t);
            return;
        }
        /* nobody can run: wait for time, the GUI or the terminal */
        dos_flush_all();
        uint64_t wait = exec_timer_wait_us();
        int breakable = 0;
        for (int i = 0; i < ntasks; i++)
            if (tasks[i]->state == T_WAIT && (tasks[i]->waitmask & 0xF000)) breakable = 1;
        if (!wait && !g_gui_pump && !breakable) deadlock();
        int ms = wait ? (int)((wait + 999) / 1000) : 20;
        if (ms > 20) ms = 20;
        if (g_gui_pump) g_gui_pump(ms);
        else usleep((useconds_t)ms * 1000);
    }
}

static void trampoline(void)
{
    cpu_run(&g_cpu);                  /* returns only if the task's code stops the CPU */
    exec_task_exit();
}

uint32_t exec_spawn(uint32_t task, const cpu_t *init, void *dosctx)
{
    ensure_main();
    if (ntasks == MAXT) return 0;
    htask_t *t = calloc(1, sizeof *t);
    t->task = task;
    t->cpu = *init;
    t->dosctx = dosctx;
    t->state = T_READY;
    t->csize = CSTACK;
#ifdef _WIN32
    t->fiber = win_fiber_new(t->csize, trampoline);
    if (!t->fiber) { free(t); return 0; }
#else
    t->cstack = mmap(NULL, t->csize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (t->cstack == MAP_FAILED) { free(t); return 0; }
    getcontext(&t->uc);
    t->uc.uc_stack.ss_sp = t->cstack;
    t->uc.uc_stack.ss_size = t->csize;
    t->uc.uc_link = NULL;
    makecontext(&t->uc, trampoline, 0);
#endif
    tasks[ntasks++] = t;
    wr8(t->task + TC_STATE, TS_READY);
    list_addtail(g_execbase + EB_TASKREADY, t->task);
    return t->task;
}

/* the main program ended while the Workbench runs: ami68x stays until the
 * Workbench quits, as an Amiga does after LoadWB */
static uint32_t linger_task;
static int linger_rc;

int exec_linger_for(const char *name, int rc)
{
    if (linger_task) return 0;
    for (int i = 0; i < ntasks; i++) {
        htask_t *t = tasks[i];
        if (t == cur || t->state == T_DEAD || !rd32(t->task + LN_NAME)) continue;
        char *n = host_str(rd32(t->task + LN_NAME));
        int eq = !strcmp(n, name);
        free(n);
        if (!eq) continue;
        linger_task = t->task;
        linger_rc = rc;
        cur->state = T_WAIT;                       /* never woken: only the others run */
        cur->waitmask = 0;
        schedule();
        return 1;                                  /* not reached */
    }
    return 0;
}

void exec_task_exit(void)
{
    if (exec_is_main_task()) os_exit((int)g_cpu.d[0]);
    if (linger_task && cur->task == linger_task) os_shutdown(linger_rc);
    cur->state = T_DEAD;
    wr8(cur->task + TC_STATE, TS_REMOVED);
    schedule();
    abort();                          /* never comes back */
}

/* remove another task: it simply never runs again */
void exec_kill_task(uint32_t task)
{
    htask_t *t = find_ht(task);
    if (!t || t == cur) return;
    list_out(task);
    wr8(task + TC_STATE, TS_REMOVED);
    t->state = T_DEAD;
    reap();
}

void exec_block(uint32_t mask, uint64_t delay_us)
{
    ensure_main();
    cur->state = T_WAIT;
    cur->waitmask = mask;
    cur->wake = delay_us ? now_us() + delay_us : 0;
    wr32(cur->task + TC_SIGWAIT, mask);
    if (mask && (rd32(cur->task + TC_SIGRECVD) & mask)) cur->state = T_READY;
    schedule();
    wr32(cur->task + TC_SIGWAIT, 0);
}

/* Delay(), timer DoIO: other tasks run meanwhile */
void exec_sleep_us(uint64_t us)
{
    uint64_t end = now_us() + us;
    for (;;) {
        uint64_t now = now_us();
        if (now >= end) return;
        if (exec_mt_active()) { exec_block(0, end - now); continue; }
        exec_timer_poll();
        uint64_t left = end - now, step = left > 20000 ? 20000 : left;
        if (g_gui_pump) g_gui_pump((int)((step + 999) / 1000));
        else { dos_flush_all(); usleep((useconds_t)step); }
        if (rd32(g_this_task + TC_SIGRECVD) & SIGBREAKF_CTRL_C) return;
    }
}

/* called on entry to every library function */
void exec_maybe_yield(void)
{
    static unsigned n;
    if (ntasks < 2) return;
    if ((int8_t)rd8(g_execbase + EB_TDNEST) >= 0) return;     /* Forbid() */
    if (g_resched) {                                          /* preemption by priority */
        g_resched = 0;
        for (int i = 0; i < ntasks; i++)
            if (tasks[i] != cur && tasks[i]->state == T_READY && task_pri(tasks[i]) > task_pri(cur)) { schedule(); return; }
    }
    if (++n & 15) return;
    if (now_us() - slice_start < 20000) return;
    int other = 0;                    /* the time slice goes to tasks of the same or higher priority */
    for (int i = 0; i < ntasks; i++)
        if (tasks[i] != cur && tasks[i]->state == T_READY && task_pri(tasks[i]) >= task_pri(cur)) other = 1;
    if (!other) { slice_start = now_us(); return; }
    schedule();
}

/* SetTaskPri() changed a priority: maybe another task should run now */
void exec_priority_changed(void) { g_resched = 1; }

/* Signal(): wakes the task if it waits for one of these signals */
void exec_signal(uint32_t task, uint32_t sigs)
{
    if (!task || !mem_valid(task, 92)) return;
    wr32(task + TC_SIGRECVD, rd32(task + TC_SIGRECVD) | sigs);
    htask_t *t = find_ht(task);
    if (!t || t->state != T_WAIT || !(rd32(task + TC_SIGRECVD) & t->waitmask)) return;
    t->state = T_READY;
    t->wake = 0;
    if (t != cur && rd8(task + TC_STATE) == TS_WAIT) {
        list_remove(task);
        wr8(task + TC_STATE, TS_READY);
        list_addtail(g_execbase + EB_TASKREADY, task);
    }
    if (cur && t != cur && task_pri(t) > task_pri(cur)) g_resched = 1;
}

/* FindTask(name): the running task and the ready/waiting ones */
uint32_t exec_find_task(const char *name)
{
    char *mine = rd32(g_this_task + LN_NAME) ? host_str(rd32(g_this_task + LN_NAME)) : strdup("");
    int eq = !strcmp(mine, name);
    free(mine);
    if (eq) return g_this_task;
    for (int i = 0; i < ntasks; i++) {
        uint32_t nm = rd32(tasks[i]->task + LN_NAME);
        if (tasks[i]->state == T_DEAD || !nm) continue;
        char *h = host_str(nm);
        eq = !strcmp(h, name);
        free(h);
        if (eq) return tasks[i]->task;
    }
    return 0;
}
