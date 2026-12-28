/*
 * Sony's movie library (libmpeg) on the PS3's own MPEG-2 decoder. The game's player (ico2/ito/mpeg) stays as it is: its buffers, timing, pausing.
 * Its pictures here are Y, U and V one after the other, not the PS2's RGB: screen.c makes the colours.
 *
 * Different from the PS2: no time stamps, which the game's player never looks at; the decoder's pictures are not the same to the last bit
 * (docs/movies.md).
 *
 * This file is built with the PS3 library's own headers and 8-byte pointers, not the game's (see the Makefile): pass numbers and addresses only.
 */
#include <stdio.h>
#include <string.h>
#include <ppu-asm.h>
#include <codec/vdec.h>
#include <sys/memory.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sysmodule/sysmodule.h>

#define CHECK(x) do { int e = (x); if (e) stop(#x, e); } while (0)
#define AT(address) ((void *)(u64)(u32)(address))
enum { UNITS = 4, UNIT = 256 << 10 }; /* pictures handed over at once; the largest one: 224 KB at this level of MPEG-2 */

typedef struct {
    s32 width, height, count;
} Movie; /* the start of the game's sceMpeg */

/* the game's functions, by the address of their descriptor */
typedef s32 (*Call)(u32 movie, u32 info, u32 data);
static struct {
    u32 function, data;
} nodata, stream[2]; /* video, sound */

/* the PS2's data transfer to its decoder: the player's list of 2048-byte sectors (eeregs.h) */
extern volatile u32 eeMovie[4];
enum { CHCR, MADR, TADR };

extern void debug_assertMessage(const char *file, int line, const char *mes);

static u32 memory, memorySize, handle;
static u8 *units;
static u32 sent, taken, size, last;       /* size, last: of the picture being cut out */
static int slices, ready, over, ended, finished; /* ready: that picture is whole; over: no more; ended: the decoder knows; finished: all pictures taken */
static volatile u32 unitsDone, picturesOut, sequenceDone, failed;

static void stop(const char *what, int error)
{
    char s[200];

    snprintf(s, sizeof s, "%s: %08x", what, error);
    debug_assertMessage("movie.c", 0, s);
    sysProcessExit(1);
}

/* called on the decoder's own thread */
static u32 onDecoder(u32 h, u32 type, u32 data, u32 arg)
{
    if (type == VDEC_CALLBACK_AUDONE) {
        __sync_fetch_and_add(&unitsDone, 1);
    } else if (type == VDEC_CALLBACK_PICOUT) {
        __sync_fetch_and_add(&picturesOut, 1);
    } else if (type == VDEC_CALLBACK_SEQDONE) {
        sequenceDone = 1;
    } else {
        failed = data ? data : 1;
    }
    return 0;
}

void sceMpegInit(void) {}

int sceMpegCreate(Movie *m, void *buffer, int bytes)
{
    vdecType type = {VDEC_CODEC_TYPE_MPEG2, VDEC_MPEG2_MP_ML};
    vdecAttr attr;
    vdecConfig config;
    vdecClosure closure = {(u32)__get_opd32(onDecoder), 0};
    static int loaded;

    if (!loaded++) {
        CHECK(sysModuleLoad(SYSMODULE_VDEC_MPEG2));
    }
    CHECK(vdecQueryAttr(&type, &attr));
    memorySize = (attr.mem_size + UNITS * UNIT + 0xFFFFF) & ~0xFFFFF;
    CHECK(sysMemoryAllocate(memorySize, SYS_MEMORY_PAGE_SIZE_1M, &memory));
    units = AT(memory + memorySize - UNITS * UNIT);
    config.mem_addr = memory;
    config.mem_size = attr.mem_size;
    config.ppu_thread_prio = 900;
    config.ppu_thread_stack_size = 0x4000;
    config.spu_thread_prio = 90;
    config.num_spus = 1;
    CHECK(vdecOpen(&type, &config, &closure, &handle));
    CHECK(vdecStartSequence(handle));
    sent = taken = size = unitsDone = picturesOut = sequenceDone = failed = 0;
    slices = ready = over = ended = finished = 0;
    last = 0xFFFFFFFF;
    m->count = -1;
    return 1;
}

int sceMpegDelete(Movie *m)
{
    vdecPictureFormat format = {VDEC_PICFMT_YUV420P, VDEC_COLOR_MATRIX_BT601, 0};
    int tries;

    if (!handle) {
        return 1;
    }
    if (!ended) {
        CHECK(vdecEndSequence(handle));
    }
    for (tries = 0; (!sequenceDone || taken < picturesOut) && tries < 10000; tries++) { /* 2 seconds */
        if (taken < picturesOut) {
            CHECK(vdecGetPicture(handle, &format, NULL)); /* thrown away */
            taken++;
        } else {
            sysUsleep(200);
        }
    }
    CHECK(vdecClose(handle));
    CHECK(sysMemoryFree(memory));
    handle = 0;
    return 1;
}

void sceMpegReset(Movie *m) {} /* the game does it only before sceMpegDelete */

u32 sceMpegAddCallback(Movie *m, int type, u32 function, u32 data)
{
    if (type == 1) {
        nodata.function = function;
        nodata.data = data;
    }
    return 0;
}

int sceMpegAddStrCallback(Movie *m, int type, int channel, u32 function, u32 data)
{
    stream[type == 2].function = function; /* 0: video, 2: sound */
    stream[type == 2].data = data;
    return 1;
}

int sceMpegIsEnd(Movie *m) { return finished; }
int sceMpegIsRefBuffEmpty(Movie *m) { return finished; }

