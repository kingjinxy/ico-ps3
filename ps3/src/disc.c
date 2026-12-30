/*
 * The disc: the sceCd* calls, reading the user's own disc files copied to the PS3's hard disk, in DISC with the same folders
 * and names as on the disc (only DFDATAS/DATA.DF is needed).
 *
 * A read is finished when the next screen starts, not earlier: during a load the game counts on other threads getting their
 * turn (its main loop drops the old stage's objects from its lists).
 *
 * The system reads in the background, as the PS2's second processor did; a read is finished with the first screen after that. Small ones too (a piece
 * of music every 2.5 seconds, the next stage's streams): most take under 1 ms, but some 20 to 200, and the game must not stand still for those.
 * Only in runs that must repeat exactly (kernelTimed is not 1) the game waits for the small ones.
 *
 * Different from the PS2: that is faster than its disc, and the disc is always there: no open tray, no read retries.
 */
#include <string.h>
#include <time.h>
#include <libcdvd.h>
#include <sifrpc.h>
#include "kernel.h"

#define DISC "/dev_hdd0/ico/"

extern int open(const char *path, int flags, ...);
extern long read(int fd, void *buf, unsigned long n);
extern long lseek(int fd, long pos, int from);

extern int usleep(unsigned int us);
extern long write(int fd, const void *buf, unsigned long n);

/* the system's file functions (PSL1GHT's lv2/sysfs.h, whose names clash with the PS2's) */
typedef struct {
    int fd;
    unsigned long offset;
    unsigned int buffer;
    unsigned long size, data;
} Request;
extern int sysModuleLoad(int id); /* 14: files */
extern int sysFsOpen(const char *path, int flags, int *fd, const void *arg, unsigned long size);
extern int sysFsAioInit(const char *path);
extern int sysFsAioRead(Request *request, int *id, void (*done)(Request *, int error, int id, unsigned long size));

extern void debug_assertMessage(const char *file, int line, const char *mes);

/* a sector number is the file's place in this table and the sector in the file, so each can have 2 GB */
enum { FILES = 16, SHIFT = 20 };
static struct {
    char name[64];
    int fd, system; /* the system's own number for the same file, for reads in the background; -1: none */
} files[FILES];

/* the part of the directory record every caller has room for */
struct sceCdlFILE {
    unsigned int lsn, size;
};

enum { LARGE = 512 }; /* sectors: 1 MB */
static Request request;
static int loading; /* in the background */
static volatile int loaded; /* -1: not yet, else how much */
int discLoads; /* for tests/console.c */

extern int kernelTimed;
static int error, streamLsn, streamSectors, readTick = -1; /* the screen the last read started in */

int sceCdInit(int mode) { return 1; }
int sceCdMmode(int media) { return 1; }
int sceCdDiskReady(int mode) { return 2; }  /* ready */
int sceCdGetDiskType(void) { return 20; }   /* a PlayStation 2 DVD */
int sceCdStatus(void) { return 10; }        /* waiting */
int sceCdGetError(void) { return error; }

/* called by the system, on a thread of its own */
static void onLoaded(Request *r, int result, int id, unsigned long size)
{
    __asm__ volatile("sync");
    loaded = result ? 0 : (int)size;
}

/* 1: the read in the background still goes on */
static int busy(void)
{
    if (loading && loaded >= 0) {
        __asm__ volatile("sync");
        memset((char *)(unsigned long)request.buffer + loaded, 0, request.size - loaded); /* the end of the file, inside its last sector */
        error = request.size - loaded >= 2048 ? 0x30 : 0; /* read error */
        loading = 0;
        discLoads++;
    }
    return loading;
}

/* the system may still write to the buffer, so nothing else before it is done */
static void finish(void)
{
    while (busy()) {
        usleep(1000);
    }
}

int sceCdBreak(void) { return finish(), readTick = -1, 1; }

/* 1: still reading; mode 0 waits for the end */
int sceCdSync(int mode)
{
    while (mode == 0 && (busy() || readTick == kernelTicks)) {
        kernelIdle();
    }
    return busy() || readTick == kernelTicks;
}

