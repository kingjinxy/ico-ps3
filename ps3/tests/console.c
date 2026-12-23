/*
 * For a run on the console by script (tests/console.sh): writes what happens to LOG, with times, and always ends the program:
 * when the pad script is over ("DONE"), when a call is missing ("STOPPED") or after LIMIT seconds ("STOPPED").
 *
 * A line: screens passed, milliseconds, stage, screen layout, the boy's place; then since the last line: pad reads (one a
 * frame), milliseconds in all, in the slowest frame, swapping bytes and reading the disc.
 * With SHOT the pictures of those game frames go to PICTURE, with the frame's number, and as shown on the TV to the same name with .tv,
 * for tools/ps2_record/picture.py.
 * With STATE a line for each frame instead, as in recordings/NAME/state.txt of tools/ps2_record.
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ppu-types.h>
#include <sys/file.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sys/thread.h>

#define LOG "/dev_hdd0/tmp/ico_log.txt"
#define PICTURE "/dev_hdd0/tmp/ico_picture.%d.raw"
#define GIVEN "/dev_hdd0/ico/given.raw" /* if it exists, it replaces the picture */
#ifndef SHOT
#define SHOT -1
#endif
#ifndef TIMED
#define TIMED 0
#endif
#ifndef STAGE
#define STAGE 0 /* where to start, 0 for the title */
#endif
#ifndef STATE
#define STATE 0
#endif
#ifndef STEP
#define STEP 2 /* screens a frame: 1 is 60 FPS */
#endif
enum { LIMIT = TIMED ? 100 : 60, EVERY = 240 / STEP };

extern int kernelTimed, kernelTicks, stage_no, current_layout_id, systemStatus[];
extern int lock_execIcoMisc;
extern unsigned int randNext;
extern unsigned int boyGObj, girlGObj; /* the game's pointers have 4 bytes */
extern void GetRootPosition(float *pos, void *obj);

static s32 fd = -1;
static unsigned long start, last, frame, slowest, swapping, reading;

static inline unsigned long now(void)
{
    unsigned long t;
    __asm__ __volatile__("mftb %0" : "=r"(t));
    return t;
}

static double ms(unsigned long t) { return t / 79800.0; }

static void put(const char *s, unsigned long n)
{
    u64 done;
    sysLv2FsWrite(fd, s, n, &done);
}

static void end(const char *s)
{
    put(s, strlen(s));
    sysLv2FsClose(fd);
    sysProcessExit(0);
}

static void watch(void *arg)
{
    sysUsleep(LIMIT * 1000000);
    end("\nSTOPPED: time is up\n");
}

/* what the program prints goes to the log as well */
long __real_write(int to, const void *buf, unsigned long n);
long __wrap_write(int to, const void *buf, unsigned long n)
{
    if (fd >= 0) {
        put(buf, n);
    }
    return __real_write(to, buf, n);
}

int __real_main(void);
int __wrap_main(void)
{
    sys_ppu_thread_t id;

    sysLv2FsOpen(LOG, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &fd, 0666, 0, 0);
    put("started\n", 8);
    sysThreadCreate(&id, watch, 0, 100, 0x4000, 0, "limit");
    kernelTimed = TIMED;
    systemStatus[1] = STEP;
    start = last = frame = now();
    return __real_main();
}

void __real_swapFile(char *name, void *p, int size);
void __wrap_swapFile(char *name, void *p, int size)
{
    unsigned long t = now();
    __real_swapFile(name, p, size);
    swapping += now() - t;
}

int __real_sceCdRead(int lsn, int sectors, void *buf, void *mode);
int __wrap_sceCdRead(int lsn, int sectors, void *buf, void *mode)
{
    unsigned long t = now();
    int r = __real_sceCdRead(lsn, sectors, buf, mode);
    reading += now() - t;
    return r;
}

int __real_scePadRead(int port, int slot, void *data);
int __real_debug_TryToGetStartStage(void);
int __wrap_debug_TryToGetStartStage(void) { return STAGE ? STAGE : __real_debug_TryToGetStartStage(); }

static char copy[512 * 448 * 4]; /* files cannot go straight to or from the RSX's memory */

