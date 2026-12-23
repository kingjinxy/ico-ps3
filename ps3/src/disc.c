/*
 * The disc: the sceCd* calls, reading the user's own disc files copied to the PS3's hard disk, in DISC with the same folders
 * and names as on the disc (only DFDATAS/DATA.DF is needed).
 *
 * A read is finished when the next screen starts, not earlier: during a load the game counts on other threads getting their
 * turn (its main loop drops the old stage's objects from its lists).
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
extern void *memalign(unsigned long align, unsigned long size);
extern void free(void *p);

extern void debug_assertMessage(const char *file, int line, const char *mes);

/* a sector number is the file's place in this table and the sector in the file, so each can have 2 GB */
enum { FILES = 16, SHIFT = 20 };
static struct {
    char name[64];
    int fd;
} files[FILES];

/* the part of the directory record every caller has room for */
struct sceCdlFILE {
    unsigned int lsn, size;
};

static int error, streamLsn, streamSectors, readTick = -1; /* the screen the last read started in */

int sceCdInit(int mode) { return 1; }
int sceCdMmode(int media) { return 1; }
int sceCdDiskReady(int mode) { return 2; }  /* ready */
int sceCdGetDiskType(void) { return 20; }   /* a PlayStation 2 DVD */
int sceCdStatus(void) { return 10; }        /* waiting */
int sceCdBreak(void) { return readTick = -1, 1; }
int sceCdGetError(void) { return error; }

/* 1: still reading; mode 0 waits for the end */
int sceCdSync(int mode)
{
    while (mode == 0 && readTick == kernelTicks) {
        kernelIdle();
    }
    return readTick == kernelTicks;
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
        strcpy(files[i].name, name);
    }
    fp->lsn = i << SHIFT;
    fp->size = lseek(files[i].fd, 0, 2);
    return 1;
}

int sceCdRead(int lsn, int sectors, void *buf, CdRMode *mode)
{
    int fd = files[lsn >> SHIFT].fd;
    long size = sectors * 2048L, done = 0, n;

    lseek(fd, (lsn & ((1 << SHIFT) - 1)) * 2048L, 0);
    while (done < size && (n = read(fd, (char *)buf + done, size - done)) > 0) {
        done += n;
    }
    memset((char *)buf + done, 0, size - done); /* the end of the file, inside its last sector */
    error = size - done >= 2048 ? 0x30 : 0;     /* read error */
    readTick = kernelTicks;
    return 1;
}

/* sound memory is ordinary memory here */
int sceCdReadIOPm(int lsn, int sectors, void *buf, CdRMode *mode) { return sceCdRead(lsn, sectors, buf, mode); }
int sceSifAllocIopHeap(int size) { return (int)memalign(64, size); }
int sceSifFreeIopHeap(int addr) { return free((void *)addr), 0; }
int sceSifSetDma(sceSifDmaData *d, int n)
{
    while (n--) {
        memcpy((void *)d->dest, (void *)d->src, d->size);
        d++;
    }
    return 1;
}

/* streaming, for movies: the buffer is always full */
int sceCdStInit(int bufmax, int bankmax, void *buf) { return streamSectors = bufmax; }
int sceCdStStart(int lsn, CdRMode *mode) { return streamLsn = lsn, 1; }
int sceCdStStop(void) { return 1; }
int sceCdStStat(void) { return streamSectors; }
int sceCdStRead(int sectors, void *buf, int mode, int *err)
{
    sceCdRead(streamLsn, sectors, buf, 0);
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
