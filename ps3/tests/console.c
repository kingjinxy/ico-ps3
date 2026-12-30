/*
 * For a run on the console by script (tests/console.sh): writes what happens to LOG, with times, and always ends the program:
 * when the pad script is over ("DONE"), when a call is missing ("STOPPED") or after LIMIT seconds ("STOPPED").
 *
 * A line: screens passed, milliseconds, stage, screen layout, the boy's place; then since the last line: pad reads (one a
 * frame), milliseconds in all, in the slowest frame, swapping bytes and reading the disc.
 * With SHOT the pictures of those game frames go to PICTURE, with the frame's number, and as shown on the TV to the same name with .tv,
 * for tools/ps2_record/picture.py.
 * With RECORD somebody plays, at real speed and without a limit; the log is then for replay.py, which makes the pad script that repeats it.
 * L3 and R3 together save the picture and write MARK; held for three seconds they end it. The numbers after the last bar: the frame's
 * milliseconds, those without waiting for the screen, the RSX's (three frames before). It beeps once at the start and twice at the end.
 * With FROM nothing is drawn before that game frame, which gets a long replay there much sooner; the game itself does not notice.
 * With PART only that many of each 80 frames are drawn, and with STATE the RSX's times follow: a list three before, the last picture's shrinking.
 * Everything the mixer makes goes to SOUND: 48 kHz, stereo, 16 bits, high byte first.
 * With STATE a line for each frame instead, as in recordings/NAME/state.txt of tools/ps2_record.
 * With SCENES the cutscenes one after the other, see scenes.c; the sound is not saved, the disk would fill up.
 */
#include <stdio.h>
#include "../src/size.h"
#include <rsx/rsx.h>
#include <string.h>
#include <stdlib.h>
#include <ppu-types.h>
#include <ppu-lv2.h>
#include <sys/file.h>
#include <sysutil/sysutil.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sys/thread.h>

#define PICTURE "/dev_hdd0/tmp/ico_picture.%d.raw"
#ifndef RECORD
#define RECORD 0
#endif
#if RECORD
#define LOG "/dev_hdd0/tmp/ico_record.txt"
#else
#define LOG "/dev_hdd0/tmp/ico_log.txt"
#endif
#define SOUND "/dev_hdd0/tmp/ico_sound.raw"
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
#ifndef BEEP
#define BEEP RECORD
#endif
#ifndef FROM
#define FROM 0
#endif
#ifndef PART
#define PART 0
#endif
#define SKIPPED (lock_execIcoMisc < FROM || (PART && lock_execIcoMisc % 80 >= PART))
#ifndef STATE
#define STATE 0
#endif
#ifndef STEP
#define STEP 2 /* screens a frame: 1 is 60 FPS */
#endif
#ifndef SECONDS
#define SECONDS (TIMED ? 100 : 60)
#endif
enum { LIMIT = SECONDS, EVERY = 240 / STEP };

extern int padRecord, kernelTimed, kernelTicks, stage_no, current_layout_id, systemStatus[];
extern int lock_execIcoMisc;
extern void effectsEnd(void);
extern unsigned int randNext;
extern unsigned int boyGObj, girlGObj; /* the game's pointers have 4 bytes */
extern void GetRootPosition(float *pos, void *obj);

static s32 fd = -1;
static int wanted; /* a picture of this frame */
static unsigned long start, last, frame, slowest, swapping, reading;

static inline unsigned long now(void)
{
    unsigned long t;
    __asm__ __volatile__("mftb %0" : "=r"(t));
    return t;
}

static double ms(unsigned long t) { return t / 79800.0; }

/* the log goes to the disk from a thread of its own, so that the game does not wait for it */
static char waiting[1 << 20];
static volatile unsigned long filled, saved;

static char heard[1 << 20];
static volatile unsigned long heardIn, heardOut;

void __real_mixer_mix(short *out, int count);
void __wrap_mixer_mix(short *out, int count)
{
    int i;
#ifdef SILENT
    memset(out, 0, count * 4);
    return;
#endif
    __real_mixer_mix(out, count);
#ifdef SCENES
    return;
#endif
    for (i = 0; i < count * 4; i++) {
        heard[(heardIn + i) % sizeof heard] = ((char *)out)[i];
    }
    __sync_synchronize();
    heardIn += count * 4;
}