/* 1: the system reads it in the background; 0: it cannot */
static int load(int file, long offset, long size, void *buf)
{
    int id;

    if (files[file].system < 0) {
        return 0;
    }
    request = (Request){files[file].system, offset, (unsigned int)(unsigned long)buf, size, 0};
    loaded = -1;
    loading = 1;
    if (sysFsAioRead(&request, &id, onLoaded)) {
        loading = 0;
    }
    return loading;
}

/* 1: the system's file functions can be used; calling one before its module is loaded stops the program */
static int ready(void)
{
    static int state;

    if (!state) {
        state = sysModuleLoad(14) || sysFsAioInit("/dev_hdd0") ? -1 : 1;
    }
    return state > 0;
}

int sceCdSearchFile(struct sceCdlFILE *fp, const char *name)
{
    char path[sizeof DISC + sizeof files[0].name] = DISC, *p;
    int i;

    for (i = 0; i < FILES && files[i].name[0]; i++) {
        if (!strcmp(files[i].name, name)) {
            break;
        }
    }
    if (i == FILES || strlen(name) >= sizeof files[0].name) {
        debug_assertMessage(__FILE__, __LINE__, name);
    }
    if (!files[i].name[0]) {
        strcpy(path + strlen(path), name + 1); /* \DFDATAS\DATA.DF;1 */
        for (p = path; *p && *p != ';'; p++) {
            if (*p == '\\') {
                *p = '/';
            }
        }
        *p = 0;
        files[i].fd = open(path, 0);
        if (files[i].fd < 0) {
            debug_assertMessage(__FILE__, __LINE__, path); /* so far every file the game asks for should be there */
            return 0;
        }
        if (!ready() || sysFsOpen(path, 0, &files[i].system, 0, 0)) {
            files[i].system = -1;
        }
        strcpy(files[i].name, name);
    }
    fp->lsn = i << SHIFT;
    fp->size = lseek(files[i].fd, 0, 2);
    return 1;
}

int sceCdRead(int lsn, int sectors, void *buf, CdRMode *mode)
{
    int fd = files[lsn >> SHIFT].fd;
    long size = sectors * 2048L, offset = (lsn & ((1 << SHIFT) - 1)) * 2048L, done = 0, n;

    finish();
    if (sectors >= LARGE || kernelTimed == 1) {
        if (load(lsn >> SHIFT, offset, size, buf)) {
            readTick = kernelTicks;
            return 1;
        }
        write(1, "disc: no reading in the background\n", 35);
    }
    lseek(fd, offset, 0);
    while (done < size && (n = read(fd, (char *)buf + done, size - done)) > 0) {
        done += n;
    }
    memset((char *)buf + done, 0, size - done); /* the end of the file, inside its last sector */
    error = size - done >= 2048 ? 0x30 : 0;     /* read error */
    readTick = kernelTicks;
    return 1;
}

/* The PS2's second processor has 2 MB of its own. Together here as well: the sound driver gets only 24 bits of an address. */
char iopMemory[0x200000] __attribute__((aligned(64)));
static struct {
    int at, size;
} iopBlock[16];

int sceSifAllocIopHeap(int size)
{
    int at = 0, i, place = -1;

    size = (size + 63) & ~63;
    for (i = 0; i < 16; i++) {
        if (iopBlock[i].size == 0) {
            place = i;
        } else if (at < iopBlock[i].at + iopBlock[i].size && iopBlock[i].at < at + size) {
            at = iopBlock[i].at + iopBlock[i].size;
            i = -1; /* from the start: the blocks are in no order */
        }
    }
    if (size <= 0 || place < 0 || at + size > (int)sizeof iopMemory) {
        return 0;
    }
    iopBlock[place].at = at;
    iopBlock[place].size = size;
    return (int)iopMemory + at;
}

int sceSifFreeIopHeap(int address)
{
    int i;

    for (i = 0; i < 16; i++) {
        if (iopBlock[i].size != 0 && iopBlock[i].at == address - (int)iopMemory) {
            iopBlock[i].size = 0;
            return 0;
        }
    }
    return -1;
}