/* The file's packets, in a ring: hands each to the player's function for its kind. Returns how many bytes it is done with: whole packets, up to the
 * first that the player has no room for. */
int sceMpegDemuxPssRing(Movie *m, const u8 *data, int bytes, u32 ringAt, int ringSize)
{
    const u8 *ring = AT(ringAt);
    u32 from = data - ring;
    int done = 0;
#define BYTE(i) ring[(from + done + (i)) % ringSize]

    for (;;) {
        int left = bytes - done, kind, n;

        if (left < 4) {
            return done;
        }
        kind = BYTE(3);
        if (BYTE(0) || BYTE(1) || BYTE(2) != 1) {
            done++; /* between packets */
            continue;
        }
        if (kind == 0xB9) { /* the end */
            done += 4;
            continue;
        }
        if (left < 14) {
            return done;
        }
        n = kind == 0xBA ? 14 + (BYTE(13) & 7) : 6 + (BYTE(4) << 8 | BYTE(5));
        if (left < n) {
            return done;
        }
        if (kind == 0xE0 || kind == 0xBD) {
            /* the game's record: type, the bytes' address and number, two time stamps (none) */
            s32 info[8] = {kind == 0xBD ? 2 : 0, 0, 0, 0, -1, -1, -1, -1};
            int head = 9 + BYTE(8), i = kind == 0xBD;
            u32 descriptor = stream[i].function;

            info[2] = ringAt + (from + done + head) % ringSize;
            info[3] = n - head;
            if (n > head && descriptor && !((Call)AT(descriptor))((u32)(u64)m, (u32)(u64)info, stream[i].data)) {
                return done;
            }
        }
        done += n;
    }
}

/* the player's next sector, as the PS2's hardware goes through its list; 0: none yet */
static const u8 *sector(void)
{
    while (eeMovie[CHCR] & 0x100) {
        const u32 *tag = AT(eeMovie[TADR]); /* what it is, and an address */
        int id = tag[0] >> 28 & 7;

        if (id == 2) { /* the list goes on elsewhere */
            eeMovie[TADR] = tag[1];
            continue;
        }
        if (id == 0) { /* the last so far */
            eeMovie[CHCR] &= ~0x100;
        }
        eeMovie[TADR] += 16;
        eeMovie[MADR] = tag[1] + 2048;
        return AT(tag[1]);
    }
    return 0;
}

/* Goes on cutting out the next picture, with the headers before it. 0: the data ran out. Only when its buffer is free: the decoder reads there. */
static int cut(void)
{
    static const u8 *in;
    static int inLeft;
    u8 *to = units + sent % UNITS * UNIT;

    if (sent == 0 && size == 0) {
        inLeft = 0;
    } else if (size == 0 && !over) { /* the start code that ended the last one; only now is this buffer free */
        to[0] = to[1] = 0;
        to[2] = 1;
        to[3] = last;
        size = 4;
    }
    while (!ready && !over) {
        if (inLeft == 0) {
            if (!(in = sector())) {
                return 0;
            }
            inLeft = 2048;
        }
        inLeft--;
        last = last << 8 | (to[size++] = *in++);
        if (last >> 8 == 1) {
            int code = last & 255;

            if (code == 0xB7) { /* the end */
                over = 1;
            } else if (slices && (code == 0 || code == 0xB3 || code == 0xB8)) {
                ready = 1;
            }
            slices |= code >= 1 && code <= 0xAF;
            if (over || ready) {
                size -= 4;
                ready = slices;
            }
        }
        if (size == UNIT) {
            stop("a movie's picture is too large", UNIT);
        }
    }
    return 1;
}

/* hands the picture over; 0: the decoder is busy */
static int send(void)
{
    vdecAU au = {(u32)(u64)(units + sent % UNITS * UNIT), size, {VDEC_TS_INVALID, VDEC_TS_INVALID}, {VDEC_TS_INVALID, VDEC_TS_INVALID}, sent, 0};
    s32 e = vdecDecodeAu(handle, VDEC_DECODER_MODE_NORMAL, &au);

    if (e == (s32)VDEC_ERROR_BUSY) {
        return 0;
    }
    CHECK(e);
    sent++;
    slices = ready = size = 0;
    return 1;
}

/* the next picture, into the player's buffer; other threads get their turn while there is none */
int sceMpegGetPicture(Movie *m, u32 buffer, int blocks)
{
    vdecPictureFormat format = {VDEC_PICFMT_YUV420P, VDEC_COLOR_MATRIX_BT601, 0};
    int got = 0;

    for (;;) {
        if (failed) {
            stop("the movie decoder", failed);
        }
        if (taken < picturesOut && !got) {
            u32 item;
            const vdecMPEG2Info *info;

            CHECK(vdecGetPicItem(handle, &item));
            info = AT(((vdecPicture *)AT(item))->codec_specific_addr);
            m->width = info->width;
            m->height = info->height;
            if (m->width != 720 || m->height != 480) {
                stop("a movie that is not 720x480", m->width << 16 | m->height);
            }
            CHECK(vdecGetPicture(handle, &format, AT(buffer)));
            taken++;
            m->count++;
            got = 1;
        }
        finished = sequenceDone && taken == picturesOut;
        if (finished || (got && !(over && !ready))) { /* near the end: is it the last one? */
            return got ? 0 : -1;
        }
        if (got && taken < picturesOut) {
            return 0;
        }
        if (!ended && sent - unitsDone < UNITS && cut()) {
            if (ready) {
                if (send()) {
                    continue;
                }
            } else {
                CHECK(vdecEndSequence(handle));
                ended = 1;
            }
        }
        ((Call)AT(nodata.function))((u32)(u64)m, 0, nodata.data);
    }
}
