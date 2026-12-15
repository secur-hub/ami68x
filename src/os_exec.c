/* exec.library, implemented natively. */
#include "os.h"
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>

uint32_t g_execbase, g_this_task;
volatile int g_sigint;

#define EB_THISTASK 276
#define EB_IDNEST 294
#define EB_TDNEST 295
#define EB_ATTNFLAGS 296
#define EB_DEVICELIST 350
#define EB_LIBLIST 378
#define EB_PORTLIST 392
#define EB_SEMLIST 532

uint32_t exec_this_task(void) { return g_this_task; }

/* ------------------------------------------------------------------ */
/* Signals                                                             */

void os_check_break(void)
{
    if (g_sigint && g_this_task) {
        g_sigint = 0;
        wr32(g_this_task + TC_SIGRECVD, rd32(g_this_task + TC_SIGRECVD) | SIGBREAKF_CTRL_C);
    }
}

void exec_signal(uint32_t task, uint32_t sigs)
{
    if (task == g_this_task)
        wr32(task + TC_SIGRECVD, rd32(task + TC_SIGRECVD) | sigs);
}

uint32_t exec_wait(cpu_t *c, uint32_t mask)
{
    uint32_t t = g_this_task;
    for (;;) {
        os_check_break();
        uint32_t r = rd32(t + TC_SIGRECVD);
        if (r & mask) {
            wr32(t + TC_SIGRECVD, r & ~mask);
            return r & mask;
        }
        if (g_gui_pump) {     /* windows are open: their input can send the signal */
            dos_flush_all();
            g_gui_pump(20);
            continue;
        }
        if (!(mask & 0xF000))
            guru(c, "Wait($%08x): the program waits for signals that can never arrive "
                    "(another task, a window or a device would have to send them)", mask);
        dos_flush_all();
        usleep(20000);    /* only Ctrl-C/D/E/F can still arrive: from the terminal */
    }
}

NATIVE(ex_SetSignal)
{
    os_check_break();
    uint32_t t = g_this_task, old = rd32(t + TC_SIGRECVD);
    wr32(t + TC_SIGRECVD, (old & ~D(1)) | (D(0) & D(1)));
    D(0) = old;
    return 0;
}

NATIVE(ex_Wait)   { D(0) = exec_wait(c, D(0)); return 0; }
NATIVE(ex_Signal) { exec_signal(A(1), D(0)); return 0; }

NATIVE(ex_AllocSignal)
{
    uint32_t t = g_this_task, alloc = rd32(t + TC_SIGALLOC);
    int32_t n = (int8_t)D(0);
    if (n == -1) {
        for (n = 31; n >= 16; n--) if (!(alloc & (1u << n))) break;
        if (n < 16) { D(0) = (uint32_t)-1; return 0; }
    } else if (alloc & (1u << (n & 31))) {
        D(0) = (uint32_t)-1;
        return 0;
    }
    wr32(t + TC_SIGALLOC, alloc | (1u << n));
    wr32(t + TC_SIGRECVD, rd32(t + TC_SIGRECVD) & ~(1u << n));
    D(0) = (uint32_t)n;
    return 0;
}

NATIVE(ex_FreeSignal)
{
    int32_t n = (int32_t)D(0);
    if (n >= 0 && n < 32) wr32(g_this_task + TC_SIGALLOC, rd32(g_this_task + TC_SIGALLOC) & ~(1u << n));
    return 0;
}

NATIVE(ex_AllocTrap) { D(0) = (int32_t)D(0) == -1 ? 15 : D(0); return 0; }
NATIVE(ex_FreeTrap)  { return 0; }
NATIVE(ex_SetExcept) { D(0) = 0; return 0; }

/* ------------------------------------------------------------------ */
/* Interrupts, supervisor                                              */

NATIVE(ex_Disable) { wr8(g_execbase + EB_IDNEST, rd8(g_execbase + EB_IDNEST) + 1); return 0; }
NATIVE(ex_Enable)  { wr8(g_execbase + EB_IDNEST, rd8(g_execbase + EB_IDNEST) - 1); return 0; }
NATIVE(ex_Forbid)  { wr8(g_execbase + EB_TDNEST, rd8(g_execbase + EB_TDNEST) + 1); return 0; }
NATIVE(ex_Permit)  { wr8(g_execbase + EB_TDNEST, rd8(g_execbase + EB_TDNEST) - 1); return 0; }