int sceCdReadIOPm(int lsn, int sectors, void *buf, CdRMode *mode) { return sceCdRead(lsn, sectors, buf, mode); }
int sceSifSetDma(sceSifDmaData *d, int n)
{
    while (n--) {
        memcpy((void *)d->dest, (void *)d->src, d->size);
        d++;
    }
    return 1;
}

/*
 * Streaming. With a small buffer (packed stage files) each read is done at once, and the buffer counts as full. A movie's large one is read ahead by
 * the system in the background, a quarter at a time, so that a slow moment of the disk does not hold up the player.
 */
enum { QUARTERS = 4 };
static char *ring;               /* 0: a small buffer */
static Request ahead;
static volatile int aheadBusy, aheadError;
static volatile unsigned ringIn; /* sectors read into the ring so far; streamAt: taken out of it */
static unsigned streamAt;

static void onAhead(Request *r, int result, int id, unsigned long size)
{
    aheadError |= result;
    __asm__ volatile("sync");
    ringIn += streamSectors / QUARTERS;
    aheadBusy = 0;
}

/* reads the next quarter if there is room */
static void readAhead(void)
{
    int n = streamSectors / QUARTERS, id;

    if (!aheadBusy && ringIn - streamAt <= streamSectors - n) {
        int from = streamLsn + ringIn;

        aheadBusy = 1;
        ahead = (Request){files[from >> SHIFT].system, (from & ((1 << SHIFT) - 1)) * 2048L,
                          (unsigned int)(unsigned long)(ring + ringIn % streamSectors * 2048L), n * 2048L, 0};
        if (sysFsAioRead(&ahead, &id, onAhead)) {
            debug_assertMessage(__FILE__, __LINE__, "reading a movie");
        }
    }
}

int sceCdStInit(int bufmax, int bankmax, void *buf)
{
    ring = bufmax >= LARGE ? buf : 0;
    return streamSectors = bufmax;
}

int sceCdStStop(void)
{
    while (aheadBusy) { /* it still writes to the buffer */
        usleep(1000);
    }
    ring = 0;
    return 1;
}

/* returns when the first part is there: without that the player would pause at once */
int sceCdStStart(int lsn, CdRMode *mode)
{
    streamLsn = lsn;
    streamAt = ringIn = aheadError = 0;
    if (ring) {
        readAhead();
        while (aheadBusy) {
            usleep(1000);
        }
        readAhead();
    }
    return 1;
}

int sceCdStStat(void)
{
    if (ring) {
        readAhead();
        return ringIn - streamAt;
    }
    return streamSectors;
}

int sceCdStRead(int sectors, void *buf, int mode, int *err)
{
    if (ring) {
        int done, n;

        for (done = 0; done < sectors; done += n) {
            readAhead();
            n = ringIn - streamAt;
            if (n == 0) {
                usleep(500);
                kernelPoll();
                continue;
            }
            __asm__ volatile("sync");
            n = n < sectors - done ? n : sectors - done;
            n = n < streamSectors - (int)(streamAt % streamSectors) ? n : streamSectors - (int)(streamAt % streamSectors);
            memcpy((char *)buf + done * 2048L, ring + streamAt % streamSectors * 2048L, n * 2048L);
            streamAt += n;
        }
        *err = aheadError ? 0x30 : 0;
        return sectors;
    }
    sceCdRead(streamLsn, sectors, buf, 0);
    finish();
    streamLsn += sectors;
    *err = error;
    return sectors;
}

/* the PS2's clock: Japanese time, each number in BCD */
struct sceCdCLOCK {
    unsigned char stat, second, minute, hour, pad, day, month, year;
};

static int bcd(int n) { return n / 10 * 16 + n % 10; }

int sceCdReadClock(struct sceCdCLOCK *clock)
{
    time_t now = time(0) + 9 * 3600;
    struct tm *t = gmtime(&now);
    struct sceCdCLOCK c = {0, bcd(t->tm_sec), bcd(t->tm_min), bcd(t->tm_hour), 0, bcd(t->tm_mday), bcd(t->tm_mon + 1),
                           bcd(t->tm_year % 100)};
    *clock = c;
    return 1;
}