#ifdef SOUNDS /* what Sony's library sends the driver, and which sounds the game starts */
static void put(const char *s, unsigned long n);

int *__real_mixer_tick(const int *w, int count);
int *__wrap_mixer_tick(const int *w, int count)
{
#ifdef MOVIE /* if started at the movie, the game has not turned the sound up */
    static const int loud[4] = {0x28, 1, 0x3FFF, 0x3FFF};
    static int ticks;
    if (STAGE && ++ticks == 60) {
        __real_mixer_tick(loud, 1);
    }
#endif
    char s[100];
    int i;
    for (i = 0; i < count; i++, w += 4) {
        if (w[0] <= 4 || w[0] == 10 || w[0] == 0x20 || w[0] == 0x28 || w[0] == 0x3E || w[0] >= 0x46) {
            put(s, sprintf(s, "C %d %02x %x %x %x\n", kernelTicks, w[0], w[1], w[2], w[3]));
        }
    }
    return __real_mixer_tick(w - count * 4, count);
}

int __real_SgSePlay(int bank, int program, int tone);
int __wrap_SgSePlay(int bank, int program, int tone)
{
    char s[100];
    int n = __real_SgSePlay(bank, program, tone);
    put(s, sprintf(s, "PLAY %d bank %x %d:%d = %d\n", kernelTicks, bank, program, tone, n));
    return n;
}
#endif

static void flush(void)
{
    static s32 to = -1;
    u64 done;
    if (to < 0) {
        sysLv2FsOpen(SOUND, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &to, 0666, 0, 0);
    }
    while (heardOut != heardIn) {
        unsigned long at = heardOut % sizeof heard, n = heardIn - heardOut;
        n = n < sizeof heard - at ? n : sizeof heard - at;
        sysLv2FsWrite(to, heard + at, n, &done);
        heardOut += n;
    }
    while (saved != filled) {
        unsigned long at = saved % sizeof waiting, n = filled - saved;
        n = n < sizeof waiting - at ? n : sizeof waiting - at;
        sysLv2FsWrite(fd, waiting + at, n, &done);
        saved += n;
    }
    sysLv2FsFsync(fd);
}

static void put(const char *s, unsigned long n)
{
    static int taken; /* the list's thread writes too */
    unsigned long i;
    while (__sync_lock_test_and_set(&taken, 1)) {
        sysUsleep(20);
    }
    for (i = 0; i < n; i++) {
        waiting[(filled + i) % sizeof waiting] = s[i];
    }
    __sync_synchronize();
    filled += n;
    __sync_lock_release(&taken);
}

static void beep(int times)
{
    if (BEEP) {
        char s[40];
        lv2syscall3(392, 0x1004, times == 1 ? 4 : 7, times == 1 ? 6 : 0x36); /* sys_sm_ring_buzzer */
        put(s, sprintf(s, "beep: %x\n", (u32)p1));
    }
}

/* src/audio.c: of the 5.33 ms that 256 samples last */
static void sound(void)
{
    extern unsigned long audioSpent, audioMost, audioCount, audioLate;
    char s[120];
    put(s, sprintf(s, "\nsound: %.2f ms for 256 samples, at most %.2f; %lu times, %lu too late\n", ms(audioSpent) / (audioCount + !audioCount), ms(audioMost),
                   audioCount, audioLate));
}

static void end(const char *s)
{
    sound();
    beep(2);
    effectsEnd();
    put(s, strlen(s));
    sysUsleep(600000); /* the thread writes the rest */
    sysLv2FsClose(fd);
    sysProcessExit(0);
}

static void watch(void *arg)
{
    int i;
    for (i = 0; RECORD || i < LIMIT * 4; i++) {
        sysUsleep(250000);
        flush();
    }
    sound();
    put("\nSTOPPED: time is up\n", 21);
    flush();
    effectsEnd();
    sysProcessExit(0);
}

/* what the program prints goes to the log as well */
long __real_write(int to, const void *buf, unsigned long n);
long __wrap_write(int to, const void *buf, unsigned long n)
{
    static s32 first = -1;
    static int lines;
    u64 done;

    if (fd >= 0) {
        put(buf, n);
        if (!lines) {
            sysLv2FsOpen(LOG ".first", SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &first, 0666, 0, 0);
        }
        if (lines++ < 40 && first >= 0) { /* on the disc at once: the log is lost when the console freezes */
            sysLv2FsWrite(first, buf, n, &done);
            sysLv2FsFsync(first);
        }
    }
    return __real_write(to, buf, n);
}