NATIVE(ex_SetSR)
{
    uint32_t old = get_sr(c);
    set_sr(c, (old & ~D(1)) | (D(0) & D(1)));
    D(0) = old;
    return 0;
}

NATIVE(ex_GetCC) { D(0) = get_sr(c) & 0xFF; return 0; }

NATIVE(ex_Supervisor)
{
    /* Build a 68010+ exception frame that returns to our caller, then run
     * the user function in "supervisor mode" (same stack: no real MMU). */
    uint32_t ret = pop32(c);
    uint32_t sr = get_sr(c);
    push16(c, 0x0020);          /* format 0, vector 8 */
    push32(c, ret);
    push16(c, sr);
    set_sr(c, sr | 0x2000);
    c->pc = A(5);
    return 1;
}

NATIVE(ex_SuperState) { D(0) = A(7); set_sr(c, get_sr(c) | 0x2000); return 0; }
NATIVE(ex_UserState)  { set_sr(c, get_sr(c) & ~0x2000u); return 0; }
NATIVE(ex_Nop)        { return 0; }
NATIVE(ex_Zero)       { D(0) = 0; return 0; }

NATIVE(ex_Alert)
{
    fflush(stdout);
    fprintf(stderr, "*** Alert $%08x\n", D(7));
    if (D(7) & 0x80000000u) os_exit(20);
    return 0;
}

NATIVE(ex_ColdReboot) { fprintf(stderr, "*** ColdReboot() called\n"); os_exit(0); }

NATIVE(ex_RawPutChar) { if (D(0) & 0xFF) fputc((int)(D(0) & 0xFF), stderr); return 0; }
NATIVE(ex_RawMayGetChar) { D(0) = (uint32_t)-1; return 0; }

/* ------------------------------------------------------------------ */
/* Memory                                                              */

NATIVE(ex_AllocMem) { D(0) = mem_alloc(D(0), D(1)); return 0; }
NATIVE(ex_FreeMem)  { mem_free(A(1), D(0)); return 0; }
NATIVE(ex_AvailMem) { D(0) = mem_avail(D(1)); return 0; }
NATIVE(ex_TypeOfMem){ D(0) = mem_type(A(1)); return 0; }
NATIVE(ex_AllocAbs) { D(0) = 0; return 0; }

NATIVE(ex_AllocVec)
{
    uint32_t a = mem_alloc(D(0) + 8, D(1));
    if (a) { wr32(a + 4, D(0) + 8); a += 8; }
    D(0) = a;
    return 0;
}

NATIVE(ex_FreeVec)
{
    uint32_t a = A(1);
    if (a) mem_free(a - 8, rd32(a - 4));
    return 0;
}

static void copy_guest(uint32_t src, uint32_t dst, uint32_t n)
{
    if (!n) return;
    memmove(H(dst), H(src), n);
    for (uint32_t pg = dst >> SMC_SHIFT; pg <= (dst + n - 1) >> SMC_SHIFT; pg++)
        if (g_codepage[pg]) { smc_write(dst, n); break; }
}

NATIVE(ex_CopyMem) { copy_guest(A(0), A(1), D(0)); return 0; }

NATIVE(ex_CacheClearU) { return 0; }   /* writes into code are tracked page by page */
NATIVE(ex_CacheClearE) { return 0; }
NATIVE(ex_CacheControl) { D(0) = 0x0101; return 0; }

NATIVE(ex_AllocEntry)
{
    uint32_t in = A(0), n = rd16(in + 14);
    uint32_t out = mem_alloc(16 + 8 * n, MEMF_PUBLIC | MEMF_CLEAR);
    wr16(out + 14, n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t req = rd32(in + 16 + 8 * i), len = rd32(in + 20 + 8 * i);
        uint32_t a = mem_alloc(len, req);
        if (!a && len) {
            for (uint32_t j = 0; j < i; j++) mem_free(rd32(out + 16 + 8 * j), rd32(out + 20 + 8 * j));
            mem_free(out, 16 + 8 * n);
            D(0) = req | 0x80000000u;
            return 0;
        }
        wr32(out + 16 + 8 * i, a);
        wr32(out + 20 + 8 * i, len);
    }
    D(0) = out;
    return 0;
}