static void save(int asShown)
{
    char name[80];
    extern void *screenPicture(int asShown, unsigned int *bytes);
    unsigned int bytes;
    void *p = screenPicture(asShown, &bytes);
    s32 f;
    u64 n;

    sprintf(name, asShown ? PICTURE ".tv" : PICTURE, lock_execIcoMisc);
    sysLv2FsOpen(name, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &f, 0666, 0, 0);
    memcpy(copy, p, bytes);
    sysLv2FsWrite(f, copy, bytes, &n);
    sysLv2FsClose(f);
}

/* the finished picture of a frame, before it is shrunk for the TV and after */
void __real_screenShrink(int red, int green, int blue);
void __wrap_screenShrink(int red, int green, int blue)
{
    static const int shots[] = {SHOT};
    int i, shot = 0;

    for (i = 0; i < sizeof shots / sizeof *shots; i++) {
        shot |= lock_execIcoMisc == shots[i];
    }
    if (shot) {
        extern void *screenPicture(int asShown, unsigned int *bytes);
        unsigned int bytes;
        void *p = screenPicture(0, &bytes);
        s32 f;
        u64 n;

        if (sysLv2FsOpen(GIVEN, SYS_O_RDONLY, &f, 0, 0, 0) == 0) { /* test the shrinking on another picture */
            sysLv2FsRead(f, copy, bytes, &n);
            memcpy(p, copy, bytes);
            sysLv2FsClose(f);
            put("given picture\n", 14);
        }
        save(0);
    }
    __real_screenShrink(red, green, blue);
    if (shot) {
        save(1);
        char s[80];
        put(s, sprintf(s, "picture, tint %d %d %d\n", red, green, blue));
    }
}

/* place and motion of an object */
static int place(char *s, unsigned int obj)
{
    float p[4];
    unsigned int dobj = obj ? *(unsigned int *)(unsigned long)(obj + 0x15C) : 0;

    if (!dobj) {
        return sprintf(s, " | - - - -");
    }
    GetRootPosition(p, (void *)(unsigned long)obj);
    return sprintf(s, " | %.3f %.3f %.3f %d", p[0], p[1], p[2], *(int *)(unsigned long)(dobj + 0x4A0));
}

/* the frame that just ended, with what it read from the controller */
static void state(void *data)
{
    static unsigned char d[8] = {0, 0, 255, 255, 128, 128, 128, 128};
    char s[300];
    int n = sprintf(s, "%d %d %d %d %08x", lock_execIcoMisc - 1, kernelTicks, stage_no, current_layout_id, randNext);

    n += place(s + n, boyGObj);
    n += place(s + n, girlGObj);
    put(s, n + sprintf(s + n, " | %04x %d %d %d %d\n", (d[2] << 8 | d[3]) ^ 0xFFFF, d[6], d[7], d[4], d[5]));
    __real_scePadRead(0, 0, data);
    memcpy(d, data, 8);
}

int __real_scePadRead(int port, int slot, void *data);
int __wrap_scePadRead(int port, int slot, void *data)
{
    extern int scriptOver(void);
    static int reads, stage = -1, layout = -1;
    unsigned long t = now();
    char s[200];

    if (port == 0) {
        if (t - frame > slowest) {
            slowest = t - frame;
        }
        frame = t;
        reads++;
        if (!STATE && (stage != stage_no || layout != current_layout_id || reads == EVERY)) {
            float p[4] = {0, 0, 0, 0};
            if (boyGObj && *(unsigned int *)(unsigned long)(boyGObj + 0x15C)) {
                GetRootPosition(p, (void *)(unsigned long)boyGObj);
            }
            put(s, sprintf(s, "t%d %.0f ms stage %d layout %d boy %.1f %.1f %.1f | %d reads %.1f ms, slowest %.1f, swap %.1f, disc %.1f\n",
                           kernelTicks, ms(t - start), stage_no, current_layout_id, p[0], p[1], p[2], reads, ms(t - last),
                           ms(slowest), ms(swapping), ms(reading)));
            stage = stage_no, layout = current_layout_id;
            reads = slowest = swapping = reading = 0;
            last = frame = now();
        }
        if (scriptOver()) {
            end("DONE\n");
        }
        if (STATE) {
            state(data);
            return 32;
        }
    }
    if (STEP == 1 && port == 0) { /* the script counts in frames of two screens */
        static int n, len;
        static char same[32];
        if (n++ % 2 == 0) {
            len = __real_scePadRead(port, slot, same);
        }
        memcpy(data, same, 32);
        return len;
    }
    return __real_scePadRead(port, slot, data);
}
