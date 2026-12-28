/*
 * The sound output: a thread of its own mixes (mixer.c) at the pace of the PS3's audio hardware, 256 samples at a time, 48 kHz. And the calls
 * with which Sony's library (sce/libsndn2/sound.c) reaches the sound driver on the PS2's second processor.
 *
 * Different from the PS2: a command takes effect at the next 256 samples (up to 5 ms later).
 *
 * In runs that must repeat exactly (kernelTimed is not 1), each tick mixes its sixtieth of a second itself, because the game waits for sounds to end.
 *
 * This file is built with the PS3 library's own headers and 8-byte pointers, not the game's (see the Makefile): pass numbers and addresses only.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <audio/audio.h>
#include <sys/mutex.h>
#include <sys/process.h>
#include <sys/thread.h>
#include "mixer.h"

#define DRIVER "/dev_hdd0/ico/SNDN2DRV.IRX" /* the disc's, for its table of pitches */
#define CHECK(x) do { int e = (x); if (e) stop(#x, e); } while (0)
enum { BLOCKS = 8, AHEAD = 2, KEEP = 1 << 14 }; /* AHEAD: blocks written before they are played */

extern char iopMemory[];
extern int kernelTimed;
extern void debug_assertMessage(const char *file, int line, const char *mes);

unsigned long audioSpent, audioMost, audioCount, audioLate; /* for tests/console.c: time mixing 256 samples, times the thread came too late */

static sys_mutex_t lock;
static audioPortConfig port;
static sys_event_queue_t queue;
static short kept[KEEP][2]; /* mixed by ticks, not played yet */
static volatile unsigned long keptIn, keptOut;

static void stop(const char *what, int error)
{
    char s[200];

    snprintf(s, sizeof s, "%s: %08x", what, error);
    debug_assertMessage("audio.c", 0, s);
    sysProcessExit(1);
}

static unsigned long now(void)
{
    unsigned long t;
    __asm__ __volatile__("mftb %0" : "=r"(t));
    return t;
}

static void block(float *to)
{
    static short s[AUDIO_BLOCK_SAMPLES][2];
    int i;

    if (kernelTimed == 1) {
        unsigned long t = now();
        CHECK(sysMutexLock(lock, 0));
        mixer_mix(s[0], AUDIO_BLOCK_SAMPLES);
        CHECK(sysMutexUnlock(lock));
        t = now() - t;
        audioSpent += t;
        audioCount++;
        if (t > audioMost) {
            audioMost = t;
        }
    } else {
        for (i = 0; i < AUDIO_BLOCK_SAMPLES; i++) {
            int any = keptOut != keptIn;
            s[i][0] = any ? kept[keptOut % KEEP][0] : 0;
            s[i][1] = any ? kept[keptOut % KEEP][1] : 0;
            keptOut += any;
        }
    }
    for (i = 0; i < AUDIO_BLOCK_SAMPLES; i++) {
        to[i * 2] = s[i][0] / 32768.0f;
        to[i * 2 + 1] = s[i][1] / 32768.0f;
    }
}

static void play(void *arg)
{
    volatile u64 *playing = (volatile u64 *)(u64)port.readIndex;
    int done = *playing;
    sys_event_t event;

    for (;;) {
        int target;
        CHECK(sysEventQueueReceive(queue, &event, 0));
        target = (*playing + AHEAD) % BLOCKS;
        if (done == (int)*playing) {
            audioLate++;
        }
        while (done != target) {
            done = (done + 1) % BLOCKS;
            block((float *)(u64)port.audioDataStart + done * AUDIO_BLOCK_SAMPLES * 2);
        }
    }
}

static void begin(void)
{
    static unsigned char irx[0x4000];
    static int started;
    sys_mutex_attr_t attr;
    audioPortParam param = {AUDIO_PORT_2CH, AUDIO_BLOCK_8, 0, 1.0f};
    sys_ppu_thread_t id;
    sys_ipc_key_t key;
    u32 number;
    int fd, n = 0;

    if (started) {
        CHECK(sysMutexLock(lock, 0));
        mixer_init(iopMemory, irx + MIXER_PITCHES);
        CHECK(sysMutexUnlock(lock));
        return;
    }
    started = 1;
    fd = open(DRIVER, O_RDONLY);
    if (fd >= 0) {
        n = read(fd, irx, sizeof irx);
        close(fd);
    }
    if (n < MIXER_PITCHES + 620 * 2) {
        stop(DRIVER " is missing: copy it from the disc", 0);
    }
    mixer_init(iopMemory, irx + MIXER_PITCHES);
    sysMutexAttrInitialize(attr);
    attr.attr_protocol = SYS_MUTEX_PROTOCOL_PRIO_INHERIT;
    CHECK(sysMutexCreate(&lock, &attr));
    CHECK(audioInit());
    CHECK(audioPortOpen(&param, &number));
    CHECK(audioGetPortConfig(number, &port));
    CHECK(audioCreateNotifyEventQueue(&queue, &key));
    CHECK(audioSetNotifyEventQueue(key));
    CHECK(audioPortStart(number));
    CHECK(sysThreadCreate(&id, play, 0, 200, 0x4000, 0, "sound"));
}

int sceSifBindRpc(void *client, int number, int mode)
{
    ((int *)client)[9] = 1; /* serve: there */
    return 0;
}

int sceSifCheckStatRpc(void *client) { return 0; } /* finished */

int sceSifCallRpc(void *client, int number, int mode, void *send, int ssize, void *receive, int rsize, void *end, void *arg)
{
    if (number == 0x65) {
        begin();
        return 0;
    }
    CHECK(sysMutexLock(lock, 0));
    memcpy(receive, mixer_tick(send, ssize / 16), rsize);
    if (kernelTimed != 1) {
        static short s[801][2];
        static int ticks;
        int i, n = 800 + (ticks++ % 5 != 0); /* 48000 * 1001 / 60000 = 800.8 */

        mixer_mix(s[0], n);
        for (i = 0; i < n && keptIn - keptOut < KEEP; i++) {
            kept[keptIn % KEEP][0] = s[i][0];
            kept[keptIn % KEEP][1] = s[i][1];
            keptIn++;
        }
    }
    CHECK(sysMutexUnlock(lock));
    return 0;
}