NATIVE(ex_FreeEntry)
{
    uint32_t ml = A(0), n = rd16(ml + 14);
    for (uint32_t i = 0; i < n; i++) mem_free(rd32(ml + 16 + 8 * i), rd32(ml + 20 + 8 * i));
    mem_free(ml, 16 + 8 * n);
    return 0;
}

/* Pools: every allocation carries a 16-byte header linking it into the
 * pool, so FreePooled and DeletePool need no host-side bookkeeping. */
#define POOL_HDR 16
NATIVE(ex_CreatePool)
{
    uint32_t p = mem_alloc(16, MEMF_PUBLIC | MEMF_CLEAR);
    if (p) wr32(p + 8, D(0));    /* +0 first alloc, +8 flags */
    D(0) = p;
    return 0;
}

NATIVE(ex_AllocPooled)
{
    uint32_t pool = A(0), size = D(0);
    if (!pool || !size) { D(0) = 0; return 0; }
    uint32_t a = mem_alloc(size + POOL_HDR, rd32(pool + 8));
    if (!a) { D(0) = 0; return 0; }
    uint32_t first = rd32(pool);
    wr32(a, first);             /* next */
    wr32(a + 4, 0);             /* prev */
    wr32(a + 8, size + POOL_HDR);
    wr32(a + 12, pool);
    if (first) wr32(first + 4, a);
    wr32(pool, a);
    D(0) = a + POOL_HDR;
    return 0;
}

static void pool_unlink(uint32_t pool, uint32_t a)
{
    uint32_t next = rd32(a), prev = rd32(a + 4);
    if (prev) wr32(prev, next); else wr32(pool, next);
    if (next) wr32(next + 4, prev);
}

NATIVE(ex_FreePooled)
{
    uint32_t pool = A(0), mem = A(1);
    if (!pool || !mem) return 0;
    uint32_t a = mem - POOL_HDR;
    pool_unlink(pool, a);
    mem_free(a, rd32(a + 8));
    return 0;
}

NATIVE(ex_DeletePool)
{
    uint32_t pool = A(0);
    if (!pool) return 0;
    for (uint32_t a = rd32(pool); a;) {
        uint32_t next = rd32(a);
        mem_free(a, rd32(a + 8));
        a = next;
    }
    mem_free(pool, 16);
    return 0;
}

