/*
 * Decodes the title's trailer (advertise.pss, straight out of the game's DATA.DF) with the PS3's own MPEG-2 decoder, as fast as it can.
 * Built, and its pictures compared, by movie.py. No sound, nothing shown.
 *
 * Writes times to LOG and some pictures to PICTURES (each 720x480, Y then U then V): every EVERYth, and all of RUN from RUN_AT on.
 */
#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <ppu-asm.h>
#include <ppu-types.h>
#include <codec/vdec.h>
#include <sys/file.h>
#include <sys/process.h>
#include <sys/systime.h>
#include <sysmodule/sysmodule.h>

#define LOG "/dev_hdd0/tmp/ico_log.txt"
#define PICTURES "/dev_hdd0/tmp/ico_movie.yuv"
#define DATA "/dev_hdd0/ico/DFDATAS/DATA.DF"
enum { W = 720, H = 480, PICTURE = W * H * 3 / 2, EVERY = 50, RUN_AT = 1950, RUN = 30, UNITS = 4, UNIT = 512 << 10 };
SYS_PROCESS_PARAM(1001, 0x40000)

static s32 log_, movie;
static u64 moviePlace, movieLeft;
static char text[400];
#define SAY(...) do { u64 done; sysLv2FsWrite(log_, text, sprintf(text, __VA_ARGS__), &done); } while (0)
#define TRY(x) do { s32 e = (x); if (e) { SAY(#x ": %08x\nSTOPPED\n", e); sysProcessExit(1); } } while (0)

static double ms(void)
{
    unsigned long t;
    __asm__ __volatile__("mftb %0" : "=r"(t));
    return t / 79800.0;
}

