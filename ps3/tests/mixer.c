/*
 * Sony's sound library (sce/libsndn2/sound.c, as it is) on the port's mixer, on the PC: writes what one would hear. Started by
 * mixer.py. The starts and the stream's reading follow the game's s_init.c and adpcm_init.c.
 *
 * mixer IRX SECONDS REVERB [stream FILE HZ LOOPSTART SECTORS] [bank HD BD] [play TICK PROGRAM TONE]... > 48 kHz stereo, 16 bits
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sound.h>
#include "../src/mixer.h"

#define RING 0x5C000

static unsigned char irx[0x4000], iop[4 << 20] __attribute__((aligned(64)));
static int ticks;

int sceSifCallRpc(void *client, int number, int mode, void *send, int ssize, void *receive, int rsize, void *end, void *arg)
{
    if (number == 0x65) {
        mixer_init(iop, irx + MIXER_PITCHES);
    } else {
        int *w = send, i;
        for (i = 0; i < ssize / 16 && getenv("COMMANDS"); i++) {
            fprintf(stderr, "%d %02x %x %x %x\n", ticks, w[i * 4], w[i * 4 + 1], w[i * 4 + 2], w[i * 4 + 3]);
        }
        memcpy(receive, mixer_tick(send, ssize / 16), rsize);
    }
    return 0;
}

int sceSifCheckStatRpc(void *client) { return 0; }
int sceSifBindRpc(void *client, int number, int mode) { return 0; }
void sceSifInitRpc(int mode) {}
void FlushCache(int mode) {}

static int load(const char *name, void *to, int size)
{
    FILE *f = fopen(name, "rb");
    int n;

    if (f == 0) {
        perror(name);
        exit(1);
    }
    n = fread(to, 1, size, f);
    fclose(f);
    return n;
}

static void tick(void)
{
    static short out[800 * 2];

    SgCalledTickProc();
    mixer_mix(out, 800);
    fwrite(out, 4, 800, stdout);
    ticks++;
}

int main(int argc, char **argv)
{
    static int hd[0x4000] __attribute__((aligned(64)));
    int seconds = atoi(argv[2]), depth = atoi(argv[3]) * 32767 / 100, i, n, slots[4], vab = -1;
    int hz = 0, loop = 0, size = 0, seek = 0, pos = RING;
    FILE *file = 0;

    load(argv[1], irx, sizeof irx);
    SgInit();
    SgSetTickMode(60);
    SgSetReverbEndAddr(0, 0x1FFFFF);
    SgSetReverbEndAddr(1, 0x1DFFFF);
    SgSetReverbType(0, 4);
    SgSetReverbType(1, 4);
    for (i = 0; i < 2; i++) {
        SgSetReverbDepth(i, depth, depth);
        SgSetMasterVol(i, 0x3FFF, 0x3FFF);
    }
    for (i = 0; i < 4; i++) {
        slots[i] = SgGetSpuSlotMalloc(1);
    }
    SgStAdpcmInit();

    for (i = 4; i < argc; i++) {
        if (!strcmp(argv[i], "stream")) {
            file = fopen(argv[i + 1], "rb");
            hz = atoi(argv[i + 2]);
            loop = atoi(argv[i + 3]) * 2048;
            size = atoi(argv[i + 4]) * 2048;
            fread(iop, 1, RING, file);
            for (n = 0; n < 2; n++) {
                int open[6] = {slots[n], 0x20002, 0, RING, 0x1E0000, 0x4000};
                open[2] = (int)iop + n * 0x400;
                open[4] += n * 0x4000;
                SgStAdpcmOpen(open);
                SgStAdpcmChannelVolume(1ULL << slots[n], n ? 0 : 0x3FFF, n ? 0x3FFF : 0);
            }
        } else if (!strcmp(argv[i], "bank")) {
            load(argv[i + 1], hd, sizeof hd);
            n = load(argv[i + 2], iop + RING * 2, 0x200000);
            vab = SgVabOpenFakeBody(hd, 0x5010);
            SgSetSeMasterVol(vab, 127);
            SgDmaWrite((unsigned)iop + RING * 2, 0x5010 & ~0xF, n);
        }
    }
    tick();
    SgStAdpcmPlay(file ? 1ULL << slots[0] | 1ULL << slots[1] : 0);

    while (ticks < seconds * 60) {
        if (file) {
            int now = SgStAdpcmIopReadAddr(slots[0]);
            if (now != seek) {
                n = now > seek ? now - seek : RING - seek;
                if (n > 0x1EAAA || now < seek) {
                    fseek(file, pos, SEEK_SET);
                    fread(iop + seek, 1, n, file);
                    pos += n;
                    seek = (seek + n) % RING;
                }
                if (pos >= size) {
                    pos = loop + pos - size;
                }
            }
            SgStAdpcmChannelPitch(1ULL << slots[0], hz);
            SgStAdpcmChannelPitch(1ULL << slots[1], hz);
        }
        for (i = 4; i < argc; i++) {
            if (!strcmp(argv[i], "play") && atoi(argv[i + 1]) == ticks) {
                n = SgSePlay(vab, atoi(argv[i + 2]), atoi(argv[i + 3]));
                if (n < 0) {
                    fprintf(stderr, "%s %s does not play\n", argv[i + 2], argv[i + 3]);
                }
            }
        }
        tick();
    }
    return 0;
}
