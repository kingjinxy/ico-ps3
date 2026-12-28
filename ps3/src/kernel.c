/*
 * The PS2 kernel's threads, semaphores and interrupts on one PS3 thread, by its rules: the ready thread with the highest
 * priority (lowest number) runs, in turn among equals, and a call that makes a higher one ready switches to it at once.
 *
 * A screen starts every 1/59.94 s. Different from the PS2: its interrupt arrives when the game calls one of these functions
 * or has nothing left to do, not in the middle of a calculation; if several are due by then, they come one after another.
 */
#include <stdio.h>
#include <string.h>
#include <eekernel.h>
#include "kernel.h"

extern void *memalign(unsigned long align, unsigned long size); /* the PS3 library's; its headers clash with the PS2's */
extern void free(void *p);
extern int usleep(unsigned int us);

extern void debug_assertMessage(const char *file, int line, const char *mes);
#define CHECK(x) ((x) ? (void)0 : debug_assertMessage(__FILE__, __LINE__, #x))

enum { THREADS = 256, SEMAS = 256, STACK_SCALE = 4, STACK_MIN = 65536 };

/* ThreadParam.status and waitType as the PS2 kernel gives them */
enum { RUN = 1, READY = 2, WAIT = 4, SUSPEND = 8, DORMANT = 16 };
enum { WAIT_NONE, WAIT_SLEEP, WAIT_SEMA };

typedef struct Thread {
    int used, status, priority, waitType, waitId, wakeups, waitFailed;
    long order; /* among equal priorities the lowest runs first */
    struct ThreadParam param;
    void *arg;
    char *stack;
    unsigned long sp; /* saved registers while not running; the switch needs all 8 bytes */
} Thread;

typedef struct {
    int used, count;
    struct SemaParam param;
} Sema;

volatile int eeTimer[4];                               /* eeregs.h */
volatile unsigned int eeDraw[4], eeMovie[4], eeControl[4];
char scratchpad[16384] __attribute__((aligned(16384))); /* the PS2's fast memory: ps3.h */

static Thread threads[THREADS]; /* 0 is unused, as on the PS2 */
static Sema semas[SEMAS];
static int current;
static long lastOrder = 0, firstOrder = 0;
static int interruptsOff, inInterrupt;

static struct {
    int (*handler[2])(int); /* the movie player's, which goes first; the game's */
    int on;
} intc[16];

/* saves the registers a call must keep on the old stack and takes up the new one */
void kernelSwitch(unsigned long *oldSp, unsigned long newSp);
void kernelEntry(void);

#ifdef __powerpc64__
/* frame: 0 back chain, 16 LR, 40 TOC, 48 r14-r31, 192 f14-f31, 336 CR. No AltiVec: the game's code does not use it. */
#define EACH_SAVED(X)                                                                                                    \
    X(14) X(15) X(16) X(17) X(18) X(19) X(20) X(21) X(22) X(23) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31)
#define SAVE(n) "std " #n ", 48+(" #n "-14)*8(1)\n stfd " #n ", 192+(" #n "-14)*8(1)\n"
#define LOAD(n) "ld " #n ", 48+(" #n "-14)*8(1)\n lfd " #n ", 192+(" #n "-14)*8(1)\n"
#define FUNCTION(name) \
    ".globl " name "\n.section .opd,\"aw\"\n.align 3\n" name ": .quad .L." name ", .TOC.@tocbase, 0\n.previous\n.L." name ":\n"
__asm__(".text\n.align 2\n" FUNCTION("kernelSwitch")
        "mflr 0\n std 0, 16(1)\n stdu 1, -352(1)\n mfcr 0\n std 0, 336(1)\n std 2, 40(1)\n" EACH_SAVED(SAVE)
        "std 1, 0(3)\n mr 1, 4\n" EACH_SAVED(LOAD)
        "ld 2, 40(1)\n ld 0, 336(1)\n mtcr 0\n addi 1, 1, 352\n ld 0, 16(1)\n mtlr 0\n blr\n"
        /* a new thread: returned to by kernelSwitch, on its empty stack */
        FUNCTION("kernelEntry") "bl kernelRun\n nop\n trap\n");

static unsigned long newStack(char *stack, long size)
{
    unsigned long *top = (unsigned long *)(stack + size - 512), *sp = top - 352 / 8;
    memset(sp, 0, 352 + 512);
    top[2] = *(unsigned long *)kernelEntry; /* LR: the code address in the function's descriptor */
    sp[0] = (unsigned long)top;
    sp[5] = ((unsigned long *)kernelEntry)[1]; /* TOC */
    return (unsigned long)sp;
}
#else /* the PC test */
__asm__(".text\n.globl kernelSwitch\nkernelSwitch:\n push %rbp\n push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n"
        " mov %rsp, (%rdi)\n mov %rsi, %rsp\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbx\n pop %rbp\n ret\n"
        ".globl kernelEntry\nkernelEntry:\n call kernelRun\n ud2\n");