static u32 little(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

static void openMovie(void)
{
    u8 entry[40];
    u64 n;
    u32 i, count;

    TRY(sysLv2FsOpen(DATA, SYS_O_RDONLY, &movie, 0, 0, 0));
    TRY(sysLv2FsRead(movie, entry, 4, &n));
    for (i = 0, count = little(entry); i < count; i++) {
        TRY(sysLv2FsRead(movie, entry, 40, &n));
        if (strcmp((char *)entry, "advertise.pss") == 0) {
            moviePlace = little(entry + 32);
            movieLeft = little(entry + 36);
            return;
        }
    }
    SAY("no advertise.pss\nSTOPPED\n");
    sysProcessExit(1);
}

/* the next bytes of the file */
static u8 chunk[1 << 20];
static u32 chunkAt, chunkEnd;
static double reading;

static int bytes(void *to, u32 size)
{
    while (size) {
        u32 n;
        if (chunkAt == chunkEnd) {
            u64 got = 0;
            double t = ms();
            if (movieLeft == 0) {
                return 0;
            }
            TRY(sysLv2FsRead(movie, chunk, movieLeft < sizeof chunk ? movieLeft : sizeof chunk, &got));
            reading += ms() - t;
            movieLeft -= got;
            chunkAt = 0;
            chunkEnd = got;
            if (got == 0) {
                return 0;
            }
        }
        n = chunkEnd - chunkAt < size ? chunkEnd - chunkAt : size;
        if (to) {
            memcpy(to, chunk + chunkAt, n);
            to = (u8 *)to + n;
        }
        chunkAt += n;
        size -= n;
    }
    return 1;
}

/* the video's next bytes, without the packets around them */
static u8 video[1 << 16];
static u32 videoAt, videoEnd;

static int more(void)
{
    u8 h[16];
    for (;;) {
        u32 size;
        if (!bytes(h, 4) || h[0] || h[1] || h[2] != 1 || h[3] == 0xB9) {
            return 0;
        }
        if (h[3] == 0xBA) { /* a pack */
            if (!bytes(h, 10) || !bytes(0, h[9] & 7)) {
                return 0;
            }
            continue;
        }
        if (!bytes(h + 4, 2)) {
            return 0;
        }
        size = h[4] << 8 | h[5];
        if (h[3] != 0xE0) {
            if (!bytes(0, size)) {
                return 0;
            }
            continue;
        }
        if (!bytes(h + 6, 3) || !bytes(0, h[8]) || !bytes(video, size - 3 - h[8])) {
            return 0;
        }
        videoAt = 0;
        videoEnd = size - 3 - h[8];
        if (videoEnd) {
            return 1;
        }
    }
}

/* The next picture with the headers before it. Returns its size, 0 at the end. */
static u32 unit(u8 *to)
{
    static u32 kept; /* start code that ended the one before */
    static int over;
    u32 n = 0, last = 0xFFFFFFFF;
    int slices = 0;

    if (over) {
        return 0;
    }
    if (kept) {
        to[0] = to[1] = 0;
        to[2] = 1;
        to[3] = kept & 255;
        n = 4;
    }
    for (;;) {
        if (videoAt == videoEnd && !more()) {
            over = 1;
            return n;
        }
        last = last << 8 | (to[n++] = video[videoAt++]);
        if (last >> 8 == 1) {
            int code = last & 255;
            if (slices && (code == 0 || code == 0xB3 || code == 0xB8)) {
                kept = last;
                return n - 4;
            }
            slices |= code >= 1 && code <= 0xAF;
        }
        if (n == UNIT) {
            SAY("a picture of more than %d bytes\nSTOPPED\n", UNIT);
            sysProcessExit(1);
        }
    }
}

static volatile u32 unitsDone, picturesOut, sequenceDone, failed;

static u32 onDecoder(u32 handle, u32 type, u32 data, u32 arg)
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

int main(void)
{
    static u8 *units, *picture;
    vdecType type = {VDEC_CODEC_TYPE_MPEG2, VDEC_MPEG2_MP_ML};
    vdecAttr attr;
    vdecConfig config;
    vdecClosure closure;
    vdecPictureFormat format = {VDEC_PICFMT_YUV420P, VDEC_COLOR_MATRIX_BT601, 0};
    u32 handle, sent = 0, taken = 0, size = 0, saved = 0, busy = 0;
    double from, last, slowest = 0, getting = 0, making = 0, sending = 0, saving = 0, t;
    s32 out, e;
    int ended = 0;

    sysLv2FsOpen(LOG, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &log_, 0666, 0, 0);
    TRY(sysLv2FsOpen(PICTURES, SYS_O_WRONLY | SYS_O_CREAT | SYS_O_TRUNC, &out, 0666, 0, 0));
    openMovie();
    {
        u64 at;
        TRY(sysLv2FsLSeek64(movie, moviePlace, SEEK_SET, &at));
    }
    TRY(sysModuleLoad(SYSMODULE_VDEC_MPEG2));
    TRY(vdecQueryAttr(&type, &attr));
    SAY("decoder: %u bytes, %d units at once, version %08x %08x; %d SPUs\n", attr.mem_size, attr.cmd_depth, attr.ver_major, attr.ver_minor, SPUS);
    config.mem_addr = (u32)(u64)memalign(1 << 20, attr.mem_size);
    config.mem_size = attr.mem_size;
    config.ppu_thread_prio = 900;
    config.ppu_thread_stack_size = 0x4000;
    config.spu_thread_prio = 100;
    config.num_spus = SPUS;
    closure.fn = (u32)__get_opd32(onDecoder);
    closure.arg = 0;
    TRY(vdecOpen(&type, &config, &closure, &handle));
    TRY(vdecStartSequence(handle));
    units = memalign(128, UNITS * UNIT);
    picture = memalign(128, PICTURE);

    from = last = ms();
    while (!sequenceDone || taken < picturesOut) {
        if (failed) {
            SAY("decoder error %08x after %u pictures\nSTOPPED\n", failed, taken);
            sysProcessExit(1);
        }
        if (taken < picturesOut) {
            u32 itemAt;
            vdecPicture *item;
            const vdecMPEG2Info *info;
            t = ms();
            TRY(vdecGetPicItem(handle, &itemAt));
            item = (vdecPicture *)(u64)itemAt;
            info = (vdecMPEG2Info *)(u64)item->codec_specific_addr;
            if (taken < 6 || item->status || item->attr) {
                SAY("picture %u: status %08x attr %u, %u bytes, %ux%u, type %d structure %d, progressive %d, top first %d, repeat %d\n", taken, item->status,
                    item->attr, item->picture_size, info->width, info->height, info->picture_coding_type[0], info->picture_structure[0], info->progressive_frame,
                    info->top_field_first, info->repeat_first_field);
            }
            TRY(vdecGetPicture(handle, &format, picture));
            getting += ms() - t;
            if (t - last > slowest && taken > 10) {
                slowest = t - last;
            }
            if (taken % EVERY == 0 || (taken >= RUN_AT && taken < RUN_AT + RUN)) {
                u64 n;
                double w = ms();
                TRY(sysLv2FsWrite(out, picture, PICTURE, &n));
                saving += ms() - w;
                saved++;
            }
            last = ms();
            taken++;
        } else if (!ended && sent - unitsDone < UNITS) {
            u8 *to = units + sent % UNITS * UNIT;
            if (size == 0) { /* else it was too busy for this one */
                t = ms();
                size = unit(to);
                making += ms() - t;
            }
            if (size == 0) {
                TRY(vdecEndSequence(handle));
                ended = 1;
                continue;
            }
            vdecAU au = {(u32)(u64)to, size, {VDEC_TS_INVALID, VDEC_TS_INVALID}, {VDEC_TS_INVALID, VDEC_TS_INVALID}, sent, 0};
            t = ms();
            e = vdecDecodeAu(handle, VDEC_DECODER_MODE_NORMAL, &au);
            if (e == (s32)VDEC_ERROR_BUSY) {
                busy++;
                sysUsleep(100);
                continue;
            }
            TRY(e);
            size = 0;
            sending += ms() - t;
            sent++;
        } else {
            sysUsleep(100);
        }
        if (ms() - from > 150000) {
            SAY("too slow: %u pictures\nSTOPPED\n", taken);
            sysProcessExit(0);
        }
    }
    t = ms() - from;
    SAY("%u units, %u pictures, %u saved, %.0f ms, busy %u times\n", sent, taken, saved, t, busy);
    SAY("a picture: %.2f ms in all without saving, slowest %.1f; of these reading %.2f, cutting %.2f, handing over %.2f, getting %.2f\n", (t - saving) / taken,
        slowest, reading / taken, (making - reading) / taken, sending / taken, getting / taken);
    TRY(vdecClose(handle));
    SAY("DONE\n");
    sysLv2FsClose(out);
    sysLv2FsClose(log_);
    return 0;
}