NATIVE(ex_StackSwap)
{
    uint32_t sss = A(0), t = g_this_task;
    uint32_t ret = pop32(c);
    uint32_t lo = rd32(t + TC_SPLOWER), hi = rd32(t + TC_SPUPPER), sp = A(7);
    wr32(t + TC_SPLOWER, rd32(sss));
    wr32(t + TC_SPUPPER, rd32(sss + 4));
    A(7) = rd32(sss + 8);
    wr32(sss, lo);
    wr32(sss + 4, hi);
    wr32(sss + 8, sp);
    c->pc = ret;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Lists                                                               */

NATIVE(ex_AddHead) { list_addhead(A(0), A(1)); return 0; }
NATIVE(ex_AddTail) { list_addtail(A(0), A(1)); return 0; }
NATIVE(ex_Remove)  { list_remove(A(1)); return 0; }
NATIVE(ex_RemHead) { D(0) = list_remhead(A(0)); return 0; }

NATIVE(ex_RemTail)
{
    uint32_t l = A(0), n = rd32(l + LH_TAILPRED);
    if (!rd32(n + LN_PRED)) { D(0) = 0; return 0; }
    list_remove(n);
    D(0) = n;
    return 0;
}

NATIVE(ex_Insert)
{
    uint32_t l = A(0), n = A(1), pred = A(2);
    if (!pred) { list_addhead(l, n); return 0; }
    uint32_t succ = rd32(pred + LN_SUCC);
    if (!succ) { list_addtail(l, n); return 0; }   /* pred is the list tail */
    wr32(n + LN_SUCC, succ);
    wr32(n + LN_PRED, pred);
    wr32(succ + LN_PRED, n);
    wr32(pred + LN_SUCC, n);
    return 0;
}

static void enqueue(uint32_t l, uint32_t n)
{
    int8_t pri = (int8_t)rd8(n + LN_PRI);
    uint32_t x = rd32(l + LH_HEAD);
    while (rd32(x + LN_SUCC) && (int8_t)rd8(x + LN_PRI) >= pri) x = rd32(x + LN_SUCC);
    uint32_t pred = rd32(x + LN_PRED);
    wr32(n + LN_SUCC, x);
    wr32(n + LN_PRED, pred);
    wr32(pred + LN_SUCC, n);
    wr32(x + LN_PRED, n);
}

NATIVE(ex_Enqueue) { enqueue(A(0), A(1)); return 0; }

static uint32_t find_name(uint32_t start, uint32_t name)
{
    char *want = host_str(name);
    uint32_t found = 0;
    for (uint32_t n = rd32(start); n && rd32(n + LN_SUCC); n = rd32(n + LN_SUCC)) {
        uint32_t nm = rd32(n + LN_NAME);
        if (!nm) continue;
        char *s = host_str(nm);
        int eq = !strcmp(s, want);
        free(s);
        if (eq) { found = n; break; }
    }
    free(want);
    return found;
}

NATIVE(ex_FindName) { D(0) = find_name(A(0), A(1)); return 0; }

/* ------------------------------------------------------------------ */
/* Tasks, ports, messages                                              */

NATIVE(ex_FindTask)
{
    uint32_t t = g_this_task;
    if (A(1)) {
        char *want = host_str(A(1)), *mine = host_str(rd32(t + LN_NAME));
        if (strcmp(want, mine)) t = 0;
        free(want); free(mine);
    }
    D(0) = t;
    return 0;
}

NATIVE(ex_SetTaskPri)
{
    uint32_t t = A(1) ? A(1) : g_this_task;
    uint32_t old = (uint32_t)(int8_t)rd8(t + LN_PRI);
    wr8(t + LN_PRI, D(0));
    D(0) = old;
    return 0;
}

NATIVE(ex_AddTask) { warn("AddTask: multitasking is not supported in this prototype"); D(0) = 0; return 0; }
NATIVE(ex_RemTask) { if (!A(1) || A(1) == g_this_task) os_exit(0); return 0; }

static void put_msg(uint32_t port, uint32_t msg, int type)
{
    wr8(msg + LN_TYPE, type);
    list_addtail(port + MP_MSGLIST, msg);
    if ((rd8(port + MP_FLAGS) & 3) == 0)   /* PA_SIGNAL */
        exec_signal(rd32(port + MP_SIGTASK), 1u << (rd8(port + MP_SIGBIT) & 31));
}

void exec_put_msg(uint32_t port, uint32_t msg) { put_msg(port, msg, NT_MESSAGE); }

void exec_reply_msg(uint32_t msg)
{
    uint32_t rp = rd32(msg + MN_REPLYPORT);
    if (!rp) wr8(msg + LN_TYPE, NT_FREEMSG);
    else put_msg(rp, msg, NT_REPLYMSG);
}

NATIVE(ex_PutMsg) { put_msg(A(0), A(1), NT_MESSAGE); return 0; }

NATIVE(ex_GetMsg)
{
    uint32_t port = A(0);
    if (g_gui_pump && !rd32(rd32(port + MP_MSGLIST) + LN_SUCC)) {
        /* programs that poll their window port: keep the windows alive */
        static struct timespec last;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long dms = (ts.tv_sec - last.tv_sec) * 1000 + (ts.tv_nsec - last.tv_nsec) / 1000000;
        if (dms >= 5) { last = ts; g_gui_pump(0); }
    }
    D(0) = list_remhead(port + MP_MSGLIST);
    return 0;
}

NATIVE(ex_ReplyMsg)
{
    uint32_t msg = A(1), rp = rd32(msg + MN_REPLYPORT);
    if (!rp) wr8(msg + LN_TYPE, NT_FREEMSG);
    else put_msg(rp, msg, NT_REPLYMSG);
    return 0;
}

NATIVE(ex_WaitPort)
{
    uint32_t port = A(0), l = port + MP_MSGLIST;
    while (!rd32(rd32(l + LH_HEAD) + LN_SUCC))
        exec_wait(c, 1u << (rd8(port + MP_SIGBIT) & 31));
    D(0) = rd32(l + LH_HEAD);
    return 0;
}

NATIVE(ex_AddPort)
{
    list_init(A(1) + MP_MSGLIST);
    wr8(A(1) + LN_TYPE, NT_MSGPORT);
    enqueue(g_execbase + EB_PORTLIST, A(1));
    return 0;
}

NATIVE(ex_RemPort)  { list_remove(A(1)); return 0; }
NATIVE(ex_FindPort) { D(0) = find_name(g_execbase + EB_PORTLIST, A(1)); return 0; }

static uint32_t create_port(void)
{
    uint32_t t = g_this_task, alloc = rd32(t + TC_SIGALLOC);
    int n;
    for (n = 31; n >= 16; n--) if (!(alloc & (1u << n))) break;
    if (n < 16) return 0;
    uint32_t p = mem_alloc(34, MEMF_PUBLIC | MEMF_CLEAR);
    wr32(t + TC_SIGALLOC, alloc | (1u << n));
    wr8(p + LN_TYPE, NT_MSGPORT);
    wr8(p + MP_FLAGS, 0);
    wr8(p + MP_SIGBIT, n);
    wr32(p + MP_SIGTASK, t);
    list_init(p + MP_MSGLIST);
    return p;
}

NATIVE(ex_CreateMsgPort) { D(0) = create_port(); return 0; }

NATIVE(ex_DeleteMsgPort)
{
    uint32_t p = A(0);
    if (!p) return 0;
    int n = rd8(p + MP_SIGBIT) & 31;
    wr32(g_this_task + TC_SIGALLOC, rd32(g_this_task + TC_SIGALLOC) & ~(1u << n));
    mem_free(p, 34);
    return 0;
}

NATIVE(ex_CreateIORequest)
{
    uint32_t port = A(0), size = D(0);
    if (!port || size < 20) { D(0) = 0; return 0; }
    uint32_t io = mem_alloc(size, MEMF_PUBLIC | MEMF_CLEAR);
    if (io) {
        wr8(io + LN_TYPE, NT_REPLYMSG);
        wr32(io + MN_REPLYPORT, port);
        wr16(io + MN_LENGTH, size);
    }
    D(0) = io;
    return 0;
}

NATIVE(ex_DeleteIORequest)
{
    if (A(0)) mem_free(A(0), rd16(A(0) + MN_LENGTH));
    return 0;
}

/* ------------------------------------------------------------------ */
/* Semaphores (one task: they never block)                             */

#define SS_NESTCOUNT 14
#define SS_WAITQUEUE 16
#define SS_OWNER 40
#define SS_QUEUECOUNT 44

static void sem_init(uint32_t s)
{
    wr8(s + LN_TYPE, NT_SEMAPHORE);
    wr16(s + SS_NESTCOUNT, 0);
    list_init(s + SS_WAITQUEUE);
    wr32(s + SS_OWNER, 0);
    wr16(s + SS_QUEUECOUNT, 0xFFFF);
}

static void sem_obtain(uint32_t s)
{
    wr16(s + SS_NESTCOUNT, rd16(s + SS_NESTCOUNT) + 1);
    wr16(s + SS_QUEUECOUNT, rd16(s + SS_QUEUECOUNT) + 1);
    wr32(s + SS_OWNER, g_this_task);
}

NATIVE(ex_InitSemaphore)    { sem_init(A(0)); return 0; }
NATIVE(ex_ObtainSemaphore)  { sem_obtain(A(0)); return 0; }
NATIVE(ex_AttemptSemaphore) { sem_obtain(A(0)); D(0) = 1; return 0; }

NATIVE(ex_ReleaseSemaphore)
{
    uint32_t s = A(0), n = rd16(s + SS_NESTCOUNT);
    if (n) wr16(s + SS_NESTCOUNT, --n);
    wr16(s + SS_QUEUECOUNT, rd16(s + SS_QUEUECOUNT) - 1);
    if (!n) wr32(s + SS_OWNER, 0);
    return 0;
}

NATIVE(ex_AddSemaphore)  { sem_init(A(1)); enqueue(g_execbase + EB_SEMLIST, A(1)); return 0; }
NATIVE(ex_RemSemaphore)  { list_remove(A(1)); return 0; }
NATIVE(ex_FindSemaphore) { D(0) = find_name(g_execbase + EB_SEMLIST, A(1)); return 0; }

/* ------------------------------------------------------------------ */
/* Libraries and devices                                               */

NATIVE(ex_OpenLibrary)
{
    char *name = host_str(A(1));
    D(0) = os_open_library(name, D(0));
    free(name);
    return 0;
}

NATIVE(ex_OldOpenLibrary)
{
    char *name = host_str(A(1));
    D(0) = os_open_library(name, 0);
    free(name);
    return 0;
}

NATIVE(ex_CloseLibrary)
{
    uint32_t b = A(1);
    if (b) {
        uint32_t n = rd16(b + LIB_OPENCNT);
        if (n) wr16(b + LIB_OPENCNT, n - 1);
    }
    return 0;
}

NATIVE(ex_SetFunction)
{
    uint32_t slot = A(1) + (uint32_t)(int32_t)(int16_t)A(0);
    uint32_t old = rd16(slot) == 0x4EF9 ? rd32(slot + 2) : slot;
    wr16(slot, 0x4EF9);
    wr32(slot + 2, D(0));
    D(0) = old;
    return 0;
}

NATIVE(ex_AddLibrary) { list_addtail(g_execbase + EB_LIBLIST, A(1)); return 0; }

NATIVE(ex_MakeFunctions)
{
    uint32_t target = A(0), arr = A(1), base = A(2), n = 0;
    for (;; n++) {
        uint32_t fn;
        if (base) {
            int16_t off = (int16_t)rd16(arr + 2 * n);
            if (off == -1) break;
            fn = base + off;
        } else {
            fn = rd32(arr + 4 * n);
            if (fn == 0xFFFFFFFFu) break;
        }
        uint32_t slot = target - 6 * (n + 1);
        wr16(slot, 0x4EF9);
        wr32(slot + 2, fn);
    }
    D(0) = 6 * n;
    return 0;
}

/* Devices: only the ones a CLI program typically needs. */
uint32_t dev_open(const char *name, uint32_t unit, uint32_t io, uint32_t flags);
void     dev_beginio(cpu_t *c, uint32_t io);

NATIVE(ex_OpenDevice)
{
    char *name = host_str(A(0));
    D(0) = dev_open(name, D(0), A(1), D(1));
    free(name);
    return 0;
}

NATIVE(ex_CloseDevice) { return 0; }

NATIVE(ex_DoIO)
{
    uint32_t io = A(1);
    wr8(io + IO_FLAGS, rd8(io + IO_FLAGS) | 1);   /* IOF_QUICK */
    dev_beginio(c, io);
    D(0) = (uint32_t)(int8_t)rd8(io + IO_ERROR);
    return 0;
}

NATIVE(ex_SendIO)
{
    uint32_t io = A(1);
    wr8(io + IO_FLAGS, rd8(io + IO_FLAGS) & ~1u);
    dev_beginio(c, io);
    /* everything completes synchronously: reply right away */
    uint32_t rp = rd32(io + MN_REPLYPORT);
    if (rp) put_msg(rp, io, NT_REPLYMSG); else wr8(io + LN_TYPE, NT_REPLYMSG);
    return 0;
}

NATIVE(ex_CheckIO)
{
    uint32_t io = A(1);
    D(0) = (rd8(io + IO_FLAGS) & 1) || rd8(io + LN_TYPE) == NT_REPLYMSG ? io : 0;
    return 0;
}

NATIVE(ex_WaitIO)
{
    uint32_t io = A(1);
    if (!(rd8(io + IO_FLAGS) & 1) && rd8(io + LN_TYPE) == NT_REPLYMSG) {
        uint32_t rp = rd32(io + MN_REPLYPORT);
        /* remove it from the reply port if it is still queued there */
        if (rp) {
            for (uint32_t n = rd32(rp + MP_MSGLIST); rd32(n + LN_SUCC); n = rd32(n + LN_SUCC))
                if (n == io) { list_remove(io); break; }
        }
    }
    D(0) = (uint32_t)(int8_t)rd8(io + IO_ERROR);
    return 0;
}

NATIVE(ex_AbortIO) { D(0) = 0; return 0; }

/* ------------------------------------------------------------------ */
/* RawDoFmt                                                            */

typedef struct { cpu_t *c; uint32_t proc; } rdf_ctx_t;

static void rdf_put(void *vctx, int ch)
{
    rdf_ctx_t *x = vctx;
    cpu_t *c = x->c;
    if (rd16(x->proc) == 0x16C0 && rd16(x->proc + 2) == 0x4E75) {   /* move.b d0,(a3)+ ; rts */
        wr8(A(3), ch);
        A(3)++;
        return;
    }
    D(0) = (uint32_t)ch & 0xFF;
    cpu_call(c, x->proc);
}

NATIVE(ex_RawDoFmt)
{
    rdf_ctx_t x = { c, A(2) };
    uint32_t fmt = A(0), data = A(1);
    uint32_t save[4] = { A(0), A(1), A(2), D(1) };
    uint32_t end = raw_do_fmt(fmt, data, rdf_put, &x);
    rdf_put(&x, 0);
    A(0) = save[0]; A(1) = save[1]; A(2) = save[2]; D(1) = save[3];
    D(0) = end;
    return 0;
}

/* ------------------------------------------------------------------ */

static const native_def_t exec_natives[] = {
    { "Supervisor", ex_Supervisor }, { "Alert", ex_Alert }, { "Debug", ex_Nop },
    { "Disable", ex_Disable }, { "Enable", ex_Enable }, { "Forbid", ex_Forbid }, { "Permit", ex_Permit },
    { "SetSR", ex_SetSR }, { "SuperState", ex_SuperState }, { "UserState", ex_UserState },
    { "SetIntVector", ex_Zero }, { "AddIntServer", ex_Nop }, { "RemIntServer", ex_Nop }, { "Cause", ex_Nop },
    { "AllocMem", ex_AllocMem }, { "AllocAbs", ex_AllocAbs }, { "FreeMem", ex_FreeMem },
    { "AvailMem", ex_AvailMem }, { "AllocEntry", ex_AllocEntry }, { "FreeEntry", ex_FreeEntry },
    { "Insert", ex_Insert }, { "AddHead", ex_AddHead }, { "AddTail", ex_AddTail }, { "Remove", ex_Remove },
    { "RemHead", ex_RemHead }, { "RemTail", ex_RemTail }, { "Enqueue", ex_Enqueue }, { "FindName", ex_FindName },
    { "AddTask", ex_AddTask }, { "RemTask", ex_RemTask }, { "FindTask", ex_FindTask }, { "SetTaskPri", ex_SetTaskPri },
    { "SetSignal", ex_SetSignal }, { "SetExcept", ex_SetExcept }, { "Wait", ex_Wait }, { "Signal", ex_Signal },
    { "AllocSignal", ex_AllocSignal }, { "FreeSignal", ex_FreeSignal }, { "AllocTrap", ex_AllocTrap }, { "FreeTrap", ex_FreeTrap },
    { "AddPort", ex_AddPort }, { "RemPort", ex_RemPort }, { "PutMsg", ex_PutMsg }, { "GetMsg", ex_GetMsg },
    { "ReplyMsg", ex_ReplyMsg }, { "WaitPort", ex_WaitPort }, { "FindPort", ex_FindPort },
    { "AddLibrary", ex_AddLibrary }, { "RemLibrary", ex_Zero }, { "OldOpenLibrary", ex_OldOpenLibrary },
    { "CloseLibrary", ex_CloseLibrary }, { "SetFunction", ex_SetFunction }, { "SumLibrary", ex_Nop },
    { "AddDevice", ex_Nop }, { "RemDevice", ex_Zero }, { "OpenDevice", ex_OpenDevice }, { "CloseDevice", ex_CloseDevice },
    { "DoIO", ex_DoIO }, { "SendIO", ex_SendIO }, { "CheckIO", ex_CheckIO }, { "WaitIO", ex_WaitIO }, { "AbortIO", ex_AbortIO },
    { "AddResource", ex_Nop }, { "RemResource", ex_Nop }, { "OpenResource", ex_Zero },
    { "RawIOInit", ex_Nop }, { "RawMayGetChar", ex_RawMayGetChar }, { "RawPutChar", ex_RawPutChar },
    { "RawDoFmt", ex_RawDoFmt }, { "GetCC", ex_GetCC }, { "TypeOfMem", ex_TypeOfMem },
    { "Procure", ex_Zero }, { "Vacate", ex_Nop }, { "OpenLibrary", ex_OpenLibrary },
    { "InitSemaphore", ex_InitSemaphore }, { "ObtainSemaphore", ex_ObtainSemaphore },
    { "ReleaseSemaphore", ex_ReleaseSemaphore }, { "AttemptSemaphore", ex_AttemptSemaphore },
    { "ObtainSemaphoreList", ex_Nop }, { "ReleaseSemaphoreList", ex_Nop }, { "FindSemaphore", ex_FindSemaphore },
    { "AddSemaphore", ex_AddSemaphore }, { "RemSemaphore", ex_RemSemaphore }, { "SumKickData", ex_Zero },
    { "AddMemList", ex_Nop }, { "CopyMem", ex_CopyMem }, { "CopyMemQuick", ex_CopyMem },
    { "CacheClearU", ex_CacheClearU }, { "CacheClearE", ex_CacheClearE }, { "CacheControl", ex_CacheControl },
    { "CreateIORequest", ex_CreateIORequest }, { "DeleteIORequest", ex_DeleteIORequest },
    { "CreateMsgPort", ex_CreateMsgPort }, { "DeleteMsgPort", ex_DeleteMsgPort },
    { "ObtainSemaphoreShared", ex_ObtainSemaphore }, { "AllocVec", ex_AllocVec }, { "FreeVec", ex_FreeVec },
    { "CreatePool", ex_CreatePool }, { "DeletePool", ex_DeletePool }, { "AllocPooled", ex_AllocPooled },
    { "FreePooled", ex_FreePooled }, { "AttemptSemaphoreShared", ex_AttemptSemaphore },
    { "ColdReboot", ex_ColdReboot }, { "StackSwap", ex_StackSwap },
    { "CachePreDMA", ex_Zero }, { "CachePostDMA", ex_Nop }, { "AddMemHandler", ex_Nop }, { "RemMemHandler", ex_Nop },
    { "MakeFunctions", ex_MakeFunctions },
    { 0, 0 }
};

static void on_sigint(int sig)
{
    (void)sig;
    if (g_sigint) {   /* second Ctrl-C while the first is still unhandled */
        static const char m[] = "\n*** Break (program did not react to Ctrl-C)\n";
        if (write(2, m, sizeof m - 1)) {}
        _exit(130);
    }
    g_sigint = 1;
}

void exec_init(void)
{
    hle_register("exec.library", exec_natives);
    uint32_t eb = make_library("exec.library", 632, 40, 68);
    g_execbase = eb;
    wr32_raw(4, eb);    /* AbsExecBase */
    wr16(eb + 34, 40);  /* SoftVer */
    wr32(eb + 62, CHIP_BASE + CHIP_SIZE);              /* MaxLocMem */
    wr32(eb + 78, FAST_BASE + g_fast_size);            /* MaxExtMem */
    wr8(eb + EB_IDNEST, 0xFF);
    wr8(eb + EB_TDNEST, 0xFF);
    wr16(eb + EB_ATTNFLAGS, 0x33);   /* 68010 | 68020 | 68881 | 68882 */
    wr8(eb + 530, 50);               /* VBlankFrequency */
    wr8(eb + 531, 50);               /* PowerSupplyFrequency */
    wr32(eb + 568, 709379);          /* ex_EClockFrequency (PAL) */
    static const int lists[] = { 322, 336, 350, 364, 378, 392, 406, 420, 532 };
    for (unsigned i = 0; i < sizeof lists / sizeof *lists; i++) list_init(eb + lists[i]);
    list_addtail(eb + EB_LIBLIST, eb);

    struct sigaction sa = { 0 };
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
}