static unsigned long newStack(char *stack, long size)
{
    unsigned long *top = (unsigned long *)(stack + size - 64), *sp = top - 7;
    memset(sp, 0, 7 * 8 + 64);
    top[-1] = (unsigned long)kernelEntry;
    return (unsigned long)sp;
}
#endif

void kernelRun(void)
{
    threads[current].param.entry(threads[current].arg);
    ExitThread();
}

static Thread *get(int id)
{
    return id > 0 && id < THREADS && threads[id].used ? &threads[id] : 0;
}

static int best(void)
{
    int i, b = 0;
    for (i = 1; i < THREADS; i++) {
        Thread *t = &threads[i];
        if (t->used && (t->status == RUN || t->status == READY) &&
            (!b || t->priority < threads[b].priority ||
             (t->priority == threads[b].priority && t->order < threads[b].order))) {
            b = i;
        }
    }
    return b;
}

static void ready(Thread *t)
{
    t->status = READY;
    t->order = ++lastOrder;
    t->waitType = WAIT_NONE;
    t->waitId = 0;
}

/* ---- the clock ---- */

int kernelTimed = 1; /* 0: no clock, for tests. 2: at real speed, but screens only start where the game waits for one, as with 0, so that a
                      * recording can be played again exactly; a frame that takes too long then slows the game down */
long kernelWaited; /* time spent waiting for screens */
static long screenAt; /* when the next screen starts */
enum { SCREEN = 1331330 }; /* 1001/60000 s of the time base's 79.8 MHz */
enum { WOKEN = 0x10 }; /* priorities up to this: the game's signal, scheduler and sound threads, which a screen wakes */

static long now(void)
{
    long t = 0;
#ifdef __powerpc64__
    do {
        __asm__ __volatile__("mftb %0" : "=r"(t));
    } while ((int)t == 0); /* the upper half can be old just as the lower one starts again */
#endif
    return t;
}

/* until the next screen starts */
static void waitScreen(void)
{
    long left, from = now();
    while (kernelTimed && (left = screenAt - now()) > 0) {
        usleep(left * 10 / 798 + 1);
    }
    kernelWaited += now() - from;
    if (kernelTimed == 2 && now() - screenAt > SCREEN) {
        screenAt = now(); /* late: nothing to catch up with */
    }
    kernelTick();
}

/* gives the processor to the thread that should have it */
static void reschedule(void)
{
    int old = current, next;
    if (inInterrupt) {
        return;
    }
    while (!(next = best())) {
        waitScreen(); /* everybody waits */
    }
    if (next == old) {
        threads[old].status = RUN;
        return;
    }
    if (threads[old].status == RUN) { /* interrupted: stays first among its equals */
        threads[old].status = READY;
        threads[old].order = --firstOrder;
    }
    threads[next].status = RUN;
    current = next;
    CHECK(!threads[old].stack || *(int *)threads[old].stack == 0x57AC57AC); /* stack overflow */
    kernelSwitch(&threads[old].sp, threads[next].sp);
}

/* ---- interrupts ---- */

int kernelTicks;

/* one screen: runs the game's handler for its start. Threads it wakes run once it is done. */
void kernelTick(void)
{
    CHECK(!inInterrupt);
    kernelTicks++;
    screenAt += SCREEN;
    if (intc[2].on) {
        int i;
        inInterrupt = 1;
        for (i = 0; i < 2; i++) {
            if (intc[2].handler[i]) {
                intc[2].handler[i](2);
            }
        }
        inInterrupt = 0;
    }
}

/* for loops that wait without calling the kernel, and for waiting until the next screen */
void kernelIdle(void)
{
    waitScreen();
    reschedule();
}

/* The screens that started since the last call; every call that a PS2 interrupt could come before makes this one. Not for the
 * threads a screen wakes: on the PS2 they are done long before the next one, so here they finish before it is counted. */
void kernelPoll(void)
{
    while (kernelTimed == 1 && threads[current].priority > WOKEN && !inInterrupt && !interruptsOff && now() >= screenAt) {
        kernelTick();
        reschedule();
    }
}

/* waits for the next screen; the field it returns alternates */
int sceGsSyncV(int mode)
{
    kernelIdle();
    return kernelTicks & 1;
}

int AddIntcHandler(int cause, int (*handler)(int cause), int next)
{
    int id = next != 0; /* 0: before the others, -1: after them */
    CHECK(cause == 2 && !intc[cause].handler[id]); /* all the game uses */
    intc[cause].handler[id] = handler;
    return id;
}