/* the PS button's quit: end as above */
static void onSystem(u64 status, u64 parameter, void *data)
{
    if (status == SYSUTIL_EXIT_GAME) {
        end("\nDONE\n");
    }
}

s32 __real_sysUtilRegisterCallback(s32 slot, sysutilCallback cb, void *data);
s32 __wrap_sysUtilRegisterCallback(s32 slot, sysutilCallback cb, void *data) { return __real_sysUtilRegisterCallback(slot, onSystem, data); }

int __real_main(void);
int __wrap_main(void)
{
    sys_ppu_thread_t id;

    sysLv2FsOpen(LOG, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &fd, 0666, 0, 0);
    put("started\n", 8);
    sysThreadCreate(&id, watch, 0, 100, 0x4000, 0, "limit");
    kernelTimed = RECORD ? 2 : TIMED;
    padRecord = RECORD;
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

/* logs how long the game stood still for a read, not how long the disk took */
int __real_sceCdRead(int lsn, int sectors, void *buf, void *mode);
int __wrap_sceCdRead(int lsn, int sectors, void *buf, void *mode)
{
    unsigned long t = now();
    int r = __real_sceCdRead(lsn, sectors, buf, mode);
    reading += now() - t;
#ifdef WORK
    {
        char s[120];
        put(s, sprintf(s, "READ %d stage %d: %d sectors at %d in %.1f ms\n", lock_execIcoMisc, stage_no, sectors, lsn, ms(now() - t)));
    }
#endif
    return r;
}
int __wrap_sceCdReadIOPm(int lsn, int sectors, void *buf, void *mode) { return __wrap_sceCdRead(lsn, sectors, buf, mode); } /* music */

int __real_scePadRead(int port, int slot, void *data);
int __real_debug_TryToGetStartStage(void);
/* With MOVIE=N,...: what the TV gets in the Nth, ... half picture of a movie (1/60 s each), whole screen, for picture.py. */
#ifdef MOVIE
/* what keeps the player waiting: calls of over 20 ms, and how full its buffer of the file is, at its lowest in each 256 reads */
extern int sceCdStStat(void);
#define TIMES(type, name, args, given) \
    type __real_##name args; \
    type __wrap_##name args \
    { \
        unsigned long t = now(); \
        type r = __real_##name given; \
        char s[100]; \
        t = now() - t; \
        if (t > 20 * 79800) { \
            put(s, sprintf(s, "slow: " #name " %.0f ms at %d\n", ms(t), kernelTicks)); \
        } \
        return r; \
    }
TIMES(int, moviePicture, (u32 address, u32 after), (address, after))
TIMES(int, vdecGetPicture, (u32 handle, const void *format, void *to), (handle, format, to))
TIMES(int, vdecDecodeAu, (u32 handle, u32 mode, const void *unit), (handle, mode, unit))
int __real_sceCdStRead(int sectors, u32 to, int mode, u32 error);
int __wrap_sceCdStRead(int sectors, u32 to, int mode, u32 error)
{
    static int n, low = 9999;
    unsigned long t = now();
    int have = sceCdStStat(), r = __real_sceCdStRead(sectors, to, mode, error);
    char s[100];

    low = have < low ? have : low;
    t = now() - t;
    if (t > 20 * 79800 || ++n % 256 == 0) {
        put(s, sprintf(s, "file: %.0f ms, %d sectors ready, at least %d, at %d\n", ms(t), have, low, kernelTicks));
        low = 9999;
    }
    return r;
}

/* how long the RSX draws at each half picture: from when the TV has let go of the buffer. The last 8 are kept, as some still wait for the RSX. */
static int fields = -1; /* drawn so far; -1: not in movieField() */
static void movieStamp(int i)
{
    extern gcmContextData *rsx;

    rsxSetWaitForIdle(rsx);
    *rsx->current++ = 0x00041800; /* as in stamp() */
    *rsx->current++ = 0x01000000 | i * 16;
}

void __real_gcmSetWaitFlip(gcmContextData *context);
void __wrap_gcmSetWaitFlip(gcmContextData *context)
{
    __real_gcmSetWaitFlip(context);
    if (fields >= 0) {
        movieStamp(940 + fields % 8 * 2);
    }
}

extern void *screenTv(unsigned int *bytes);
void __real_movieField(int odd);
void __wrap_movieField(int odd)
{
    static const int wanted[] = {MOVIE};
    static int n;
    unsigned int bytes, i;
    char name[sizeof PICTURE + 12];
    s32 to;
    u64 done;

    extern gcmContextData *rsx;
    extern u32 screenSent;
    extern int movieDropped;
    static int drawn, counted;
    static float sum, most;
    u32 before = screenSent;
    char s[100];

    fields = drawn;
    __real_movieField(odd);
    fields = -1;
    if (screenSent != before) {
        movieStamp(941 + drawn % 8 * 2);
        rsxFlushBuffer(rsx);
        if (++drawn >= 8) {
            float t = (gcmGetTimeStamp(941 + drawn % 8 * 2) - gcmGetTimeStamp(940 + drawn % 8 * 2)) / 1e6f;
            sum += t;
            most = t > most ? t : most;
            counted++;
        }
    }
    if (n % 300 == 0) {
        put(s, sprintf(s, "field %d: %d dropped, RSX %.2f ms each, at most %.2f\n", n, movieDropped, counted ? sum / counted : 0, most));
        sum = most = counted = 0;
    }
    for (n++, i = 0; i < sizeof wanted / sizeof *wanted; i++) {
        if (wanted[i] == n) {
            void *p = screenTv(&bytes);
            sprintf(name, PICTURE ".tv", n);
            sysLv2FsOpen(name, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &to, 0666, 0, 0);
            sysLv2FsWrite(to, p, bytes, &done);
            sysLv2FsClose(to);
        }
    }
}
#endif

int __wrap_debug_TryToGetStartStage(void) { return STAGE ? STAGE : __real_debug_TryToGetStartStage(); }

static const int shots[] = {SHOT};
static int roomStart; /* with SCENES: the first frame of a scene in a room */
static int shotName(int frame) /* what SHOT calls it: the game frame; with SCENES scene * 1000000 + stage * 10000 + frames since then, as loading takes a little longer or shorter each time */
{
#ifdef SCENES
    extern int sceneNow(void);
    return sceneNow() * 1000000 + stage_no * 10000 + frame - roomStart;
#else
    return frame;
#endif
}

static char copy[PICTURE_W * PICTURE_H * 4]; /* files cannot go straight to or from the RSX's memory */

static void save(int asShown)
{
    char name[80];
    extern void *screenPicture(int asShown, unsigned int *bytes);
    unsigned int bytes;
    void *p = screenPicture(asShown, &bytes);
    s32 f;
    u64 n;

    sprintf(name, asShown ? PICTURE ".tv" : PICTURE, shotName(lock_execIcoMisc));
    sysLv2FsOpen(name, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &f, 0666, 0, 0);
    memcpy(copy, p, bytes);
    sysLv2FsWrite(f, copy, bytes, &n);
    sysLv2FsClose(f);
}

/* the RSX writes the time when it gets here */
static void stamp(int i)
{
    extern gcmContextData *rsx;
    extern void screenRoom(void);
    if (rsx && (RECORD || PART)) {
        screenRoom();
        rsxSetWaitForIdle(rsx);
        *rsx->current++ = 0x00041800; /* PSL1GHT's rsxSetTimeStamp() is wrong */
        *rsx->current++ = 0x01000000 | i * 16;
    }
}

/* the finished picture of a frame, before it is shrunk for the TV and after */
void __real_screenShrink(int red, int green, int blue);
void __wrap_screenShrink(int red, int green, int blue)
{
    int i, shot = wanted;

    if (SKIPPED) {
        return;
    }
    sceGsSyncPath(0, 0);
    wanted = 0;
    for (i = 0; i < sizeof shots / sizeof *shots; i++) {
        shot |= shotName(lock_execIcoMisc) == shots[i];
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
    stamp(8);
    __real_screenShrink(red, green, blue);
    stamp(9);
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

/* the RSX's time for each frame's list */
static int lists, listFrame; /* begun so far; the game frame of the last */
extern int sceGsSyncPath(int mode, int timeout); /* 0: waits until the last one is done */
extern struct Work { unsigned long wait, textureTime, modelTime; u32 textures, bytes, thrown, models; } gsWork; /* gs.c */
static struct Work work[4];
static unsigned long built[4];
int __real_sceDmaSend(void *channel, void *list);
int __wrap_sceDmaSend(void *channel, void *list)
{
    extern gcmContextData *rsx;

    if (SKIPPED) {
        return 0;
    }
    if (rsx && (u32)(u64)list >= 16) {
        sceGsSyncPath(0, 0);
        lists += RECORD || PART;
        listFrame = lock_execIcoMisc;
    }
    return __real_sceDmaSend(channel, list);
}

/* with SHOT: the drawing list of those frames, each piece's two words and data in the order they are read, for tools/ps2_record/lists.py */
static void saveList(u32 at)
{
    char name[80];
    u32 back[2];
    s32 f;
    u64 done;
    int depth = 0, more = 1, pieces = 0;

    sprintf(name, "/dev_hdd0/tmp/ico_list.%d.raw", shotName(listFrame));
    sysLv2FsOpen(name, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &f, 0666, 0, 0);
    while (more && pieces++ < 100000) {
        const u32 *tag = (u32 *)(u64)at;
        u32 n = tag[0] & 0xFFFF, kind = tag[0] >> 28 & 7, address = tag[1] & 0x7FFFFFFF, data = at + 16, next = data + 16 * n;

        if (kind == 0 || kind == 3 || kind == 4) {
            data = address, next = at + 16;
        } else if (kind == 2) {
            next = address;
        } else if (kind == 5 && address >= 16) { /* else a program of the vector unit, see gs.c */
            back[depth++ & 1] = next, next = address;
        }
        more = kind && kind != 7;
        if (kind == 6 && (more = depth > 0)) {
            next = back[--depth & 1];
        }
        sysLv2FsWrite(f, tag + 2, 8, &done);
        sysLv2FsWrite(f, (void *)(u64)data, 16 * n, &done);
        at = next;
    }
    sysLv2FsClose(f);
}

/* on the thread for it */
void __real_gsList(u32 list);
void __wrap_gsList(u32 list)
{
    extern gcmContextData *rsx;
    int i, mine = RECORD || PART, n = (lists - 1) & 3;

    for (i = 0; i < sizeof shots / sizeof *shots; i++) {
        if (shotName(listFrame) == shots[i]) {
            saveList(list);
        }
    }
#ifdef ROOMS
    if (mine) { /* the last of each PART frames once in each way (see gs.c), then as always */
        extern int rooms, roomsModels, roomsVertices;
        extern void screenWait(void);
        enum { WAYS = ROOMS > 1 ? ROOMS : 7 };
        static float built[WAYS];
        extern void screenAgain(void);
        static int frame, stage;
        char s[400];

        if (frame) {
            int n = sprintf(s, "ROOMS %d stage %d:", frame, stage);
            for (i = 0; i < WAYS; i++) {
                n += sprintf(s + n, " %.2f %u", (gcmGetTimeStamp(921 + 2 * i) - gcmGetTimeStamp(920 + 2 * i)) / 1e6,
                             gcmGetReportDataAddress(921 + 2 * i)->value - gcmGetReportDataAddress(920 + 2 * i)->value);
            }
            n += sprintf(s + n, " | PPU %.2f %.2f %.2f, %d models %d vertices", built[1], built[2], built[WAYS - 1], roomsModels, roomsVertices);
            put(s, n + sprintf(s + n, "\n"));
            frame = 0;
        }
        if (listFrame % 80 == PART - 1) {
            frame = listFrame, stage = stage_no;
            rsxSetZPixelCountEnable(rsx, 1);
            *rsx->current++ = 0x000417C8; /* the pixel counter from 0: it stops at 2^32 */
            *rsx->current++ = 1;
            for (i = 0; i < WAYS; i++) {
                unsigned long t;
                rooms = (i + 1) % WAYS; /* the last one as always */
                if (i) {
                    screenAgain();
                }
                screenWait();
                roomsModels = roomsVertices = 0;
                stamp(920 + 2 * i);
                t = now();
                __real_gsList(list);
                built[i] = ms(now() - t);
                stamp(921 + 2 * i);
                rsxFlushBuffer(rsx);
            }
            return;
        }
    }
#endif
#ifdef EFFECTS_ALL
    extern int effectsMode;
    effectsMode = listFrame / 80 % 3;
#endif
#ifdef WORK
    { /* each draw's time, for the frames WORK to WORK + 7 and the group 640 later */
        extern int rooms;
#ifdef SCENES /* as SHOT names them, 24 in a row */
        rooms = shotName(listFrame) >= WORK && shotName(listFrame) < WORK + 24;
#else
        rooms = listFrame >= WORK && (listFrame - WORK) % 664 < 8;
#endif
    }
#endif
    for (i = 0; i < 2; i++) {
        if (i) {
            built[n] = now();
            __real_gsList(list);
            built[n] = now() - built[n];
            work[n] = gsWork;
        }
        if (mine) {
            stamp(n * 2 + i);
            if (i) { /* else it waits for the PPU's next commands */
                rsxFlushBuffer(rsx);
            }
        }
    }
}

int __real_sceGsSwapDBuff(void *db, int id);
int __wrap_sceGsSwapDBuff(void *db, int id)
{
    extern gcmContextData *rsx;
    if (rsx && SKIPPED) {
        sysUtilCheckCallback();
        return 0;
    }
    return __real_sceGsSwapDBuff(db, id);
}

#ifdef SCENES
/* without TIMED: as many pictures as the PS3 can make. The TV changes to each at once (they tear), and the game's waiting for the list does not count as its work. */
void __real_gcmSetFlipMode(const u32 mode);
void __wrap_gcmSetFlipMode(const u32 mode) { __real_gcmSetFlipMode(TIMED ? mode : GCM_FLIP_HSYNC); }
int __real_sceGsSyncPath(int mode, int timeout);
int __wrap_sceGsSyncPath(int mode, int timeout)
{
    extern long kernelWaited;
    unsigned long t = now();
    int r = __real_sceGsSyncPath(mode, timeout);
    if (!TIMED) {
        kernelWaited += now() - t;
    }
    return r;
}

#include "scenes.c"
int sceneNow(void) { return step == 3 ? scene + 1 : 0; }
#endif

#ifdef PROFILE
/* Which of the game's functions is running: they are compiled to say so when they begin and when they are back in their caller (console.sh), and a thread
 * looks 5000 times a second. One file for each scene, for profile.py;
 * with PROFILE=ROOM only that room, a file for each 300 frames (scene * 100 + which) of its last visit. The small functions that are called most look slower than they are. */
static volatile u32 running; /* a function, or a place in the caller */
static u32 seen[0x400000 / 4]; /* how often, by address; the first: elsewhere, so the array is too small */
static u64 game; /* the game's thread, by its r13 (thread-local data); the drawing list, sound and others do not count */
#define THREAD ({ u64 r; __asm__("mr %0,13" : "=r"(r)); r; })
void __cyg_profile_func_enter(void *function, void *from) { if (THREAD == game) running = (u32)(u64)function; }
void __cyg_profile_func_exit(void *function, void *from) { if (THREAD == game) running = (u32)(u64)from; }

/* only for a part of Texture.c that never runs, and is kept because it says so too */
void sceGsSetDefLoadImage(void) {}
void sceGsExecLoadImage(void) {}

static void look(void *unused)
{
    for (;;) {
        u32 at = running;
        if (step == 3 && current_layout_id == 55) {
            seen[at < sizeof seen ? at / 4 : 0]++;
        }
        sysUsleep(200);
    }
}

static void profile(void)
{
    static int last, frames;
    static sys_ppu_thread_t id;
    int now = sceneNow();
#if PROFILE > 1
    frames = now && current_layout_id == 55 && stage_no == PROFILE ? frames + 1 : 0;
    now = frames ? now * 100 + frames / 300 : 0;
#endif
    if (!id) {
        game = THREAD;
        sysThreadCreate(&id, look, 0, 50, 0x4000, 0, "look");
    }
    if (last && last != now) {
        char name[80];
        s32 f;
        u64 n;
        sprintf(name, "/dev_hdd0/tmp/ico_profile.%d.raw", last);
        sysLv2FsOpen(name, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &f, 0666, 0, 0);
        sysLv2FsWrite(f, seen, sizeof seen, &n);
        sysLv2FsClose(f);
    }
    if (last != now) {
        memset(seen, 0, sizeof seen);
    }
    last = now;
}
#endif

/* the frame that just ended, with what it read from the controller */
static void state(void *data)
{
    static unsigned char d[8] = {0, 0, 255, 255, 128, 128, 128, 128};
    char s[500];
    int n = sprintf(s, "%d %d %d %d %08x", lock_execIcoMisc - 1, kernelTicks, stage_no, current_layout_id, randNext);

    n += place(s + n, boyGObj);
    n += place(s + n, girlGObj);
    n += sprintf(s + n, " | %04x %d %d %d %d", (d[2] << 8 | d[3]) ^ 0xFFFF, d[6], d[7], d[4], d[5]);
    if (PART && !SKIPPED && lists > 3) {
        n += sprintf(s + n, " | %.2f %.2f", (gcmGetTimeStamp((lists - 3) % 4 * 2 + 1) - gcmGetTimeStamp((lists - 3) % 4 * 2)) / 1e6,
                     (gcmGetTimeStamp(9) - gcmGetTimeStamp(8)) / 1e6);
        {
            extern int effectsMode, effectsTrips, effectsSprites;
            extern float effectsTime, effectsWorked;
            n += sprintf(s + n, " %d %d %d %.3f %.3f", effectsMode, effectsTrips, effectsSprites, effectsTime, effectsWorked);
        }
    }
#ifdef WORK /* what the PPU did for the same list */
    if (PART && !SKIPPED && lists > 3) {
        static unsigned long before;
        struct Work *w = &work[(lists - 3) % 4];
        unsigned long t = now();
        n += sprintf(s + n, " | frame %.1f list %.1f wait %.1f textures %u %uk %.1f thrown %u models %u %.1f", ms(t - before), ms(built[(lists - 3) % 4]), ms(w->wait), w->textures,
                     w->bytes >> 10, ms(w->textureTime), w->thrown, w->models, ms(w->modelTime));
        before = t;
        {
            extern int discLoads;
            static int loads;
            if (loads != discLoads) {
                n += sprintf(s + n, " LOADED");
                loads = discLoads;
            }
        }
    }
#endif
#ifdef SCENES /* the frame's milliseconds, and those without waiting for the screen */
    {
        extern long kernelWaited;
        static unsigned long before;
        static long waited;
        unsigned long t = now();
        n += sprintf(s + n, " | busy %.1f %.1f", ms(t - before), ms(t - before) - ms(kernelWaited - waited));
        before = t, waited = kernelWaited;
    }
#endif
    if (RECORD) {
        extern long kernelWaited;
        static unsigned long before;
        static long waited;
        static int held;
        unsigned long t = now();
        int both = !(d[2] & 6); /* L3 and R3 */

        n += sprintf(s + n, " | %.1f %.1f %.1f", ms(t - (before ? before : t)), ms(t - (before ? before : t)) - ms(kernelWaited - waited),
                     lists > 3 ? (gcmGetTimeStamp((lists - 3) % 4 * 2 + 1) - gcmGetTimeStamp((lists - 3) % 4 * 2)) / 1e6 : 0);
        before = t, waited = kernelWaited;
        held = both ? held + 1 : 0;
        if (held == 1) {
            wanted = 1;
            n += sprintf(s + n, "\nMARK %d", lock_execIcoMisc);
        } else if (held == 90) {
            put(s, n);
            end("\nDONE\n");
        }
    }
    put(s, n + sprintf(s + n, "\n"));
#ifdef SCENES
    memcpy(data, "\0\x73\xFF\xFF\x80\x80\x80\x80", 8); /* stays so when the controller has switched itself off */
#endif
    __real_scePadRead(0, 0, data);
#ifdef SCENES
    scenesFrame(data);
#ifdef PROFILE
    profile();
#endif
    {
        static int last;
        int now = step == 3 && current_layout_id == 55 ? scene * 100 + stage_no : last;
        if (now != last) {
            roomStart = lock_execIcoMisc;
            last = now;
        }
    }
#endif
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
        if (!reads && stage < 0) {
            beep(1);
            stage = 0;
        }
        if (t - frame > slowest) {
            slowest = t - frame;
        }
        frame = t;
        reads++;
        if (!STATE && !RECORD && (stage != stage_no || layout != current_layout_id || reads == EVERY)) {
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
        if (STATE || RECORD) {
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