int RemoveIntcHandler(int cause, int id)
{
    intc[cause].handler[id] = 0;
    return 0;
}

int EnableIntc(int cause)
{
    int was = intc[cause].on;
    intc[cause].on = 1;
    return !was;
}

int DisableIntc(int cause)
{
    int was = intc[cause].on;
    intc[cause].on = 0;
    return was;
}

/* nothing interrupts between two calls; these hold back kernelPoll */
int DIntr(void)
{
    int was = !interruptsOff;
    interruptsOff = 1;
    return was;
}

int EIntr(void)
{
    int was = !interruptsOff;
    interruptsOff = 0;
    kernelPoll();
    return was;
}

/* ---- threads ---- */

int CreateThread(struct ThreadParam *param)
{
    int i;
    for (i = 1; i < THREADS && threads[i].used; i++) {}
    if (i == THREADS) {
        return -1;
    }
    memset(&threads[i], 0, sizeof(threads[i]));
    threads[i].used = 1;
    threads[i].status = DORMANT;
    threads[i].param = *param;
    threads[i].priority = param->initPriority;
    return i;
}

int StartThread(int id, void *arg)
{
    Thread *t = get(id);
    long size;
    kernelPoll();
    if (!t || t->status != DORMANT) {
        return -1;
    }
    /* PPU code needs more stack than the PS2's, so the game's own goes unused */
    size = (long)t->param.stackSize * STACK_SCALE;
    if (size < STACK_MIN) {
        size = STACK_MIN;
    }
    size &= ~15L;
    if (!t->stack) {
        CHECK((t->stack = memalign(16, size)) != 0);
    }
    *(int *)t->stack = 0x57AC57AC;
    t->sp = newStack(t->stack, size);
    t->arg = arg;
    t->priority = t->param.initPriority;
    t->wakeups = 0;
    ready(t);
    reschedule();
    return id;
}

static void stop(Thread *t)
{
    t->status = DORMANT;
    t->waitType = WAIT_NONE;
    t->waitId = 0;
}

void ExitThread(void)
{
    stop(&threads[current]);
    reschedule();
}

int TerminateThread(int id)
{
    Thread *t = get(id);
    if (!t || t->status == DORMANT || id == current) {
        return -1;
    }
    stop(t);
    return id;
}

int DeleteThread(int id)
{
    Thread *t = get(id);
    if (!t || t->status != DORMANT) {
        return -1;
    }
    free(t->stack);
    t->used = 0;
    return id;
}

int GetThreadId(void)
{
    kernelPoll();
    return current;
}

int ChangeThreadPriority(int id, int priority)
{
    Thread *t = get(id ? id : current);
    int old;
    kernelPoll();
    if (!t || t->status == DORMANT || priority < 0 || priority > 127) {
        return -1;
    }
    old = t->priority;
    t->priority = priority;
    t->order = id == 0 || id == current ? --firstOrder : ++lastOrder; /* the running one goes on unless a higher one is ready */
    reschedule();
    return old;
}

int RotateThreadReadyQueue(int priority)
{
    int i, first = 0;
    kernelPoll();
    for (i = 1; i < THREADS; i++) {
        Thread *t = &threads[i];
        if (t->used && t->priority == priority && (t->status == RUN || t->status == READY) &&
            (!first || i == current || (first != current && t->order < threads[first].order))) {
            first = i;
        }
    }
    if (first) {
        threads[first].order = ++lastOrder;
        if (first == current) {
            threads[first].status = READY;
        }
        reschedule();
    }
    return priority;
}

int ReferThreadStatus(int id, struct ThreadParam *info)
{
    Thread *t = get(id ? id : current);
    kernelPoll();
    if (!t) {
        return -1;
    }
    if (info) {
        *info = t->param;
        info->status = t->status;
        info->currentPriority = t->priority;
        info->waitType = t->waitType;
        info->waitId = t->waitId;
        info->wakeupCount = t->wakeups;
    }
    return t->status;
}

static void wait(int type, int id)
{
    Thread *t = &threads[current];
    t->status = WAIT;
    t->waitType = type;
    t->waitId = id;
    reschedule();
}

/* ends a wait; a suspended thread stays suspended */
static void wake(Thread *t)
{
    if (t->status & SUSPEND) {
        t->status = SUSPEND;
        t->waitType = WAIT_NONE;
        t->waitId = 0;
    } else {
        ready(t);
    }
}

int SleepThread(void)
{
    kernelPoll();
    if (threads[current].wakeups > 0) {
        threads[current].wakeups--;
    } else {
        wait(WAIT_SLEEP, 0);
    }
    return current;
}

int WakeupThread(int id)
{
    Thread *t = get(id);
    kernelPoll();
    if (!t || t->status == DORMANT || t->status == RUN) {
        return -1;
    }
    if (t->waitType == WAIT_SLEEP) {
        wake(t);
        reschedule();
    } else {
        t->wakeups++;
    }
    return id;
}

/* the same call from an interrupt handler, where reschedule waits for its end */
int iWakeupThread(int id)
{
    CHECK(inInterrupt);
    return WakeupThread(id);
}

int CancelWakeupThread(int id)
{
    Thread *t = get(id ? id : current);
    int n;
    kernelPoll();
    if (!t || t->status == DORMANT) {
        return -1;
    }
    n = t->wakeups;
    t->wakeups = 0;
    return n;
}

int SuspendThread(int id)
{
    Thread *t = get(id);
    kernelPoll();
    if (!t || t->status == DORMANT || (t->status & SUSPEND)) {
        return -1;
    }
    t->status = t->status == WAIT ? WAIT | SUSPEND : SUSPEND;
    reschedule();
    return id;
}

int ResumeThread(int id)
{
    Thread *t = get(id);
    kernelPoll();
    if (!t || !(t->status & SUSPEND)) {
        return -1;
    }
    if (t->status & WAIT) {
        t->status = WAIT;
    } else {
        ready(t);
        reschedule();
    }
    return id;
}

/* ---- semaphores ---- */

static Sema *getSema(int id)
{
    return id >= 0 && id < SEMAS && semas[id].used ? &semas[id] : 0;
}

/* the thread that has waited longest */
static int firstWaiting(int id, int *n)
{
    int i, first = 0;
    for (*n = 0, i = 1; i < THREADS; i++) {
        if (threads[i].used && threads[i].waitType == WAIT_SEMA && threads[i].waitId == id) {
            ++*n;
            if (!first || threads[i].order < threads[first].order) {
                first = i;
            }
        }
    }
    return first;
}

int CreateSema(struct SemaParam *param)
{
    int i;
    for (i = 0; i < SEMAS && semas[i].used; i++) {}
    if (i == SEMAS) {
        return -1;
    }
    semas[i].used = 1;
    semas[i].param = *param;
    semas[i].count = param->initCount;
    return i;
}

int DeleteSema(int id)
{
    int i, n;
    if (!getSema(id)) {
        return -1;
    }
    while ((i = firstWaiting(id, &n)) != 0) {
        threads[i].waitFailed = 1;
        wake(&threads[i]);
    }
    semas[id].used = 0;
    reschedule();
    return id;
}

int SignalSema(int id)
{
    Sema *s = getSema(id);
    int i, n;
    kernelPoll();
    if (!s) {
        return -1;
    }
    if ((i = firstWaiting(id, &n)) != 0) {
        wake(&threads[i]);
        reschedule();
    } else {
        s->count++;
    }
    return id;
}

int WaitSema(int id)
{
    Sema *s = getSema(id);
    kernelPoll();
    if (!s) {
        return -1;
    }
    if (s->count > 0) {
        s->count--;
    } else {
        threads[current].order = ++lastOrder; /* the queue at the semaphore is in order of arrival */
        threads[current].waitFailed = 0;
        wait(WAIT_SEMA, id);
        if (threads[current].waitFailed) {
            return -1; /* deleted meanwhile */
        }
    }
    return id;
}

int ReferSemaStatus(int id, struct SemaParam *info)
{
    Sema *s = getSema(id);
    int n;
    kernelPoll();
    if (!s) {
        return -1;
    }
    firstWaiting(id, &n);
    *info = s->param;
    info->currentCount = s->count;
    info->numWaitThreads = n;
    return id;
}

/* ---- start ---- */

extern int icoMain(void);

static void startGame(void *arg)
{
    icoMain();
    CHECK(!"the game's main ended");
}

/* The game's main runs as a thread like the others, on a stack at a low address: the game keeps pointers in ints. */
int main(void)
{
    struct ThreadParam p;
    unsigned long sp;
#ifdef __powerpc64__
    /* The PS2 rounds toward zero; so must any PS3 thread that runs game code. (Not a constructor function: with 4-byte
     * pointers the compiler writes a table of them that the PS3 library cannot read.) */
    __asm__ __volatile__("mtfsfi 7,1");
#endif
    memset(&p, 0, sizeof(p));
    p.entry = startGame;
    p.stackSize = 65536;
    p.initPriority = 1;
    inInterrupt = 1; /* no switch yet: this is not one of the threads */
    StartThread(CreateThread(&p), 0);
    inInterrupt = 0;
    current = best();
    threads[current].status = RUN;
    screenAt = now() + SCREEN;
    kernelSwitch(&sp, threads[current].sp);
    return 1;
}
